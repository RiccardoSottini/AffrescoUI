#pragma once

/// @file
/// Following a window's accessibility tree: what is in it, and what changed since it was last read, by ids that last.
/// It asks nothing of a platform, so whatever keeps a copy of the tree elsewhere (a page's elements over a canvas, a
/// file) works from it. The adapters of the desktops have their own table, as AccessKit asks for it from other threads.

#include "affresco/render/Accessibility.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace affresco {

/// One element of the tree, as AccessibilityReader keeps it: with the ids of those around it.
struct AccessibleElement {
	AccessibleNode node;                 ///< The element; its own `children` are empty.
	std::uint64_t parent = 0;            ///< The element it is in; 0 for the window's.
	std::vector<std::uint64_t> children; ///< Those in it, in order.
	std::uint64_t panel = 0;             ///< The accessibleId() of its panel: its own id, unless it is a part of one.
};

/// What a reading of the tree found.
struct AccessibleChanges {
	/// One element that isn't as it was.
	struct Changed {
		std::uint64_t id = 0; ///< Which.
		bool added = false;   ///< It wasn't in the tree.
	};

	std::vector<std::uint64_t> removed; ///< The elements gone, those inside them too.
	/// The elements that are new, read otherwise (AccessibleNode::reads()), or hold others or in another order: each
	/// after the one it is in. One that moved is told by the elements it left and entered.
	std::vector<Changed> changed;
	bool focusChanged = false; ///< AccessibilityReader::focus() is another element.

	/// Whether nothing changed.
	[[nodiscard]] bool empty() const noexcept { return removed.empty() && changed.empty() && !focusChanged; }
};

/// Reads a window's tree again and again, telling what changed. The window's own element, with its title and size, is
/// the root.
class AccessibilityReader {
public:
	/// The id of the window's own element.
	static constexpr std::uint64_t windowId = 1;
	/// Changes the tree before it is compared, given the window's element: to move or leave out what its reader can't
	/// hold.
	using Shape = std::function<void(AccessibleNode& window)>;

	/// A reader of a window; nothing is read yet.
	/// @param window The window; it outlives the reader.
	/// @param shape What to do to each tree read; nothing by default.
	explicit AccessibilityReader(Window& window, Shape shape = {});

	/// Reads the tree as last laid out.
	/// @return What changed since the last call: every element the first time. Kept until the next one.
	const AccessibleChanges& read();
	/// Forgets what was read: the next read() gives every element, as new.
	void forget();
	/// An element, as last read.
	/// @param id Its id.
	/// @return It, or nullptr when there is none.
	[[nodiscard]] const AccessibleElement* find(std::uint64_t id) const;
	/// The element that has the focus, as last read: a list's row rather than the list.
	/// @return Its id; windowId when none has it.
	[[nodiscard]] std::uint64_t focus() const noexcept { return focus_; }
	/// How many elements there were, the window's included.
	[[nodiscard]] std::size_t size() const noexcept { return elements_.size(); }

	/// Does something to an element, as performAccessibleAction() does.
	/// @param id The element.
	/// @param action The action.
	/// @return Whether it was done; false too when the element's panel is gone since the tree was read.
	bool act(std::uint64_t id, AccessibleAction action);
	/// Gives an element a value, as setAccessibleValue() does.
	/// @param id The element.
	/// @param utf8 The text, or the number written in it.
	/// @return Whether it took it.
	bool setValue(std::uint64_t id, std::string_view utf8);
	/// The panel of an element, if it is still there.
	/// @param id The element.
	/// @return The panel, or nullptr.
	[[nodiscard]] Panel* panelOf(std::uint64_t id) const;

private:
	/// The elements by id.
	using Table = std::unordered_map<std::uint64_t, AccessibleElement>;

	/// Adds an element and those inside it to a table, and their ids to the order they are told in.
	/// @param node The element; its children are taken from it.
	/// @param parent The element it is in.
	/// @param table The table.
	/// @return Whether it was added: one whose id is there already isn't.
	bool add(AccessibleNode& node, std::uint64_t parent, Table& table);

	Window* window_;                   ///< The window.
	Shape shape_;                      ///< See Shape.
	Table elements_;                   ///< The tree, as last read.
	std::vector<std::uint64_t> order_; ///< Its ids, each after its parent's.
	AccessibleChanges changes_;        ///< What read() returned last.
	std::uint64_t focus_ = 0;          ///< See focus().
};

} // namespace affresco
