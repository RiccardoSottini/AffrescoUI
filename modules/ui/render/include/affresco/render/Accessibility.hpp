#pragma once

/// @file
/// The accessibility tree: the panels that mean something to a person (a role and a name, values, states and
/// actions), the way assistive tools see them, and finding them by role and name (like Testing Library's getByRole).
/// The window hands this tree to the platform's API (modules/ui/render/src/platform/Accessibility.hpp).

#include "affresco/render/Panel.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco {

/// What an assistive technology can do to an element, as bit flags (AccessibleNode::actions).
enum class AccessibleAction : std::uint8_t {
	Press = 1,      ///< Click it (a button, a tab, a checkbox).
	Focus = 2,      ///< Give it the keyboard focus.
	Increment = 4,  ///< Raise its value by a step (a slider).
	Decrement = 8,  ///< Lower its value by a step.
	Expand = 16,    ///< Expand it (a collapsed tree item).
	Collapse = 32,  ///< Collapse it.
	Reveal = 64,    ///< Scroll it into view.
	SetValue = 128, ///< Give it a text or a number (setAccessibleValue()).
};

/// A slider's value and range.
struct AccessibleRange {
	double value = 0.0;   ///< The value.
	double minimum = 0.0; ///< The lowest value.
	double maximum = 0.0; ///< The highest value.
	double step = 0.0;    ///< The step; 0 for none.

	/// Equal when every field is.
	bool operator==(const AccessibleRange&) const = default;
};

/// A part of a panel that the panel draws itself, without a panel of its own: a list's row, a table's cell.
struct AccessiblePart {
	/// What `cell` is for a whole row.
	static constexpr std::size_t whole = static_cast<std::size_t>(-1);

	std::string item;         ///< The item's id; empty for a table's header.
	std::size_t cell = whole; ///< The column, or whole.

	/// Equal when both fields are.
	bool operator==(const AccessiblePart&) const = default;
};

/// One element of the accessibility tree.
struct AccessibleNode {
	Panel* panel = nullptr; ///< The panel; nullptr for the root of a tree whose root has no role.
	/// The part of the panel it is; nothing for the panel itself.
	std::optional<AccessiblePart> part;
	/// Stays the same while the panel lives, and for a part while its item is in the panel (accessibleId()). Below
	/// 2^53, so a JavaScript number holds it.
	std::uint64_t id = 0;
	std::string role;                     ///< Its role (accessibleRole()).
	std::string name;                     ///< Its name (accessibleName()); a container's only if it was given one.
	bool namedByContent = false;          ///< The name is the text inside it, not one it was given.
	std::string description;              ///< Its description (Panel::accessibleDescription()).
	std::string value;                    ///< A text field's text, at most maxAccessibleText bytes; a secret's: none.
	std::string placeholder;              ///< What a text field shows while it is empty.
	TextEntry entry = TextEntry::None;    ///< What a text field takes; None for one that is only read.
	std::optional<AccessibleRange> range; ///< A slider's value and range.
	std::optional<bool> checked;          ///< A checkbox's or a switch's state.
	AccessibleState state;                ///< Expanded, selected, disabled, live (Panel::accessibleState()).
	/// A text field's selection, from and to, in code points of its value; the caret when they are equal.
	std::optional<std::pair<std::size_t, std::size_t>> selection;
	std::size_t position = 0;       ///< Its place among the items of its list, tree, menu or table, from 1; 0: none.
	std::size_t setSize = 0;        ///< How many those are, shown or not; 0 for none.
	std::size_t level = 0;          ///< How deep it is in a tree, from 1; 0 for none.
	std::size_t column = 0;         ///< A cell's column, from 1; 0 for none.
	std::optional<bool> descending; ///< A column header the rows are sorted by: whether the largest comes first.
	bool multiselectable = false;   ///< Several of its items can be selected.
	/// Whether part of it is on screen. The elements just past the edges of what scrolls are in the tree too, so that a
	/// screen reader finds the next one; `bounds` is then where they would be.
	bool inView = true;
	Rect bounds;                          ///< Where it is, in window units (the visible part).
	std::uint8_t actions = 0;             ///< The AccessibleAction flags it supports.
	bool focused = false;                 ///< It has the window's focus.
	std::vector<AccessibleNode> children; ///< The elements inside it.

	/// Whether two elements read the same, their children left aside.
	/// @param other The other.
	/// @return true when a reader has nothing to tell about the change from one to the other.
	[[nodiscard]] bool reads(const AccessibleNode& other) const;
};

/// The longest text field value the tree carries, in bytes: longer text is cut (an editor's whole file isn't
/// sent on each keystroke).
inline constexpr std::size_t maxAccessibleText = std::size_t{16} * 1024;

/// The most elements accessibilityTree() returns: past it, the rest are left out.
inline constexpr std::size_t maxAccessibleNodes = 20'000;

/// A panel's role: the one it was given (Panel::setAccessibleRole()), or the one its widget implies: "textbox"
/// for a TextArea or a TextEditor, "text" for a Label, "checkbox" for a Toggle, "slider" for a Slider, "img" for an
/// ImageView, "listbox" for a ListView, "tree" for a TreeView, "grid" for a TableView, "tablist" for Tabs
/// (Panel::impliedRole()); empty for anything else.
/// @param panel The panel.
/// @return The role, or empty if it has none.
[[nodiscard]] std::string accessibleRole(const Panel& panel);

/// A panel's name: its label (Panel::setAccessibleLabel()), else its own text (a Label's), else the texts of
/// the labels inside it, joined by spaces, else its tooltip. A text field or a slider takes no name from its text,
/// which is its value: its label, else its tooltip.
/// @param panel The panel.
/// @return The name, or empty.
[[nodiscard]] std::string accessibleName(const Panel& panel);

/// The accessibility tree of the panels shown under a root: panels with a role are elements, others are
/// skipped (their children take their place); hidden panels and what is inside them are left out, but for those just
/// past the edges of what scrolls (AccessibleNode::inView). The rows of lists, trees and tables in view, and the cells
/// of tables, are elements too, though they have no panel (AccessibleNode::part).
/// @param root The root, usually Window's.
/// @return The root's element, or an element without a panel holding the top elements if the root has no role.
[[nodiscard]] AccessibleNode accessibilityTree(Panel& root);

/// A panel's id in the tree: the same while it lives, never 0 or 1 (the window's own element).
/// @param panel The panel.
/// @return The id.
[[nodiscard]] std::uint64_t accessibleId(const Panel& panel) noexcept;

/// A part's id in the tree: the same for the same item of the same panel. Never a panel's id.
/// @param panel The panel that draws it.
/// @param part The part.
/// @return The id.
[[nodiscard]] std::uint64_t accessibleId(const Panel& panel, const AccessiblePart& part) noexcept;

/// The panel shown under a root that has an id.
/// @param root Where to look.
/// @param id Its accessibleId().
/// @return The panel, or nullptr if none has it (it was destroyed since the tree was read).
[[nodiscard]] Panel* findByAccessibleId(Panel& root, std::uint64_t id) noexcept;

/// Does what an assistive technology asked: presses a button (a click at its centre, or flipping a toggle),
/// focuses, steps a slider (telling its listeners), expands or collapses (a click), scrolls it into view. A panel that
/// scrolling hides is scrolled into view before it is pressed.
/// @param window The panel's window, which routes the click.
/// @param panel The panel.
/// @param action The action.
/// @return Whether the panel supports it.
bool performAccessibleAction(Window& window, Panel& panel, AccessibleAction action);

/// Does what an assistive technology asked of a part a panel draws itself: selects a row or sorts by a column (a click
/// at its centre, once it is in view), moves the focus to a row, expands or collapses a tree's item, scrolls to it.
/// @param window The panel's window.
/// @param panel The panel.
/// @param part The part.
/// @param action The action.
/// @return Whether the panel has the part and it supports the action.
bool performAccessibleAction(Window& window, Panel& panel, const AccessiblePart& part, AccessibleAction action);

/// Gives a text field a text, or a slider a number, as an assistive technology asks: the text is pasted over the
/// field's, so its limits and its listeners hold as for the person's own.
/// @param window The panel's window.
/// @param panel The panel.
/// @param utf8 The text, or the number written in it.
/// @return Whether the panel takes a value, and this is one.
bool setAccessibleValue(Window& window, Panel& panel, std::string_view utf8);

/// The shown panels with a role, and a name if given, depth first.
/// @param root Where to look.
/// @param role The role.
/// @param name The exact name, or empty for any.
/// @return The matching panels, in tree order.
[[nodiscard]] std::vector<Panel*> findByRole(Panel& root, std::string_view role, std::string_view name = {});

} // namespace affresco
