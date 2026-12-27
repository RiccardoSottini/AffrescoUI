/// @file
/// Screen::fileChanges(): a change as a reviewer reads it, file by file (VERSION_CONTROL.md, "The changes, file
/// by file"): each file's entries before and after, printed in a notation, with what the change does besides.

#include "ScreenImpl.hpp"

#include "affresco/core/TextDiff.hpp"
#include "affresco/notation/Notation.hpp"

#include <affresco/lisp/Document.hpp>

#include <algorithm>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace affresco {

namespace {

/// The longest text a file's side may print to, in bytes: past it, the file is listed without its text or
/// counts.
constexpr std::size_t mostFileText = 4U << 20;

/// The name of the row that lists what a change did to the live state, which no file holds.
constexpr const char* stateRow = "live state";

/// What a request names: the two sides of a change.
struct Sides {
	json before;                ///< The document before it.
	json after;                 ///< The document after it.
	json patch;                 ///< From one to the other.
	json description;           ///< Who, what and how it stands.
	json state = json::array(); ///< What it did to the live state that the sides don't show (stateOperations()).
};

/// A path's first member.
/// @param pointer The path.
/// @return Its key, as written in the pointer.
[[nodiscard]] std::string_view sectionOf(std::string_view pointer) {
	if(pointer.empty()) return pointer;
	pointer.remove_prefix(1);
	return pointer.substr(0, pointer.find('/'));
}

/// Tells whether a path is in a feature's program, which is listed on its own, as the program is. Such a path is
/// `/features/<name>/provides/program...`.
/// @param path The path.
/// @return true if it is.
[[nodiscard]] bool inFeatureProgram(std::string_view path) {
	constexpr std::string_view features = "/features/", program = "/provides/program";
	if(!path.starts_with(features)) return false;
	const std::size_t slash = path.find('/', features.size());
	if(slash == std::string_view::npos) return false;
	const std::string_view rest = path.substr(slash);
	return rest.starts_with(program) && (rest.size() == program.size() || rest[program.size()] == '/');
}

/// The paths a patch touches, without assets and programs, which are listed on their own.
/// @param patch The patch.
/// @return The paths, as written.
[[nodiscard]] std::set<std::string> touchedPaths(const json& patch) {
	std::set<std::string> paths;
	for(const json& operation : patch) {
		for(const char* key : {"path", "from"})
			if(operation.contains(key) && operation[key].is_string()) {
				std::string path = operation[key].get<std::string>();
				if(sectionOf(path) != "assets" && sectionOf(path) != "program" && !inFeatureProgram(path))
					paths.insert(std::move(path));
			}
	}
	return paths;
}

/// Whether project() leaves a member out: the document's assets and program, listed on their own, and the live
/// state but for what the change touches (at, above or below it).
/// @param pointer The path of the value the member is in.
/// @param key The member's key.
/// @param path The member's path.
/// @param touched The paths the change touches.
/// @return Whether it is left out.
bool leftOut(const std::string& pointer, const std::string& key, const std::string& path,
             const std::set<std::string>& touched) {
	if(pointer.empty() && (key == "assets" || key == "program")) return true;
	if(sectionOf(path) != "state") return false;
	const auto near = [&path](const std::string& t) {
		return t == path || t.starts_with(path + '/') || path.starts_with(t + '/');
	};
	return std::ranges::none_of(touched, near);
}

/// A file's part of a document, in the document's order. The live state is left out but for what the change
/// touches: it is the running app's and not what the file says, and it can be large.
/// @param value The value.
/// @param pointer Its path.
/// @param file The file.
/// @param sources Who holds what.
/// @param touched The paths the change touches.
/// @param out Where the file's members go.
void project(const json& value, const std::string& pointer, const std::string& file, const detail::SourceMap& sources,
             const std::set<std::string>& touched, json& out) {
	for(const auto& [key, member] : value.items()) {
		const std::string path = detail::SourceMap::child(pointer, key);
		if(leftOut(pointer, key, path, touched)) continue;
		if(member.is_object() && (sources.hasEntriesBelow(path) || sectionOf(path) == "state")) {
			json part = json::object();
			project(member, path, file, sources, touched, part);
			if(!part.empty()) out[key] = std::move(part);
		} else if(sources.ownerOf(path) == file) {
			out[key] = member;
		}
	}
}

/// Splits a text into lines.
/// @param text The text.
/// @return Its lines, views into it.
[[nodiscard]] std::vector<std::string_view> linesOf(std::string_view text) {
	std::vector<std::string_view> lines;
	while(!text.empty()) {
		const std::size_t end = text.find('\n');
		lines.push_back(text.substr(0, end));
		text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
	}
	return lines;
}

/// Prints a value as the file would be read.
/// @param value The value.
/// @param lisp Whether in the Lisp notation.
/// @return The text; nothing for an empty side.
[[nodiscard]] std::string printed(const json& value, bool lisp) {
	if(value.empty()) return {};
	std::string text = lisp ? notation::write(value, notation::Notation::Lisp) : value.dump(1, '\t');
	while(text.ends_with('\n')) text.pop_back(); // a last line break would show as an empty last line
	return text;
}

/// The entries of the live state that operations altered or took away.
/// @param operations The operations (Sides::state).
/// @param added Set to true if one added a whole entry, which may have replaced one of that name.
/// @return Their paths; an empty one for the whole state.
[[nodiscard]] std::set<std::string> alteredEntries(const json& operations, bool& added) {
	std::set<std::string> altered;
	const auto touch = [&](const std::string& path, const std::string& kind) {
		if(sectionOf(path) != "state") return;
		const std::size_t entry = path.find('/', 1);
		if(entry == std::string::npos) altered.insert(std::string()); // the whole state
		else if(const std::size_t inside = path.find('/', entry + 1); inside != std::string::npos || kind != "add")
			altered.insert(path.substr(0, inside));
		else added = true;
	};
	for(const json& operation : operations) {
		const std::string kind = operation.value("op", std::string());
		if(kind == "test") continue;
		touch(operation.value("path", std::string()), kind);
		if(kind == "move") touch(operation.value("from", std::string()), kind); // a copy leaves what it reads
	}
	return altered;
}

/// Counts in an impact what a change did to the live state, which the documents its impact compares don't hold: a
/// commit's operations on "/state" are kept apart from them.
/// @param impact The impact from the documents, or null.
/// @param operations The operations (Sides::state).
/// @return The impact. Its "state" is left out when all that is known is that whole entries were added: whether one
/// replaced an entry of that name isn't recorded, so nothing is said either way.
[[nodiscard]] json withStateOperations(json impact, const json& operations) {
	if(!impact.is_object()) return impact;
	bool added = false;
	const std::size_t altered = alteredEntries(operations, added).size();
	const std::size_t known = impact.value("state", std::size_t{0});
	if(altered > known) {
		impact["state"] = altered;
		// "logic" counts the state's entries too, as it does where the documents hold them
		impact["logic"] = impact.value("logic", std::size_t{0}) + altered - known;
	} else if(known == 0 && added) impact.erase("state");
	return impact;
}

/// A proposal closed without being merged, as its branch left it: read-only, from its base to its head.
/// @param versions The version control.
/// @param committed main's head as a document, its live state in it.
/// @param id The proposal's id.
/// @param head Its head, which must match if it isn't null: ids restart with a new history.
/// @return The sides.
/// @throws DocumentError If no closed proposal is kept with that id (and head).
[[nodiscard]] Sides closedSides(const VersionControl& versions, const json& committed, int id, const json& head) {
	const std::vector<ClosedProposalInfo> closed = versions.closedProposals();
	const auto found = std::ranges::find_if(closed, [&](const ClosedProposalInfo& p) {
		return p.id == id && (head.is_null() || (head.is_string() && head.get_ref<const std::string&>() == p.head));
	});
	if(found == closed.end())
		expect::fail("proposal",
		             "there is no proposal " + std::to_string(id) + (head.is_null() ? "" : " at that head"));
	Sides sides;
	sides.patch = versions.diff(found->base, found->head);
	sides.before = committed.patch(versions.diff("HEAD", found->base));
	sides.after = committed.patch(versions.diff("HEAD", found->head));
	sides.state = versions.stateOperations(found->base, found->head);
	sides.description = {{"kind", "proposal"},
	                     {"proposal", id},
	                     {"author", found->author},
	                     {"message", found->message},
	                     {"head", found->head},
	                     {"base", found->base},
	                     {"closed", true},
	                     {"outcome", found->outcome},
	                     {"reason", found->reason},
	                     {"time", found->time},
	                     {"closedAt", found->closedAt},
	                     {"impact", withStateOperations(versions.impact(found->base, found->head), sides.state)}};
	return sides;
}

/// What a request names, with the documents on both sides.
/// @param versions The version control.
/// @param committed main's head as a document, its live state in it.
/// @param request `proposal` (with `head` for one closed without being merged: closedSides()), or `from` and `to`.
/// @return The sides.
/// @throws DocumentError If there is no such proposal or commit.
[[nodiscard]] Sides sidesOf(const VersionControl& versions, const json& committed, const json& request) {
	Sides sides;
	if(request.contains("proposal")) {
		const int id = expect::integer(request["proposal"], "proposal");
		const json head = request.value("head", json());
		const std::vector<ProposalInfo> open = versions.proposals();
		const auto found = std::ranges::find(open, id, &ProposalInfo::id);
		if(found == open.end() || (!head.is_null() && head != json(found->head)))
			return closedSides(versions, committed, id, head);
		sides.patch = versions.proposalDiff(id);
		sides.before = committed;
		sides.after = committed.patch(sides.patch);
		sides.description = {{"kind", "proposal"},      {"proposal", id},
		                     {"author", found->author}, {"message", found->message},
		                     {"head", found->head},     {"reason", found->reason},
		                     {"policy", found->policy}, {"behaviour", found->behaviour},
		                     {"person", found->person}, {"conflicts", found->conflicts},
		                     {"assets", found->assets}, {"run", found->run},
		                     {"impact", found->impact}};
		return sides;
	}
	const json to = request.value("to", json("HEAD"));
	const CommitInfo newer = versions.resolve(to);
	// The commit's own parent when only `to` is named, as `git show` compares it
	const json from = request.contains("from") ? request["from"] : json(newer.number > 0 ? newer.number - 1 : 0);
	sides.patch = versions.diff(from, to);
	sides.before = committed.patch(versions.diff("HEAD", from));
	sides.after = committed.patch(versions.diff("HEAD", to));
	sides.state = versions.stateOperations(from, to);
	sides.description = {{"kind", "commit"},
	                     {"commit", newer.id},
	                     {"revision", newer.number},
	                     {"author", newer.author},
	                     {"message", newer.message},
	                     {"head", newer.id},
	                     {"from", from},
	                     {"to", to},
	                     {"impact", withStateOperations(versions.impact(from, to), sides.state)}};
	return sides;
}

/// The assets a patch brings or removes, for a commit (a proposal's say so themselves).
/// @param patch The patch.
/// @return `[{"name", "removed"}]`.
[[nodiscard]] json assetsOfPatch(const json& patch) {
	json assets = json::array();
	for(const json& operation : patch) {
		const std::string path = operation.value("path", std::string());
		if(sectionOf(path) != "assets" || path.size() <= std::string_view("/assets/").size()) continue;
		json asset = {{"name", path.substr(std::string_view("/assets/").size())}};
		if(operation.value("op", std::string()) == "remove") asset["removed"] = true;
		assets.push_back(std::move(asset));
	}
	return assets;
}

/// One file's row: its counts and, when asked for, its texts.
/// @param shown The name to show.
/// @param original The file's text before the change.
/// @param modified Its text after it.
/// @param withText Whether to give the texts.
/// @return `{"file", "added", "removed", "before"?, "after"?}`, or with `"tooLarge": true`.
[[nodiscard]] json textRow(const std::string& shown, const std::string& original, const std::string& modified,
                           bool withText) {
	json row = {{"file", shown}};
	if(original.size() > mostFileText || modified.size() > mostFileText) {
		row["tooLarge"] = true;
		return row;
	}
	const std::vector<std::string_view> oldLines = linesOf(original);
	const std::vector<std::string_view> newLines = linesOf(modified);
	std::size_t added = 0;
	std::size_t removed = 0;
	for(const DiffEdit& edit : diffLines(oldLines, newLines)) {
		if(edit.kind == DiffEdit::Kind::Insert) added += edit.count;
		else if(edit.kind == DiffEdit::Kind::Delete) removed += edit.count;
	}
	row["added"] = added;
	row["removed"] = removed;
	if(withText) {
		row["before"] = original;
		row["after"] = modified;
	}
	return row;
}

/// The row of what a change did to the live state that no file shows (Sides::state): its operations, one after
/// another, as they were submitted. The live state before them isn't kept, so they are all added lines.
/// @param operations The operations.
/// @param lisp Whether in the Lisp notation.
/// @param withText Whether to give the texts.
/// @return The row, with `"state": true`.
[[nodiscard]] json stateText(const json& operations, bool lisp, bool withText) {
	std::string text;
	for(const json& op : operations) {
		if(!text.empty()) text += '\n';
		text += lisp ? printed(op, true) : op.dump(-1, ' ', false, json::error_handler_t::replace);
	}
	json row = textRow(stateRow, "", text, withText);
	row["state"] = true;
	return row;
}

/// A program's file as a reviewer reads it: its definitions' texts, comments and all, one after another.
/// @param program The program.
/// @param file The file.
/// @return The text; nothing if the program has no such file.
[[nodiscard]] std::string programText(const json& program, const std::string& file) {
	std::string text;
	if(!program.is_object() || !program.contains(file) || !program[file].is_object()) return text;
	for(const auto& [name, entry] : program[file].items()) {
		if(!text.empty()) text += "\n\n";
		if(entry.is_string()) text += entry.get_ref<const std::string&>();
	}
	return text;
}

/// The rows of the program's files a change touches: the app's own, and its features', each a
/// `features/<name>/<file>` (lisp::effectiveProgram()).
/// @param sides The two sides.
/// @param wanted The file to give the text of.
/// @param files Gets them.
void addProgramRows(const Sides& sides, const std::string& wanted, json& files) {
	const json was = lisp::effectiveProgram(sides.before), is = lisp::effectiveProgram(sides.after);
	std::set<std::string> names;
	for(const json* program : {&was, &is})
		if(program->is_object())
			for(const auto& [file, entries] : program->items()) names.insert(file);
	for(const std::string& file : names) {
		const std::string before = programText(was, file), after = programText(is, file);
		if(before != after) files.push_back(textRow(file, before, after, file == wanted));
	}
}

/// What a side of a change builds, as a reviewer reads it: the tree without the source or the live state.
/// @param rules The rules.
/// @param side The side, its live state in it.
/// @param lisp Whether in the Lisp notation.
/// @return The text; nothing if it holds no program.
[[nodiscard]] std::string builtText(const DocumentRules& rules, const json& side, bool lisp) {
	json source = side;
	source.erase("state");
	std::optional<json> tree = rules.built(source);
	if(!tree) return {};
	tree->erase("program");
	return printed(*tree, lisp);
}

} // namespace

json Screen::fileChanges(const json& request) const { return impl_->fileChanges(request); }

json Screen::source(const std::string& at) const { return impl_->runtime.source(at); }

json Screen::picks() const { return impl_->runtime.picks(); }

json Screen::Impl::fileChanges(const json& request) const {
	const VersionControl& versions = repository;
	const Sides sides = sidesOf(versions, repository.committedView(), request);
	const std::set<std::string> touched = touchedPaths(sides.patch);
	const std::string& entry = entryFile;
	const bool lisp =
	    request.value("notation", notation::notationOf(entry) == notation::Notation::Lisp ? "lisp" : "json") == "lisp";
	std::set<std::string> owners;
	for(const std::string& path : touched) owners.insert(sources.ownerOf(path));

	const std::string wanted = request.value("file", std::string());
	json files = json::array();
	for(const std::string& owner : owners) {
		const std::string shown = detail::shownName(owner, entry, screenFolder);
		json before = json::object();
		json after = json::object();
		project(sides.before, "", owner, sources, touched, before);
		project(sides.after, "", owner, sources, touched, after);
		files.push_back(textRow(shown, printed(before, lisp), printed(after, lisp), shown == wanted));
	}
	addProgramRows(sides, wanted, files);
	// Beside the definitions, what they build: it is what the running app shows
	if(const std::string before = builtText(rules, sides.before, lisp), after = builtText(rules, sides.after, lisp);
	   before != after) {
		json row = textRow("what it builds", before, after, wanted == "what it builds");
		row["built"] = true;
		files.push_back(std::move(row));
	}
	if(!sides.state.empty()) files.push_back(stateText(sides.state, lisp, wanted == stateRow));
	json answer = sides.description;
	answer["files"] = std::move(files);
	answer["notation"] = lisp ? "lisp" : "json";
	if(!answer.contains("assets")) answer["assets"] = assetsOfPatch(sides.patch);
	return answer;
}

} // namespace affresco
