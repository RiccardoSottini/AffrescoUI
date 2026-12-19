/// @file
/// A state key added to a program file's text, or removed from it (Edit.hpp): `(defstate name value)` with the
/// file's other state keys, separated as they are.

#include <affresco/lisp/Edit.hpp>

#include "edit/SourceForms.hpp"

#include <affresco/core/Json.hpp>
#include <affresco/notation/Words.hpp>

#include <optional>
#include <string>

namespace affresco::lisp {

using edit::SourceForm;
using edit::SourceForms;
using notation::TokenKind;

namespace {

/// Tells whether a byte is white space between top-level forms.
/// @param c The byte.
/// @return true if it is.
bool isSpace(char c) noexcept { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ','; }

/// The top-level definition forms of a text with a head and a name, in order.
/// @param forms The text's forms.
/// @param head The head they have, or "" for every definition (`def...`).
/// @param name The name they define, or "" for any.
/// @return Their indices.
std::vector<std::size_t> definitions(const SourceForms& forms, std::string_view head, std::string_view name) {
	std::vector<std::size_t> found;
	for(std::size_t index = 0; index < forms.forms().size(); ++index) {
		const SourceForm& form = forms.forms()[index];
		if(form.parent != edit::noForm || form.prefix != TokenKind::End || form.elements.size() < 2) continue;
		const std::string_view formHead = forms.headOf(index);
		if(head.empty() ? !formHead.starts_with("def") : formHead != head) continue;
		if(name.empty() || forms.textOf(form.elements[1]) == name) found.push_back(index);
	}
	return found;
}

/// Where the white space before an offset starts.
/// @param text The text.
/// @param offset The offset.
/// @return The start.
std::size_t spaceBefore(std::string_view text, std::size_t offset) noexcept {
	while(offset > 0 && isSpace(text[offset - 1])) --offset;
	return offset;
}

/// Where a new state key goes, and what separates it from what is before: after the last defstate as that one is
/// separated, else after the `ns` form, else after the text's last form or comment.
/// @param forms The text's forms.
/// @param text The text.
/// @param separator Set to the separator.
/// @return The offset.
std::size_t stateInsertion(const SourceForms& forms, std::string_view text, std::string& separator) {
	separator = "\n\n";
	if(const std::vector<std::size_t> states = definitions(forms, "defstate", ""); !states.empty()) {
		const SourceForm& last = forms.forms()[states.back()];
		const std::size_t spaceStart = spaceBefore(text, last.start);
		if(const std::string_view space = text.substr(spaceStart, last.start - spaceStart);
		   spaceStart > 0 && space.contains('\n'))
			separator = std::string(space);
		return edit::trailingCommentEnd(text, last.end);
	}
	for(std::size_t index = 0; index < forms.forms().size(); ++index)
		if(forms.forms()[index].parent == edit::noForm && forms.headOf(index) == "ns")
			return edit::trailingCommentEnd(text, forms.forms()[index].end);
	const std::size_t end = spaceBefore(text, text.size());
	if(end == 0) separator.clear();
	return end;
}

} // namespace

TextEdit addDefstate(std::string_view text, std::string_view name, std::string_view value) {
	if(!notation::isPlainWord(name)) return {{}, "a state key is a plain word, not `" + std::string(name) + "`"};
	if(const std::string refusal = edit::notOneForm(value); !refusal.empty()) return {{}, refusal};
	try {
		const SourceForms forms(text);
		if(const std::vector<std::size_t> defined = definitions(forms, "", name); !defined.empty())
			return {{},
			        "`" + std::string(name) + "` is already defined here, by " +
			            std::string(forms.headOf(defined.front()))};
		std::string separator;
		const std::size_t at = stateInsertion(forms, text, separator);
		std::string result(text.substr(0, at));
		result.append(separator).append("(defstate ").append(name).append(" ").append(value).append(")");
		result.append(text.substr(at));
		static_cast<void>(SourceForms(result)); // the new text must still read
		return {std::move(result), {}};
	} catch(const DocumentError& error) {
		return {{}, edit::unreadable(error.what())};
	}
}

TextEdit removeDefstate(std::string_view text, std::string_view name) {
	try {
		const SourceForms forms(text);
		const std::vector<std::size_t> defined = definitions(forms, "defstate", name);
		if(defined.empty()) return {{}, "no defstate of `" + std::string(name) + "` is here"};
		const SourceForm& form = forms.forms()[defined.front()];
		std::string result(text.substr(0, spaceBefore(text, form.start)));
		result.append(text.substr(edit::trailingCommentEnd(text, form.end)));
		return {std::move(result), {}};
	} catch(const DocumentError& error) {
		return {{}, edit::unreadable(error.what())};
	}
}

} // namespace affresco::lisp
