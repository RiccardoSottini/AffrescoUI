/// @file
/// @brief Places in a built `program` section (Document.hpp): those that differ between two builds, and where each
/// node comes from: the entry, line and column whose form gives it its id.

#include <affresco/lisp/Document.hpp>

#include "program/DocumentParts.hpp"
#include "program/Rebuild.hpp"

#include <affresco/notation/Lexer.hpp>

#include <algorithm>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::lisp {

using notation::Lexer;
using notation::Token;
using notation::TokenKind;

namespace {

/// @brief The names two objects have, either or both.
/// @param before One. @param after The other.
/// @return Them, sorted.
std::set<std::string> keysOfBoth(const json& before, const json& after) {
	std::set<std::string> keys;
	for(const json* tree : {&before, &after})
		for(const auto& [key, value] : tree->items()) keys.insert(key);
	return keys;
}

/// @brief The members of two objects that differ, as JSON pointers.
/// @param before The earlier object.
/// @param after The later.
/// @param pointer Where the two are in their trees.
/// @param places Gets them.
void addMemberDifferences(const json& before, const json& after, const json::json_pointer& pointer,
                          std::vector<std::string>& places) {
	for(const std::string& member : keysOfBoth(before, after))
		if(!before.contains(member) || !after.contains(member) || before[member] != after[member])
			places.push_back((pointer / member).to_string());
}

/// @brief The members of two trees' objects that differ, as JSON pointers: each top-level key, or each member of
/// one that is an object in both.
/// @param before The earlier tree.
/// @param after The later.
/// @param places Gets them.
void addDifferences(const json& before, const json& after, std::vector<std::string>& places) {
	for(const std::string& key : keysOfBoth(before, after)) {
		const json::json_pointer pointer = json::json_pointer() / key;
		const bool both = before.contains(key) && after.contains(key);
		if(both && before[key] == after[key]) continue;
		if(!both || !before[key].is_object() || !after[key].is_object() || key == "root") {
			places.push_back(pointer.to_string());
			continue;
		}
		addMemberDifferences(before[key], after[key], pointer, places);
	}
}

} // namespace

std::vector<std::string> changedPlaces(const BuiltProgram& before, const BuiltProgram& after) {
	std::vector<std::string> places;
	if(!before.record || !after.record || after.record->whole || after.record->from != before.record->serial) {
		addDifferences(before.tree, after.tree, places);
		return places;
	}
	std::set<std::string> seen;
	for(const std::string& place : after.record->touched) {
		if(!seen.insert(place).second) continue;
		const json::json_pointer pointer(place);
		const bool had = before.tree.contains(pointer);
		const bool has = after.tree.contains(pointer);
		if(had != has || (had && before.tree[pointer] != after.tree[pointer])) places.push_back(place);
	}
	return places;
}

namespace {

/// @brief A `program` section as a Program whose entries each start on lines of their own: in each file, an entry
/// starts on the line after the previous one's last, so that a place names one entry (programOf() reads every entry
/// from line 1).
/// @param section The section, its shape checked.
/// @return The program, each entry read (Program::addEntry()), so that its kind is known.
/// @throws LispError If an entry isn't one form with its address, or a name is taken.
Program programWithOwnLines(const json& section) {
	Program program;
	for(const auto& [file, entries] : section.items()) {
		std::size_t line = 1;
		for(const auto& [name, text] : entries.items()) {
			if(name == namespaceEntry) {
				program.declareNamespace(file, text.get<std::string>());
				continue;
			}
			Entry entry;
			entry.file = file;
			entry.name = name;
			entry.text = text.get<std::string>();
			entry.line = line;
			line += static_cast<std::size_t>(std::ranges::count(entry.text, '\n')) + 1U;
			program.addEntry(std::move(entry));
		}
	}
	return program;
}

/// @brief A program's entries by file, each file's in the order of their start lines (programWithOwnLines()).
using EntriesByFile = std::map<std::string_view, std::vector<const Entry*>, std::less<>>;

/// @brief The entry whose lines hold a place a recording build noted.
/// @param files The program's entries by file; they start on lines of their own.
/// @param name The place's file.
/// @param line The place's line, as the entries' start lines count it.
/// @return The entry, or nullptr if none holds it.
const Entry* holderOf(const EntriesByFile& files, std::string_view name, std::size_t line) {
	const auto file = files.find(name);
	if(file == files.end()) return nullptr;
	const auto after =
	    std::ranges::upper_bound(file->second, line, std::less<>(), [](const Entry* entry) { return entry->line; });
	if(after == file->second.begin()) return nullptr;
	const Entry* holder = *std::prev(after);
	const auto lines = static_cast<std::size_t>(std::ranges::count(holder->text, '\n')) + 1U;
	return line < holder->line + lines ? holder : nullptr;
}

/// @brief Where each line of the entries' texts starts, worked out once per entry that holds a noted place, so that
/// finding many places in one large definition costs its text once.
class LineStarts {
public:
	/// @brief The byte where a line and a column of an entry's text are.
	/// @param entry The entry.
	/// @param line The line, from 1 at its text's first.
	/// @param column The column, from 1, in characters.
	/// @return The byte; the text's size if it is shorter.
	std::size_t offset(const Entry& entry, std::size_t line, std::size_t column) {
		auto [found, added] = starts_.try_emplace(&entry);
		std::vector<std::size_t>& starts = found->second;
		if(added) {
			starts.push_back(0);
			for(std::size_t at = 0; at < entry.text.size(); ++at)
				if(entry.text[at] == '\n') starts.push_back(at + 1U);
		}
		if(line == 0 || line > starts.size()) return entry.text.size();
		std::size_t at = starts[line - 1U];
		for(std::size_t columns = 1; columns < column && at < entry.text.size(); ++columns) {
			++at; // past a character: its first byte and those that continue it
			while(at < entry.text.size() && (static_cast<unsigned char>(entry.text[at]) & 0xC0U) == 0x80U) ++at;
		}
		return at;
	}

private:
	std::map<const Entry*, std::vector<std::size_t>> starts_; ///< By entry, where each line starts.
};

/// @brief How the node form at a byte of a text gives a node its id: written out, `(type#id` or `:id "id"` among its
/// properties, which come before its children; or as an expression, `:id ~name` or `:id ~(str "row" i)`.
/// @param text The text.
/// @param at Where the form starts.
/// @param id The id.
/// @return NodeOrigin::Id::Form if it writes that id, NodeOrigin::Id::Expression if an expression gives it, or
/// std::nullopt if no node form there has an id.
/// @throws DocumentError If the form doesn't read as tokens; it read in the build, so it does.
std::optional<NodeOrigin::Id> idOfForm(std::string_view text, std::size_t at, std::string_view id) {
	Lexer lexer(text.substr(at), true);
	if(lexer.next().kind != TokenKind::OpenNode) return std::nullopt;
	const Token head = lexer.next();
	if(head.kind != TokenKind::Word) return std::nullopt;
	if(const std::size_t hash = head.text.find('#'); hash != std::string_view::npos)
		return head.text.substr(hash + 1U) == id ? std::optional(NodeOrigin::Id::Form) : std::nullopt;
	for(Token key = lexer.next(); key.kind == TokenKind::Key; key = lexer.next()) {
		const Token value = lexer.next();
		if(lexer.name(key) != "id") {
			static_cast<void>(formEnd(lexer, value, ""));
			continue;
		}
		if(value.kind != TokenKind::String) return NodeOrigin::Id::Expression;
		return lexer.unquote(value.text, value.offset) == id ? std::optional(NodeOrigin::Id::Form) : std::nullopt;
	}
	return std::nullopt;
}

/// @brief Whether an id's text, in quotes, is written at a byte of a text: where a call hands it in.
/// @param text The text.
/// @param at Where it would start.
/// @param id The id.
/// @return true if it is.
/// @throws DocumentError If the text there doesn't read as a token; it read in the build, so it does.
bool writesText(std::string_view text, std::size_t at, std::string_view id) {
	Lexer lexer(text.substr(at), true);
	const Token token = lexer.next();
	return token.kind == TokenKind::String && lexer.unquote(token.text, token.offset) == id;
}

/// @brief What nodeOrigins() gives, built anew.
/// @param section The section.
/// @return The origins; empty if the section can't be built.
std::shared_ptr<const NodeOrigins> recordOrigins(const json& section) {
	auto origins = std::make_shared<NodeOrigins>();
	try {
		checkProgramShape(section);
		Program program = programWithOwnLines(section);
		Limits limits;
		limits.budget.operations = maxBuildOperations;
		limits.budget.bytes = maxBuildBytes;
		program.recordOrigins(true);
		static_cast<void>(program.build(limits));
		EntriesByFile files;
		for(const Entry& entry : program.entries()) files[entry.file].push_back(&entry);
		LineStarts lines;
		for(const NodePlace& noted : program.nodePlaces()) {
			const Entry* form = holderOf(files, noted.file, noted.line);
			if(form == nullptr) continue;
			const std::size_t line = noted.line - form->line + 1U;
			const std::optional<NodeOrigin::Id> id =
			    idOfForm(form->text, lines.offset(*form, line, noted.column), noted.id);
			if(!id) continue;
			// An expression that hands in an id's text a call wrote: the origin is that call's
			if(const Entry* call =
			       *id == NodeOrigin::Id::Expression ? holderOf(files, noted.idFile, noted.idLine) : nullptr) {
				const std::size_t callLine = noted.idLine - call->line + 1U;
				if(writesText(call->text, lines.offset(*call, callLine, noted.idColumn), noted.id)) {
					origins->emplace(noted.id, NodeOrigin{call->file, call->name, call->kind,
					                                      static_cast<std::uint32_t>(callLine), noted.idColumn,
					                                      NodeOrigin::Id::Call});
					continue;
				}
			}
			origins->emplace(noted.id, NodeOrigin{form->file, form->name, form->kind, static_cast<std::uint32_t>(line),
			                                      noted.column, *id});
		}
	} catch(const DocumentError&) { // a LispError too: builtProgram() reports it, with the lines the history has
		origins->clear();
	}
	return origins;
}

} // namespace

std::shared_ptr<const NodeOrigins> nodeOrigins(const json& section) {
	thread_local std::vector<std::pair<json, std::shared_ptr<const NodeOrigins>>> kept;
	const auto found = std::ranges::find_if(kept, [&](const auto& origins) { return origins.first == section; });
	if(found != kept.end()) {
		std::rotate(kept.begin(), found, found + 1);
		return kept.front().second;
	}
	std::shared_ptr<const NodeOrigins> origins = recordOrigins(section);
	if(kept.size() >= keptBuilds) kept.pop_back();
	kept.emplace(kept.begin(), section, origins);
	return origins;
}

} // namespace affresco::lisp
