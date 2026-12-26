/// @file
/// The seams of styling: a backdrop clamps into its range, NaN and infinities included; Tool::Style is declared but
/// not offered until the host offers it, and every tool still fits the mask of those hidden; a panel keeps its
/// backdrop and momentum and draws its backdrop in place of its fill; a part without momentum isn't carried; a Style
/// gesture is one revision.

#include "Headless.hpp"
#include "window/Toolboxing.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using affresco::Backdrop;
using affresco::Color;
using affresco::CornerRadii;
using affresco::Momentum;
using affresco::Rect;
using affresco::Tool;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
namespace limits = affresco::backdropLimits;

namespace {

constexpr float notANumber = std::numeric_limits<float>::quiet_NaN(); ///< Not a number.
constexpr float infinity = std::numeric_limits<float>::infinity();    ///< Positive infinity.

/// A Painter that records which function drew, and with what.
class CallPainter final : public affresco::Painter {
public:
	/// Records a rectangle.
	/// @param rect The rectangle.
	/// @param color Its colour.
	void fillRect(const Rect& rect, Color color) override {
		calls.emplace_back("fillRect");
		rects.push_back(rect);
		colors.push_back(color);
	}

	/// Records a rounded rectangle.
	/// @param rect The rectangle.
	/// @param radii Ignored.
	/// @param color Its colour.
	void fillRoundedRect(const Rect& rect, const CornerRadii& radii, Color color) override {
		static_cast<void>(radii);
		calls.emplace_back("fillRoundedRect");
		rects.push_back(rect);
		colors.push_back(color);
	}

	/// Records that text was drawn.
	/// @param font Ignored.
	/// @param text Ignored.
	/// @param origin Ignored.
	/// @param color Ignored.
	void drawText(const affresco::Font& font, std::u32string_view text, affresco::Vec2 origin, Color color) override {
		static_cast<void>(font);
		static_cast<void>(text);
		static_cast<void>(origin);
		static_cast<void>(color);
		calls.emplace_back("drawText");
	}

	std::vector<std::string> calls; ///< What was drawn, in order.
	std::vector<Rect> rects;        ///< The rectangles filled, in order.
	std::vector<Color> colors;      ///< Their colours, in order.
};

/// A panel whose paint() a test can call.
class PaintablePanel final : public affresco::Panel {
public:
	/// Paints the panel, as the renderer would.
	/// @param painter The painter.
	void paintWith(affresco::Painter& painter) const { paint(painter); }
};

/// A small screen of one card in a column.
constexpr const char* cardScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"root": { "id": "root", "children": [{ "type": "column", "id": "main", "width": 200, "height": 100, "children": [
		{ "type": "panel", "id": "card", "width": 120, "height": 40 }
	] }] }
})json";

} // namespace

TEST_CASE("style: a backdrop's values clamp into their ranges, and NaN or infinity gives the default") {
	const Backdrop defaults{};
	CHECK(Backdrop{notANumber, infinity}.clamped() == defaults);
	CHECK(Backdrop{-infinity, notANumber}.clamped() == defaults);
	CHECK(Backdrop{100.0f, -1.0f}.clamped() == Backdrop{limits::maxBlur, 0.0f});
	CHECK(Backdrop{20.0f, 1.2f}.clamped() == Backdrop{20.0f, 1.2f});
	CHECK(Backdrop{100.0f, -1.0f}.clamped().clamped() == Backdrop{100.0f, -1.0f}.clamped()); // twice: no change
	CHECK(Backdrop{}.isIdentity());
	CHECK_FALSE(Backdrop{.blur = 1.0f}.isIdentity());
	CHECK_FALSE(Backdrop{.saturation = 0.0f}.isIdentity());
}

TEST_CASE("style: Tool::Style is declared but not offered, and every tool fits the mask") {
	using affresco::detail::toolBit;
	using affresco::detail::toolKinds;
	REQUIRE(toolKinds.size() == 7u);         // Cut out is Sculpt's, with no tool of its own
	CHECK(toolKinds[6].tool == Tool::Style); // last
	CHECK(toolKinds[6].key == affresco::Key::P);
	CHECK(toolKinds[6].name == std::string_view("Style"));
	CHECK_FALSE(toolKinds[6].offered);
	CHECK((affresco::detail::hiddenByDefault() & toolBit(Tool::Style)) != 0);

	// Every tool, and as many more as the mask holds, has a bit of its own
	std::uint16_t bits = 0;
	for(int tool = 0; tool < 16; ++tool) {
		const auto bit = toolBit(static_cast<Tool>(tool));
		CHECK(bit != 0);
		CHECK((bits & bit) == 0);
		bits = static_cast<std::uint16_t>(bits | bit);
	}

	const ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock);
	CHECK_FALSE(window->toolOffered(Tool::Style));
	window->setTool(Tool::Style);
	CHECK(window->tool() == Tool::Use);
}

TEST_CASE("style: a panel keeps its backdrop and momentum, clamped, and draws its backdrop in place of its fill") {
	PaintablePanel panel;
	panel.setColor(affresco::colors::blue.withAlpha(0.5f));
	CallPainter before;
	panel.paintWith(before);
	CHECK(panel.backdrop() == nullptr);
	CHECK(panel.momentum() == nullptr);

	panel.setBackdrop(Backdrop{.blur = 100.0f});
	REQUIRE(panel.backdrop() != nullptr);
	CHECK(panel.backdrop()->blur == limits::maxBlur);
	panel.setMomentum(Momentum{.spring = affresco::DragSpring::Gentle});
	REQUIRE(panel.momentum() != nullptr);
	CHECK(panel.momentum()->spring == affresco::DragSpring::Gentle);

	CallPainter after;
	panel.paintWith(after);
	CHECK(after.calls == before.calls); // Painter::drawBackdrop() fills the colour where the fill was
	CHECK(after.rects == before.rects);
	CHECK(after.colors == before.colors);

	panel.setBackdrop(Backdrop{}); // changes nothing: none
	CHECK(panel.backdrop() == nullptr);
	panel.setBackdrop(Backdrop{.blur = 4.0f});
	panel.setBackdrop(std::nullopt);
	CHECK(panel.backdrop() == nullptr);
	panel.setMomentum(std::nullopt);
	CHECK(panel.momentum() == nullptr);
}

TEST_CASE("style: a Painter that draws no backdrops fills the part's colour") {
	CallPainter painter;
	const Rect rect{0.0f, 0.0f, 40.0f, 20.0f};
	const Color seeThrough = affresco::colors::red.withAlpha(0.8f);
	painter.drawBackdrop(rect, {}, seeThrough, Backdrop{.blur = 20.0f});
	painter.drawBackdrop(rect, CornerRadii::all(4.0f), seeThrough, Backdrop{.blur = 20.0f});
	CHECK(painter.calls == std::vector<std::string>{"fillRect", "fillRoundedRect"});
	CHECK(painter.colors == std::vector<Color>{seeThrough, seeThrough});
}

TEST_CASE("style: a part without momentum isn't carried, and a backdrop leaves the frame the same") {
	const ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock);
	affresco::Screen screen = affresco::Screen::fromString(cardScreen);
	screen.build(*window);
	window->render();
	const Rect frame = screen.get("card").screenBounds();
	CHECK_FALSE(window->reducedTransparency());

	affresco::Carry& carry = window->carry();
	carry.start(screen.get("card"), {10.0f, 10.0f});
	CHECK_FALSE(carry.carrying());
	CHECK(carry.part() == nullptr);
	carry.move({50.0f, 50.0f});
	CHECK_FALSE(carry.release({60.0f, 60.0f}).has_value());
	carry.cancel();
	CHECK(carry.statistics().carries == 0);

	screen.get("card").setBackdrop(Backdrop{.blur = 12.0f});
	window->render();
	CHECK(screen.get("card").screenBounds() == frame);
	CHECK(window->frameStatistics().backdropPasses == 0); // a headless window blurs nothing
	CHECK(window->frameStatistics().backdropFallbacks == 0);
}

TEST_CASE("style: a Style gesture is one revision, which sets the part's keys") {
	const ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock);
	affresco::Screen screen = affresco::Screen::fromString(cardScreen);
	screen.build(*window);
	const int revision = screen.revision();
	const affresco::SculptResult result =
	    screen.sculpt({.kind = affresco::GestureKind::Style, .addresses = {"#card"}, .style = {.elevation = 8.0}});
	INFO(result.reason);
	CHECK(result.outcome == affresco::SculptOutcome::Landed);
	CHECK(screen.revision() == revision + 1);
	CHECK(result.revision == screen.revision());
	window->render();
	CHECK(screen.get("card").shadow().isVisible());
}
