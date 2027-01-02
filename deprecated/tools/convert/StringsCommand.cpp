/// @file
/// `affrescoui_convert strings`: moves the text an app written in JSON says in place, or keeps in its screen's
/// "strings", to one language file per language. Only what must change in a file changes: its layout stays.

#include "Commands.hpp"
#include "JsonText.hpp"
#include "commands/Strings.hpp"

#include <affresco/format/Literals.hpp>
#include <affresco/notation/Notation.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <set>

namespace affresco::cli {

namespace fs = std::filesystem;

namespace {

using strings::App;
using strings::isLanguage;
using strings::literalsOf;
using strings::OwnFile;
using strings::readApp;
using strings::shownName;
using strings::stringsOf;

/// The option that has no value.
constexpr std::array<std::string_view, 1> stringsFlags = {"--write"};

/// A change to a file's text.
struct Splice {
	std::size_t at;     ///< Where it starts.
	std::size_t length; ///< What it replaces.
	std::string text;   ///< What goes there.
};

/// Applies changes to a text.
/// @param text The text.
/// @param splices The changes, which don't overlap.
/// @return The new text.
std::string spliced(std::string text, std::vector<Splice> splices) {
	std::ranges::sort(splices, std::greater<>{}, &Splice::at); // from the end, so the offsets before stay right
	for(const Splice& splice : splices) text.replace(splice.at, splice.length, splice.text);
	return text;
}

/// The change that puts files first in a screen's "include": first, so that the screen's own text still wins
/// over what the other includes say, as it did while it held that text itself.
/// @param tree The screen, as written.
/// @param names The files to add.
/// @return The change.
Splice includeFirst(TextValue& tree, const std::vector<std::string>& names) {
	std::string listed;
	for(const std::string& name : names) listed += (listed.empty() ? "" : ", ") + json(name).dump();
	TextValue* include = memberOf(tree, "include");
	if(include == nullptr) {
		const TextValue* after = memberOf(tree, "version");
		if(after == nullptr) throw std::runtime_error("the screen has no \"version\"");
		return {after->end, 0, std::format(",{}\"include\": [{}]", tree.lead, listed)};
	}
	if(include->kind == TextValue::Kind::Scalar)
		return {include->start, include->end - include->start, std::format("[{}, {}]", listed, include->text)};
	if(include->members.empty()) return {include->start + 1, 0, listed};
	std::string each;
	for(const std::string& name : names) each += include->lead + json(name).dump() + ",";
	if(include->lead.empty()) each = listed + ", ";
	return {include->start + 1, 0, each};
}

/// Adds messages to a language's file, making it if it isn't there yet.
/// @param folder The screen's folder.
/// @param language The language.
/// @param messages Its keys and messages.
/// @param extension The file's extension.
/// @return The file's name as an include names it, and whether it is new.
std::pair<std::string, bool> addToLanguageFile(const fs::path& folder, const std::string& language,
                                               const json& messages, std::string_view extension) {
	const std::string name = std::format("locales/{}{}", language, extension);
	const fs::path path = folder / name;
	const bool isNew = !fs::exists(path);
	json document = isNew ? json{{"strings", {{language, json::object()}}}} : parseUntrusted(readFile(path));
	json& table = document["strings"][language];
	for(const auto& [key, message] : messages.items()) {
		if(table.contains(key) && table[key] != message)
			throw FileProblem(std::format("{}: '{}' already says something else", path.string(), key));
		table[key] = message;
	}
	fs::create_directories(path.parent_path());
	writeFile(path, printText(parseText(document.dump(1, '\t'))));
	return {name, isNew};
}

/// The texts of the languages a file's "strings" holds, and the change that takes them out of its text.
/// @param tree The file, as written.
/// @param section Its "strings".
/// @return The changes.
std::vector<Splice> withoutLanguages(TextValue& tree, const json& section) {
	const TextValue* written = memberOf(tree, "strings");
	if(written == nullptr || written->kind != TextValue::Kind::Object) return {};
	std::vector<Splice> splices;
	const auto& members = written->members;
	const auto isMoved = [&](const TextValue::Member& member) {
		const std::string key = json::parse(member.key).get<std::string>();
		return section.contains(key) && isLanguage(key, section[key]);
	};
	for(std::size_t i = 0; i < members.size(); ++i) {
		if(!isMoved(members[i])) continue;
		std::size_t last = i;
		while(last + 1 < members.size() && isMoved(members[last + 1])) ++last;
		if(last + 1 < members.size())
			splices.push_back({members[i].start, members[last + 1].start - members[i].start, ""});
		else if(i > 0)
			splices.push_back({members[i - 1].value.end, members[last].value.end - members[i - 1].value.end, ""});
		else // nothing else in it: "strings" goes too
			for(std::size_t m = 0; m < tree.members.size(); ++m)
				if(&tree.members[m].value == written) {
					const std::size_t from = m > 0 ? tree.members[m - 1].value.end : written->start;
					const std::size_t to = m + 1 < tree.members.size() && m == 0 ? tree.members[1].start : written->end;
					splices.push_back({from, to - from, ""});
				}
		i = last;
	}
	return splices;
}

/// Refuses a Lisp file: what moves literal texts reads JSON, and a program calls t() itself.
/// @param path The file.
/// @throws FileProblem If it is one.
void refuseLisp(const fs::path& path) {
	if(notation::notationOf(path) == notation::Notation::Lisp)
		throw FileProblem(path.string() + ": extract and split write JSON: a program says ~(t \"key\") itself, with a "
		                                  "file for each language");
}

/// `strings extract`: moves literal text to the default language's file, each replaced by its key.
/// @param app The screen.
/// @param write Write the files; else only list.
/// @return How it ended.
Exit extract(const App& app, bool write) {
	refuseLisp(app.entry);
	const json section = stringsOf(app);
	const std::string language = section.value("default", std::string("en"));
	json messages = json::object();
	const json known = section.value(language, json::object());
	std::map<const OwnFile*, std::vector<Splice>> edits;
	std::map<const OwnFile*, TextValue> trees;
	std::map<const OwnFile*, std::string> texts;
	std::size_t left = 0;
	for(const auto& [file, literal] : literalsOf(app)) {
		if(literal.built) {
			std::cout << std::format("{}: {}: left: text around an expression: {}\n", shownName(app, *file),
			                         literal.pointer, json(literal.text).dump());
			++left;
			continue;
		}
		const std::string message = format::messageOfText(literal.text);
		std::string key = literal.key;
		for(int n = 2; (messages.contains(key) && messages[key] != message) || known.contains(key); ++n)
			key = std::format("{}-{}", literal.key, n);
		messages[key] = message;
		std::cout << std::format("{}: {} -> {}\n", shownName(app, *file), literal.pointer, key);
		if(!texts.contains(file)) {
			refuseLisp(file->path);
			texts[file] = readFile(file->path);
			trees[file] = parseText(texts[file]);
		}
		const TextValue* value = valueAt(trees[file], literal.pointer);
		if(value == nullptr) throw std::runtime_error(file->path.string() + ": nothing at " + literal.pointer);
		edits[file].push_back(
		    {value->start, value->end - value->start, json(std::format("{{{{t('{}')}}}}", key)).dump()});
	}
	std::cout << std::format("{} texts to move, {} left\n", messages.size(), left);
	if(!write || messages.empty()) return Exit::Success;
	const auto [name, isNew] = addToLanguageFile(app.entry.parent_path(), language, messages, ".json");
	const OwnFile* entry = &app.files.front();
	if(!texts.contains(entry)) {
		texts[entry] = readFile(entry->path);
		trees[entry] = parseText(texts[entry]);
	}
	if(isNew) edits[entry].push_back(includeFirst(trees[entry], {name}));
	for(auto& [file, splices] : edits) writeFile(file->path, spliced(texts[file], std::move(splices)));
	return Exit::Success;
}

/// What `strings split` moves.
struct SplitPlan {
	std::map<std::string, json> languages; ///< Each language's messages, from every file.
	std::vector<const OwnFile*> holders;   ///< The files they leave.
	std::set<fs::path> emptied;            ///< The files with nothing else in them, which go.
	json settings = json::object();        ///< What the files that go said besides, such as the default language.
};

/// Whether a file holds nothing but its text, so that it can go once that has moved.
/// @param file The file.
/// @return Whether it does.
bool holdsOnlyStrings(const OwnFile& file) {
	static constexpr std::array<std::string_view, 5> plain = {"$schema", "format", "version", "note", "strings"};
	return std::ranges::all_of(file.document.items(), [](const auto& member) {
		return std::ranges::find(plain, std::string_view(member.key())) != plain.end();
	});
}

/// Reads what to move, through every file of a screen but the language files.
/// @param app The screen.
/// @return The plan.
/// @throws FileProblem If two files say different things for a key: which is meant is for a person to say.
SplitPlan splitPlanOf(const App& app) {
	const fs::path locales = app.entry.parent_path().lexically_normal() / "locales";
	SplitPlan plan;
	for(const OwnFile& file : app.files) {
		if(file.path.parent_path() == locales) continue;
		const json section = file.document.value("strings", json::object());
		if(!section.is_object()) continue;
		bool holds = false;
		for(const auto& [language, table] : section.items()) {
			if(!isLanguage(language, table)) continue;
			holds = true;
			json& messages = plan.languages.try_emplace(language, json::object()).first->second;
			for(const auto& [key, message] : table.items()) {
				if(messages.contains(key) && messages[key] != message)
					throw FileProblem(
					    std::format("{}: '{}' in {} differs from another file's", file.path.string(), key, language));
				messages[key] = message;
			}
		}
		if(!holds) continue;
		plan.holders.push_back(&file);
		if(&file == &app.files.front() || !holdsOnlyStrings(file)) continue;
		plan.emptied.insert(file.path);
		for(const auto& [key, value] : section.items())
			if(!isLanguage(key, value) && !plan.settings.contains(key)) plan.settings[key] = value;
	}
	return plan;
}

/// A file's "include" as a list.
/// @param file The file.
/// @return What it names.
json includesOf(const OwnFile& file) {
	const json named = file.document.value("include", json::array());
	return named.is_array() ? named : json::array({named});
}

/// Whether an include names a file that goes.
/// @param file The file that includes it.
/// @param include What it names.
/// @param emptied The files that go.
/// @return Whether it does.
bool namesEmptied(const OwnFile& file, const json& include, const std::set<fs::path>& emptied) {
	return include.is_string() &&
	       emptied.contains((file.path.parent_path() / include.get<std::string>()).lexically_normal());
}

/// The change that adds files to a file's "include" and takes away those that go.
/// @param file The file.
/// @param tree The file, as written.
/// @param names The files to add.
/// @param emptied The files that go; one of them is in its "include".
/// @return The change.
Splice includeWithout(const OwnFile& file, TextValue& tree, const std::vector<std::string>& names,
                      const std::set<fs::path>& emptied) {
	std::string listed;
	const auto list = [&listed](const json& name) { listed += (listed.empty() ? "" : ", ") + name.dump(); };
	std::ranges::for_each(names, list);
	for(const json& include : includesOf(file))
		if(!namesEmptied(file, include, emptied)) list(include);
	const TextValue* include = memberOf(tree, "include");
	return {include->start, include->end - include->start, std::format("[{}]", listed)};
}

/// The change that gives a screen the settings of the files that go. What the screen says itself stays.
/// @param tree The screen, as written.
/// @param section The screen's "strings".
/// @param settings The settings.
/// @return The change, if there is one.
std::optional<Splice> settingsChange(TextValue& tree, const json& section, const json& settings) {
	json added = json::object();
	for(const auto& [key, value] : settings.items())
		if(!section.contains(key)) added[key] = value;
	if(added.empty()) return std::nullopt;
	std::string listed;
	for(const auto& [key, value] : added.items())
		listed += std::format("{}{}: {}", listed.empty() ? "" : ", ", json(key).dump(), value.dump());
	const auto staysThere = [&](const auto& member) {
		const std::string& key = member.key();
		return !isLanguage(key, member.value());
	};
	TextValue* written = memberOf(tree, "strings");
	if(written != nullptr && std::ranges::any_of(section.items(), staysThere)) {
		return Splice{written->start + 1, 0, std::format("{}{},", written->lead, listed)};
	}
	const TextValue* after = memberOf(tree, "version");
	if(after == nullptr) throw std::runtime_error("the screen has no \"version\"");
	return Splice{after->end, 0, std::format(",{}\"strings\": {{ {} }}", tree.lead, listed)};
}

/// A file being changed.
struct FileEdit {
	std::string text;            ///< Its text.
	TextValue tree;              ///< That text, read.
	std::vector<Splice> splices; ///< The changes to it.
};

/// The changes to a screen's files that `strings split` makes, but for the language files themselves.
/// @param app The screen.
/// @param plan What moves.
/// @param names The language files that are new.
/// @return Each file's changes.
std::map<const OwnFile*, FileEdit> splitEdits(const App& app, const SplitPlan& plan,
                                              const std::vector<std::string>& names) {
	std::map<const OwnFile*, FileEdit> edits;
	const auto editOf = [&edits](const OwnFile& file) -> FileEdit& {
		const auto [place, isNew] = edits.try_emplace(&file);
		if(isNew) {
			refuseLisp(file.path);
			place->second.text = readFile(file.path);
			place->second.tree = parseText(place->second.text);
		}
		return place->second;
	};
	for(const OwnFile* file : plan.holders)
		if(!plan.emptied.contains(file->path)) {
			FileEdit& edit = editOf(*file);
			std::ranges::move(withoutLanguages(edit.tree, file->document.value("strings", json::object())),
			                  std::back_inserter(edit.splices));
		}
	const OwnFile& entry = app.files.front();
	for(const OwnFile& file : app.files) {
		const std::vector<std::string> added = &file == &entry ? names : std::vector<std::string>{};
		const json includes = includesOf(file);
		const bool removes = std::ranges::any_of(
		    includes, [&](const json& include) { return namesEmptied(file, include, plan.emptied); });
		if(plan.emptied.contains(file.path) || (!removes && added.empty())) continue;
		FileEdit& edit = editOf(file);
		edit.splices.push_back(removes ? includeWithout(file, edit.tree, added, plan.emptied)
		                               : includeFirst(edit.tree, added));
	}
	if(!plan.settings.empty()) {
		FileEdit& edit = editOf(entry);
		if(const auto change =
		       settingsChange(edit.tree, entry.document.value("strings", json::object()), plan.settings))
			edit.splices.push_back(*change);
	}
	return edits;
}

/// `strings split`: moves the languages of a screen's files to one file each, and removes the files left with
/// nothing else in them. The language files come first in the screen's "include", so its own text still wins.
/// @param app The screen.
/// @param write Write the files; else only list.
/// @return How it ended.
Exit split(const App& app, bool write) {
	refuseLisp(app.entry);
	const SplitPlan plan = splitPlanOf(app);
	const fs::path folder = app.entry.parent_path().lexically_normal();
	for(const auto& [language, messages] : plan.languages)
		std::cout << std::format("{}: {} keys -> locales/{}.json\n", language, messages.size(), language);
	for(const fs::path& file : plan.emptied)
		std::cout << std::format("{}: holds nothing else, so it goes\n",
		                         file.lexically_relative(folder).generic_string());
	if(!write || plan.languages.empty()) return Exit::Success;
	std::vector<std::string> names;
	for(const auto& [language, messages] : plan.languages) {
		const auto [name, isNew] = addToLanguageFile(app.entry.parent_path(), language, messages, ".json");
		if(isNew) names.push_back(name);
	}
	for(auto& [file, edit] : splitEdits(app, plan, names))
		writeFile(file->path, spliced(std::move(edit.text), std::move(edit.splices)));
	for(const fs::path& file : plan.emptied) fs::remove(file);
	return Exit::Success;
}

} // namespace

Exit moveStrings(std::span<const std::string_view> args) {
	if(args.empty()) throw UsageError("strings takes extract or split");
	const std::string_view action = args[0];
	const Arguments arguments(args.subspan(1), {}, stringsFlags);
	if(action != "extract" && action != "split") throw UsageError("strings takes extract or split");
	const App app = readApp(arguments.file());
	return action == "extract" ? extract(app, arguments.flag("--write")) : split(app, arguments.flag("--write"));
}

} // namespace affresco::cli
