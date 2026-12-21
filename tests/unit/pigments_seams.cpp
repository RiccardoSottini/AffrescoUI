/// @file
/// The seams of materials and weight: every value clamps into its range, NaN and infinities included; Tool::Pigments
/// is declared but not offered, and every tool still fits the mask of those hidden; a panel keeps its material and
/// weight and draws its material in place of its colour; a material gesture is one revision, and the carry does nothing
/// yet.

#include "Headless.hpp"
#include "window/Toolboxing.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/Material.hpp>

#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <vector>

using affresco::Color;
using affresco::CornerRadii;
using affresco::Light;
using affresco::MaterialKind;
using affresco::MaterialLook;
using affresco::Rect;
using affresco::Tool;
using affresco::Weight;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
namespace limits = affresco::materialLimits;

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

TEST_CASE("pigments: a material's values clamp into their ranges, and NaN or infinity gives the default") {
	const MaterialLook defaults{};
	MaterialLook wild{.kind = MaterialKind::Glass,
	                  .tint = {notANumber, 2.0f, -1.0f, infinity},
	                  .blur = 100.0f,
	                  .saturation = -infinity,
	                  .refraction = notANumber,
	                  .rim = 3.0f,
	                  .grain = -0.5f,
	                  .elevation = infinity};
	const MaterialLook look = wild.clamped();
	CHECK(look.kind == MaterialKind::Glass);
	CHECK(look.tint.r == 0.0f);
	CHECK(look.tint.g == 1.0f);
	CHECK(look.tint.b == 0.0f);
	CHECK(look.tint.a == 0.0f); // a channel that isn't finite is 0
	CHECK(look.blur == limits::maxGlassBlur);
	CHECK(look.saturation == defaults.saturation);
	CHECK(look.refraction == defaults.refraction);
	CHECK(look.rim == limits::maxRim);
	CHECK(look.grain == 0.0f);
	CHECK(look.elevation == defaults.elevation);
	CHECK(look.clamped() == look); // clamping twice changes nothing

	wild.kind = static_cast<MaterialKind>(200); // not a kind: none
	CHECK(wild.clamped().kind == MaterialKind::None);
	CHECK(MaterialLook{}.clamped() == MaterialLook{});
}

TEST_CASE("pigments: a weight and the light clamp into their ranges, and NaN or infinity gives the default") {
	const Weight defaults{};
	CHECK(Weight{notANumber, infinity, -infinity}.clamped() == defaults);
	CHECK(Weight{0.0f, 2.0f, -1.0f}.clamped() == Weight{limits::minMass, limits::maxBounce, 0.0f});
	CHECK(Weight{100.0f, -1.0f, 5.0f}.clamped() == Weight{limits::maxMass, 0.0f, limits::maxFriction});
	CHECK(Weight{2.0f, 0.5f, 0.25f}.clamped() == Weight{2.0f, 0.5f, 0.25f});

	CHECK(Light{notANumber, infinity, -infinity}.clamped() == Light{});
	const Light low = Light{-45.0f, 0.0f, -3.0f}.clamped();
	CHECK(low.angle == doctest::Approx(315.0f)); // wraps into [0, 360)
	CHECK(low.height == limits::minLightHeight);
	CHECK(low.warmth == -limits::maxWarmth);
	const Light high = Light{720.0f, 120.0f, 3.0f}.clamped();
	CHECK(high.angle == doctest::Approx(0.0f));
	CHECK(high.height == limits::maxLightHeight);
	CHECK(high.warmth == limits::maxWarmth);
}

TEST_CASE("pigments: Tool::Pigments is declared but not offered, and every tool fits the mask") {
	using affresco::detail::toolBit;
	using affresco::detail::toolKinds;
	REQUIRE(toolKinds.size() == 9);
	CHECK(toolKinds[7].tool == Tool::Pigments); // after Cut out, before Layers
	CHECK(toolKinds[7].key == affresco::Key::P);
	CHECK_FALSE(toolKinds[7].offered);
	CHECK((affresco::detail::hiddenByDefault() & toolBit(Tool::Pigments)) != 0);

	// Ten tools, as many as the packages after this one may add, each have a bit of their own
	std::uint16_t bits = 0;
	for(int tool = 0; tool < 10; ++tool) {
		const auto bit = toolBit(static_cast<Tool>(tool));
		CHECK(bit != 0);
		CHECK((bits & bit) == 0);
		bits = static_cast<std::uint16_t>(bits | bit);
	}

	const ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock);
	CHECK_FALSE(window->toolOffered(Tool::Pigments));
	window->setTool(Tool::Pigments);
	CHECK(window->tool() == Tool::Use);
}

TEST_CASE("pigments: a panel keeps its material and weight, clamped, and draws its material in place of its colour") {
	PaintablePanel panel;
	panel.setColor(affresco::colors::blue);
	CallPainter before;
	panel.paintWith(before);
	CHECK(panel.material() == nullptr);
	CHECK(panel.weight() == nullptr);

	panel.setMaterial(MaterialLook{.kind = MaterialKind::Glass, .blur = 100.0f});
	REQUIRE(panel.material() != nullptr);
	CHECK(panel.material()->kind == MaterialKind::Glass);
	CHECK(panel.material()->blur == limits::maxGlassBlur);
	panel.setWeight(Weight{.mass = 20.0f});
	REQUIRE(panel.weight() != nullptr);
	CHECK(panel.weight()->mass == limits::maxMass);

	CallPainter after;
	panel.paintWith(after);
	CHECK(after.calls == before.calls); // Painter::drawMaterial() fills the tint where the colour was
	CHECK(after.rects == before.rects);
	CHECK(after.colors == std::vector<Color>{panel.material()->tint});

	panel.setMaterial(MaterialLook{}); // MaterialKind::None: no material
	CHECK(panel.material() == nullptr);
	panel.setMaterial(MaterialLook{.kind = MaterialKind::Paper});
	panel.setMaterial(std::nullopt);
	CHECK(panel.material() == nullptr);
	panel.setWeight(std::nullopt);
	CHECK(panel.weight() == nullptr);
}

TEST_CASE("pigments: a Painter that draws no materials fills the material's tint") {
	CallPainter painter;
	const Rect rect{0.0f, 0.0f, 40.0f, 20.0f};
	const MaterialLook look{.kind = MaterialKind::Glass, .tint = affresco::colors::red};
	painter.drawMaterial(rect, {}, look);
	painter.drawMaterial(rect, CornerRadii::all(4.0f), look);
	CHECK(painter.calls == std::vector<std::string>{"fillRect", "fillRoundedRect"});
	CHECK(painter.colors == std::vector<Color>{affresco::colors::red, affresco::colors::red});
}

TEST_CASE("pigments: a window's light clamps, its carry does nothing yet, and its frame is the same") {
	const ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock);
	affresco::Screen screen = affresco::Screen::fromString(cardScreen);
	screen.build(*window);
	window->render();
	const Rect frame = screen.get("card").screenBounds();

	CHECK(window->light() == Light{});
	window->setLight({.angle = -90.0f, .height = 200.0f, .warmth = 0.5f});
	CHECK(window->light() == Light{.angle = 270.0f, .height = limits::maxLightHeight, .warmth = 0.5f});
	CHECK_FALSE(window->reducedTransparency());

	affresco::Carry& carry = window->carry();
	carry.start(screen.get("card"), {10.0f, 10.0f});
	CHECK_FALSE(carry.carrying());
	CHECK(carry.part() == nullptr);
	carry.move({50.0f, 50.0f});
	CHECK_FALSE(carry.release({60.0f, 60.0f}).has_value());
	carry.cancel();
	CHECK(carry.statistics().carries == 0);

	screen.get("card").setMaterial(MaterialLook{.kind = MaterialKind::Glass});
	screen.get("card").setWeight(Weight{});
	window->render();
	CHECK(screen.get("card").screenBounds() == frame);
	CHECK(window->frameStatistics().backdropPasses == 0);
	CHECK(window->frameStatistics().materialFallbacks == 0);
}

TEST_CASE("pigments: a material gesture is one revision, which sets the part's material") {
	const ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock);
	affresco::Screen screen = affresco::Screen::fromString(cardScreen);
	screen.build(*window);
	const int revision = screen.revision();
	const affresco::SculptResult result =
	    screen.sculpt({.kind = affresco::GestureKind::Material, .addresses = {"#card"}, .material = "glass"});
	INFO(result.reason);
	CHECK(result.outcome == affresco::SculptOutcome::Landed);
	CHECK(screen.revision() == revision + 1);
	CHECK(result.revision == screen.revision());
}
