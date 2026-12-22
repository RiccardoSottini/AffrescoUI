/// @file
/// Window::sketch(), from the keyboard: Tab and Shift+Tab walk the containers, the arrows along a container's
/// direction move the insertion line between its shown children, Enter marks the place and Enter again ends; each
/// place is previewed once, its caption is a polite live region, Backspace takes the place back, and a container
/// destroyed is forgotten.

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
using affresco::LiveRegion;
using affresco::Mark;
using affresco::MarkShape;
using affresco::Mods;
using affresco::Panel;
using affresco::PlacePreview;
using affresco::px;
using affresco::Sketch;
using affresco::SketchOptions;
using affresco::Window;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using affresco::detail::SketchLayer;

namespace {

constexpr int shiftKey = 0x0001; ///< Mods::shift()'s bit.

/// A place as the callback saw it: the container is valid only while it runs.
struct Placed {
	std::string container{}; ///< The container's id.
	std::size_t index = 0;   ///< Where in it.
};

/// A 400 by 300 headless window holding two containers: "form", a column of three fields (at 20,20, 160 by 240),
/// and "bar", a row of two buttons (at 200,20, 180 by 60). A drawing is under way whose containers are the panels
/// with an id, and whose previews say where they are.
struct Fixture {
	ManualClock clock;                                                      ///< The window's clock.
	std::unique_ptr<Window> window = createHeadlessWindow(400, 300, clock); ///< The window.
	Panel* form = &box("form", 20.0f, 20.0f, 160.0f, 240.0f);               ///< The column.
	Panel* bar = &box("bar", 200.0f, 20.0f, 180.0f, 60.0f);                 ///< The row.
	int asked = 0;                                                          ///< Previews asked.
	int called = 0;                                                         ///< How often the callback ran.
	std::optional<Sketch> drawn{};                                          ///< What it got last.
	std::vector<Placed> places{};                                           ///< Its places, read while it ran.
	std::uint64_t id = 0;                                                   ///< The drawing's id.

	/// Builds the window, lays it out and starts a drawing.
	Fixture() {
		for(int field = 0; field < 3; ++field)
			part(*form, 10.0f, 10.0f + 70.0f * static_cast<float>(field), 140.0f, 60.0f);
		for(int button = 0; button < 2; ++button)
			part(*bar, 10.0f + 85.0f * static_cast<float>(button), 10.0f, 75.0f, 40.0f);
		window->render();
		SketchOptions options;
		options.container = [](Panel* panel) {
			for(; panel; panel = panel->parent())
				if(!panel->id().empty()) return panel;
			return static_cast<Panel*>(nullptr);
		};
		options.preview = [this](const Mark& mark) {
			++asked;
			PlacePreview look;
			look.line = mark.bounds;
			look.caption = mark.container->id() + " at " + std::to_string(mark.index);
			return std::optional<PlacePreview>(look);
		};
		id = window->sketch(std::move(options), [this](std::optional<Sketch> got) {
			++called;
			places.clear();
			if(got)
				for(const Mark& mark : got->marks)
					if(mark.shape == MarkShape::Place && mark.container)
						places.push_back({mark.container->id(), mark.index});
			drawn = std::move(got);
		});
	}

	/// Adds a container to the root.
	/// @param name Its id.
	/// @param x Its left.
	/// @param y Its top.
	/// @param across Its width.
	/// @param down Its height.
	/// @return It.
	Panel& box(const std::string& name, float x, float y, float across, float down) const {
		Panel& made = window->root().add<Panel>();
		made.setId(name);
		made.setPosition(px(x), px(y));
		made.setSize(px(across), px(down));
		return made;
	}

	/// Adds a child, with no id, to a container.
	/// @param parent The container.
	/// @param x Its left in it.
	/// @param y Its top in it.
	/// @param across Its width.
	/// @param down Its height.
	static void part(Panel& parent, float x, float y, float across, float down) {
		Panel& made = parent.add<Panel>();
		made.setPosition(px(x), px(y));
		made.setSize(px(across), px(down));
	}

	/// Presses and lets go of a key.
	/// @param key The key.
	/// @param mods The modifiers.
	void type(Key key, int mods = 0) const {
		window->routeKey({key, 0, Action::Press, Mods{mods}});
		window->routeKey({key, 0, Action::Release, Mods{mods}});
	}

	/// The layer, laid out.
	/// @return It.
	[[nodiscard]] const SketchLayer& layer() const {
		window->render();
		const auto* layer = dynamic_cast<const SketchLayer*>(window->sketchLayer());
		REQUIRE(layer != nullptr);
		return *layer;
	}

	/// The first caption shown.
	/// @return Its text, or empty.
	[[nodiscard]] std::string caption() const {
		const SketchLayer& shown = layer();
		if(shown.captions().empty() || !shown.captions().front()->isVisible()) return {};
		return shown.captions().front()->text();
	}
};

} // namespace

TEST_CASE("sketch keys: Tab walks the containers, the arrows move the line along one, each place asked once") {
	const Fixture f;
	REQUIRE(f.id != 0);
	CHECK(f.layer().previewsShown() == 0U);
	f.type(Key::Tab);
	CHECK(f.caption() == "form at 0");
	CHECK(f.asked == 1);
	CHECK(f.layer().previewsShown() == 1U);
	f.type(Key::Down);
	CHECK(f.caption() == "form at 1");
	f.type(Key::Right); // across the column: nothing
	f.type(Key::Left);
	CHECK(f.caption() == "form at 1");
	for(int step = 0; step < 5; ++step) f.type(Key::Down);
	CHECK(f.caption() == "form at 3"); // after the last field, and no further
	CHECK(f.asked == 4);               // once for each place the line stood at
	f.type(Key::Up);
	CHECK(f.caption() == "form at 2");

	f.type(Key::Tab);
	CHECK(f.caption() == "bar at 0");
	f.type(Key::Right);
	CHECK(f.caption() == "bar at 1");
	f.type(Key::Down); // across the row: nothing
	CHECK(f.caption() == "bar at 1");
	f.type(Key::Tab); // wraps
	CHECK(f.caption() == "form at 0");
	f.type(Key::Tab, shiftKey);
	CHECK(f.caption() == "bar at 0");
	f.type(Key::Tab, shiftKey);
	CHECK(f.caption() == "form at 0");
	CHECK(f.called == 0);
}

TEST_CASE("sketch keys: Enter marks the place and Enter again ends; the caption is a polite live region") {
	Fixture f;
	f.type(Key::Tab);
	f.type(Key::Down);
	f.type(Key::Down);
	CHECK(f.layer().captions().front()->accessibleState().live == LiveRegion::Polite);
	const int asked = f.asked;
	f.type(Key::Enter);
	CHECK(f.called == 0);
	CHECK(f.asked == asked); // marking the place it shows asks again for nothing
	CHECK(f.layer().previewsShown() == 1U);
	f.type(Key::Tab); // a second place, in the row
	f.type(Key::Right);
	f.type(Key::Right);
	f.type(Key::Enter);
	CHECK(f.layer().previewsShown() == 2U);
	f.type(Key::Enter);
	CHECK(f.called == 1);
	REQUIRE(f.drawn.has_value());
	const Sketch& drawn = *f.drawn; // NOLINT(bugprone-unchecked-optional-access): REQUIRE above
	CHECK(drawn.strokes.empty());
	REQUIRE(drawn.marks.size() == 2U);
	CHECK(drawn.marks[0].strokes.empty());
	REQUIRE(f.places.size() == 2U);
	CHECK(f.places[0].container == "form");
	CHECK(f.places[0].index == 2U);
	CHECK(f.places[1].container == "bar");
	CHECK(f.places[1].index == 2U);
}

TEST_CASE("sketch keys: Backspace takes a place back; a container destroyed is forgotten") {
	Fixture f;
	f.type(Key::Tab);
	f.type(Key::Enter);
	f.type(Key::Backspace);                 // the place goes; Enter marks it again, and Enter again ends
	CHECK(f.layer().previewsShown() == 1U); // the line still shows where it stands
	f.type(Key::Tab);
	f.type(Key::Enter);
	f.window->root().removeChildren(1); // the bar goes, with its place
	f.form = nullptr;
	f.bar = nullptr;
	f.window->render();
	f.type(Key::Enter);
	CHECK(f.called == 1);
	REQUIRE(f.drawn.has_value());
	const Sketch& drawn = *f.drawn; // NOLINT(bugprone-unchecked-optional-access): REQUIRE above
	REQUIRE(drawn.marks.size() == 1U);
	CHECK(drawn.marks.front().container == nullptr);
	CHECK(f.places.empty()); // the form's place was taken back; the bar's container is gone
}
