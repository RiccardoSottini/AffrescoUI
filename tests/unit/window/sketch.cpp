/// @file
/// Window::sketch(), with the pointer: strokes come from the person's own press, points too near the last are
/// dropped, and strokes and points are capped with the hint saying so; no panel and no window signal hears input
/// while drawing; Enter, Done, Escape, a right click, Backspace, confirm(), another tool and the window closing end
/// or change it as they should; one mode runs at a time; and a drawing that waits for input asks for no frame and no
/// timer. Morph::growFrom() grows what enters from an area, then clears. Pixels are in sketch_ink.cpp, the keyboard
/// path in sketch_keys.cpp.

#include "Headless.hpp"
#include "window/Sketching.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/Sketch.hpp>

#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using affresco::Action;
using affresco::Key;
using affresco::KeyEvent;
using affresco::maxSketchStrokes;
using affresco::maxStrokePoints;
using affresco::Mods;
using affresco::MouseButton;
using affresco::MouseButtonEvent;
using affresco::Panel;
using affresco::px;
using affresco::Rect;
using affresco::Sketch;
using affresco::SketchOptions;
using affresco::Tool;
using affresco::Vec2;
using affresco::Window;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using affresco::detail::SketchLayer;

namespace {

/// A 400 by 300 headless window holding a button (from 20,20, 120 by 40) that counts what it hears, with a drawing
/// under way whose callback keeps what it got.
struct Fixture {
	ManualClock clock;                                                      ///< The window's clock.
	std::unique_ptr<Window> window = createHeadlessWindow(400, 300, clock); ///< The window.
	Panel* button = &window->root().add<Panel>();                           ///< The button.
	int heard = 0;                                                          ///< Input the button heard.
	int windowSignals = 0;         ///< The window's onKey, onChar, onMouseMove, onMouseButton and onScroll.
	int called = 0;                ///< How often the callback ran.
	std::optional<Sketch> drawn{}; ///< What it got last.
	std::uint64_t id = 0;          ///< The drawing's id.

	/// Builds the window, lays it out and starts a drawing.
	Fixture() {
		button->setPosition(px(20.0f), px(20.0f));
		button->setSize(px(120.0f), px(40.0f));
		button->onMouseButton.connect([this](const MouseButtonEvent&) { ++heard; });
		button->onKey.connect([this](const KeyEvent&) { ++heard; });
		button->onMouseMove.connect([this](const affresco::MouseMoveEvent&) { ++heard; });
		window->onKey.connect([this](const KeyEvent&) { ++windowSignals; });
		window->onChar.connect([this](const affresco::CharEvent&) { ++windowSignals; });
		window->onMouseMove.connect([this](const affresco::MouseMoveEvent&) { ++windowSignals; });
		window->onMouseButton.connect([this](const MouseButtonEvent&) { ++windowSignals; });
		window->onScroll.connect([this](const affresco::ScrollEvent&) { ++windowSignals; });
		window->render();
		id = start();
	}

	/// Starts a drawing.
	/// @param options Its options.
	/// @return Its id, or 0.
	std::uint64_t start(SketchOptions options = {}) {
		return window->sketch(std::move(options), [this](std::optional<Sketch> got) {
			++called;
			drawn = std::move(got);
		});
	}

	/// Presses and lets go of a key.
	/// @param key The key.
	void type(Key key) const {
		window->routeKey({key, 0, Action::Press, Mods{}});
		window->routeKey({key, 0, Action::Release, Mods{}});
	}

	/// Clicks a mouse button at a point.
	/// @param at Where.
	/// @param which Which button.
	void click(Vec2 at, MouseButton which = MouseButton::Left) const {
		window->routeMouseButton({which, Action::Press, Mods{}, at});
		window->routeMouseButton({which, Action::Release, Mods{}, at});
	}

	/// Draws a straight stroke with the left button, in steps.
	/// @param from Where it is pressed.
	/// @param to Where it is let go.
	/// @param steps How many moves it takes.
	void stroke(Vec2 from, Vec2 to, int steps = 8) const {
		window->routeMouseMove(from);
		window->routeMouseButton({MouseButton::Left, Action::Press, Mods{}, from});
		for(int step = 1; step <= steps; ++step) {
			const float t = static_cast<float>(step) / static_cast<float>(steps);
			window->routeMouseMove({from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t});
		}
		window->routeMouseButton({MouseButton::Left, Action::Release, Mods{}, to});
	}

	/// Lets deferred tasks run, and a frame.
	void settle() {
		clock.advance(20.0);
		window->runDeferredTasks();
		window->render();
	}

	/// The layer, laid out.
	/// @return It.
	[[nodiscard]] const SketchLayer& layer() const {
		window->render();
		const auto* layer = dynamic_cast<const SketchLayer*>(window->sketchLayer());
		REQUIRE(layer != nullptr);
		return *layer;
	}
};

} // namespace

TEST_CASE("sketch: a stroke is the person's points, the ones too near the last dropped, and Enter gives it") {
	Fixture f;
	REQUIRE(f.id != 0);
	CHECK(f.window->sketching());
	f.window->routeMouseButton({MouseButton::Left, Action::Press, Mods{}, {50.0f, 100.0f}});
	f.window->routeMouseMove({51.0f, 100.0f}); // 1 unit: too near
	f.window->routeMouseMove({52.0f, 100.0f}); // 2 from the first: kept
	f.window->routeMouseMove({80.0f, 120.0f});
	f.window->routeMouseButton({MouseButton::Left, Action::Release, Mods{}, {80.0f, 120.0f}});
	f.stroke({100.0f, 200.0f}, {300.0f, 200.0f});
	CHECK(f.called == 0);
	f.type(Key::Enter);
	CHECK(f.called == 1); // once the key is delivered
	CHECK_FALSE(f.window->sketching());
	CHECK(f.window->sketchLayer() == nullptr);
	REQUIRE(f.drawn.has_value());
	const Sketch& drawn = *f.drawn; // NOLINT(bugprone-unchecked-optional-access): REQUIRE above
	REQUIRE(drawn.strokes.size() == 2U);
	CHECK(drawn.strokes[0].points == std::vector<Vec2>{{50.0f, 100.0f}, {52.0f, 100.0f}, {80.0f, 120.0f}});
	CHECK(drawn.strokes[1].points.size() == 9U);
	CHECK(drawn.window == Vec2{400.0f, 300.0f});
	CHECK(drawn.marks.size() <= drawn.strokes.size()); // the recogniser reads at most a mark per stroke
	f.settle();
	CHECK(f.called == 1);
}

TEST_CASE("sketch: at most 32 strokes of 4,096 points each, and the hint says when no more fit") {
	Fixture f;
	CHECK(f.layer().done().isVisible());
	CHECK_FALSE(f.layer().hint().isVisible()); // no hint asked: Done alone
	for(std::size_t made = 0; made < maxSketchStrokes; ++made) f.click({200.0f, 150.0f});
	CHECK_FALSE(f.layer().hint().isVisible());
	f.click({210.0f, 150.0f}); // one too many: nothing drawn
	CHECK(f.layer().hint().text().contains("No more strokes fit"));
	f.type(Key::Backspace); // undoes one: room again
	CHECK_FALSE(f.layer().hint().isVisible());

	// A stroke over every other unit of the window, row by row: far more points than one holds
	f.window->routeMouseButton({MouseButton::Left, Action::Press, Mods{}, {2.0f, 2.0f}});
	for(int row = 0; row < 30; ++row)
		for(int column = 0; column < 190; ++column) {
			const float x = 2.0f + 2.0f * static_cast<float>(row % 2 == 0 ? column : 189 - column);
			f.window->routeMouseMove({x, 2.0f + 2.0f * static_cast<float>(row)});
		}
	CHECK(f.layer().hint().text().contains("A stroke holds no more points"));
	f.window->routeMouseButton({MouseButton::Left, Action::Release, Mods{}, {2.0f, 60.0f}});
	f.type(Key::Enter);
	REQUIRE(f.drawn.has_value());
	const Sketch& drawn = *f.drawn; // NOLINT(bugprone-unchecked-optional-access): REQUIRE above
	REQUIRE(drawn.strokes.size() == maxSketchStrokes);
	CHECK(drawn.strokes.back().points.size() == maxStrokePoints);
}

TEST_CASE("sketch: no panel and no signal of the window hears input while drawing") {
	Fixture f;
	const Vec2 over{80.0f, 40.0f}; // the button's middle
	f.window->routeMouseMove(over);
	f.stroke(over, {300.0f, 250.0f});
	f.click(over);
	f.type(Key::A);
	f.type(Key::Space);
	f.window->routeChar({U'x'});
	f.window->routeScroll({{0.0f, 1.0f}, over});
	f.window->routeDrop({{"/a"}, over});
	CHECK(f.heard == 0);
	CHECK(f.windowSignals == 0);
	CHECK(f.window->focusedPanel() == nullptr);
	CHECK(f.window->mouseGrabber() == nullptr);
	CHECK(f.window->sketching());

	f.window->endSketch(f.id); // ended by its caller: no callback, and the screen hears again
	f.settle();
	CHECK(f.called == 0);
	f.type(Key::A);
	f.click(over);
	CHECK(f.windowSignals > 0);
	CHECK(f.heard > 0);
}

TEST_CASE("sketch: Escape, a right click and Enter with nothing drawn cancel; a key pressed before is ignored") {
	Fixture f;
	f.stroke({100.0f, 100.0f}, {200.0f, 100.0f});
	f.type(Key::Escape);
	CHECK(f.called == 1);
	CHECK_FALSE(f.drawn.has_value());

	f.id = f.start();
	f.stroke({100.0f, 100.0f}, {200.0f, 100.0f});
	f.click({150.0f, 150.0f}, MouseButton::Right);
	CHECK(f.called == 2);
	CHECK_FALSE(f.drawn.has_value());

	f.id = f.start();
	f.type(Key::Enter);
	CHECK(f.called == 3);
	CHECK_FALSE(f.drawn.has_value());

	f.window->routeKey({Key::Enter, 0, Action::Press, Mods{}}); // pressed before the drawing starts
	f.id = f.start();
	f.window->routeKey({Key::Enter, 0, Action::Release, Mods{}});
	CHECK(f.window->sketching());
	CHECK(f.called == 3);
}

TEST_CASE("sketch: Backspace undoes the last stroke, and Done ends the drawing") {
	Fixture f;
	f.stroke({100.0f, 100.0f}, {200.0f, 100.0f});
	f.stroke({100.0f, 200.0f}, {200.0f, 200.0f});
	f.type(Key::Backspace);
	const Rect done = f.layer().doneArea();
	const Vec2 middle{(done.left + done.right) / 2.0f, (done.top + done.bottom) / 2.0f};
	f.window->routeMouseMove(middle);
	f.click(middle);
	CHECK(f.called == 1);
	REQUIRE(f.drawn.has_value());
	const Sketch& drawn = *f.drawn; // NOLINT(bugprone-unchecked-optional-access): REQUIRE above
	REQUIRE(drawn.strokes.size() == 1U);
	CHECK(drawn.strokes.front().points.front() == Vec2{100.0f, 100.0f});
}

TEST_CASE("sketch: confirm(), another tool and the window closing cancel it; one mode runs at a time") {
	Fixture f;
	CHECK(f.start() == 0);
	CHECK(f.window->pick({}, [](Panel*) {}) == 0);
	f.stroke({100.0f, 100.0f}, {200.0f, 100.0f});
	static_cast<void>(f.window->confirm({"Sure?", "", "", "OK", "Cancel"}, [](bool) {}));
	f.settle();
	CHECK(f.called == 1);
	CHECK_FALSE(f.drawn.has_value());
	CHECK(f.start() == 0); // the question is shown

	Fixture tool;
	tool.window->endSketch(tool.id);
	tool.window->setToolOffered(Tool::Draw, true);
	tool.window->onToolChanged.connect([&tool](Tool chosen) {
		if(chosen == Tool::Draw) tool.id = tool.start();
	});
	tool.window->setTool(Tool::Draw);
	CHECK(tool.window->sketching());
	CHECK(tool.window->tool() == Tool::Draw);
	tool.window->setTool(Tool::Use);
	tool.settle();
	CHECK(tool.called == 1);
	CHECK_FALSE(tool.window->sketching());
	tool.window->setTool(Tool::Draw); // and Enter returns the tool to Use with the drawing
	tool.stroke({100.0f, 100.0f}, {200.0f, 100.0f});
	tool.type(Key::Enter);
	CHECK(tool.called == 2);
	CHECK(tool.drawn.has_value());
	CHECK(tool.window->tool() == Tool::Use);

	Fixture closing;
	closing.window->setShouldClose(true);
	closing.settle();
	CHECK(closing.called == 1);
	CHECK_FALSE(closing.drawn.has_value());
}

TEST_CASE("sketch: a wait with no input asks for no frame and no timer, and a picture leaves the drawing on") {
	Fixture f;
	f.stroke({100.0f, 100.0f}, {200.0f, 100.0f});
	f.settle();
	const std::uint64_t frames = f.window->frameStatistics().frames;
	for(int turn = 0; turn < 10; ++turn) f.settle();
	CHECK(f.window->frameStatistics().frames == frames);
	CHECK_FALSE(f.window->secondsToNextTimer().has_value());
	f.window->setPickLayerVisible(false); // a picture hides the layer (sketch_ink.cpp), and the drawing goes on
	f.settle();
	f.window->setPickLayerVisible(true);
	f.stroke({100.0f, 200.0f}, {200.0f, 200.0f});
	f.type(Key::Enter);
	REQUIRE(f.drawn.has_value());
	CHECK(f.drawn->strokes.size() == 2U); // NOLINT(bugprone-unchecked-optional-access): REQUIRE above
}

TEST_CASE("sketch: Morph::growFrom grows what enters from an area, for one morph") {
	Fixture f;
	f.window->endSketch(f.id);
	f.window->root().setMorphKey(1);
	f.window->morph().setEnabled(true);
	f.window->render();
	f.window->morph().capture(affresco::MorphCause::Revision);
	const Rect area{300.0f, 200.0f, 340.0f, 240.0f};
	f.window->morph().growFrom(area);
	Panel& born = f.window->root().add<Panel>();
	born.setMorphKey(7);
	born.setPosition(px(20.0f), px(100.0f));
	born.setSize(px(80.0f), px(40.0f));
	f.window->render();
	REQUIRE(f.window->morph().running());
	CHECK(f.window->morph().statistics().enters == 0);
	CHECK(f.window->morph().statistics().movers == 1);
	REQUIRE(born.presentation().box);
	const Rect first = born.presentation().box.value_or(Rect{});
	CHECK(first.left + born.presentation().dx == doctest::Approx(area.left)); // drawn at the area, first
	CHECK(first.width() == doctest::Approx(area.width()));
	CHECK(born.presentation().alpha == doctest::Approx(1.0f)); // with no fade
	f.window->morph().settle();
	CHECK_FALSE(born.hasPresentation());

	f.window->morph().capture(affresco::MorphCause::Revision); // the next one grows from its own centre again
	Panel& next = f.window->root().add<Panel>();
	next.setMorphKey(8);
	next.setSize(px(20.0f), px(20.0f));
	f.window->render();
	CHECK(f.window->morph().statistics().enters == 1);
}
