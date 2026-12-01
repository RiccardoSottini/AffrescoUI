/// @file
/// @brief A tree a million levels deep (each item the only child of the one before), open all the way, with indent
/// guides and sticky folders: it builds its rows, draws, scrolls to the bottom and back, and steps with Left. The time
/// per frame is reported, not bounded.

#include "Headless.hpp"

#include <affresco/render/ListView.hpp>
#include <affresco/render/TreeView.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <chrono>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

using affresco::Action;
using affresco::ItemList;
using affresco::Key;
using affresco::ListItem;
using affresco::px;
using affresco::TreeView;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

TEST_CASE("tree: a million levels deep, open, with guides and sticky folders, builds, draws, scrolls and steps") {
	constexpr std::size_t depth = 1'000'000;
	std::vector<ListItem> items(depth);
	std::vector<std::string> open;
	open.reserve(depth);
	for(std::size_t i = 0; i < depth; ++i) {
		items[i].id = std::to_string(i);
		items[i].cells = {"level " + items[i].id};
		items[i].depth = static_cast<std::uint32_t>(i);
		items[i].end = depth;
		items[i].expandable = i + 1 < depth;
		if(items[i].expandable) open.push_back(items[i].id);
	}

	ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock);
	auto& tree = window->root().add<TreeView>();
	tree.setSize(px(400), px(300));
	tree.setGuides(true);
	tree.setStickyRows(3);
	tree.setModel(std::make_shared<const ItemList>(std::move(items)));
	tree.setExpanded(open);
	REQUIRE(tree.rowCount() == depth);

	double slowest = 0.0;
	const auto frame = [&] {
		const auto start = std::chrono::steady_clock::now();
		window->render();
		slowest = std::max(slowest, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
	};
	frame();
	tree.scrollToRow(depth - 1);
	frame();
	CHECK(tree.stuck().size() == 3);
	tree.scrollToRow(depth / 2);
	frame();
	window->setFocus(&tree);
	window->routeKey({Key::End, 0, Action::Press, {}});
	window->routeKey({Key::Left, 0, Action::Press, {}}); // to the parent: the row above
	frame();
	tree.scrollToRow(0);
	frame();
	CHECK(tree.stuck().empty());
	MESSAGE("a tree " << depth << " levels deep: slowest of 5 frames " << slowest * 1000.0 << " ms");
}
