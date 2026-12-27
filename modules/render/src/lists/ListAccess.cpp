/// @file
/// What lists, trees and tables tell assistive technologies: an element for each row in view and for the few past the
/// edges, a table's header and cells, and doing what is asked of them. Only the rows near the view are described,
/// so a list of a million items costs as much as one of a hundred; each says its place among all of them.

#include "affresco/render/Accessibility.hpp"
#include "affresco/render/ListView.hpp"
#include "affresco/render/TableView.hpp"
#include "affresco/render/TreeView.hpp"
#include "affresco/render/Window.hpp"
#include "window/AccessibleText.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco {

namespace {

constexpr std::size_t rowsPastEdges = 8; ///< Rows described before and after the view, for a reader to go on to.

/// The role of a row, by the role of what holds it.
/// @param holder The list's role.
/// @return The role.
std::string_view rowRole(std::string_view holder) noexcept {
	if(holder == "tree") return "treeitem";
	if(holder == "grid" || holder == "table" || holder == "treegrid") return "row";
	if(holder == "menu") return "menuitem";
	return holder == "listbox" ? "option" : "listitem";
}

/// What an assistive technology may ask of a row or a header's cell.
/// @param disabled Whether the list takes no input.
/// @return The AccessibleAction flags.
std::uint8_t partActions(bool disabled) noexcept {
	const unsigned reveal = static_cast<unsigned>(AccessibleAction::Reveal);
	if(disabled) return static_cast<std::uint8_t>(reveal);
	return static_cast<std::uint8_t>(reveal | static_cast<unsigned>(AccessibleAction::Press) |
	                                 static_cast<unsigned>(AccessibleAction::Focus));
}

/// The part of a rectangle inside another.
/// @param area The rectangle.
/// @param within The other.
/// @return It; std::nullopt when nothing of it is.
std::optional<Rect> inside(const Rect& area, const Rect& within) noexcept {
	const Rect cut{std::max(area.left, within.left), std::max(area.top, within.top), std::min(area.right, within.right),
	               std::min(area.bottom, within.bottom)};
	if(cut.right <= cut.left || cut.bottom <= cut.top) return std::nullopt;
	return cut;
}

/// Says where an element is: its part in view, or all of it when none is.
/// @param node The element.
/// @param area Where it is drawn.
/// @param view What shows.
void place(AccessibleNode& node, const Rect& area, const Rect& view) noexcept {
	const std::optional<Rect> cut = inside(area, view);
	node.inView = cut.has_value();
	node.bounds = cut.value_or(area);
}

} // namespace

/* Lists */

std::size_t ListView::rowOfId(std::string_view id) const noexcept {
	const auto shows = [&](std::size_t item) { return model_->item(item).id == id; };
	if(!model_ || id.empty()) return rows_.size();
	// What is asked for is nearly always near the view
	const RowRange near = window_.visible(scroll_, viewport(), rowsPastEdges);
	for(std::size_t row = near.first; row < near.last; ++row)
		if(shows(rows_[row])) return row;
	return static_cast<std::size_t>(std::ranges::find_if(rows_, shows) - rows_.begin());
}

void ListView::describeElement(AccessibleNode& node) const {
	node.multiselectable = selectionMode_ == SelectionMode::Multiple;
	if(!model_) return;
	const std::string_view role = rowRole(node.role);
	const bool focused = window() && window()->focusedPanel() == this;
	Rect view = bounds();
	view.top = std::max(view.top, frame().top + headerHeight());
	const RowRange range = window_.visible(scroll_, viewport(), rowsPastEdges);
	node.children.reserve(node.children.size() + range.last - range.first);
	for(std::size_t row = range.first; row < range.last; ++row) {
		const ListItem& item = model_->item(rows_[row]);
		AccessibleNode element;
		element.panel = node.panel;
		element.part = AccessiblePart{item.id};
		element.id = accessibleId(*this, *element.part);
		element.role = role;
		if(!item.cells.empty()) element.name = detail::spokenText(item.cells.front());
		element.namedByContent = true;
		element.state.disabled = node.state.disabled;
		if(selectionMode_ != SelectionMode::None) element.state.selected = isSelected(item.id);
		element.position = row + 1;
		element.setSize = rows_.size();
		element.focused = focused && rows_[row] == cursor_;
		element.actions = partActions(node.state.disabled);
		place(element, rowRect(row), view);
		describeRow(row, element);
		node.children.push_back(std::move(element));
	}
}

std::optional<Rect> ListView::partRect(const AccessiblePart& part) const {
	const std::size_t row = rowOfId(part.item);
	return row < rows_.size() ? std::optional(rowRect(row)) : std::nullopt;
}

bool ListView::actOnPart(const AccessiblePart& part, AccessibleAction action) {
	const std::size_t row = rowOfId(part.item);
	if(row >= rows_.size() || (action != AccessibleAction::Reveal && action != AccessibleAction::Focus)) return false;
	if(action == AccessibleAction::Focus && cursor_ != rows_[row]) {
		cursor_ = rows_[row]; // the selection stays: reading a list changes nothing in it
		invalidatePaint();
	}
	scrollToRow(row);
	return true;
}

/* Trees */

// One pass over the rows with a stack of the folders open at each: when a folder ends, its rows learn its count
void TreeView::placeRows() const {
	if(places_.size() == rowCount()) return;
	places_.assign(rowCount(), {});
	/// The rows of one folder found so far.
	struct Folder {
		std::uint32_t depth = 0;       ///< Their depth.
		std::vector<std::size_t> rows; ///< Their numbers.
	};
	std::vector<Folder> open;
	const auto close = [this, &open] {
		for(const std::size_t row : open.back().rows)
			places_[row].count = static_cast<std::uint32_t>(open.back().rows.size());
		open.pop_back();
	};
	for(std::size_t row = 0; row < rowCount(); ++row) {
		const std::uint32_t depth = model()->item(itemAt(row)).depth;
		while(!open.empty() && open.back().depth > depth) close();
		if(open.empty() || open.back().depth < depth) open.push_back({depth, {}});
		open.back().rows.push_back(row);
		places_[row].position = static_cast<std::uint32_t>(open.back().rows.size());
	}
	while(!open.empty()) close();
}

void TreeView::describeRow(std::size_t row, AccessibleNode& element) const {
	placeRows();
	const std::size_t index = itemAt(row);
	const ListItem& item = model()->item(index);
	element.level = std::size_t{item.depth} + 1;
	element.position = places_[row].position;
	element.setSize = places_[row].count;
	if(!item.expandable) return;
	element.state.expanded = isExpanded(index);
	if(!element.state.disabled)
		element.actions |=
		    static_cast<std::uint8_t>(isExpanded(index) ? AccessibleAction::Collapse : AccessibleAction::Expand);
}

bool TreeView::actOnPart(const AccessiblePart& part, AccessibleAction action) {
	if(action != AccessibleAction::Expand && action != AccessibleAction::Collapse)
		return ListView::actOnPart(part, action);
	const std::size_t row = rowOfId(part.item);
	if(row >= rowCount() || !model()->item(itemAt(row)).expandable) return false;
	expand(itemAt(row), action == AccessibleAction::Expand);
	return true;
}

/* Tables */

void TableView::describeElement(AccessibleNode& node) const {
	AccessibleNode header;
	header.panel = node.panel;
	header.part = AccessiblePart{};
	header.id = accessibleId(*this, *header.part);
	header.role = "row";
	header.namedByContent = true;
	const Rect& f = frame();
	place(header, {f.left, f.top, f.right, f.top + headerSize()}, bounds());
	const std::size_t sorted = sortColumn();
	for(std::size_t column = 0; column < columns_.size(); ++column) {
		AccessibleNode cell;
		cell.panel = node.panel;
		cell.part = AccessiblePart{{}, column};
		cell.id = accessibleId(*this, *cell.part);
		cell.role = "columnheader";
		cell.name = detail::spokenText(columns_[column].title);
		cell.namedByContent = true;
		cell.column = column + 1;
		cell.state.disabled = node.state.disabled;
		if(column == sorted) cell.descending = sort_.descending;
		if(!node.state.disabled) cell.actions = static_cast<std::uint8_t>(AccessibleAction::Press);
		place(cell, headerRect(column), bounds());
		header.children.push_back(std::move(cell));
	}
	if(!columns_.empty()) node.children.push_back(std::move(header));
	ListView::describeElement(node);
	for(AccessibleNode& row : node.children)
		for(AccessibleNode& cell : row.children)
			if(cell.role != "columnheader") cell.role = cellRole(node.role);
}

void TableView::describeRow(std::size_t row, AccessibleNode& element) const {
	const ListItem& item = model()->item(itemAt(row));
	element.name.clear(); // its cells are read
	Rect view = bounds();
	view.top = std::max(view.top, frame().top + headerSize());
	for(std::size_t column = 0; column < columns_.size(); ++column) {
		AccessibleNode cell;
		cell.panel = element.panel;
		cell.part = AccessiblePart{item.id, column};
		cell.id = accessibleId(*this, *cell.part);
		if(column < item.cells.size()) cell.name = detail::spokenText(item.cells[column]);
		cell.namedByContent = true;
		cell.column = column + 1;
		place(cell, cellRect(row, column), view);
		element.children.push_back(std::move(cell));
	}
}

std::optional<Rect> TableView::partRect(const AccessiblePart& part) const {
	if(!part.item.empty()) return ListView::partRect(part); // a cell's click is its row's
	if(part.cell < columns_.size()) return headerRect(part.cell);
	return std::nullopt;
}

} // namespace affresco
