#pragma once

/// @file
/// A definition's source split into its parts, each with its exact text and place, and data read from them.

#include "affresco/server/Program.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::server {

/// A form of a file.
struct Form {
	std::string text;       ///< Its exact text.
	std::string file;       ///< Its file, from the server's folder.
	std::size_t line = 1;   ///< Its line.
	std::size_t column = 1; ///< Its column.

	/// Whether it starts with a character. @param c The character. @return true if it does.
	[[nodiscard]] bool starts(char c) const noexcept { return !text.empty() && text.front() == c; }
	/// Whether it is a plain word. @return true if so.
	[[nodiscard]] bool isWord() const noexcept;
	/// Whether it is a keyword, `:when`. @return true if so.
	[[nodiscard]] bool isKeyword() const noexcept { return text.size() > 1 && text.front() == ':'; }
};

/// Fails with an error at a form. @param form The form. @param definition The definition it is in. @param message What
/// is wrong. @throws ProgramError Always.
[[noreturn]] void failAt(const Form& form, const std::string& definition, const std::string& message);

/// The forms inside a list, a vector or a map. @param form It: its first and last characters are left out.
/// @return They, with their places in the file.
[[nodiscard]] std::vector<Form> inside(const Form& form);
/// The top-level forms of a file. @param text The text. @param file Its name. @return They.
[[nodiscard]] std::vector<Form> formsOfFile(std::string_view text, const std::string& file);

/// A keyword and the value after it.
struct Pair {
	Form key;         ///< `:when`, or a text.
	std::string name; ///< `when`.
	Form value;       ///< What follows it.
};

/// Reads pairs from a place in a list of forms on, while keywords follow.
/// @param forms The forms. @param from Where the pairs start; left after them. @param definition For errors.
/// @return They.
[[nodiscard]] std::vector<Pair> pairsOf(const std::vector<Form>& forms, std::size_t& from,
                                        const std::string& definition);
/// The members of a map. @param form The map. @param definition For errors. @return They.
[[nodiscard]] std::vector<Pair> membersOf(const Form& form, const std::string& definition);

/// Where code found in data goes: given the code's text and place and its JSON Pointer.
using CodeSink = std::function<void(const Form& code, const std::string& pointer)>;

/// Reads a form as data: words are texts, `(string :maxLength 3)` is `{"type": "string", "maxLength": 3}`.
/// @param form The form.
/// @param definition For errors.
/// @param code Gets each `~code`, which becomes `{"lisp": "code"}`; without one, `~` is an error.
/// @param pointer Its place in the definition's keys.
/// @param words Whether plain words are code too: the names a connection's operation is given.
/// @return The data.
[[nodiscard]] json dataOf(const Form& form, const std::string& definition, const CodeSink& code = {},
                          const std::string& pointer = "", bool words = false);

/// The text of a text form. @param form The form. @return It, or std::nullopt if it isn't one.
[[nodiscard]] std::optional<std::string> textOf(const Form& form);

/// A key as a part of a JSON Pointer. @param key The key. @return It, `~` and `/` escaped.
[[nodiscard]] std::string pointerPart(std::string_view key);

} // namespace affresco::server
