#pragma once

/// @file
/// The server's def-forms and the keys of each: the one table to read, and to add a word to. The words themselves are
/// in the language's table of def-forms too (affresco/lisp/DefForms.hpp), which readers, editors and edits go by:
/// registerServerForms() puts them there.

#include <affresco/lisp/DefForms.hpp>

#include <cstdint>
#include <span>
#include <string_view>

namespace affresco::server {

/// How a key's value is written, and what the document keeps of it.
enum class Shape : std::uint8_t {
	Data,      ///< Any data.
	Name,      ///< One plain word.
	Names,     ///< A word, or a list of them.
	Text,      ///< A text.
	Flag,      ///< true or false.
	Count,     ///< A whole number from 0.
	Types,     ///< A map of names to types.
	Arguments, ///< A map of names to `{:type ... :description ...}`, or to types.
	Code,      ///< Code, kept as its text.
	Template,  ///< Data where `~code` is worked out when it is used.
	Undo,      ///< `{:while code :note text}`.
	Migrations ///< Data, where what a step works out is code: `:with (* value 100) :inverse (/ value 100)`.
};

/// A key a definition may have.
struct KeySpec {
	std::string_view name; ///< `when`.
	Shape shape;           ///< How its value is written.
	bool required = false; ///< Whether it must be there.
};

/// A word that defines something.
struct WordSpec {
	const lisp::DefForm* form = nullptr; ///< Its entry in the language's table: `defquery`, its section, its sentence.
	std::span<const KeySpec> keys;       ///< Its keys.
	bool openKeys = false;               ///< Whether it may have others, kept as data: a promise a resource asks for.

	/// Whether it may have a body, after its parameters. @return true if so.
	[[nodiscard]] constexpr bool body() const noexcept { return form->takes.arguments; }
};

/// The words, in the order the document has their sections. @return Them.
[[nodiscard]] std::span<const WordSpec> serverWords() noexcept;
/// A word's entry. @param word The word. @return It, or nullptr if it isn't one of the server's.
[[nodiscard]] const WordSpec* serverWord(std::string_view word) noexcept;

} // namespace affresco::server
