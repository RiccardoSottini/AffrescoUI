/// @file
/// AccessibilityReader: the tree as a table by id, and what differs from the one read before.

#include "affresco/render/AccessibilityReader.hpp"
#include "affresco/render/Window.hpp"

#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco {

AccessibilityReader::AccessibilityReader(Window& window, Shape shape) : window_(&window), shape_(std::move(shape)) {}

bool AccessibilityReader::add(AccessibleNode& node, std::uint64_t parent, Table& table) {
	const std::uint64_t id = node.id;
	if(!table.try_emplace(id).second) return false;
	order_.push_back(id);
	if(node.focused) focus_ = id; // those inside come later: the innermost one has it
	std::vector<AccessibleNode> children = std::exchange(node.children, {});
	std::vector<std::uint64_t> ids;
	ids.reserve(children.size());
	for(AccessibleNode& child : children) {
		const std::uint64_t inside = child.id;
		if(add(child, id, table)) ids.push_back(inside);
	}
	AccessibleElement& element = table.at(id); // the table may have grown since
	element.parent = parent;
	element.children = std::move(ids);
	element.panel = node.panel ? accessibleId(*node.panel) : 0;
	element.node = std::move(node);
	return true;
}

const AccessibleChanges& AccessibilityReader::read() {
	AccessibleNode window;
	AccessibleNode tree = accessibilityTree(window_->root());
	if(tree.panel) window.children.push_back(std::move(tree)); // the root has a role
	else window.children = std::move(tree.children);
	window.id = windowId;
	window.role = "window";
	window.name = window_->title();
	window.bounds = {0.0F, 0.0F, static_cast<float>(window_->width()), static_cast<float>(window_->height())};
	if(shape_) shape_(window);

	const std::uint64_t before = std::exchange(focus_, windowId);
	order_.clear();
	changes_ = {};
	Table now;
	now.reserve(elements_.size());
	add(window, 0, now);
	for(const auto& [id, element] : elements_)
		if(!now.contains(id)) changes_.removed.push_back(id);
	for(const std::uint64_t id : order_) {
		const auto old = elements_.find(id);
		const AccessibleElement& element = now.at(id);
		const bool added = old == elements_.end();
		if(added || old->second.children != element.children || !element.node.reads(old->second.node))
			changes_.changed.push_back({id, added});
	}
	changes_.focusChanged = before != focus_;
	elements_ = std::move(now);
	return changes_;
}

void AccessibilityReader::forget() {
	elements_.clear();
	focus_ = 0;
}

const AccessibleElement* AccessibilityReader::find(std::uint64_t id) const {
	const auto found = elements_.find(id);
	return found == elements_.end() ? nullptr : &found->second;
}

// Looked for again, as the tree may have changed since it was read: a panel gone is never touched, nor is another one
// that took its address, unless it is of the same kind
Panel* AccessibilityReader::panelOf(std::uint64_t id) const {
	const AccessibleElement* element = find(id);
	if(!element || element->panel == 0) return nullptr;
	Panel* panel = findByAccessibleId(window_->root(), element->panel);
	if(!panel || (!element->node.part && accessibleRole(*panel) != element->node.role)) return nullptr;
	return panel;
}

bool AccessibilityReader::act(std::uint64_t id, AccessibleAction action) {
	Panel* panel = panelOf(id);
	if(!panel) return false;
	if(const auto part = elements_.at(id).node.part) return performAccessibleAction(*window_, *panel, *part, action);
	return performAccessibleAction(*window_, *panel, action);
}

bool AccessibilityReader::setValue(std::uint64_t id, std::string_view utf8) {
	Panel* panel = panelOf(id);
	return panel && !elements_.at(id).node.part && setAccessibleValue(*window_, *panel, utf8);
}

} // namespace affresco
