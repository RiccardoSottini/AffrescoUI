/// @file
/// html::Builder: lists, trees and tables that draw their own rows, as rows of the page.

#include "Builder.hpp"

#include "affresco/render/ListView.hpp"
#include "affresco/render/TableView.hpp"
#include "affresco/render/TreeView.hpp"
#include "affresco/render/Window.hpp"

#include "affresco/core/Utf8.hpp"

#include "Css.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <utility>

namespace affresco::html {

namespace {

/// The room before a row's text, and around a cell's.
constexpr float rowPadding = 8.0f;
/// The width a tree keeps for the mark that opens an item.
constexpr float markWidth = 14.0f;
/// How much further in each level of a tree starts.
constexpr float levelIndent = 16.0f;

} // namespace

void Builder::addItem(const ListView& list, const ListItem& item, Element& row, float left) {
	const Font* font = list.font();
	if(!font) return;
	const char32_t icon = item.icon.empty() ? 0 : font->codepointNamed(item.icon);
	if(icon != 0) {
		Element glyph = part(Tag::Span, list, Target::Kind::Other, 0);
		glyph.attributes.set(Attribute::Hidden, "true");
		detail::appendUtf8(glyph.text, icon);
		if(item.iconColor) glyph.styles.set(Style::Color, css::color(*item.iconColor));
		placeAt(glyph, {left, 0.0f, 0.0f, 0.0f});
		const std::u32string shown(1, icon);
		left += std::round(font->measure(shown) + font->measure(U" "));
		write(*font, shown);
		row.children.push_back(std::move(glyph));
	}
	Element text = part(Tag::Span, list, Target::Kind::Other, 1);
	text.text = item.cells.empty() ? std::string() : item.cells.front();
	placeAt(text, {left, 0.0f, 0.0f, 0.0f});
	if(ids_.characters) write(*font, detail::fromUtf8(text.text));
	row.children.push_back(std::move(text));
}

Element Builder::row(const ListView& list, std::size_t row, Tag tag) {
	const std::size_t index = list.itemAt(row);
	const ListItem& item = list.model()->item(index);
	const auto* tree = dynamic_cast<const TreeView*>(&list);
	const auto* table = dynamic_cast<const TableView*>(&list);
	// Named by its item, so that a row that moves is the same element
	const Target target{changeable(list), Target::Kind::Row, row, 0};
	Element made{.id = id({&list, Target::Kind::Row, std::hash<std::string>{}(item.id), 0}, target), .tag = tag};
	Values<Attribute>& attributes = made.attributes;
	attributes.set(Attribute::Role, table ? "row" : tree ? "treeitem" : "option");
	attributes.set(Attribute::Position, std::to_string(row + 1));
	attributes.set(Attribute::SetSize, std::to_string(list.rowCount()));
	const bool selected = list.isSelected(item.id);
	attributes.set(Attribute::Selected, selected ? "true" : "false");
	if(tree) attributes.set(Attribute::Level, std::to_string(item.depth + 1));
	if(tree && item.expandable) attributes.set(Attribute::Expanded, tree->isExpanded(index) ? "true" : "false");
	const Rect& frame = list.frame();
	const Rect at = list.rowRect(row);
	placeAt(made, {0.0f, at.top - frame.top + list.scrollPosition(), 0.0f, 0.0f});
	made.styles.set(Style::Width, "100%");
	made.styles.set(Style::Height, css::px(at.height()));
	if(selected) {
		made.styles.set(Style::Background, css::color(list.selectedBackground()));
		made.styles.set(Style::Color, css::color(list.selectedTextColor()));
	}
	if(table) {
		addCells(*table, item, row, made);
		return made;
	}
	if(!tree) {
		addItem(list, item, made, rowPadding);
		return made;
	}
	const float indent = rowPadding + static_cast<float>(item.depth) * levelIndent;
	if(item.expandable) {
		Element mark = part(Tag::Span, list, Target::Kind::Other, 4);
		mark.attributes.set(Attribute::Hidden, "true");
		mark.attributes.set(Attribute::Part, "mark");
		placeAt(mark, {indent, 0.0f, 0.0f, 0.0f});
		made.children.push_back(std::move(mark));
	}
	addItem(list, item, made, indent + markWidth);
	return made;
}

void Builder::addCells(const TableView& table, const ListItem& item, std::size_t row, Element& element) {
	for(std::size_t column = 0; column < table.columns().size(); ++column) {
		const Rect cell = table.cellRect(row, column);
		Element shown = part(Tag::Cell, table, Target::Kind::Cell, row, column);
		shown.attributes.set(Attribute::Role, "gridcell");
		shown.text = column < item.cells.size() ? item.cells[column] : std::string();
		if(ids_.characters && table.font()) write(*table.font(), detail::fromUtf8(shown.text));
		placeAt(shown, {cell.left - table.frame().left, 0.0f, 0.0f, 0.0f});
		shown.styles.set(Style::Width, css::px(cell.width()));
		element.children.push_back(std::move(shown));
	}
}

Element Builder::header(const TableView& table) {
	const std::string height = css::px(TableView::headerSize());
	Element head = part(Tag::Row, table, Target::Kind::Other, 3);
	head.attributes.set(Attribute::Role, "row");
	head.attributes.set(Attribute::Part, "head");
	head.styles.set(Style::Width, "100%");
	head.styles.set(Style::Height, height);
	head.styles.set(Style::LineHeight, height);
	head.styles.set(Style::Background, css::color(table.color()));
	head.styles.set(Style::Shadow, css::innerBorder(1.0f, table.accent().withAlpha(0.25f)));
	for(std::size_t column = 0; column < table.columns().size(); ++column) {
		const Rect at = table.headerRect(column);
		Element cell = part(Tag::HeaderCell, table, Target::Kind::Header, column);
		cell.attributes.set(Attribute::Role, "columnheader");
		cell.text = table.columns()[column].title;
		if(ids_.characters && table.font()) write(*table.font(), detail::fromUtf8(cell.text));
		if(table.sort().column == table.columns()[column].id)
			cell.attributes.set(Attribute::Sort, table.sort().descending ? "descending" : "ascending");
		placeAt(cell, {at.left - table.frame().left, 0.0f, 0.0f, 0.0f});
		cell.styles.set(Style::Width, css::px(at.width()));
		head.children.push_back(std::move(cell));
	}
	return head;
}

void Builder::fill(const ListView& list, Element& element) {
	const auto* table = dynamic_cast<const TableView*>(&list);
	const std::string role = table ? "grid" : dynamic_cast<const TreeView*>(&list) ? "tree" : "listbox";
	if(element.tag == Tag::Division) element.tag = table ? Tag::Table : Tag::List;
	Values<Attribute>& attributes = element.attributes;
	if(!attributes.find(Attribute::Role)) attributes.set(Attribute::Role, role);
	attributes.set(Attribute::TabIndex, "0");
	attributes.set(Attribute::Part, "rows");
	if(list.selectionMode() == SelectionMode::Multiple) attributes.set(Attribute::Multiselectable, "true");
	attributes.set(Attribute::ScrollTop, css::number(list.scrollPosition()));
	element.styles.set(Style::OverflowX, "hidden");
	element.styles.set(Style::OverflowY, "auto");
	const Font* font = list.font();
	if(!font || !list.model()) return;
	setFont(element, *font, window_.defaultFont());
	element.styles.set(Style::LineHeight, css::px(list.rowHeight()));
	element.styles.set(Style::Color, css::color(list.textColor()));
	addRows(list, element);
	// Read first; it stays on top as the rows scroll
	if(table) element.children.insert(element.children.begin(), header(*table));
}

void Builder::addRows(const ListView& list, Element& element) {
	const Tag tag = element.tag == Tag::List ? Tag::ListItem : element.tag == Tag::Table ? Tag::Row : Tag::Span;

	// The rows in view, and enough around them for the next strokes of a finger
	const float header = dynamic_cast<const TableView*>(&list) ? TableView::headerSize() : 0.0f;
	const std::size_t count = list.rowCount();
	const auto rowAt = [&](float y) {
		return std::min(count, static_cast<std::size_t>(std::max(0.0f, y / std::max(1.0f, list.rowHeight()))));
	};
	const std::size_t first = rowAt(list.scrollPosition()), last = rowAt(list.scrollPosition() + list.frame().height());
	for(std::size_t row = first - std::min(first, PageReader::rowsAround);
	    row < std::min(count, last + 1 + PageReader::rowsAround); ++row)
		element.children.push_back(this->row(list, row, tag));
	const std::optional<ScrollBar> bar = list.scrollBar(ScrollBar::Axis::Vertical);
	if(bar && bar->scrolls()) // as tall as all the rows, those that aren't there too
		element.children.push_back(contentEnd(list, tag, {0.0f, header + bar->content}));
}

} // namespace affresco::html
