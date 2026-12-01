/// @file
/// @brief Unit tests for detail::ShrinkAfterPeak: the renderer's per-frame buffers give back what a peak left them
/// once frames stay under a quarter of the capacity for a while, and keep it otherwise.

#include "detail/ShrinkAfterPeak.hpp"

#include <doctest/doctest.h>

#include <cstddef>
#include <optional>
#include <vector>

using namespace affresco;

namespace {

constexpr std::size_t peak = 100000; ///< A capacity a peak left.

/// @brief Notes the same use for a number of frames.
/// @param shrink The decider.
/// @param used The use.
/// @param frames How many frames.
/// @return The last decision.
std::optional<std::size_t> noteFrames(detail::ShrinkAfterPeak& shrink, std::size_t used, std::size_t frames) {
	std::optional<std::size_t> decision;
	for(std::size_t frame = 0; frame < frames; ++frame) {
		decision = shrink.note(used, peak);
		if(decision && frame + 1 < frames) return std::nullopt; // too early
	}
	return decision;
}

} // namespace

TEST_CASE("shrink after peak: quiet frames shrink to the most they used, on the sixtieth") {
	detail::ShrinkAfterPeak shrink;
	CHECK_FALSE(noteFrames(shrink, 1000, detail::ShrinkAfterPeak::quietFrames - 1));
	CHECK(shrink.note(2000, peak) == 2000);
	CHECK_FALSE(shrink.note(1000, peak)); // counting starts again
}

TEST_CASE("shrink after peak: a frame using a quarter or more starts the count again") {
	detail::ShrinkAfterPeak shrink;
	CHECK_FALSE(noteFrames(shrink, 1000, 59));
	CHECK_FALSE(shrink.note(peak / 4, peak));
	CHECK_FALSE(noteFrames(shrink, 10, 59));
	CHECK(shrink.note(10, peak) == 10); // not the 1000 from before the busy frame
}

TEST_CASE("shrink after peak: small buffers are kept, empty ones too") {
	detail::ShrinkAfterPeak shrink;
	for(int frame = 0; frame < 200; ++frame) {
		CHECK_FALSE(shrink.note(0, detail::ShrinkAfterPeak::smallestShrunk - 1));
		CHECK_FALSE(shrink.note(0, 0));
	}
}

TEST_CASE("shrink after peak: a buffer emptied with a capacity keeps no elements and that capacity") {
	std::vector<int> buffer(peak, 7);
	detail::emptyWithCapacity(buffer, 300);
	CHECK(buffer.empty());
	CHECK(buffer.capacity() >= 300);
	CHECK(buffer.capacity() < peak);
}
