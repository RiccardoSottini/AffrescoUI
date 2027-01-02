#pragma once

/// @file
/// Loop: where timers and deferred tasks run, and TaskLoop, one a program without a window turns by itself.

#include "affresco/core/Clock.hpp"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace affresco {

/// What runs a document's later work on the main thread: tasks after the current event, timers, and the clock they
/// read. A window is one, turned by the application; a program that draws nothing turns a TaskLoop. Main thread only.
class Loop {
public:
	virtual ~Loop() = default;

	Loop(const Loop&) = delete;
	Loop& operator=(const Loop&) = delete;
	Loop(Loop&&) = delete;
	Loop& operator=(Loop&&) = delete;

	/// The clock its timers read.
	/// @return It.
	[[nodiscard]] virtual const Clock& clock() const noexcept = 0;
	/// Runs a task once the current event has been fully delivered.
	/// @param task The work to run; it may defer more.
	virtual void defer(std::function<void()> task) = 0;
	/// Runs a task later.
	/// @param delayMs Milliseconds from now.
	/// @param task The work to run; it may set more timers.
	/// @return An id for cancelTimer(), never 0.
	virtual std::uint64_t setTimer(double delayMs, std::function<void()> task) = 0;
	/// Cancels a timer that hasn't run yet.
	/// @param id From setTimer(); unknown ids are ignored.
	virtual void cancelTimer(std::uint64_t id) = 0;

protected:
	Loop() = default;
};

/// A loop with no window: turn() runs what is due, and its owner decides when to turn it (a server between two
/// requests, a test after moving its clock).
class TaskLoop final : public Loop {
public:
	/// A loop on a clock.
	/// @param clock The clock; outlives this object.
	explicit TaskLoop(const Clock& clock) : clock_(clock) {}

	[[nodiscard]] const Clock& clock() const noexcept override { return clock_; }
	void defer(std::function<void()> task) override { deferred_.push_back(std::move(task)); }
	std::uint64_t setTimer(double delayMs, std::function<void()> task) override {
		const std::uint64_t id = next_++;
		timers_.emplace(id, Timer{clock_.seconds() + std::max(delayMs, 0.0) / 1000.0, std::move(task)});
		return id;
	}
	void cancelTimer(std::uint64_t id) override { timers_.erase(id); }

	/// Runs the timers due now, the earliest first, and then the deferred tasks, with those they defer. A timer set
	/// meanwhile waits for the next turn.
	void turn() {
		std::vector<std::pair<double, std::uint64_t>> due;
		for(const auto& [id, timer] : timers_)
			if(timer.due <= clock_.seconds()) due.emplace_back(timer.due, id);
		std::ranges::sort(due);
		for(const auto& [when, id] : due) {
			const auto timer = timers_.find(id);
			if(timer == timers_.end()) continue; // cancelled by an earlier one
			const std::function<void()> task = std::move(timer->second.task);
			timers_.erase(timer);
			task();
		}
		while(!deferred_.empty())
			for(const std::function<void()>& task : std::exchange(deferred_, {})) task();
	}

	/// How long until the next work is due.
	/// @return Seconds, 0 if some is due now, or std::nullopt if there is none.
	[[nodiscard]] std::optional<double> secondsToNext() const {
		if(!deferred_.empty()) return 0.0;
		std::optional<double> first;
		for(const auto& [id, timer] : timers_) first = std::min(first.value_or(timer.due), timer.due);
		if(!first) return std::nullopt;
		return std::max(*first - clock_.seconds(), 0.0);
	}

private:
	/// A timer that waits.
	struct Timer {
		double due;                 ///< The clock's seconds when it runs.
		std::function<void()> task; ///< The work.
	};
	const Clock& clock_;                          ///< See the constructor.
	std::uint64_t next_ = 1;                      ///< The next timer's id.
	std::map<std::uint64_t, Timer> timers_;       ///< The timers waiting, by id.
	std::vector<std::function<void()>> deferred_; ///< The tasks waiting.
};

} // namespace affresco
