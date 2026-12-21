/// @file
/// The forms of a text as the source edits see them (SourceForms.hpp), read by tokens so that every byte keeps its
/// place.

#include "edit/SourceForms.hpp"

#include <affresco/core/Json.hpp>

#include <algorithm>
#include <array>
#include <string>

namespace affresco::lisp::edit {

using notation::Lexer;
using notation::Token;
using notation::TokenKind;

namespace {

/// How deep forms may nest: the notation's 256 levels, with room for the prefixes and maps of program text.
constexpr std::size_t maxDepth = 512;

/// The heads of the forms that run each of their branches at most once: a node inside one is still built once.
constexpr std::array<std::string_view, 12> onceHeads = {"if",    "if-not", "when", "when-not", "cond", "case",
                                                        "condp", "let",    "do",   "and",      "or",   "when-let"};

/// The definitions whose forms after the name are data, as a screen's body is.
constexpr std::array<std::string_view, 11> dataDefinitions = {"defscreen", "defcomponent", "defstyle",   "defmenu",
                                                              "defpart",   "defdefaults",  "deftokens",  "defstate",
                                                              "defcustom", "defform",      "defmaterial"};

/// The top-level heads of a program that aren't definitions but still run.
constexpr std::array<std::string_view, 5> programHeads = {"ns", "include", "add-hook", "remove-hook", "advice"};

/// Tells whether a token stands before the form it changes.
/// @param kind The token's kind.
/// @return true for a prefix.
bool isPrefix(TokenKind kind) noexcept { return kind >= TokenKind::Quote && kind <= TokenKind::Splice; }

/// Tells whether a token opens a bracket.
/// @param kind The token's kind.
/// @return true if it does.
bool isOpening(TokenKind kind) noexcept {
	return kind == TokenKind::OpenNode || kind == TokenKind::OpenList || kind == TokenKind::OpenMap;
}

/// Tells whether a token closes a bracket.
/// @param kind The token's kind.
/// @return true if it does.
bool isClosing(TokenKind kind) noexcept {
	return kind == TokenKind::CloseNode || kind == TokenKind::CloseList || kind == TokenKind::CloseMap;
}

/// Tells whether a list is among a set of heads.
/// @param heads The heads.
/// @param head The list's head.
/// @return true if it is.
template <std::size_t size> bool among(const std::array<std::string_view, size>& heads, std::string_view head) {
	return std::ranges::find(heads, head) != heads.end();
}

/// Throws that a text can't be read here.
/// @param text The text.
/// @param offset Where.
/// @param message What is wrong.
/// @throws DocumentError Always.
[[noreturn]] void fail(std::string_view text, std::size_t offset, const std::string& message) {
	const TextPlace place = placeOf(text, offset);
	throw DocumentError("line " + std::to_string(place.line) + ", column " + std::to_string(place.column) + ": " +
	                    message);
}

/// Excerpts a head for a refusal.
/// @param head The head.
/// @return It in backquotes, cut short when long.
std::string shownHead(std::string_view head) { return "`" + Lexer::excerpt(head) + "`"; }

} // namespace

SourceForms::SourceForms(std::string_view text) : text_(text) {
	Lexer lexer(text, true);
	for(Token token = lexer.next(); token.kind != TokenKind::End; token = lexer.next())
		static_cast<void>(read(lexer, token, noForm, false, 0));
}

std::size_t SourceForms::read(Lexer& lexer, Token token, std::size_t parent, bool data, std::size_t depth) {
	if(depth > maxDepth) fail(text_, token.offset, "forms nest too deep to edit");
	SourceForm form;
	form.start = token.offset;
	form.parent = parent;
	for(; isPrefix(token.kind); token = lexer.next()) {
		if(form.prefix == TokenKind::End) form.prefix = token.kind;
		if(token.kind == TokenKind::Quote || token.kind == TokenKind::Backquote) data = true;
		if(token.kind == TokenKind::Unquote || token.kind == TokenKind::Splice || token.kind == TokenKind::Lambda)
			data = false;
	}
	if(token.kind == TokenKind::End) fail(text_, form.start, "the text ends after a prefix");
	if(isClosing(token.kind)) fail(text_, token.offset, "a closing bracket with nothing open");
	form.open = token.offset;
	form.kind = token.kind;
	form.data = data;
	form.end = lexer.lastEnd();
	const std::size_t index = forms_.size();
	forms_.push_back(std::move(form));
	if(isOpening(token.kind)) readElements(lexer, index, depth);
	return index;
}

void SourceForms::readElements(Lexer& lexer, std::size_t index, std::size_t depth) {
	bool data = forms_[index].data;
	for(Token token = lexer.next(); !isClosing(token.kind); token = lexer.next()) {
		if(token.kind == TokenKind::End) fail(text_, forms_[index].open, "the form never closes");
		const std::size_t element = read(lexer, token, index, data, depth + 1);
		forms_[index].elements.push_back(element);
		if(forms_[index].elements.size() != 1 || forms_[index].kind != TokenKind::OpenNode) continue;
		// A top-level form's head says how the rest is read: a definition's body runs unless it is a screen's or
		// another data definition's, and a form that is no definition is a data file's node
		const std::string_view head = headOf(index);
		if(forms_[index].parent != noForm || forms_[index].prefix != TokenKind::End) continue;
		const bool program = head.starts_with("def") || among(programHeads, head);
		if(!program) forms_[index].data = true;
		data = !program || among(dataDefinitions, head);
	}
	forms_[index].end = lexer.lastEnd();
}

std::string_view SourceForms::textOf(std::size_t index) const {
	const SourceForm& form = forms_[index];
	return text_.substr(form.start, form.end - form.start);
}

std::string_view SourceForms::headOf(std::size_t index) const {
	const SourceForm& form = forms_[index];
	if(form.kind != TokenKind::OpenNode || form.elements.empty()) return {};
	const SourceForm& head = forms_[form.elements.front()];
	if(head.kind != TokenKind::Word || head.prefix != TokenKind::End) return {};
	return text_.substr(head.open, head.end - head.open);
}

std::optional<std::size_t> SourceForms::listAt(std::size_t offset) const {
	const auto found = std::ranges::lower_bound(forms_, offset, {}, &SourceForm::open);
	if(found == forms_.end() || found->open != offset || found->kind != TokenKind::OpenNode) return std::nullopt;
	return static_cast<std::size_t>(found - forms_.begin());
}

std::string SourceForms::notLiteralNode(std::size_t index) const {
	const SourceForm& form = forms_[index];
	const std::string_view head = headOf(index);
	if(head.empty()) return "the form there has no word for its head, so it is no node";
	if(!form.data)
		return "it is made by " + shownHead(head) + ", which runs: change what it is called with, or ask the assistant";
	for(std::size_t above = form.parent; above != noForm; above = forms_[above].parent) {
		const SourceForm& outer = forms_[above];
		if(outer.prefix == TokenKind::Conditional || outer.prefix == TokenKind::ConditionalSplice)
			return "it is inside a reader conditional (#?), which picks it by platform";
		if(outer.prefix == TokenKind::Splice) return "it is spliced in by ~@, which may make any number of parts";
		if(outer.data || outer.parent == noForm || outer.kind != TokenKind::OpenNode) continue;
		const std::string_view outerHead = headOf(above);
		if(!among(onceHeads, outerHead))
			return "it is made inside " + (outerHead.empty() ? std::string("a form that runs") : shownHead(outerHead)) +
			       ", which may make it more than once: ask the assistant";
	}
	return {};
}

std::size_t SourceForms::topOf(std::size_t index) const {
	while(forms_[index].parent != noForm) index = forms_[index].parent;
	return index;
}

std::size_t propertiesStart(const SourceForms& forms, std::size_t node) {
	const std::vector<std::size_t>& elements = forms.forms()[node].elements;
	std::size_t at = 1;
	if(at < elements.size() && forms.forms()[elements[at]].kind == TokenKind::Id) ++at;
	return std::min(at, elements.size());
}

std::optional<std::size_t> offsetOf(std::string_view text, TextPlace place) noexcept {
	if(place.line == 0 || place.column == 0) return std::nullopt;
	std::size_t offset = 0;
	for(std::size_t line = 1; line < place.line; ++line) {
		const std::size_t lineEnd = text.find('\n', offset);
		if(lineEnd == std::string_view::npos) return std::nullopt;
		offset = lineEnd + 1;
	}
	// Columns count characters: every byte that doesn't continue a UTF-8 sequence starts one
	for(std::size_t column = 1; column < place.column; ++column) {
		if(offset >= text.size() || text[offset] == '\n') return std::nullopt;
		++offset;
		while(offset < text.size() && (static_cast<unsigned char>(text[offset]) & 0xC0U) == 0x80U) ++offset;
	}
	if(offset > text.size()) return std::nullopt;
	return offset;
}

TextPlace placeOf(std::string_view text, std::size_t offset) noexcept {
	TextPlace place;
	offset = std::min(offset, text.size());
	for(std::size_t at = 0; at < offset; ++at) {
		if(text[at] == '\n') {
			++place.line;
			place.column = 1;
		} else if((static_cast<unsigned char>(text[at]) & 0xC0U) != 0x80U) {
			++place.column;
		}
	}
	return place;
}

std::optional<std::size_t> lineStartBefore(std::string_view text, std::size_t offset) noexcept {
	std::size_t at = offset;
	while(at > 0 && (text[at - 1] == ' ' || text[at - 1] == '\t' || text[at - 1] == ',')) --at;
	if(at > 0 && text[at - 1] != '\n') return std::nullopt;
	return at;
}

std::size_t spacesAfter(std::string_view text, std::size_t offset) noexcept {
	while(offset < text.size() && (text[offset] == ' ' || text[offset] == '\t' || text[offset] == ',')) ++offset;
	return offset;
}

std::size_t trailingCommentEnd(std::string_view text, std::size_t end) noexcept {
	const std::size_t at = spacesAfter(text, end);
	if(at >= text.size() || text[at] != ';') return end;
	const std::size_t lineEnd = text.find('\n', at);
	std::size_t commentEnd = lineEnd == std::string_view::npos ? text.size() : lineEnd;
	if(commentEnd > at && text[commentEnd - 1] == '\r') --commentEnd;
	return commentEnd;
}

std::string literalNodeAt(const SourceForms& forms, std::string_view text, TextPlace place, std::size_t& index) {
	const std::optional<std::size_t> offset = offsetOf(text, place);
	const std::optional<std::size_t> found = offset ? forms.listAt(*offset) : std::nullopt;
	if(!found)
		return "no form starts at line " + std::to_string(place.line) + ", column " + std::to_string(place.column);
	index = *found;
	return forms.notLiteralNode(index);
}

std::string notOneForm(std::string_view value) {
	try {
		const SourceForms forms(value);
		// One form from the first byte to the last leaves no room for another, or for a comment
		if(forms.forms().empty() || forms.forms().front().start != 0 || forms.forms().front().end != value.size())
			return "a value is exactly one form, with nothing around it";
	} catch(const DocumentError& error) {
		return "the value can't be read: " + std::string(error.what());
	}
	return {};
}

std::string unreadable(std::string_view message) { return "the text can't be read: " + std::string(message); }

} // namespace affresco::lisp::edit
