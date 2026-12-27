/// @file
/// Unit tests for the scroll bars: the thumb's geometry, dragging it, paging beside it, and what keeps the pointer
/// instead (a tool, a question), for the panels, the lists and the editor.

#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/Font.hpp>
#include <affresco/render/ListView.hpp>
#include <affresco/render/ScrollBar.hpp>
#include <affresco/render/TextEditor.hpp>
#include <affresco/render/TimelineView.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using affresco::Action;
using affresco::MouseButton;
using affresco::Panel;
using affresco::px;
using affresco::ScrollBar;
using affresco::Vec2;
using affresco::Window;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

constexpr auto vertical = ScrollBar::Axis::Vertical;     ///< Up and down.
constexpr auto horizontal = ScrollBar::Axis::Horizontal; ///< Left and right.

/// A headless window of 400 by 300, with a pointer.
struct BarWindow {
	/// Presses or lets go of a button where the pointer is.
	/// @param action Which.
	/// @param button The button.
	void button(Action action, MouseButton button = MouseButton::Left) const {
		window->routeMouseButton({button, action, {}, window->pointer()});
	}
	/// Moves there and presses.
	/// @param position Where.
	void press(Vec2 position) const {
		window->routeMouseMove(position);
		button(Action::Press);
	}

	ManualClock clock;                                                      ///< The window's clock.
	std::unique_ptr<Window> window = createHeadlessWindow(400, 300, clock); ///< The window.
};

/// Adds a panel of 200 by 100 at the window's corner, which scrolls a child of the size given.
/// @param parent Where.
/// @param size The child's size.
/// @return The panel.
Panel& addScrolled(Panel& parent, Vec2 size) {
	Panel& panel = parent.add<Panel>();
	panel.setSize(px(200.0f), px(100.0f));
	panel.setScrollable(true, true);
	panel.add<Panel>().setSize(px(size.x), px(size.y));
	return panel;
}

/// A panel's bar, which it must have.
/// @param panel The panel.
/// @param axis The bar's axis.
/// @return The bar.
ScrollBar barOf(const Panel& panel, ScrollBar::Axis axis = vertical) {
	const std::optional<ScrollBar> bar = panel.scrollBar(axis);
	REQUIRE(bar);
	return bar.value_or(ScrollBar{});
}

} // namespace

TEST_CASE("scroll bar: the thumb shows what part is seen, and an active one is never too short to take") {
	const ScrollBar bar{.area = {0.0f, 10.0f, 200.0f, 110.0f}, .content = 400.0f, .offset = 150.0f};
	CHECK(bar.view() == 100.0f);
	CHECK(bar.reach() == 300.0f);
	CHECK(bar.thumb(false).length == 25.0f);
	CHECK(bar.thumb(false).start == doctest::Approx(47.5f));
	CHECK(bar.offsetAt(bar.thumb(true).start) == doctest::Approx(150.0f));
	CHECK(bar.offsetAt(-50.0f) == 0.0f);
	CHECK(bar.offsetAt(500.0f) == 300.0f);
	CHECK(bar.zone().width() == 10.0f); // no wider than what it draws, so a control beside it stays the app's

	ScrollBar endless = bar;
	endless.content = 1.0e6f;
	CHECK(endless.thumb(false).length == 16.0f);
	CHECK(endless.thumb(true).length == 24.0f);

	ScrollBar fits = bar;
	fits.content = 100.0f;
	CHECK_FALSE(fits.scrolls());

	// A strip keeps most of itself for its content
	const ScrollBar strip{.area = {0.0f, 0.0f, 300.0f, 32.0f}, .content = 900.0f, .axis = horizontal};
	CHECK(strip.zone().height() == 6.0f);
}

TEST_CASE("scroll bar: the content follows the thumb, off the bar and the window, until it is let go") {
	const BarWindow test;
	const Panel& panel = addScrolled(test.window->root(), {200.0f, 400.0f});
	int clicks = 0;
	panel.children().front()->onMouseButton.connect([&](const affresco::MouseButtonEvent&) { ++clicks; });
	test.window->render();

	test.press({195.0f, 10.0f});
	CHECK(test.window->isScrollBarActive(panel, vertical));
	CHECK(test.window->focusedPanel() == nullptr);
	test.window->routeMouseMove({195.0f, 40.0f}); // 30 of the 75 the thumb can move
	CHECK(panel.scrollOffset().y == doctest::Approx(120.0f));
	test.window->routeMouseMove({20.0f, 25.0f}); // off the bar
	CHECK(panel.scrollOffset().y == doctest::Approx(60.0f));
	test.window->routeCursorEnter(false);
	test.window->routeMouseMove({-300.0f, 900.0f}); // off the window
	CHECK(panel.scrollOffset().y == 300.0f);
	test.button(Action::Release);
	test.window->routeMouseMove({20.0f, 25.0f});
	CHECK(panel.scrollOffset().y == 300.0f);
	CHECK_FALSE(test.window->isScrollBarActive(panel, vertical));
	CHECK(clicks == 0);

	test.press({20.0f, 25.0f}); // beside the bar, the content hears it as ever
	test.button(Action::Release);
	CHECK(clicks == 2);
}

TEST_CASE("scroll bar: a press beside the thumb pages towards the pointer while it is held") {
	BarWindow test;
	const Panel& panel = addScrolled(test.window->root(), {200.0f, 1000.0f});
	test.window->render();
	test.press({195.0f, 60.0f});
	CHECK(panel.scrollOffset().y == 100.0f);
	for(int page = 0; page < 40; ++page) {
		test.clock.advance(400.0);
		test.window->render();
	}
	// It stops once the thumb is under the pointer
	const ScrollBar bar = barOf(panel);
	const ScrollBar::Thumb thumb = bar.thumb(true);
	CHECK(thumb.start <= 60.0f);
	CHECK(thumb.start + thumb.length > 60.0f);
	const float reached = panel.scrollOffset().y;
	test.button(Action::Release);
	test.window->routeMouseMove({195.0f, 99.0f});
	test.clock.advance(1000.0);
	test.window->render();
	CHECK(panel.scrollOffset().y == reached);

	test.press({195.0f, 1.0f});
	CHECK(panel.scrollOffset().y == reached - 100.0f);
	test.button(Action::Release);
}

TEST_CASE("scroll bar: both axes, the innermost bar, a turned panel, and nothing to scroll") {
	const BarWindow test;
	Panel& outer = addScrolled(test.window->root(), {500.0f, 400.0f});
	const Panel& inner = addScrolled(*outer.children().front(), {200.0f, 300.0f});
	Panel& fits = addScrolled(test.window->root(), {50.0f, 50.0f});
	fits.setPosition(px(0.0f), px(150.0f));
	int clicks = 0;
	fits.onMouseButton.connect([&](const affresco::MouseButtonEvent&) { ++clicks; });
	test.window->render();

	test.window->routeMouseMove({195.0f, 40.0f}); // both panels' right edge
	CHECK(test.window->isScrollBarActive(inner, vertical));
	test.window->routeMouseMove({20.0f, 97.0f});
	CHECK(test.window->isScrollBarActive(outer, horizontal));
	test.press({20.0f, 97.0f});
	test.window->routeMouseMove({50.0f, 97.0f});
	CHECK(outer.scrollOffset().x > 0.0f);
	CHECK(outer.scrollOffset().y == 0.0f);
	test.button(Action::Release);

	test.press({195.0f, 200.0f}); // where a bar would be, if it scrolled
	test.button(Action::Release);
	CHECK(clicks == 2);

	outer.scrollToStart();
	outer.setTransform(affresco::Affine2::scaling({2.0f, 2.0f}), {0.0f, 0.0f}); // zoomed: twice as far for as much
	test.window->render();
	test.press({390.0f, 20.0f});
	REQUIRE(test.window->isScrollBarActive(inner, vertical));
	test.window->routeMouseMove({390.0f, 60.0f});
	CHECK(inner.scrollOffset().y == doctest::Approx(20.0f / (100.0f - 100.0f / 3.0f) * 200.0f));
	test.button(Action::Release);
}

TEST_CASE("scroll bar: content that changes, and a panel that goes, while its thumb is held") {
	const BarWindow test;
	const Panel& panel = addScrolled(test.window->root(), {200.0f, 400.0f});
	test.window->render();
	test.press({195.0f, 5.0f});
	panel.children().front()->setSize(px(200.0f), px(1000.0f)); // it grew: the thumb is where the pointer puts it
	test.window->routeMouseMove({195.0f, 500.0f});
	CHECK(panel.scrollOffset().y == 900.0f);
	panel.children().front()->setSize(px(200.0f), px(50.0f)); // it fits now: nothing to follow
	test.window->routeMouseMove({195.0f, 20.0f});
	CHECK(panel.scrollOffset().y == 0.0f);

	int clicks = 0;
	test.window->root().onMouseButton.connect([&](const affresco::MouseButtonEvent&) { ++clicks; });
	test.window->root().removeChildren();
	test.window->routeMouseMove({195.0f, 40.0f});
	test.button(Action::Release);
	CHECK(clicks == 0); // the release of a press on a bar is no one else's
	test.press({195.0f, 40.0f});
	CHECK(clicks == 1);
}

TEST_CASE("scroll bar: other buttons on it do nothing, and a tool or a question keeps the pointer") {
	const BarWindow test;
	const Panel& panel = addScrolled(test.window->root(), {200.0f, 400.0f});
	int clicks = 0, heard = 0;
	panel.children().front()->onMouseButton.connect([&](const affresco::MouseButtonEvent&) { ++clicks; });
	test.window->onMouseButton.connect([&](const affresco::MouseButtonEvent&) { ++heard; });
	test.window->render();
	test.window->routeMouseMove({195.0f, 60.0f});
	test.button(Action::Press, MouseButton::Right);
	test.button(Action::Release, MouseButton::Right);
	CHECK(clicks == 0);
	CHECK(heard == 2); // the window's own listeners do: a menu open elsewhere closes
	CHECK(panel.scrollOffset().y == 0.0f);

	test.window->routeMouseMove({20.0f, 20.0f});
	test.window->setTool(affresco::Tool::Sculpt);
	test.press({195.0f, 60.0f});
	test.button(Action::Release);
	CHECK(panel.scrollOffset().y == 0.0f);
	test.window->setTool(affresco::Tool::Use);

	test.press({195.0f, 5.0f});
	test.window->confirm({.title = "Sure?", .message = "", .text = ""}, [](bool) {});
	test.window->routeMouseMove({195.0f, 90.0f}); // the bar stays where it is under the question
	CHECK(panel.scrollOffset().y == 0.0f);
	test.button(Action::Release);
	CHECK(test.window->confirmation() != nullptr);
}

TEST_CASE("scroll bar: a list of 100,000 rows scrolls by its thumb, and no row is chosen") {
	const BarWindow test;
	std::vector<affresco::ListItem> items(100'000);
	for(std::size_t row = 0; row < items.size(); ++row) {
		items[row].id = std::to_string(row);
		items[row].cells = {items[row].id};
	}
	auto& list = test.window->root().add<affresco::ListView>();
	list.setSize(px(200.0f), px(300.0f));
	list.setModel(std::make_shared<affresco::ItemList>(std::move(items)));
	test.window->render();
	const ScrollBar before = barOf(list);
	REQUIRE(before.scrolls());

	test.press({194.0f, 10.0f});
	test.window->routeMouseMove({194.0f, 148.0f}); // half of the 276 the thumb can move
	CHECK(barOf(list).offset == doctest::Approx(before.reach() / 2.0f));
	test.window->routeMouseMove({194.0f, 1000.0f});
	CHECK(barOf(list).offset == before.reach());
	test.button(Action::Release);
	CHECK(list.selection().empty());
}

TEST_CASE("scroll bar: an editor's, with a minimap and marks, never moves the caret") {
	const BarWindow test;
	auto& editor = test.window->root().add<affresco::TextEditor>();
	editor.setFont(affresco::Font::load(std::filesystem::path(AFFRESCOUI_FONTS_DIR) / "Roboto-Regular.ttf", 14.0f));
	std::string text;
	for(int line = 0; line < 500; ++line) text += "line\n";
	editor.setText(text);
	editor.setSize(px(400.0f), px(300.0f));
	editor.setMinimap(true);
	editor.setScrollMarks(true);
	test.window->render();
	const float reach = barOf(editor).reach();

	test.press({397.0f, 5.0f});
	test.window->routeMouseMove({397.0f, 143.0f}); // half of the 276 the thumb can move
	CHECK(barOf(editor).offset == doctest::Approx(reach / 2.0f));
	test.button(Action::Release);
	CHECK(editor.caret() == affresco::TextPosition{0, 0});
	CHECK_FALSE(editor.hasFocus());
}

TEST_CASE("scroll bar: a timeline's rows have one near the pointer, and it scrolls by whole rows") {
	const BarWindow test;
	auto& timeline = test.window->root().add<affresco::TimelineView>();
	timeline.setSize(px(400.0f), px(200.0f));
	affresco::TimelineModel model;
	model.tracks.resize(60);
	for(std::size_t row = 0; row < model.tracks.size(); ++row) model.tracks[row].id = std::to_string(row);
	timeline.setModel(std::move(model));
	test.window->render();
	const ScrollBar bar = barOf(timeline);
	REQUIRE(bar.scrolls());
	CHECK_FALSE(bar.atRest); // it never showed one

	test.press({395.0f, bar.area.top + 2.0f});
	test.window->routeMouseMove({395.0f, 1000.0f});
	test.window->render();
	CHECK(timeline.firstRow() > 0);
	CHECK(barOf(timeline).offset == doctest::Approx(bar.reach()));
	CHECK_FALSE(timeline.scrollBar(horizontal));
	test.button(Action::Release);
}

TEST_CASE("scroll bar: a finger sees one while it scrolls and a moment after, and never takes it") {
	BarWindow test;
	const Panel& other = addScrolled(test.window->root(), {200.0f, 400.0f}); // under the panel
	const Panel& panel = addScrolled(test.window->root(), {200.0f, 400.0f});
	int clicks = 0;
	panel.children().front()->onMouseButton.connect([&](const affresco::MouseButtonEvent&) { ++clicks; });
	test.window->render();
	CHECK(test.window->showsScrollBars(panel)); // for a mouse, always

	const auto finger = [&test](affresco::TouchPhase phase, float x, float y) {
		test.window->routeTouch({1, phase, {x, y}, test.clock.seconds()});
	};
	finger(affresco::TouchPhase::Began, 197.0f, 90.0f); // a tap where a mouse would take the bar
	finger(affresco::TouchPhase::Ended, 197.0f, 90.0f);
	CHECK(panel.scrollOffset().y == 0.0f);
	CHECK(clicks == 2); // its press and its release, on the content
	CHECK_FALSE(test.window->showsScrollBars(panel));

	finger(affresco::TouchPhase::Began, 100.0f, 90.0f);
	for(int step = 1; step <= 6; ++step) {
		test.clock.advance(100.0); // slowly, so it doesn't glide on
		finger(affresco::TouchPhase::Moved, 100.0f, 90.0f - 10.0f * static_cast<float>(step));
	}
	CHECK(panel.scrollOffset().y > 0.0f);
	CHECK(test.window->showsScrollBars(panel));
	CHECK_FALSE(test.window->showsScrollBars(other));
	test.clock.advance(200.0);
	finger(affresco::TouchPhase::Ended, 100.0f, 30.0f);
	test.window->render();
	CHECK(test.window->showsScrollBars(panel));
	for(int step = 0; step < 8; ++step) {
		test.clock.advance(100.0);
		test.window->render();
	}
	CHECK_FALSE(test.window->showsScrollBars(panel));

	test.window->routeMouseMove({20.0f, 25.0f});
	CHECK(test.window->showsScrollBars(panel));
	CHECK(test.window->showsScrollBars(other));
}
