/// @file
/// @brief Lookups by id over a scene's nodes or materials, and a node's children, built once per operation so that a
/// pass over every node costs O(n log n) instead of O(n²). Private to scene3d.

#pragma once

#include "affresco/scene3d/Scene.hpp"

#include <algorithm>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::scene3d::detail {

/// @brief Items of a list by their id, in one sorted array: the first item of a repeated id wins, exactly as a linear
/// search from the front finds it. It points into the list, which must outlive it and stay unchanged.
/// @tparam Item An item with an `id` (Node, Material).
template<class Item> class IdIndex {
public:
	/// @brief Indexes a list. @param items It.
	explicit IdIndex(const std::vector<Item>& items) {
		entries_.reserve(items.size());
		for(const Item& item : items) entries_.emplace_back(std::string_view(item.id), &item);
		// Pointers into one array order the items of an id as the list does, so the first comes first
		std::ranges::sort(entries_);
	}

	/// @brief The first item of an id. @param id It. @return The item, or null.
	[[nodiscard]] const Item* find(std::string_view id) const noexcept {
		const auto found = std::ranges::lower_bound(entries_, id, {}, &Entry::first);
		return found != entries_.end() && found->first == id ? found->second : nullptr;
	}

private:
	/// @brief An item's id and the item.
	using Entry = std::pair<std::string_view, const Item*>;
	std::vector<Entry> entries_; ///< By id, then by place in the list.
};

/// @brief Each node's children, by the parent's id, in the order of the nodes. It points into the nodes, which must
/// outlive it and stay unchanged.
class ChildIndex {
public:
	/// @brief A parent's id and one of its children.
	using Entry = std::pair<std::string_view, const Node*>;

	/// @brief Indexes the nodes by their parents (the roots under the empty id, as a node of the empty id finds them).
	/// @param nodes The nodes.
	explicit ChildIndex(const std::vector<Node>& nodes) {
		entries_.reserve(nodes.size());
		for(const Node& node : nodes) entries_.emplace_back(std::string_view(node.parent), &node);
		std::ranges::sort(entries_);
	}

	/// @brief The nodes whose parent has an id, in the order of the nodes. @param parent The id.
	/// @return Their entries: each a parent id and a child.
	[[nodiscard]] std::span<const Entry> children(std::string_view parent) const noexcept {
		const auto [first, last] = std::ranges::equal_range(entries_, parent, {}, &Entry::first);
		return std::span<const Entry>(first, last);
	}

private:
	std::vector<Entry> entries_; ///< By parent id, then by place in the nodes.
};

} // namespace affresco::scene3d::detail
