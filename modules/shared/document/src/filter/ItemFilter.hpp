#pragma once

/// @file
/// format::ItemFilter: what a collection's node key `filter` narrows its items to. When the text is not empty, only
/// the items whose fields playing the title, description or tags role (their shape, Shapes.hpp) contain it, ignoring
/// case, are shown; with none of those roles, their text fields. The builder applies it where a repeat takes its
/// items (Builder.cpp), and to a `list`, `table` or `tree` node's `items` (a tree keeps an item whose descendants
/// match); a filtered-out row is kept like one whose `when` doesn't hold, so the survivors keep their numbers, their
/// morph keys and their panels.

#include "affresco/document/Shapes.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::format {

/// A collection's filter, ready to test items: its text, case-folded, and the fields it looks in. Cheap to copy;
/// owned by the list it narrows (ListEntry::filter). Main thread only, like the builder.
class ItemFilter {
public:
	/// The longest text a filter looks for, in bytes: a longer one is cut there, at a character's start.
	static constexpr std::size_t maxText = 1024;
	/// The deepest a tree's items are narrowed: deeper ones are shown only when they match or an ancestor does.
	static constexpr int maxDepth = 64;
	/// The roles whose fields a filter looks in, in order.
	static constexpr std::array<std::string_view, 3> roles{"title", "description", "tags"};

	/// Makes the filter a text gives a list of items.
	/// @param text The `filter` value, evaluated: a text (a number counts as its text; null, false or anything else
	/// as no text).
	/// @param items The items: their fields' roles are inferred from them, as a lens infers them.
	/// @param shapes The roles registry (Runtime::shapes()).
	/// @param shape The collection's `shape` key as written, or nullptr: a role it names by a plain field ("title":
	/// "name") wins over the inferred one; a computed role ("{{...}}") is left to the inference.
	/// @return The filter, or std::nullopt when the text is empty: every item is shown, and nothing is inferred.
	[[nodiscard]] static std::optional<ItemFilter> of(const json& text, const json& items, const Shapes& shapes,
	                                                  const json* shape);

	/// Tells whether an item is shown: an object whose searched fields contain the text (a text, or a list holding a
	/// text that does), or a text or number that does. With no fields to search, any member but `children` (a tree's
	/// items of their own, matched in turn) is searched.
	/// @param item The item.
	/// @return Whether it is shown.
	[[nodiscard]] bool matches(const json& item) const;

	/// The items shown, in order: for a list or table, those that match; for a tree, also those whose descendants
	/// match, each with its `children` narrowed the same way (an item that matches keeps all of its own).
	/// @param items The items (anything else is returned as it is).
	/// @param nested Whether they nest (a tree).
	/// @return The items shown.
	[[nodiscard]] json filtered(const json& items, bool nested) const;

	/// The text looked for, case-folded.
	/// @return It; never empty.
	[[nodiscard]] const std::string& text() const noexcept { return text_; }

	/// The fields looked in: those playing the title, description and tags roles, or, with none, the items' text
	/// fields; empty when the items aren't objects.
	/// @return Them.
	[[nodiscard]] std::span<const std::string> fields() const noexcept { return fields_; }

private:
	/// Makes a filter.
	/// @param text The text, case-folded, not empty.
	/// @param fields The fields to look in.
	ItemFilter(std::string text, std::vector<std::string> fields) noexcept;

	/// Tells whether a value holds the text: a text that contains it, a number whose text does, or a list with such
	/// a value.
	/// @param value The value.
	/// @return Whether it does.
	[[nodiscard]] bool holds(const json& value) const;

	/// Tells whether a text contains the filter's text, ignoring case.
	/// @param value The text.
	/// @return Whether it does.
	[[nodiscard]] bool contains(std::string_view value) const;

	/// Narrows a list of items (filtered()).
	/// @param items The items, a list.
	/// @param nested Whether they nest.
	/// @param depth How deep they are.
	/// @return The items shown.
	[[nodiscard]] json narrow(const json& items, bool nested, int depth) const;

	std::string text_;                ///< The text, case-folded, not empty.
	std::vector<std::string> fields_; ///< The fields looked in.
};

} // namespace affresco::format
