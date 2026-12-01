/// @file
/// @brief A table's sort keeps the model's order among equal cells, both ways: many rows whose sort cells repeat,
/// numbers equal by value but written differently ("9", "9.0", "09", "-0" and "0"), equal text, empty cells and rows
/// without the cell, checked against an order worked out on its own.

#include "Headless.hpp"

#include <affresco/render/ListView.hpp>
#include <affresco/render/TableView.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

using affresco::ItemList;
using affresco::ListItem;
using affresco::px;
using affresco::TableSort;
using affresco::TableView;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// @brief A cell's sort key as the table documents it: numbers by value before text, text by its bytes.
struct Key {
	bool text = false;  ///< Not a whole finite number.
	double number = 0;  ///< Its value, if a number.
	std::string bytes;  ///< Its text, if text.
};

/// @brief The key of a cell.
/// @param cell The cell's text.
/// @return Its key.
Key keyOf(const std::string& cell) {
	char* end = nullptr;
	const double value = cell.empty() ? 0.0 : std::strtod(cell.c_str(), &end);
	if(!cell.empty() && end == cell.c_str() + cell.size() && std::isfinite(value)) return {false, value, {}};
	return {true, 0.0, cell};
}

/// @brief Whether one key comes before another, ascending.
/// @param a One.
/// @param b The other.
/// @return true if a is less.
bool less(const Key& a, const Key& b) {
	if(a.text != b.text) return !a.text;
	return a.text ? a.bytes < b.bytes : a.number < b.number;
}

} // namespace

TEST_CASE("table: a sort keeps the model's order among equal cells, ascending and descending") {
	const std::vector<std::string> cells{"9", "beta", "9.0", "", "alpha", "09", "-0", "0", "beta", "1e1", "10",
	                                     "x",  "NaN", "inf", "-3", "alpha", "", "0.0", "10.0", "9"};
	std::vector<ListItem> items;
	std::vector<std::string> sortCells;
	for(std::size_t i = 0; i < 2000; ++i) {
		ListItem item;
		item.id = std::to_string(i);
		item.cells.push_back("row " + item.id);
		if(i % 37 != 5) { // some rows lack the sort cell: it reads as empty text
			item.cells.push_back(cells[(i * 7 + i / 13) % cells.size()]);
			sortCells.push_back(item.cells.back());
		} else {
			sortCells.emplace_back();
		}
		items.push_back(std::move(item));
	}

	ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(240, 148, clock);
	auto& table = window->root().add<TableView>();
	table.setSize(px(240), px(148));
	table.setModel(std::make_shared<const ItemList>(std::move(items)));
	table.setColumns({{"name", "Name"}, {"key", "Key"}});

	for(const bool descending : {false, true}) {
		CAPTURE(descending);
		table.setSort({"key", descending});
		window->render();
		std::vector<std::size_t> expected(sortCells.size());
		for(std::size_t i = 0; i < expected.size(); ++i) expected[i] = i;
		// Not a stable sort: the model's index breaks ties, so the order is unique
		std::ranges::sort(expected, [&](std::size_t a, std::size_t b) {
			const Key x = keyOf(sortCells[a]), y = keyOf(sortCells[b]);
			if(less(x, y)) return !descending;
			if(less(y, x)) return descending;
			return a < b;
		});
		REQUIRE(table.rowCount() == expected.size());
		std::size_t wrong = 0;
		for(std::size_t row = 0; row < expected.size(); ++row) wrong += table.itemAt(row) == expected[row] ? 0 : 1;
		CHECK(wrong == 0);
		std::size_t lost = 0;
		for(std::size_t item = 0; item < expected.size(); ++item) lost += table.itemAt(table.rowOf(item)) == item ? 0 : 1;
		CHECK(lost == 0);
	}
}
