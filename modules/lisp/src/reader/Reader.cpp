/// @file
/// The language's reader (Reader.hpp). It descends one call per form and refuses a form before it would nest
/// deeper than maxNesting, so the stack it uses is bounded whatever the text.

#include "reader/Reader.hpp"

#include <affresco/notation/Notation.hpp>
#include <affresco/notation/Words.hpp>

#include <algorithm>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace affresco::lisp {

namespace {

/// Makes a LispError of a NotationError, with the file and the text's own first line and column.
/// @param error The error.
/// @param file The file.
/// @param line The text's first line.
/// @param column The text's first column.
/// @return The LispError.
LispError placed(const notation::NotationError& error, const std::string& file, std::size_t line, std::size_t column) {
	const std::size_t at = error.line() + line - 1;
	return {file, at, error.line() == 1 ? error.column() + column - 1 : error.column(), "", error.message()};
}

/// Tells whether a character is a decimal digit.
/// @param c The character.
/// @return true if it is.
constexpr bool isDigit(char c) noexcept { return c >= '0' && c <= '9'; }

/// Tells whether a character may be in a word the printer writes as a symbol: a letter, a digit, a slash, or one of a
/// set of signs. The signs are `_.@$-+*<>=!?&%`.
/// @param c The character.
/// @return true if it may.
constexpr bool isSymbolCharacter(char c) noexcept {
	constexpr std::string_view extra = "_.@$-+*/<>=!?&%";
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || isDigit(c) || extra.contains(c);
}

} // namespace

bool isSymbolWord(std::string_view text) noexcept {
	if(text.empty() || !std::ranges::all_of(text, isSymbolCharacter)) return false;
	if(isDigit(text.front())) return false;
	const bool signed_ = text.front() == '-' || text.front() == '+' || text.front() == '.';
	return !signed_ || text.size() == 1 || !isDigit(text[1]);
}

Reader::Reader(Heap& heap, std::string_view text, const std::string& file, std::size_t line, std::size_t column)
    : heap_(heap), lexer_([&] -> notation::Lexer {
	      try {
		      return notation::Lexer(text, true);
	      } catch(const notation::NotationError& error) {
		      throw placed(error, file, line, column);
	      }
      }()),
      file_(heap.file(file)), firstLine_(line), firstColumn_(column) {}

std::optional<ReadForm> Reader::next() {
	try {
		for(;;) {
			const Token token = lexer_.next();
			if(token.kind == TokenKind::End) return std::nullopt;
			ReadForm read;
			read.start = lexer_.formStart(); // a ^meta before the form is part of its text
			if(token.kind == TokenKind::Conditional) {
				const std::optional<Value> chosen = conditional(token, 0);
				if(!chosen) continue; // it chooses none: the text goes on, as after a #_
				read.form = *chosen;
			} else {
				read.form = form(token, 0);
			}
			read.end = lexer_.lastEnd();
			return read;
		}
	} catch(const notation::NotationError& error) {
		throw placed(error, *file_, firstLine_, firstColumn_);
	}
}

void Reader::shallowEnough(const Token& token, int levels) const {
	if(levels > maxNesting)
		lexer_.fail(token.offset, "nested more than " + std::to_string(maxNesting) + " levels deep");
}

Place Reader::placeAt(std::size_t offset) {
	const std::string_view text = lexer_.text();
	// Places are asked for in order, so what has been gone through isn't gone through again: a long line stays linear
	for(; scanned_ < offset && scanned_ < text.size(); ++scanned_) {
		if(text[scanned_] == '\n') {
			++line_;
			column_ = 1;
		} else if((static_cast<unsigned char>(text[scanned_]) & 0xC0U) != 0x80U) {
			++column_; // a UTF-8 continuation byte isn't one
		}
	}
	const std::size_t column = line_ == 0 ? column_ + firstColumn_ - 1 : column_;
	return {file_, static_cast<std::uint32_t>(firstLine_ + line_), static_cast<std::uint32_t>(column)};
}

Value Reader::form(const Token& token, int depth) {
	switch(token.kind) {
	case TokenKind::OpenNode:
		return list(token, depth);
	case TokenKind::OpenList:
		return vector(token, depth);
	case TokenKind::OpenMap:
		return map(token, depth);
	case TokenKind::String:
		return heap_.string(lexer_.unquote(token.text, token.offset), placeAt(token.offset));
	case TokenKind::Word:
		return word(token);
	case TokenKind::Character:
		return character(token);
	case TokenKind::Key:
		return keyword(token);
	case TokenKind::Id:
		refuseHashWord(token);
		lexer_.fail(token.offset, "an id (" + notation::Lexer::shown(token) + ") outside a node");
	case TokenKind::End:
		lexer_.fail(token.offset, "expected a value, found the end of the text");
	default:
		if(token.kind >= TokenKind::Quote && token.kind <= TokenKind::Splice) return prefix(token, depth);
		lexer_.fail(token.offset, "expected a value, found " + notation::Lexer::shown(token));
	}
}

Value Reader::prefix(const Token& token, int depth) {
	switch(token.kind) {
	case TokenKind::Quote:
		return prefixed(token, "quote", depth);
	case TokenKind::Backquote:
		return prefixed(token, "backquote", depth);
	case TokenKind::Unquote:
		return prefixed(token, "unquote", depth);
	case TokenKind::Splice:
		return prefixed(token, "unquote-splicing", depth);
	default:
		return hashForm(token, depth);
	}
}

Value Reader::prefixed(const Token& prefix, std::string_view name, int depth) {
	shallowEnough(prefix, depth + 1);
	const Place place = placeAt(prefix.offset);
	const Token next = lexer_.next();
	const std::vector<Value> items = {heap_.symbol(name, place), form(next, depth + 1)};
	return heap_.sequence(Kind::List, std::span<const Value>(items), place);
}

void Reader::elements(const Token& token, int depth, std::vector<Value>& into) {
	if(token.kind != TokenKind::Conditional && token.kind != TokenKind::ConditionalSplice) {
		into.push_back(form(token, depth));
		return;
	}
	const std::optional<Value> chosen = conditional(token, depth);
	if(!chosen) return;
	if(token.kind == TokenKind::Conditional) {
		into.push_back(*chosen);
		return;
	}
	if(chosen->kind() != Kind::Vector && chosen->kind() != Kind::List)
		lexer_.fail(token.offset, "#?@ splices the items of a vector, and chose " + std::string(describeKind(*chosen)));
	for(std::size_t at = 0; at < chosen->count(); ++at) into.push_back(chosen->at(at));
}

Value Reader::keyword(const Token& token) {
	const std::string_view written = token.text.substr(1);
	if(written.starts_with(':') || (!written.starts_with('"') && written.contains('/')))
		lexer_.fail(token.offset, "a keyword has no namespace here: write :name, or :\"a/b\"");
	return heap_.keyword(lexer_.name(token), placeAt(token.offset));
}

void Reader::refuseHashWord(const Token& token) const {
	if(token.text.starts_with("##")) lexer_.fail(token.offset, "JSON has no infinity or not-a-number");
	if(token.text.starts_with("#'")) lexer_.fail(token.offset, "there are no vars: name the function itself");
}

Value Reader::word(const Token& token) {
	if(std::optional<json> constant = lexer_.constant(token)) return Value::view(*constant); // a scalar: copied
	if(std::optional<json> number = clojureNumber(token)) return Value::view(*number);
	if(lambda_ && token.text.starts_with('%'))
		if(const std::optional<std::string> parameter = lambdaParameter(token))
			return heap_.symbol(*parameter, placeAt(token.offset));
	if(!isSymbolWord(token.text))
		lexer_.fail(token.offset, "unexpected " + notation::Lexer::shown(token) +
		                              ": not a word, a number, true, false or nil (a string "
		                              "with other characters goes in quotes)");
	return heap_.symbol(token.text, placeAt(token.offset));
}

void Reader::head(const Token& token, std::vector<Value>& items, int depth) {
	const std::size_t hash = token.kind == TokenKind::Word ? token.text.find('#') : std::string_view::npos;
	if(hash == std::string_view::npos) {
		if(token.kind == TokenKind::Id) {
			refuseHashWord(token);
			lexer_.fail(token.offset,
			            "expected the node's type, or node, after '(', found " + notation::Lexer::shown(token));
		}
		items.push_back(form(token, depth));
		return;
	}
	const std::string_view type = token.text.substr(0, hash);
	const std::string_view id = token.text.substr(hash + 1);
	if(!notation::isPlainWord(type) || !notation::isPlainWord(id))
		lexer_.fail(token.offset,
		            "expected the node's type, or node, after '(', found " + notation::Lexer::shown(token));
	const Place place = placeAt(token.offset);
	items.push_back(heap_.symbol(type, place));
	items.push_back(heap_.keyword("id", place));
	items.push_back(heap_.string(id, place));
}

Value Reader::list(const Token& open, int depth) {
	shallowEnough(open, depth + 1);
	const Place place = placeAt(open.offset);
	std::vector<Value> items;
	Token item = lexer_.next();
	if(item.kind == TokenKind::CloseNode) return heap_.sequence(Kind::List, std::move(items), place);
	if(item.kind == TokenKind::End)
		lexer_.fail(item.offset, "expected ')' to close the node opened at " + lexer_.placeOf(open.offset));
	if(item.kind == TokenKind::Conditional || item.kind == TokenKind::ConditionalSplice)
		elements(item, depth + 1, items);
	else head(item, items, depth + 1);
	for(item = lexer_.next(); item.kind != TokenKind::CloseNode; item = lexer_.next()) {
		if(item.kind == TokenKind::End)
			lexer_.fail(item.offset, "expected ')' to close the node opened at " + lexer_.placeOf(open.offset));
		if(item.kind == TokenKind::Id) { // `#x` is `:id "x"`
			refuseHashWord(item);
			const Place at = placeAt(item.offset);
			items.push_back(heap_.keyword("id", at));
			items.push_back(heap_.string(lexer_.name(item), at));
		} else {
			elements(item, depth + 1, items);
		}
	}
	return heap_.sequence(Kind::List, std::move(items), place);
}

Value Reader::vector(const Token& open, int depth) {
	shallowEnough(open, depth + 1);
	const Place place = placeAt(open.offset);
	std::vector<Value> items;
	for(Token item = lexer_.next(); item.kind != TokenKind::CloseList; item = lexer_.next()) {
		if(item.kind == TokenKind::End)
			lexer_.fail(item.offset, "expected ']' to close the list opened at " + lexer_.placeOf(open.offset));
		elements(item, depth + 1, items);
	}
	return heap_.sequence(Kind::Vector, std::move(items), place);
}

Value Reader::map(const Token& open, int depth) {
	shallowEnough(open, depth + 1);
	const Place place = placeAt(open.offset);
	std::vector<Value> pairs;
	std::set<std::string_view> seen;
	bool literal = true;
	for(Token item = lexer_.next(); item.kind != TokenKind::CloseMap; item = lexer_.next()) {
		if(item.kind == TokenKind::End)
			lexer_.fail(item.offset, "expected '}' to close the object opened at " + lexer_.placeOf(open.offset));
		std::vector<Value> chosen; // a key a reader conditional chooses, or none
		if(item.kind == TokenKind::Conditional) elements(item, depth + 1, chosen);
		else chosen.push_back(form(item, depth + 1));
		if(chosen.empty()) continue;
		const Value key = chosen.front();
		literal = literal && (key.kind() == Kind::Keyword || key.kind() == Kind::String);
		if((key.kind() == Kind::Keyword || key.kind() == Kind::String) && !seen.insert(key.text()).second)
			lexer_.fail(item.offset,
			            "the key \"" + notation::Lexer::excerpt(key.text()) + "\" twice: a key has one value");
		pairs.push_back(key);
		pairs.push_back(form(lexer_.next(), depth + 1));
	}
	if(!literal) { // worked out when it runs
		pairs.insert(pairs.begin(), heap_.symbol("%map", place));
		return heap_.sequence(Kind::List, std::move(pairs), place);
	}
	std::vector<MapEntry> entries;
	entries.reserve(pairs.size() / 2);
	for(std::size_t at = 0; at + 1 < pairs.size(); at += 2) entries.push_back({pairs[at].text(), pairs[at + 1]});
	return heap_.map(std::move(entries), place);
}

} // namespace affresco::lisp
