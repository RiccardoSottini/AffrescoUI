#pragma once

/// @file
/// detail::PaintCounters: exact counts of what refreshing the retained geometry did, for tests that prove a
/// frame records only what changed (a morph's offsets move drawings, never record them). Off unless a test turns them
/// on, so a refresh pays one load and one branch per place counted.

#include <atomic>
#include <cstdint>

namespace affresco::detail {

/// What refreshing the retained geometry did since the counters were last reset.
struct PaintCounters {
	std::uint64_t recorded = 0; ///< Panels recorded (paint() and paintOver() called).
	std::uint64_t moved = 0;    ///< Panels whose drawing was kept and only moved on screen.
};

/// Where refreshing counts, or null: a switch for tests, like detail::layoutCounting(). Set and read on the main
/// thread; atomic so that reading it is never a data race.
/// @return The switch.
inline std::atomic<PaintCounters*>& paintCounting() noexcept {
	static std::atomic<PaintCounters*> counters{nullptr};
	return counters;
}

/// The counters refreshing counts into now.
/// @return They, or null when nothing counts.
[[nodiscard]] inline PaintCounters* paintCounters() noexcept { return paintCounting().load(std::memory_order_relaxed); }

/// Makes refreshing count into some counters, for as long as it lives (a test's scope).
class CountPaint {
public:
	/// Starts counting into @p counters.
	/// @param counters Reset first; they must outlive this.
	explicit CountPaint(PaintCounters& counters) noexcept {
		counters = {};
		paintCounting().store(&counters, std::memory_order_relaxed);
	}
	/// Stops counting.
	~CountPaint() { paintCounting().store(nullptr, std::memory_order_relaxed); }
	CountPaint(const CountPaint&) = delete;
	CountPaint& operator=(const CountPaint&) = delete;
	CountPaint(CountPaint&&) = delete;
	CountPaint& operator=(CountPaint&&) = delete;
};

} // namespace affresco::detail
