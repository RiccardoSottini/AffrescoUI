/// @file
/// A window's carry (affresco/render/Carry.hpp), on a manual clock: a part carried trails the pointer on its
/// momentum's spring and reaches it; its frames stop once it settles; a fast move's velocity and landing (a flick,
/// projected and capped at the window's edges); with reduced motion it follows the pointer exactly; letting go
/// flies it home through Morph, on its spring; and a part that leaves the tree is let go. With them, the morphs
/// momentum and a backdrop give: a move on the part's spring, and a cross-fade when its backdrop changes.
///
/// Built into affrescoui_window_tests with the other window tests; its window is headless, so it draws nothing.

#include "Headless.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>

using affresco::CarryLanding;
using affresco::DragSpring;
using affresco::Momentum;
using affresco::Panel;
using affresco::px;
using affresco::Vec2;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// A headless window, 400 by 300, with one part with momentum at (100, 100), 40 by 40, laid out.
struct Rig {
	ManualClock clock;                        ///< The window's time.
	std::unique_ptr<affresco::Window> window; ///< The window.
	Panel* holder = nullptr;                  ///< The part's parent, at the window's top left.
	Panel* part = nullptr;                    ///< The part.

	/// Builds the window and its part.
	/// @param momentum The part's momentum.
	explicit Rig(Momentum momentum = {}) : window(createHeadlessWindow(400, 300, clock)) {
		window->root().setMorphKey(1);
		auto box = std::make_unique<Panel>();
		box->setMorphKey(2);
		box->setSize(px(400), px(300));
		auto piece = std::make_unique<Panel>();
		piece->setMorphKey(3);
		piece->setPosition(px(100), px(100));
		piece->setSize(px(40), px(40));
		piece->setMomentum(momentum);
		holder = &window->root().addChild(std::move(box));
		part = &holder->addChild(std::move(piece));
		window->render();
	}
	/// The window's carry.
	/// @return It.
	[[nodiscard]] affresco::Carry& carry() const { return window->carry(); }
	/// Moves the clock and runs a frame.
	/// @param ms How far.
	void step(double ms) {
		clock.advance(ms);
		window->render();
	}
	/// Runs frames 16 ms apart while a timer is set (at most 3 s).
	/// @return How many.
	int runOut() {
		int frames = 0;
		for(; frames < 190 && window->secondsToNextTimer(); ++frames) step(16.0);
		return frames;
	}
	/// Where the part is drawn, its offset from its place.
	/// @return It.
	[[nodiscard]] Vec2 offset() const {
		const affresco::Presentation& shown = std::as_const(*part).presentation();
		return {shown.dx, shown.dy};
	}
};

} // namespace

TEST_CASE("Carry: a part trails the pointer on its spring, reaches it, and its frames stop") {
	Rig rig;
	rig.carry().start(*rig.part, {120.0f, 120.0f}); // grabbed 20 units in
	CHECK(rig.carry().carrying());
	CHECK(rig.carry().part() == rig.part);
	CHECK(std::as_const(*rig.part).presentation().flight); // lifted: drawn above the rest
	CHECK(rig.offset() == Vec2{});

	rig.carry().move({220.0f, 150.0f});
	CHECK(rig.offset() == Vec2{}); // the pointer moved; the part hasn't yet
	REQUIRE(rig.window->secondsToNextTimer());
	rig.step(16.0);
	const Vec2 early = rig.offset();
	CHECK(early.x > 0.0f);
	CHECK(early.x < 100.0f); // it trails
	CHECK(early.y > 0.0f);
	CHECK(early.y < 30.0f);
	CHECK(rig.carry().statistics().steps == 3U); // 16 ms: three whole steps of 1/240 s

	const int frames = rig.runOut();
	CHECK(frames > 10);
	CHECK(frames < 70);                         // the smooth spring settles 100 units to a hundredth in about 0.8 s
	CHECK(rig.offset() == Vec2{100.0f, 30.0f}); // exactly at the pointer, less the grab
	CHECK_FALSE(rig.window->secondsToNextTimer());

	const std::uint64_t drawn = rig.window->frameStatistics().frames;
	const std::uint64_t carried = rig.carry().statistics().frames;
	for(int i = 0; i < 20; ++i) rig.step(16.0); // still carried, held still: nothing to draw
	CHECK(rig.window->frameStatistics().frames == drawn);
	CHECK(rig.carry().statistics().frames == carried);
	CHECK(rig.carry().carrying());
}

TEST_CASE("Carry: the same moves at the same times give the same frames") {
	const auto run = [] {
		Rig rig(Momentum{.spring = DragSpring::Bouncy});
		rig.carry().start(*rig.part, {110.0f, 110.0f});
		for(int i = 1; i <= 12; ++i) {
			rig.clock.advance(7.0); // moves between the timer's ticks
			rig.carry().move({110.0f + static_cast<float>(i) * 9.0f, 110.0f});
			if(i % 2 == 0) rig.step(0.0);
		}
		rig.step(16.0);
		return std::pair{rig.offset(), rig.carry().statistics().steps};
	};
	const auto first = run();
	CHECK(first == run());
	CHECK(first.first.x > 0.0f);
	CHECK(first.first.x < 108.0f);
}

// NOLINTBEGIN(bugprone-unchecked-optional-access): REQUIRE checks each optional first, and a missed one
// throws, failing the test
TEST_CASE("Carry: a release's velocity, and where a flick lands") {
	SUBCASE("a fast move down is a flick, projected by its friction") {
		Rig rig(Momentum{.spring = DragSpring::Gentle}); // friction 0.65: slows at 5900 units/s²
		rig.carry().start(*rig.part, {120.0f, 20.0f});
		for(int i = 1; i <= 20; ++i) { // 1000 units/s for 160 ms
			rig.clock.advance(8.0);
			rig.carry().move({120.0f, 20.0f + static_cast<float>(i) * 8.0f});
		}
		const std::optional<CarryLanding> landing = rig.carry().release({120.0f, 180.0f});
		REQUIRE(landing);
		CHECK(landing->velocity.x == doctest::Approx(0.0));
		CHECK(landing->velocity.y == doctest::Approx(1000.0));
		CHECK(landing->flick);
		CHECK(landing->point.x == doctest::Approx(120.0));
		CHECK(landing->point.y == doctest::Approx(180.0 + 1000.0 * 1000.0 / (2.0 * 5900.0))); // about 85 further
		CHECK(rig.carry().statistics().flicks == 1U);
		CHECK_FALSE(rig.carry().carrying());
		CHECK_FALSE(rig.part->hasPresentation()); // Morph is off: it is at its place at once
	}
	SUBCASE("a flick that would leave the window stops at its edge") {
		Rig rig(Momentum{.spring = DragSpring::Smooth}); // friction 0.5
		rig.carry().start(*rig.part, {120.0f, 120.0f});
		for(int i = 1; i <= 10; ++i) {
			rig.clock.advance(8.0);
			rig.carry().move({120.0f + static_cast<float>(i) * 16.0f, 120.0f + static_cast<float>(i) * 4.0f});
		}
		const std::optional<CarryLanding> landing = rig.carry().release({280.0f, 160.0f});
		REQUIRE(landing);
		CHECK(landing->velocity.x == doctest::Approx(2000.0));
		CHECK(landing->velocity.y == doctest::Approx(500.0));
		CHECK(landing->flick);
		CHECK(landing->point.x == doctest::Approx(400.0)); // the right edge, along the throw
		CHECK(landing->point.y == doctest::Approx(160.0 + 120.0 / 4.0));
	}
	SUBCASE("the velocity is over the last 80 ms only, and a slow one is no flick") {
		Rig rig;
		rig.carry().start(*rig.part, {120.0f, 120.0f});
		rig.clock.advance(20.0);
		rig.carry().move({320.0f, 120.0f}); // a jump, long before the release
		for(int i = 1; i <= 10; ++i) {      // then 500 units/s for 100 ms
			rig.clock.advance(10.0);
			rig.carry().move({320.0f - static_cast<float>(i) * 5.0f, 120.0f});
		}
		const std::optional<CarryLanding> landing = rig.carry().release({270.0f, 120.0f});
		REQUIRE(landing);
		CHECK(landing->velocity.x == doctest::Approx(-500.0));
		CHECK_FALSE(landing->flick);
		CHECK(landing->point == Vec2{270.0f, 120.0f});
		CHECK(rig.carry().statistics().flicks == 0U);
	}
	SUBCASE("a throw after a pause is measured from the pause, not spread over it") {
		Rig rig(Momentum{.spring = DragSpring::Gentle});
		rig.carry().start(*rig.part, {120.0f, 120.0f});
		rig.clock.advance(8.0);
		rig.carry().move({130.0f, 120.0f});
		rig.clock.advance(200.0);     // still: a pointer sends no event while it stands
		for(int i = 1; i <= 4; ++i) { // then 2000 units/s for 20 ms
			rig.clock.advance(5.0);
			rig.carry().move({130.0f + static_cast<float>(i) * 10.0f, 120.0f});
		}
		const std::optional<CarryLanding> landing = rig.carry().release({170.0f, 120.0f});
		REQUIRE(landing);
		CHECK(landing->velocity.x == doctest::Approx(2000.0)); // from the first move after the pause
		CHECK(landing->flick);
	}
	SUBCASE("held still: no velocity; nothing carried: no landing") {
		Rig rig;
		CHECK_FALSE(rig.carry().release({10.0f, 10.0f}));
		rig.carry().start(*rig.part, {120.0f, 120.0f});
		rig.clock.advance(200.0);
		const std::optional<CarryLanding> landing = rig.carry().release({120.0f, 120.0f});
		REQUIRE(landing);
		CHECK(landing->velocity == Vec2{});
		CHECK_FALSE(landing->flick);
	}
}

TEST_CASE("Carry: with reduced motion the part follows the pointer exactly") {
	Rig rig;
	rig.window->routeDisplay({.scale = 1.0f, .reducedMotion = true});
	rig.window->render();
	rig.carry().start(*rig.part, {120.0f, 120.0f});
	rig.clock.advance(100.0);
	rig.carry().move({180.0f, 140.0f});
	CHECK(rig.offset() == Vec2{60.0f, 20.0f});
	CHECK_FALSE(rig.window->secondsToNextTimer()); // no spring to step
	for(int i = 1; i <= 10; ++i) {                 // the landing is measured all the same
		rig.clock.advance(8.0);
		rig.carry().move({180.0f + static_cast<float>(i) * 10.0f, 140.0f});
		CHECK(rig.offset() == Vec2{60.0f + static_cast<float>(i) * 10.0f, 20.0f});
	}
	const std::optional<CarryLanding> landing = rig.carry().release({280.0f, 140.0f});
	REQUIRE(landing);
	CHECK(landing->flick);
	CHECK(landing->velocity.x == doctest::Approx(1250.0));
	CHECK(rig.carry().statistics().steps == 0U);
}
// NOLINTEND(bugprone-unchecked-optional-access)

TEST_CASE("Carry: let go, the part flies home on its spring through Morph") {
	Rig rig(Momentum{.spring = DragSpring::Bouncy});
	rig.window->morph().setEnabled(true);
	rig.carry().start(*rig.part, {120.0f, 120.0f});
	rig.carry().move({220.0f, 120.0f});
	rig.runOut();
	REQUIRE(rig.offset() == Vec2{100.0f, 0.0f});
	CHECK(rig.window->morph().statistics().captures == 0U);

	rig.carry().cancel();
	CHECK_FALSE(rig.carry().carrying());
	rig.step(0.0); // the layout after the capture plans the flight home
	CHECK(rig.window->morph().statistics().springs == 1U);
	CHECK(rig.offset().x == doctest::Approx(100.0f).epsilon(0.01)); // from where it was drawn
	bool passed = false;                                            // the bouncy spring passes its place on the way
	for(int i = 0; i < 120 && rig.window->morph().running(); ++i) {
		rig.step(16.0);
		passed = passed || rig.offset().x < -0.5f;
	}
	CHECK(passed);
	CHECK_FALSE(rig.window->morph().running());
	CHECK_FALSE(rig.part->hasPresentation());
}

TEST_CASE("Carry: Morph leaves the part carried alone") {
	Rig rig;
	rig.window->morph().setEnabled(true);
	rig.carry().start(*rig.part, {120.0f, 120.0f});
	rig.window->morph().capture(affresco::MorphCause::Revision);
	rig.holder->setPosition(px(50), px(0)); // a change moves its parent: the parent morphs, the part doesn't
	rig.step(0.0);
	CHECK(rig.window->morph().running());
	rig.carry().move({125.0f, 120.0f});
	rig.runOut();
	CHECK_FALSE(rig.window->morph().running());
	CHECK(rig.carry().carrying());
	CHECK(rig.offset() == Vec2{-45.0f, 0.0f}); // at the pointer less the grab, wherever its place went
}

TEST_CASE("Carry: a part that leaves the tree is let go") {
	SUBCASE("its parent taken out") {
		Rig rig;
		rig.carry().start(*rig.part, {120.0f, 120.0f});
		rig.carry().move({200.0f, 200.0f});
		const std::unique_ptr<Panel> taken = rig.window->root().takeChild(0);
		CHECK_FALSE(rig.carry().carrying());
		CHECK_FALSE(rig.part->hasPresentation());
		CHECK_FALSE(rig.window->secondsToNextTimer());
	}
	SUBCASE("the window closed while carrying") {
		auto rig = std::make_unique<Rig>();
		rig->carry().start(*rig->part, {120.0f, 120.0f});
		rig->carry().move({200.0f, 200.0f});
		rig.reset(); // the tree goes first, then the carry: nothing dangles
		CHECK_FALSE(rig);
	}
	SUBCASE("the window closed with panels of its own beside the tree") {
		auto rig = std::make_unique<Rig>();
		rig->window->setInspection(std::make_unique<Panel>()); // destroyed after the tree, forgotten as it goes
		rig->window->render();
		rig.reset(); // the carry is still there when the inspection layer is forgotten
		CHECK_FALSE(rig);
	}
}

TEST_CASE("Morph: a part with momentum moves on its spring; its fades keep the timing") {
	Rig rig(Momentum{.spring = DragSpring::Bouncy}); // settles in about 1 s, overshooting about 20%
	rig.window->morph().setEnabled(true);
	rig.window->morph().capture(affresco::MorphCause::Revision);
	rig.part->setPosition(px(200), px(100));
	rig.step(0.0);
	REQUIRE(rig.window->morph().running());
	CHECK(rig.window->morph().statistics().springs == 1U);
	CHECK(rig.offset().x == doctest::Approx(-100.0f));
	int frames = 0; // of 16 ms
	float most = 0.0f;
	for(; frames < 188 && rig.window->morph().running(); ++frames) { // within 3 s
		rig.step(16.0);
		most = std::max(most, rig.offset().x);
	}
	const double ms = frames * 16.0;
	CHECK(ms > 900.0); // far longer than the window's 260 ms
	CHECK(ms < 1100.0);
	CHECK(most == doctest::Approx(100.0f * 0.205f).epsilon(0.1)); // the overshoot
	CHECK_FALSE(rig.part->hasPresentation());
}

TEST_CASE("Morph: a part whose backdrop changes cross-fades over a ghost of its before picture") {
	Rig rig;
	rig.window->morph().setEnabled(true);
	rig.part->setBackdrop(affresco::Backdrop{.blur = 8.0f});
	rig.window->render();
	rig.window->morph().capture(affresco::MorphCause::Revision);
	rig.part->setBackdrop(affresco::Backdrop{.blur = 24.0f});
	rig.step(0.0);
	REQUIRE(rig.window->morph().running());
	CHECK(rig.window->morph().statistics().backdropFades == 1U);
	CHECK(rig.window->morph().ghosts().size() == 1U);
	rig.step(64.0);
	const float alpha = std::as_const(*rig.part).presentation().alpha;
	CHECK(alpha > 0.0f);
	CHECK(alpha < 1.0f);
	for(int i = 0; i < 40 && rig.window->morph().running(); ++i) rig.step(16.0);
	CHECK_FALSE(rig.window->morph().running());
	CHECK(rig.window->morph().ghosts().empty());
	CHECK_FALSE(rig.part->hasPresentation());

	rig.window->morph().capture(affresco::MorphCause::Revision); // the same backdrop again: nothing to fade
	rig.part->setBackdrop(affresco::Backdrop{.blur = 24.0f});
	rig.step(0.0);
	CHECK(rig.window->morph().statistics().backdropFades == 1U);
}
