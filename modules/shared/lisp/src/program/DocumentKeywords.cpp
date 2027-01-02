/// @file
/// The edit of one keyword's value in an entry's text (Document.hpp), by tokens, so that the rest of the text
/// stays as it was written.

#include <affresco/lisp/DefForms.hpp>
#include <affresco/lisp/Document.hpp>

#include "program/DocumentParts.hpp"
#include "reader/Reader.hpp"

#include <affresco/notation/Lexer.hpp>
#include <affresco/notation/Notation.hpp>

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::lisp {

using notation::Lexer;
using notation::Token;
using notation::TokenKind;

std::size_t formEnd(Lexer& lexer, Token first, const std::string& where) {
	std::size_t depth = 0;
	for(Token token = first;; token = lexer.next()) {
		if(token.kind >= TokenKind::Quote && token.kind <= TokenKind::Splice) continue; // the form it stands before
		switch(token.kind) {
		case TokenKind::OpenNode:
		case TokenKind::OpenList:
		case TokenKind::OpenMap:
			++depth;
			break;
		case TokenKind::CloseNode:
		case TokenKind::CloseList:
		case TokenKind::CloseMap:
			if(depth == 0) throw problemIn(where, "expected a value before " + Lexer::shown(token));
			--depth;
			break;
		case TokenKind::End:
			throw problemIn(where, "the text ends inside a form");
		default:
			break;
		}
		if(depth == 0) return lexer.lastEnd();
	}
}

namespace {

/// A value's place in a text.
struct Span {
	std::size_t start = 0;           ///< Where it starts.
	std::size_t end = 0;             ///< Where it ends.
	TokenKind kind = TokenKind::End; ///< Its first token.
};

/// Finds a key among the pairs a lexer is at: `:key value`, until something that isn't a key.
/// @param lexer The lexer, before the first pair.
/// @param first The token after it, or the first of the pairs.
/// @param key The key.
/// @param where The entry's address, for errors.
/// @return Its value's place, or std::nullopt if the pairs don't have it.
/// @throws LispError If they have it twice.
std::optional<Span> findKey(Lexer& lexer, Token first, std::string_view key, const std::string& where) {
	std::optional<Span> found;
	for(Token token = first; token.kind == TokenKind::Key || token.kind == TokenKind::String; token = lexer.next()) {
		const bool same =
		    token.kind == TokenKind::Key ? lexer.name(token) == key : lexer.unquote(token.text, token.offset) == key;
		const Token value = lexer.next();
		const Span span{value.offset, formEnd(lexer, value, where), value.kind};
		if(!same) continue;
		if(found) throw problemIn(where, ":" + Lexer::excerpt(key) + " is given twice");
		found = span;
	}
	return found;
}

/// Tells whether a token is the head of a definition form that takes any options (DefTakes::options).
/// @param head The token.
/// @return true if so.
bool takesOptions(const Token& head) {
	const DefForm* form = head.kind == TokenKind::Word ? defForm(head.text) : nullptr;
	return form && form->takes.options;
}

/// A screen's definition forms that take any options, as an error lists them.
/// @return "defcommand, defscreen and defcustom".
std::string formsWithOptions() {
	std::vector<std::string_view> names;
	for(const DefForm* form : defForms())
		if(form->takes.options && form->documents.contains(DocumentKind::Screen)) names.push_back(form->name);
	std::string text;
	for(std::size_t at = 0; at < names.size(); ++at)
		text.append(at == 0 ? "" : at + 1 == names.size() ? " and " : ", ").append(names[at]);
	return text;
}

/// Moves past what comes before a definition form's options: its head, its name, its value if it is written
/// before them (`defcustom`), and its docstring.
/// @param lexer The lexer, at the start of the entry's text.
/// @param where The entry's address, for errors.
/// @return The first token after them.
/// @throws LispError If the form takes no options.
Token firstOption(Lexer& lexer, const std::string& where) {
	const Token open = lexer.next();
	const Token head = lexer.next();
	if(open.kind != TokenKind::OpenNode || !takesOptions(head))
		throw problemIn(where, "only " + formsWithOptions() + " have keywords to edit");
	if(const Token name = lexer.next(); name.kind != TokenKind::Word)
		throw problemIn(where, "the form names no definition");
	Token token = lexer.next();
	if(defForm(head.text)->takes.valueFirst) {
		static_cast<void>(formEnd(lexer, token, where));
		token = lexer.next();
	}
	return token.kind == TokenKind::String ? lexer.next() : token;
}

/// Finds a keyword's value in one form, by tokens: among a definition form's options (firstOption()), or a
/// map's pairs when `maps` is true; each further keyword inside the map that is the previous one's value.
/// @param form The form's text.
/// @param keywords The keywords, without their ':'; at least one.
/// @param maps Whether a map at the top has keywords too.
/// @param where The entry's address, for errors.
/// @param missing Set to what is missing when there is no such value.
/// @return Its place in the form, or std::nullopt.
/// @throws LispError If the form is neither, or a keyword is there twice.
std::optional<Span> keywordIn(std::string_view form, std::span<const std::string> keywords, bool maps,
                              const std::string& where, std::string& missing) {
	Span span{0, form.size(), TokenKind::End};
	bool top = true;
	for(const std::string& keyword : keywords) {
		Lexer lexer(form.substr(span.start, span.end - span.start), true);
		if(!top && span.kind != TokenKind::OpenMap) {
			missing = "the value before :" + Lexer::excerpt(keyword) + " isn't a map";
			return std::nullopt;
		}
		const bool options = top && (!maps || Lexer(form, true).next().kind != TokenKind::OpenMap);
		const Token first = options ? firstOption(lexer, where) : (static_cast<void>(lexer.next()), lexer.next());
		const std::optional<Span> found = findKey(lexer, first, keyword, where);
		if(!found) {
			missing = "it has no keyword :" + Lexer::excerpt(keyword);
			return std::nullopt;
		}
		span = {span.start + found->start, span.start + found->end, found->kind};
		top = false;
	}
	return span;
}

/// Refuses text that isn't exactly one form.
/// @param value The text.
/// @param where The entry's address, for errors.
/// @throws LispError If it isn't.
void expectOneForm(std::string_view value, const std::string& where) {
	Heap heap;
	Reader reader(heap, value, where);
	const auto read = reader.next();
	if(!read || read->start != 0 || read->end != value.size() || reader.next())
		throw problemIn(where, "a keyword's new value is exactly one form");
}

} // namespace

std::string replaceKeyword(std::string_view text, std::span<const std::string> keywords, std::string_view value,
                           const std::string& where) {
	expectOneForm(value, where);
	std::string missing;
	const std::optional<Span> span = keywordIn(text, keywords, false, where, missing);
	if(!span) throw problemIn(where, missing);
	std::string result(text.substr(0, span->start));
	result.append(value).append(text.substr(span->end));
	const std::vector<Entry> entries = splitEntries(result, "");
	if(entries.size() != 1 || entries.front().name != where)
		throw problemIn(where, "the edit would make the text something other than this one definition");
	return result;
}

std::optional<std::pair<std::size_t, std::size_t>> findKeyword(std::string_view text,
                                                               std::span<const std::string> keywords) {
	if(keywords.empty()) return std::nullopt;
	Lexer lexer(text, true);
	for(Token token = lexer.next(); token.kind != TokenKind::End; token = lexer.next()) {
		const std::size_t start = token.offset;
		const std::size_t end = formEnd(lexer, token, "");
		const std::string_view form = text.substr(start, end - start);
		Lexer head(form, true);
		const Token open = head.next();
		const Token word = head.next();
		const bool options = open.kind == TokenKind::OpenNode && takesOptions(word);
		if(open.kind != TokenKind::OpenMap && !options) continue;
		std::string missing;
		if(const std::optional<Span> span = keywordIn(form, keywords, true, "", missing))
			return std::pair{start + span->start, start + span->end};
	}
	return std::nullopt;
}

std::optional<std::string> withKeyword(std::string_view text, std::span<const std::string> keywords,
                                       std::string_view value) {
	expectOneForm(value, "");
	const auto span = findKeyword(text, keywords);
	if(!span) return std::nullopt;
	std::string result(text.substr(0, span->first));
	result.append(value).append(text.substr(span->second));
	return result;
}

std::string keywordValueText(const json& value) {
	if(value.is_string()) return value.dump(-1, ' ', false, json::error_handler_t::replace);
	if(value.is_object() && value.size() == 1 && value.contains("$form")) {
		if(!value["$form"].is_string()) expect::fail("$form", "expected the form's text");
		return value["$form"].get<std::string>();
	}
	std::string text = notation::write(value, notation::Notation::Lisp);
	while(text.ends_with('\n')) text.pop_back();
	return text;
}

} // namespace affresco::lisp
