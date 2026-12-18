/// @file
/// Morph's controller, headless on a manual clock: what a capture and the next layout plan (movers, flights,
/// enters, exits, text fades, look blends, cross-fades), what never morphs, the tick, interruptions, the scrub and
/// the settle, proved by the presentations, the ghosts and the statistics.

#include "Headless.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

using affresco::Color;
using affresco::MorphCause;
using affresco::MorphPolicy;
using affresco::Panel;
using affresco::px;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using namespace affresco::literals;

namespace {

/// A headless window with Morph on, and a root of key 1 holding the parts a test adds.
struct Rig {
	ManualClock clock;                        ///< The window's time.
	std::unique_ptr<affresco::Window> window; ///< The window, 400 by 300.

	/// Builds the window, with Morph on; nothing is laid out yet.
	Rig() : window(createHeadlessWindow(400, 300, clock)) {
		window->root().setMorphKey(1);
		window->morph().setEnabled(true);
	}
	/// The window's Morph.
	/// @return It.
	[[nodiscard]] affresco::Morph& morph() const { return window->morph(); }
	/// Its statistics.
	/// @return They.
	[[nodiscard]] const affresco::MorphStatistics& stats() const { return window->morph().statistics(); }
	/// Adds a part.
	/// @param parent Where.
	/// @param key Its morph key.
	/// @param x Its left, in its parent.
	/// @param y Its top, in its parent.
	/// @param size Its width and height.
	/// @return It.
	static Panel& add(Panel& parent, std::uint64_t key, float x, float y, float size = 40.0f) {
		auto part = std::make_unique<Panel>();
		part->setMorphKey(key);
		part->setPosition(px(x), px(y));
		part->setSize(px(size), px(size));
		return parent.addChild(std::move(part));
	}
	/// Adds a part to the root.
	/// @param key Its morph key.
	/// @param x Its left.
	/// @param y Its top.
	/// @return It.
	Panel& add(std::uint64_t key, float x, float y) const { return add(window->root(), key, x, y); }
	/// Lays out and runs what is due, as a frame does.
	void frame() const { window->render(); }
	/// Moves the clock and runs a frame.
	/// @param ms How far.
	void step(double ms) {
		clock.advance(ms);
		window->render();
	}
	/// Runs frames, 16 ms apart, until the morph ends (at most 3 s).
	void runOut() {
		for(int i = 0; i < 200 && morph().running(); ++i) step(16.0);
	}
};

/// Where a part is drawn, left: its frame plus its offset and its ancestors'.
/// @param part The part.
/// @return Its left as drawn.
float drawnLeft(const Panel& part) {
	float left = part.presentation().box.value_or(part.frame()).left;
	for(const Panel* at = &part; at; at = at->parent()) left += at->presentation().dx;
	return left;
}

} // namespace

TEST_CASE("Morph: a mover starts at its old frame and ends with no offset") {
	Rig rig;
	Panel& part = rig.add(10, 10.0f, 10.0f);
	rig.frame();
	rig.morph().capture(MorphCause::Revision);
	CHECK(rig.morph().wantsBeforePicture());
	part.setPosition(100_px, 10_px);
	part.setSize(80_px, 40_px);
	rig.frame();
	CHECK(rig.morph().running());
	CHECK(rig.stats().captures == 1);
	CHECK(rig.stats().morphs == 1);
	CHECK(rig.stats().movers == 1);
	CHECK(rig.stats().participants == 1);
	CHECK(part.presentation().dx == doctest::Approx(-90.0f));
	REQUIRE(part.presentation().box);
	CHECK(part.presentation().box.value_or(affresco::Rect{}).width() == doctest::Approx(40.0f)); // the size tweens too
	CHECK(drawnLeft(part) == doctest::Approx(10.0f));
	rig.step(130.0);
	CHECK(drawnLeft(part) > 10.0f);
	rig.runOut();
	CHECK_FALSE(rig.morph().running());
	CHECK_FALSE(part.hasPresentation());
	CHECK(drawnLeft(part) == doctest::Approx(100.0f));
	CHECK(rig.stats().frames <= 17); // never more often than the timer
}

TEST_CASE("Morph: a child of a mover that keeps its place rides with it") {
	Rig rig;
	Panel& parent = rig.add(10, 10.0f, 10.0f);
	const Panel& child = Rig::add(parent, 11, 5.0f, 5.0f, 10.0f);
	rig.frame();
	rig.morph().capture(MorphCause::Revision);
	parent.setPosition(200_px, 10_px);
	rig.frame();
	CHECK(rig.stats().participants == 1);
	CHECK_FALSE(child.hasPresentation());
	CHECK(drawnLeft(child) == doctest::Approx(15.0f));
	rig.runOut();
	CHECK(rig.stats().frames >= 16); // about 17 frames in 260 ms, one per tick
	CHECK(rig.stats().frames <= 18);
}

TEST_CASE("Morph: a reparent flies, a new key enters, a removed subtree leaves one ghost") {
	Rig rig;
	Panel& left = rig.add(20, 0.0f, 0.0f);
	Panel& right = rig.add(30, 200.0f, 0.0f);
	Rig::add(left, 40, 5.0f, 5.0f, 10.0f);
	Panel& gone = rig.add(60, 0.0f, 100.0f);
	Rig::add(gone, 61, 5.0f, 5.0f, 10.0f);
	rig.frame();
	rig.morph().capture(MorphCause::Revision);
	Panel& flown = right.addChild(left.takeChild(0));
	auto removed = rig.window->root().takeChild(2);
	Panel& born = rig.add(50, 100.0f, 200.0f);
	Rig::add(born, 51, 0.0f, 0.0f, 10.0f);
	rig.frame();
	removed.reset();
	CHECK(rig.stats().flights == 1);
	CHECK(rig.stats().movers == 1);
	CHECK(flown.presentation().flight);
	CHECK(drawnLeft(flown) == doctest::Approx(5.0f));
	CHECK(rig.stats().enters == 1);
	CHECK(born.presentation().alpha == doctest::Approx(0.0f));
	REQUIRE(born.presentation().box);
	CHECK(born.presentation().box.value_or(affresco::Rect{}).width() == doctest::Approx(40.0f * 0.92f));
	CHECK(rig.stats().exits == 1);
	CHECK(rig.stats().participants == 3); // the enter's child grows with it, the ghost carries the removed child
	REQUIRE(rig.morph().ghosts().size() == 1);
	CHECK(rig.morph().ghosts().front().from.top == doctest::Approx(100.0f));
	CHECK(rig.morph().ghosts().front().flight);
	CHECK(rig.morph().ghosts().front().alpha == doctest::Approx(1.0f));
	rig.runOut();
	CHECK(rig.morph().ghosts().empty());
	CHECK_FALSE(born.hasPresentation());
}

TEST_CASE("Morph: a changed text fades, a changed colour blends") {
	Rig rig;
	auto words = std::make_unique<affresco::Label>("before");
	words->setMorphKey(70);
	words->setSize(100_px, 20_px);
	affresco::Label& label = *words;
	rig.window->root().addChild(std::move(words));
	Panel& tile = rig.add(80, 0.0f, 100.0f);
	tile.setColor(Color{1.0f, 0.0f, 0.0f, 1.0f});
	rig.frame();
	rig.morph().capture(MorphCause::Revision);
	label.setText("after");
	tile.setColor(Color{0.0f, 0.0f, 1.0f, 1.0f});
	rig.frame();
	CHECK(rig.stats().textFades == 1);
	CHECK(rig.stats().lookBlends == 1);
	CHECK(rig.stats().movers == 0);
	CHECK(label.presentation().alpha == doctest::Approx(0.0f));
	REQUIRE(rig.morph().ghosts().size() == 1);
	REQUIRE(tile.presentation().background);
	CHECK(tile.presentation().background.value_or(Color{}).r == doctest::Approx(1.0f));
	rig.step(130.0);
	CHECK(tile.presentation().background.value_or(Color{}).b > 0.5f); // `out` is past half way at half the time
	CHECK(rig.morph().ghosts().front().alpha < 0.5f);
	rig.runOut();
	CHECK_FALSE(tile.hasPresentation());
}

TEST_CASE("Morph: a duplicate key is never matched, on either side") {
	Rig rig;
	Panel& first = rig.add(90, 0.0f, 0.0f);
	Panel& second = rig.add(90, 100.0f, 0.0f);
	rig.frame();
	rig.morph().capture(MorphCause::Revision);
	first.setPosition(0_px, 100_px);
	second.setPosition(100_px, 100_px);
	rig.frame();
	CHECK(rig.stats().participants == 0);
	CHECK(rig.stats().morphs == 0);
	CHECK_FALSE(first.hasPresentation());

	rig.morph().capture(MorphCause::Revision); // a duplicate before, one panel after: still not matched
	const auto dropped = rig.window->root().takeChild(1);
	first.setPosition(0_px, 200_px);
	rig.frame();
	CHECK(rig.stats().participants == 0);
	CHECK(rig.stats().exits == 0);
}

TEST_CASE("Morph: the policy captured wins, and a state change moves only `all` parts") {
	Rig rig;
	Panel& part = rig.add(10, 0.0f, 0.0f);
	Panel& eager = rig.add(20, 100.0f, 0.0f);
	eager.setMorphPolicy(MorphPolicy::All);
	rig.frame();
	rig.morph().capture(MorphCause::Revision);
	part.setMorphPolicy(MorphPolicy::Off); // a revision that turns it off still morphs it
	part.setPosition(0_px, 50_px);
	rig.frame();
	CHECK(rig.stats().movers == 1);
	rig.runOut();

	rig.morph().capture(MorphCause::Revision); // now off when captured
	part.setPosition(0_px, 100_px);
	rig.frame();
	CHECK(rig.stats().movers == 1);

	part.setMorphPolicy(MorphPolicy::Inherit);
	rig.frame();
	rig.morph().capture(MorphCause::State);
	part.setPosition(0_px, 150_px);
	eager.setPosition(100_px, 150_px);
	rig.frame();
	CHECK(rig.stats().movers == 2);
	CHECK_FALSE(part.hasPresentation());
	CHECK(eager.hasPresentation());
}

TEST_CASE("Morph: reduced motion, Morph off and the first layout morph nothing") {
	Rig rig;
	rig.morph().capture(MorphCause::Revision); // never laid out
	Panel& part = rig.add(10, 0.0f, 0.0f);
	rig.frame();
	CHECK(rig.stats().captures == 0);
	CHECK(rig.stats().skipped == 1);

	rig.window->routeDisplay({.scale = 1.0f, .reducedMotion = true});
	rig.morph().capture(MorphCause::Revision);
	part.setPosition(50_px, 0_px);
	rig.frame();
	CHECK(rig.stats().skipped == 2);
	rig.window->routeDisplay({});

	rig.morph().setEnabled(false);
	rig.morph().capture(MorphCause::Revision);
	part.setPosition(100_px, 0_px);
	rig.frame();
	CHECK(rig.stats().participants == 0);
	CHECK(rig.stats().captures == 0);
	CHECK_FALSE(part.hasPresentation());
}

TEST_CASE("Morph: a display scale or window size changed after the capture cancels the morph") {
	Rig rig;
	Panel& part = rig.add(10, 0.0f, 0.0f);
	rig.frame();
	rig.morph().capture(MorphCause::Revision);
	part.setPosition(50_px, 0_px);
	rig.window->routeDisplay({.scale = 2.0f});
	rig.frame();
	CHECK(rig.stats().captures == 1);
	CHECK(rig.stats().morphs == 0);
	CHECK(rig.stats().skipped == 1);
}

TEST_CASE("Morph: many parts, an appearance change or a new root cross-fade the window") {
	Rig rig;
	std::vector<Panel*> parts;
	parts.reserve(1501);
	for(int i = 0; i < 1501; ++i) {
		const int column = i % 40;
		const int row = (i - column) / 40;
		parts.push_back(&Rig::add(rig.window->root(), 100U + static_cast<std::uint64_t>(i),
		                          static_cast<float>(column) * 10.0f, static_cast<float>(row) * 7.0f, 5.0f));
	}
	rig.frame();
	rig.morph().capture(MorphCause::Revision);
	for(Panel* part : parts) part->setPosition(px(part->frame().left + 1.0f), px(part->frame().top));
	rig.frame();
	CHECK(rig.stats().crossFades == 1);
	CHECK(rig.stats().movers == 0);
	REQUIRE(rig.morph().ghosts().size() == 1);
	CHECK(rig.morph().ghosts().front().from.right == doctest::Approx(400.0f));
	CHECK_FALSE(parts.front()->hasPresentation());
	rig.runOut();

	rig.morph().capture(MorphCause::Appearance);
	parts.front()->setColor(Color{0.5f, 0.5f, 0.5f, 1.0f});
	rig.frame();
	CHECK(rig.stats().crossFades == 2);
	rig.runOut();

	rig.morph().capture(MorphCause::Revision);
	rig.window->root().setMorphKey(2);
	rig.frame();
	CHECK(rig.stats().crossFades == 3);
	CHECK(rig.stats().morphs == 3);
}

TEST_CASE("Morph: a second capture before the layout is ignored") {
	const Rig rig;
	Panel& part = rig.add(10, 10.0f, 0.0f);
	rig.frame();
	rig.morph().capture(MorphCause::Revision);
	part.setPosition(100_px, 0_px);
	rig.morph().capture(MorphCause::Revision);
	part.setPosition(200_px, 0_px);
	rig.frame();
	CHECK(rig.stats().captures == 1);
	CHECK(drawnLeft(part) == doctest::Approx(10.0f));
}

TEST_CASE("Morph: an interruption continues from where the part is drawn") {
	Rig rig;
	Panel& part = rig.add(10, 10.0f, 0.0f);
	rig.frame();
	rig.morph().capture(MorphCause::Revision);
	part.setPosition(100_px, 0_px);
	rig.frame();
	rig.step(96.0);
	const float shown = drawnLeft(part);
	CHECK(shown > 10.0f);
	CHECK(shown < 100.0f);
	rig.morph().capture(MorphCause::Revision);
	part.setPosition(300_px, 0_px);
	rig.frame();
	CHECK(rig.stats().morphs == 2);
	CHECK(drawnLeft(part) == doctest::Approx(shown)); // no jump
	rig.runOut();
	CHECK(drawnLeft(part) == doctest::Approx(300.0f));
}

TEST_CASE("Morph: a first frame that comes late finds the flight as far as the time since the change") {
	Rig rig;
	Panel& part = rig.add(10, 10.0f, 0.0f);
	rig.frame();
	rig.morph().capture(MorphCause::Revision);
	part.setPosition(100_px, 0_px);
	rig.step(96.0); // the change's layout, and its first frame, come 96 ms after it
	REQUIRE(rig.morph().running());
	CHECK(drawnLeft(part) > 10.0f);
	CHECK(drawnLeft(part) < 100.0f);
	rig.morph().capture(MorphCause::Revision);
	part.setPosition(200_px, 0_px);
	rig.step(3000.0); // later than any flight: settled at its first frame
	CHECK_FALSE(rig.morph().running());
	CHECK_FALSE(part.hasPresentation());
	CHECK(rig.stats().morphs == 2);
}

TEST_CASE("Morph: an interruption whose frame comes late draws the last change, not the picture before") {
	Rig rig;
	Panel& part = rig.add(10, 10.0f, 0.0f);
	rig.add(20, 10.0f, 100.0f);
	rig.frame();
	rig.morph().capture(MorphCause::Revision);
	part.setPosition(100_px, 0_px);
	rig.frame();
	rig.step(96.0);
	REQUIRE(rig.morph().running());
	rig.morph().capture(MorphCause::Revision); // in flight: what is drawn now is what the next one starts from
	part.setPosition(300_px, 0_px);
	const auto gone = rig.window->root().takeChild(1); // the other goes: an exit, a ghost of the picture before
	rig.step(3000.0);
	CHECK_FALSE(rig.morph().running());
	CHECK(rig.morph().ghosts().empty());
	CHECK_FALSE(part.hasPresentation());
	CHECK(drawnLeft(part) == doctest::Approx(300.0f));
}

TEST_CASE("Morph: hold, set the progress, release") {
	Rig rig;
	Panel& part = rig.add(10, 0.0f, 0.0f);
	rig.frame();
	rig.morph().hold();
	rig.morph().capture(MorphCause::Scrub);
	part.setPosition(100_px, 0_px);
	rig.frame();
	REQUIRE(rig.morph().running());
	CHECK_FALSE(rig.window->secondsToNextTimer());
	rig.step(500.0);
	CHECK(drawnLeft(part) == doctest::Approx(0.0f)); // held at 0
	rig.morph().setProgress(0.2);
	rig.frame();
	const float half = drawnLeft(part);
	CHECK(half > 40.0f);
	CHECK(half < 100.0f);
	rig.morph().setProgress(7.0); // clamped
	CHECK(drawnLeft(part) == doctest::Approx(100.0f));
	rig.morph().setProgress(0.2);
	rig.morph().release();
	CHECK(rig.window->secondsToNextTimer());
	rig.step(16.0);
	CHECK(drawnLeft(part) > half);
	rig.runOut();
	CHECK_FALSE(rig.morph().running());

	rig.morph().hold(); // a capture while held settles the held morph first
	rig.morph().capture(MorphCause::Scrub);
	part.setPosition(0_px, 0_px);
	rig.frame();
	rig.morph().capture(MorphCause::Scrub);
	CHECK_FALSE(part.hasPresentation());
	rig.morph().release();
}

TEST_CASE("Morph: settle clears everything, and an idle window runs no timer") {
	Rig rig;
	Panel& part = rig.add(10, 0.0f, 0.0f);
	Panel& gone = rig.add(20, 0.0f, 100.0f);
	rig.frame();
	rig.morph().capture(MorphCause::Revision);
	part.setPosition(100_px, 0_px);
	gone.setVisible(false);
	rig.frame();
	REQUIRE(rig.morph().running());
	CHECK(rig.morph().ghosts().size() == 1);
	rig.morph().settle();
	CHECK_FALSE(rig.morph().running());
	CHECK_FALSE(part.hasPresentation());
	CHECK(rig.morph().ghosts().empty());
	CHECK_FALSE(rig.window->secondsToNextTimer());
	const std::uint64_t frames = rig.stats().frames;
	for(int i = 0; i < 60; ++i) rig.step(16.0);
	CHECK(rig.stats().frames == frames);
	CHECK_FALSE(rig.window->secondsToNextTimer());
}

TEST_CASE("Morph: a focused text field never morphs") {
	Rig rig;
	auto field = std::make_unique<affresco::TextArea>();
	field->setMorphKey(10);
	field->setSize(100_px, 20_px);
	Panel& input = rig.window->root().addChild(std::move(field));
	rig.frame();
	rig.window->setFocus(&input);
	rig.morph().capture(MorphCause::Revision);
	input.setPosition(0_px, 100_px);
	rig.frame();
	CHECK(rig.stats().participants == 0);
	CHECK_FALSE(input.hasPresentation());
}

TEST_CASE("Morph: capture and one tick with 400 movers (measure)" * doctest::skip()) {
	using Steady = std::chrono::steady_clock;
	Rig rig;
	std::vector<Panel*> parts;
	parts.reserve(400);
	for(int row = 0; row < 20; ++row)
		for(int column = 0; column < 20; ++column)
			parts.push_back(&Rig::add(rig.window->root(), 100U + static_cast<std::uint64_t>(parts.size()),
			                          static_cast<float>(column) * 20.0f, static_cast<float>(row) * 15.0f, 10.0f));
	rig.frame();
	std::vector<double> captures;
	std::vector<double> ticks;
	captures.reserve(41);
	ticks.reserve(41);
	for(int run = 0; run < 41; ++run) {
		const float shift = run % 2 == 0 ? 5.0f : -5.0f;
		const auto before = Steady::now();
		rig.morph().capture(MorphCause::Revision);
		const auto captured = Steady::now();
		for(Panel* part : parts) part->setPosition(px(part->frame().left + shift), px(part->frame().top));
		rig.frame();
		rig.clock.advance(16.0);
		const auto tickStart = Steady::now();
		rig.window->render();
		const auto ticked = Steady::now();
		captures.push_back(std::chrono::duration<double, std::micro>(captured - before).count());
		ticks.push_back(std::chrono::duration<double, std::micro>(ticked - tickStart).count());
		rig.morph().settle();
		rig.frame();
	}
	std::ranges::sort(captures);
	std::ranges::sort(ticks);
	MESSAGE("morph, 400 movers: capture " << captures[20] << " us, one tick " << ticks[20] << " us (medians of "
	                                      << captures.size() << ")");
	CHECK(rig.stats().movers == 41 * 400);
}
