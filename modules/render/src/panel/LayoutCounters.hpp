#pragma once

/// @file
/// @brief detail::LayoutCounters: exact counts of the work a layout pass does, for tests that prove a pass costs what
/// moved. Off unless a test turns them on, so a pass pays one load and one branch per place counted.

#include <atomic>
#include <cstdint>

namespace affresco::detail {

/// @brief The work layout passes did since the counters were last reset.
struct LayoutCounters {
	std::uint64_t laidOut = 0;           ///< Panels laid out past Panel::layout()'s skip test.
	std::uint64_t visited = 0;           ///< Children visited by Panel::layoutChildren().
	std::uint64_t flexItems = 0;         ///< Children a stack measured into flexible items.
	std::uint64_t fullArranges = 0;      ///< Stacks arranged from scratch.
	std::uint64_t continuedArranges = 0; ///< Stacks that continued their last arrange (an edit at the end).
};

/// @brief Where layout counts, or null: a switch for tests, like the log sink (the one global that is documented). Set
/// and read on the main thread, where layout runs; atomic so that reading it is never a data race.
/// @return The switch.
inline std::atomic<LayoutCounters*>& layoutCounting() noexcept {
	static std::atomic<LayoutCounters*> counters{nullptr};
	return counters;
}

/// @brief The counters layout counts into now.
/// @return They, or null when nothing counts.
[[nodiscard]] inline LayoutCounters* layoutCounters() noexcept {
	return layoutCounting().load(std::memory_order_relaxed);
}

/// @brief Makes layout count into some counters, for as long as it lives (a test's scope).
class CountLayout {
public:
	/// @brief Starts counting into @p counters.
	/// @param counters Reset first; they must outlive this.
	explicit CountLayout(LayoutCounters& counters) noexcept {
		counters = {};
		layoutCounting().store(&counters, std::memory_order_relaxed);
	}
	/// @brief Stops counting.
	~CountLayout() { layoutCounting().store(nullptr, std::memory_order_relaxed); }
	CountLayout(const CountLayout&) = delete;
	CountLayout& operator=(const CountLayout&) = delete;
	CountLayout(CountLayout&&) = delete;
	CountLayout& operator=(CountLayout&&) = delete;
};

} // namespace affresco::detail
