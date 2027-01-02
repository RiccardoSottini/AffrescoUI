#pragma once

/// @file
/// format::Scheduler: what a document runs later, on its loop's clock: "after", "debounce" and "animate" steps, and
/// tasks deferred to the end of the event.

#include "affresco/core/Json.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>

namespace affresco::format {

struct Engine;

/// Everything the runtime runs later, on its loop's timers and clock.
///
/// Invariants: every timer it sets is known to it (the debounces, the animations and the one-off timers), or to who
/// asked for a repeating one, until it runs or is cancelled, so cancelAll() leaves nothing on the loop that points at
/// the runtime; deferred tasks do nothing once the runtime is gone. Nothing is scheduled before the runtime has a loop.
/// Callers: the steps, the updates, and what an interface moves (Motion). Main thread only.
class Scheduler {
public:
	/// A scheduler for an engine.
	/// @param engine The runtime; outlives this object.
	explicit Scheduler(Engine& engine) : engine_(engine) {}

	static constexpr double maxDelayMs = 2147483647.0; ///< The longest delay, about 24.8 days (as in web browsers).
	static constexpr std::size_t maxWaiting = 10000;   ///< One-off timers waiting at once.

	Scheduler(const Scheduler&) = delete;
	Scheduler& operator=(const Scheduler&) = delete;
	Scheduler(Scheduler&&) = delete;
	Scheduler& operator=(Scheduler&&) = delete;
	~Scheduler() = default;

	/// Runs a task after the current event (Loop::defer), unless the runtime is gone by then: the loop
	/// can't cancel what it has deferred.
	/// @param task The work.
	void defer(std::function<void()> task) const;
	/// Sets a timer that runs once, kept until it runs (cancelOnce() and cancelAll() cancel it).
	/// @param delayMs Milliseconds from now.
	/// @param task The work.
	/// @return An id for cancelOnce().
	std::uint64_t once(double delayMs, std::function<void()> task);
	/// How many timers once() set are waiting.
	/// @return Their number, at most a few more than maxWaiting.
	[[nodiscard]] std::size_t waiting() const noexcept { return once_.size(); }
	/// Cancels a timer once() set, unless it has run or is running.
	/// @param id From once().
	void cancelOnce(std::uint64_t id);
	/// Runs a task after a delay, unless it is scheduled again under the same key before then.
	/// @param key What it is (the step's place and its sender).
	/// @param delayMs Milliseconds from now.
	/// @param task The work.
	void debounce(const std::string& key, double delayMs, std::function<void()> task);
	/// Moves a number in the state to a target, one frame at a time, replacing an animation of the same path.
	/// @param pointer The state path.
	/// @param from Where it starts.
	/// @param to Where it ends.
	/// @param ms How long it takes.
	/// @param easing "linear", "in", "out" or "inOut".
	/// @param where The step's place: a frame that can't write the path (a revision changed the state) stops the
	/// animation and is reported with it.
	void animate(const json::json_pointer& pointer, double from, const json& to, double ms, std::string easing,
	             std::string where);

	/// Sets the next timer of a repeating task, returning its id.
	using Rearm = std::function<std::uint64_t(double delayMs)>;
	/// Sets a timer whose task can set the next one, again and again: the timer owns the task, which holds
	/// itself weakly, as a strong reference to itself would never be freed.
	/// @param delayMs Milliseconds from now.
	/// @param tick The work; gets a function that sets its next timer and returns its id.
	/// @return The first timer.
	std::uint64_t repeating(double delayMs, std::function<void(const Rearm& rearm)> tick);

	/// Cancels every timer it set, and makes its deferred tasks do nothing (~Runtime).
	void cancelAll();

private:
	Engine& engine_;                                  ///< The runtime.
	std::map<std::string, std::uint64_t> debounces_;  ///< "debounce" steps waiting, by place.
	std::map<std::string, std::uint64_t> animations_; ///< "animate" steps running, by state pointer.
	std::set<std::uint64_t> once_;                    ///< "after", "focus" and "scrollTo" timers waiting.
	/// Cleared by cancelAll(): the tasks deferred on the loop then do nothing.
	std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

} // namespace affresco::format
