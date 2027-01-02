#pragma once

/// @file
/// The infrastructure's def-forms and the keys of each: the one table to read, and to add a word to.

#include <affresco/lisp/DefForms.hpp>

#include <cstdint>
#include <span>
#include <string_view>

namespace affresco::infrastructure {

/// How a key's value is written, and what the document keeps of it.
enum class Shape : std::uint8_t {
	Data,    ///< Any data; a plain word that a `def` of the infrastructure names is that value.
	Product, ///< A product, or something made like one: `(sqs :fifo true)`.
	Name,    ///< One plain word.
	Names,   ///< A word, or a list of them.
	Text,    ///< A text.
	Flag,    ///< true or false.
	Number,  ///< A number from 0.
	Count,   ///< A whole number from 0.
	Time,    ///< A length of time: `"30s"`.
	Test     ///< A test over measurements: `(<= p99.placeOrder 300)`.
};

/// A key a definition may have.
struct KeySpec {
	std::string_view name; ///< `is`.
	Shape shape;           ///< How its value is written.
	bool required = false; ///< Whether it must be there.
};

/// A word that defines something.
struct WordSpec {
	const lisp::DefForm* form = nullptr; ///< Its entry in the language's table.
	std::span<const KeySpec> keys;       ///< Its keys.
};

/// A word's entry. @param word The word. @return It, or nullptr if it isn't one of the infrastructure's.
[[nodiscard]] const WordSpec* wordOf(std::string_view word) noexcept;

} // namespace affresco::infrastructure
