/// @file
/// @brief Layout that costs what moved: a container of many children visits only the children marked since the last
/// pass, and a stack continues its last arrange when children come or go at its end. Exact counts of the work, every
/// case that falls back to the full walk or arrange, and the frames of a full pass, whatever the edits (verify mode).

#include "Headless.hpp"
#include "layout/Flex.hpp"
#include "panel/LayoutCounters.hpp"
#include "panel/LayoutVerify.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/Label.hpp>
#include <affresco/render/Stack.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <bit>
#include <cstdint>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <vector>

using affresco::Panel;
using affresco::px;
using affresco::Rect;
using affresco::detail::createHeadlessWindow;
using affresco::detail::LayoutCounters;
using affresco::detail::ManualClock;
using nlohmann::json;

namespace {

/// @brief Every panel of a tree, depth first.
/// @param panel The tree.
/// @param out Receives the panels.
void collect(Panel& panel, std::vector<Panel*>& out) {
	out.push_back(&panel);
	for(const auto& child : panel.children()) collect(*child, out);
}

/// @brief The frames, bounds and visibility of every panel of a tree, depth first.
struct Placed {
	std::vector<Rect> frames; ///< Each panel's frame.
	std::vector<Rect> bounds; ///< Each panel's bounds.
	std::vector<bool> shown;  ///< Each panel's isShown().

	/// @brief Field by field.
	bool operator==(const Placed&) const = default;
};

/// @brief What a tree's layout gave it.
/// @param root The tree.
/// @return Its panels' layout results.
Placed placedOf(Panel& root) {
	std::vector<Panel*> panels;
	collect(root, panels);
	Placed result;
	for(const Panel* panel : panels) {
		result.frames.push_back(panel->frame());
		result.bounds.push_back(panel->bounds());
		result.shown.push_back(panel->isShown());
	}
	return result;
}

/// @brief Lays a window out incrementally, then from scratch, and checks the two agree.
/// @param window The window.
void checkAgainstFullPass(affresco::Window& window) {
	window.render();
	const Placed incremental = placedOf(window.root());
	window.invalidate();
	window.render();
	CHECK(incremental == placedOf(window.root()));
}

/// @brief The bench's screen of 25,000 rows (tests/perf/screens.cpp, fiftyThousandPanels()): a column of rows, each
/// with one label, and the edits the bench makes on it.
/// @return The document.
json twentyFiveThousandRows() {
	json items = json::array();
	for(int i = 0; i < 25'000; ++i) items.push_back({{"id", i}, {"v", i}});
	json document = json::parse(R"json({
		"format": "affrescoui-screen", "version": 2,
		"actions": {
			"touch": [{ "set": "state.items[event.i].v", "to": "{{event.v}}" }],
			"append": [{ "push": "state.items", "value": {"id": -1, "v": -1} }],
			"removeLast": [{ "remove": "state.items", "at": "{{length(state.items) - 1}}" }],
			"removeFirst": [{ "remove": "state.items", "at": 0 }]
		},
		"root": { "type": "panel", "children": [{ "type": "column", "children": [
			{ "type": "row", "repeat": { "for": "item", "in": "state.items", "key": "{{item.id}}" }, "children": [
				{ "type": "label", "text": "{{item.v}}" }
			] }
		] }] }
	})json");
	document["state"]["items"] = std::move(items);
	return document;
}

/// @brief The bench's list screen, built into a headless window and laid out once.
struct RowsScreen {
	ManualClock clock;                                                                       ///< The window's clock.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(800, 600, clock);        ///< The window.
	affresco::Screen screen = affresco::Screen::fromString(twentyFiveThousandRows().dump()); ///< The screen.

	/// @brief Builds and lays out.
	RowsScreen() {
		screen.build(*window);
		window->render();
	}
	/// @brief Runs an action and lays out, counting the layout's work.
	/// @param action The action.
	/// @param event Its event.
	/// @return What the layout did.
	LayoutCounters run(const char* action, const json& event = json::object()) {
		screen.runAction(action, window->root(), event.dump());
		LayoutCounters counters;
		const affresco::detail::CountLayout counting(counters);
		window->render();
		return counters;
	}
};

/// @brief Turns the verify mode on for a test's scope, and back off.
class Verifying {
public:
	/// @brief Turns it on.
	Verifying() noexcept { affresco::detail::setVerifyLayout(true); }
	/// @brief Turns it off.
	~Verifying() { affresco::detail::setVerifyLayout(false); }
	Verifying(const Verifying&) = delete;
	Verifying& operator=(const Verifying&) = delete;
	Verifying(Verifying&&) = delete;
	Verifying& operator=(Verifying&&) = delete;
};

/// @brief A column of fixed-size rows, enough to get marks.
/// @param window The window.
/// @param count How many rows.
/// @return The column.
affresco::Stack& columnOfRows(affresco::Window& window, int count) {
	affresco::Stack& column = window.root().add<affresco::Stack>();
	column.setSize(px(300), px(2000));
	column.setGap(2.0f);
	for(int i = 0; i < count; ++i) column.add<Panel>().setSize(px(100 + static_cast<float>(i % 7)), px(10));
	return column;
}

/// @brief A child of fixed size, as columnOfRows() adds.
/// @param height Its height.
/// @return The child.
std::unique_ptr<Panel> row(float height) {
	auto panel = std::make_unique<Panel>();
	panel->setSize(px(120), px(height));
	return panel;
}

/// @brief Whether any of some children has children: the property test keeps those, as it edits the stacks inside.
/// @param parent The parent.
/// @param from The first child.
/// @param to Past the last.
/// @return true if so.
bool holdsPanels(const Panel& parent, std::size_t from, std::size_t to) {
	for(std::size_t i = from; i < to; ++i)
		if(!parent.children()[i]->children().empty()) return true;
	return false;
}

} // namespace

TEST_CASE("layout lists: an append to 25,000 rows lays out the new row and continues the column") {
	RowsScreen rows;
	const LayoutCounters appended = rows.run("append");
	CHECK(appended.laidOut == 4);   // the root, the column, the new row and its label
	CHECK(appended.visited == 3);   // the column, the new row, its label
	CHECK(appended.flexItems == 2); // the new row in the column, its label in the row
	CHECK(appended.continuedArranges == 1);
	CHECK(appended.fullArranges == 1); // the new row's own
	checkAgainstFullPass(*rows.window);

	const LayoutCounters removed = rows.run("removeLast");
	CHECK(removed.flexItems == 0);
	CHECK(removed.continuedArranges == 1);
	CHECK(removed.fullArranges == 0);
	checkAgainstFullPass(*rows.window);
}

TEST_CASE("layout lists: a label's text on 25,000 rows lays out its row, not the column") {
	RowsScreen rows;
	const LayoutCounters touched = rows.run("touch", {{"i", 12'345}, {"v", -7}});
	CHECK(touched.laidOut == 4); // the root, the column, the row and its label
	CHECK(touched.visited == 3);
	CHECK(touched.fullArranges == 1); // the row's: the column keeps its arrange
	CHECK(touched.continuedArranges == 0);
	checkAgainstFullPass(*rows.window);
}

TEST_CASE("layout lists: a removal at the front of 25,000 rows arranges the column again, and agrees") {
	RowsScreen rows;
	const LayoutCounters removed = rows.run("removeFirst");
	CHECK(removed.fullArranges == 1);
	CHECK(removed.continuedArranges == 0);
	checkAgainstFullPass(*rows.window);
}

TEST_CASE("layout lists: an edit a stack can't continue falls back to the full arrange, with the same frames") {
	const ManualClock clock;
	const auto window = createHeadlessWindow(400, 600, clock);
	affresco::Stack& column = columnOfRows(*window, 20);
	window->render();
	window->render(); // the arrange after the marks came is a full one

	const auto counted = [&window](auto&& edit) {
		edit();
		LayoutCounters counters;
		{
			const affresco::detail::CountLayout counting(counters);
			window->render();
		}
		checkAgainstFullPass(*window);
		return counters;
	};
	const auto continues = [&counted](auto&& edit) {
		const LayoutCounters counters = counted(edit);
		return counters.continuedArranges == 1 && counters.fullArranges == 0;
	};
	const auto fallsBack = [&counted](auto&& edit) {
		const LayoutCounters counters = counted(edit);
		return counters.continuedArranges == 0 && counters.fullArranges == 1;
	};

	CHECK(continues([&] { column.addChild(row(12)); }));
	CHECK(continues([&] { column.removeChildren(column.children().size() - 1U); }));
	CHECK(continues([&] { static_cast<void>(column.takeChild(column.children().size() - 1U)); }));
	CHECK(fallsBack([&] { column.insertChild(0, row(12)); }));
	// An edit inside continues from it: the children before it keep their places
	CHECK(continues([&] { column.insertChild(5, row(12)); }));
	CHECK(continues([&] { static_cast<void>(column.takeChild(3)); }));
	CHECK(continues([&] { column.moveChild(column.children().size() - 1U, 2); }));
	CHECK(continues([&] { column.replaceChild(4, row(30)); }));
	CHECK(fallsBack([&] { column.children()[6]->setHeight(px(25)); })); // a child before the end changed
	CHECK(fallsBack([&] { column.children()[7]->setVisible(false); }));
	CHECK(fallsBack([&] { column.setGap(4.0f); }));
	CHECK(fallsBack([&] { column.setWidth(px(280)); }));
	CHECK(fallsBack([&] { column.setAlignItems(affresco::CrossAlign::Center); }));
	CHECK(fallsBack([&] { window->setSize(420, 620); }));
	CHECK(fallsBack([&] { window->invalidate(); }));

	// The line isn't placed child by child: a justified, wrapping, growing or shrinking one, or a hidden child
	CHECK(fallsBack([&] { column.setJustify(affresco::Justify::Center); }));
	CHECK(fallsBack([&] { column.addChild(row(12)); }));
	CHECK(fallsBack([&] { column.setJustify(affresco::Justify::Start); }));
	const LayoutCounters unchanged = counted([] {});
	CHECK(unchanged.fullArranges + unchanged.continuedArranges == 0); // nothing changed: no arrange at all
	CHECK(fallsBack([&] { column.setWrap(true); }));
	CHECK(fallsBack([&] { column.addChild(row(12)); }));
	column.setWrap(false);
	window->render();
	CHECK(fallsBack([&] { column.addChild(row(12)).setGrow(1.0f); }));
	CHECK(fallsBack([&] { column.addChild(row(12)); }));
	column.removeChildren(column.children().size() - 2U);
	window->render();
	CHECK(fallsBack([&] { column.addChild(row(12)).setShrink(1.0f); }));
	column.removeChildren(column.children().size() - 1U);
	window->render();
	CHECK(fallsBack([&] { column.addChild(row(12)).setVisible(false); }));
	CHECK(fallsBack([&] { column.addChild(row(12)); }));
}

TEST_CASE("layout lists: a child anchored to a sibling makes the container walk every child") {
	const ManualClock clock;
	const auto window = createHeadlessWindow(400, 600, clock);
	Panel& box = window->root().add<Panel>();
	box.setSize(px(400), px(600));
	for(int i = 0; i < 20; ++i) {
		Panel& child = box.add<Panel>();
		child.setId("box" + std::to_string(i));
		child.setSize(px(40), px(10));
		child.setAnchor(affresco::Edge::Top, px(static_cast<float>(12 * i)));
	}
	Panel& follower = box.add<Panel>();
	follower.setSize(px(40), px(10));
	follower.setAnchorTo(affresco::Edge::Left, "box3", affresco::Edge::Right, 4.0f);
	window->render();
	window->render();

	box.children()[3]->setWidth(px(70)); // the follower moves, though nothing marked it
	LayoutCounters counters;
	{
		const affresco::detail::CountLayout counting(counters);
		window->render();
	}
	CHECK(counters.visited >= 21);
	CHECK(follower.frame().left == 74.0f);
	checkAgainstFullPass(*window);
}

TEST_CASE("layout lists: a container of many children visits only the marked ones") {
	const ManualClock clock;
	const auto window = createHeadlessWindow(400, 600, clock);
	Panel& box = window->root().add<Panel>();
	box.setSize(px(400), px(600));
	for(int i = 0; i < 100; ++i) box.add<Panel>().setSize(px(40), px(10));
	window->render();
	window->render();

	box.children()[42]->setWidth(px(60));
	LayoutCounters counters;
	{
		const affresco::detail::CountLayout counting(counters);
		window->render();
	}
	CHECK(counters.laidOut == 3); // the root, the box, the child
	CHECK(counters.visited == 2);
	checkAgainstFullPass(*window);
}

TEST_CASE("layout lists: a child marked and then taken away leaves nothing behind") {
	const ManualClock clock;
	const auto window = createHeadlessWindow(400, 600, clock);
	affresco::Stack& column = columnOfRows(*window, 30);
	window->render();
	window->render();

	column.children()[10]->setHeight(px(20)); // listed in the column
	column.children()[11]->children().empty() ? column.children()[11]->add<Panel>().setSize(px(5), px(5))
	                                          : column.children()[11]->children()[0]->setWidth(px(6));
	static_cast<void>(column.takeChild(10)); // destroyed here: the column's list must not keep it
	column.removeChildren(25);               // listed ones among them too
	std::unique_ptr<Panel> moved = column.takeChild(10);
	moved->setHeight(px(14));
	window->root().addChild(std::move(moved)); // marked after it left: listed in its new parent only
	checkAgainstFullPass(*window);

	column.children()[12]->setHeight(px(9));
	column.reorderChildren(5, [&column] {
		std::vector<std::size_t> order;
		for(std::size_t i = column.children().size(); i-- > 5;) order.push_back(i);
		return order;
	}());
	checkAgainstFullPass(*window);
}

TEST_CASE("layout lists: placing a line child by child lands on the bits of the whole line (flex helper)") {
	// NOLINTNEXTLINE(bugprone-random-generator-seed): a fixed seed, so a failing round can be played again
	std::mt19937 random(20261130);
	std::uniform_real_distribution<float> any(0.0f, 300.0f);
	std::vector<affresco::detail::FlexItem> items;
	std::vector<affresco::detail::FlexPlacement> whole;
	for(int round = 0; round < 500; ++round) {
		CAPTURE(round);
		const affresco::detail::FlexOptions options{
		    .main = any(random), .cross = any(random), .gap = any(random) / 37.0f, .lineGap = 0.0f};
		items.resize(1U + random() % 40U);
		for(affresco::detail::FlexItem& item : items) {
			item = {};
			item.base = any(random) / 3.0f + 0.1f * static_cast<float>(random() % 10U);
			item.minMain = random() % 4U == 0 ? any(random) / 4.0f : 0.0f;
			item.cross = any(random) / 3.0f;
			item.sized = random() % 2U == 0;
			// NOLINTNEXTLINE(readability-redundant-casting): the draw is an unsigned long on Linux
			const auto align = static_cast<unsigned>(random() % 5U);
			if(align < 4U) item.align = static_cast<affresco::CrossAlign>(align);
		}
		REQUIRE(affresco::detail::placesEachAlone(options, items));
		affresco::detail::layoutFlex(options, items, whole);
		float offset = 0.0f;
		for(std::size_t i = 0; i < items.size(); ++i) {
			affresco::detail::FlexPlacement one;
			offset = affresco::detail::placeNext(options, items[i], offset, one);
			CHECK(std::bit_cast<std::uint32_t>(one.main) == std::bit_cast<std::uint32_t>(whole[i].main));
			CHECK(one.mainSize == whole[i].mainSize);
			CHECK(one.crossOffset == whole[i].crossOffset);
			CHECK(one.crossSize == whole[i].crossSize);
			CHECK(one.fromEnd == whole[i].fromEnd);
		}
	}

	affresco::detail::FlexOptions options;
	items.assign(3, {});
	CHECK(affresco::detail::placesEachAlone(options, items));
	items[1].grow = 1.0f;
	CHECK_FALSE(affresco::detail::placesEachAlone(options, items));
	items[1] = {};
	items[2].shrink = 0.5f;
	CHECK_FALSE(affresco::detail::placesEachAlone(options, items));
	items[2] = {};
	options.wrap = true;
	CHECK_FALSE(affresco::detail::placesEachAlone(options, items));
	options.wrap = false;
	options.justify = affresco::Justify::SpaceBetween;
	CHECK_FALSE(affresco::detail::placesEachAlone(options, items));
}

namespace {

/// @brief The property test's containers: two marked columns, a marked box of anchored children, a scrolling one, with
/// nested stacks.
/// @param window The window.
/// @return The containers; the second is the scrolling column.
std::vector<Panel*> propertyContainers(affresco::Window& window) {
	affresco::Stack& left = columnOfRows(window, 24);
	affresco::Stack& right = columnOfRows(window, 18);
	right.setAnchor(affresco::Edge::Left, px(250));
	right.setScrollable(false, true);
	Panel& box = window.root().add<Panel>();
	box.setSize(px(200), px(300));
	box.setAnchor(affresco::Edge::Top, px(320));
	for(int i = 0; i < 20; ++i) {
		Panel& child = box.add<Panel>();
		child.setSize(px(20), affresco::pct(5));
		child.setAnchor(affresco::Edge::Top, px(static_cast<float>(14 * i)));
	}
	std::vector<Panel*> containers = {&left, &right, &box};
	for(Panel* column : {static_cast<Panel*>(&left), static_cast<Panel*>(&right)})
		for(std::size_t i = 0; i < 4U; ++i) {
			auto& inner = column->children()[i * 3U]->add<affresco::Stack>();
			inner.setDirection(affresco::Direction::Row);
			inner.setSize(px(60), px(8));
			for(int j = 0; j < 3; ++j) inner.add<Panel>().setSize(px(10), px(6));
			containers.push_back(&inner);
		}
	return containers;
}

/// @brief A random child-list edit of the property test, one that keeps the panels the containers list.
/// @param parent The container.
/// @param kind Which edit: 0 to 5, or another for three appends.
/// @param random The edits' generator.
/// @param size A new row's height.
void listEdit(Panel& parent, unsigned kind, std::mt19937& random, float size) {
	const std::size_t count = parent.children().size();
	const std::size_t at = count == 0 ? 0 : random() % count;
	switch(kind) {
	case 0:
		parent.addChild(row(size));
		break;
	case 1:
		parent.insertChild(at, row(size));
		break;
	case 2:
		if(count > 1 && !holdsPanels(parent, at, at + 1U)) static_cast<void>(parent.takeChild(at));
		break;
	case 3:
		if(const std::size_t from = count - 1U - random() % 2U; count > 2 && !holdsPanels(parent, from, count))
			parent.removeChildren(from);
		break;
	case 4:
		parent.moveChild(at, random() % count);
		break;
	case 5:
		if(!holdsPanels(parent, at, at + 1U)) parent.replaceChild(at, row(size));
		break;
	default:
		for(int i = 0; i < 3; ++i) parent.addChild(row(size));
	}
}

/// @brief A random change of the property test: a child's size, visibility or growth, a stack's justification, the
/// window's size or the scrolling column's offset.
/// @param window The window.
/// @param containers The containers (propertyContainers()).
/// @param parent The container, with children.
/// @param kind Which change: 6 to 10.
/// @param random The edits' generator.
/// @param round The round, which makes every 25th window change a resize.
void propertyChange(affresco::Window& window, const std::vector<Panel*>& containers, Panel& parent, unsigned kind,
                    std::mt19937& random, int round) {
	Panel& child = *parent.children()[random() % parent.children().size()];
	const float size = static_cast<float>(4U + random() % 30U);
	switch(kind) {
	case 6:
		child.setHeight(px(size));
		break;
	case 7:
		child.setVisible(!child.isVisible());
		break;
	case 8:
		child.setGrow(static_cast<float>(random() % 2U));
		break;
	case 9:
		if(auto* stack = dynamic_cast<affresco::Stack*>(&parent))
			stack->setJustify(random() % 3U == 0 ? affresco::Justify::End : affresco::Justify::Start);
		break;
	default:
		if(round % 25 == 0)
			window.setSize(450 + static_cast<int>(random() % 100), 600 + static_cast<int>(random() % 200));
		else containers[1]->scrollBy({0.0f, static_cast<float>(random() % 40) - 20.0f});
	}
}

/// @brief One random edit of the property test: a child-list edit, or a change of a child, a stack or the window.
/// @param window The window.
/// @param containers The containers to edit (propertyContainers()).
/// @param random The edits' generator.
/// @param round The round, which makes every 25th window change a resize.
void propertyEdit(affresco::Window& window, const std::vector<Panel*>& containers, std::mt19937& random, int round) {
	Panel& parent = *containers[random() % containers.size()];
	// NOLINTNEXTLINE(readability-redundant-casting): the draw is an unsigned long on Linux
	const unsigned kind = parent.children().empty() ? 0U : static_cast<unsigned>(random() % 12U);
	if(kind >= 6U && kind <= 10U) propertyChange(window, containers, parent, kind, random, round);
	else listEdit(parent, kind, random, static_cast<float>(4U + random() % 30U));
}

} // namespace

TEST_CASE("layout lists: child-list edits and changes give the frames of a full pass (property test, verify mode)") {
	const Verifying verifying;
	const std::uint64_t mismatches = affresco::detail::layoutMismatches();
	const ManualClock clock;
	const auto window = createHeadlessWindow(500, 700, clock);
	const std::vector<Panel*> containers = propertyContainers(*window);
	window->render();

	// NOLINTNEXTLINE(bugprone-random-generator-seed): a fixed seed, so a failing round can be played again
	std::mt19937 random(20261131);
	for(int round = 0; round < 400; ++round) {
		CAPTURE(round);
		propertyEdit(*window, containers, random, round);
		checkAgainstFullPass(*window);
	}
	CHECK(affresco::detail::layoutMismatches() == mismatches);
}
