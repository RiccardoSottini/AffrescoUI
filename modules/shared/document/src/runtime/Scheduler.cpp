/// @file
/// format::Scheduler: timers, animations, debounces, transitions and deferred tasks.

#include "Scheduler.hpp"
#include "BuildLimits.hpp"
#include "Engine.hpp"

#include <algorithm>
#include <string_view>
#include <utility>

namespace affresco::format {

void Scheduler::defer(std::function<void()> task) const {
	engine_.loop->defer([alive = alive_, task = std::move(task)] {
		if(*alive) task();
	});
}

std::uint64_t Scheduler::once(double delayMs, std::function<void()> task) {
	const auto id = std::make_shared<std::uint64_t>(); // known once set, before it can run
	*id = engine_.loop->setTimer(delayMs, [this, id, task = std::move(task)] {
		once_.erase(*id);
		task();
	});
	once_.insert(*id);
	return *id;
}

void Scheduler::cancelOnce(std::uint64_t id) {
	if(once_.erase(id) != 0) engine_.loop->cancelTimer(id); // a timer that runs is no longer in once_
}

void Scheduler::debounce(const std::string& key, double delayMs, std::function<void()> task) {
	Loop& loop = *engine_.loop;
	if(const auto it = debounces_.find(key); it != debounces_.end()) loop.cancelTimer(it->second);
	// NOLINTNEXTLINE(bugprone-exception-escape): only copying the captures can throw, if memory runs out
	debounces_[key] = loop.setTimer(delayMs, [this, key, task = std::move(task)] {
		debounces_.erase(key);
		task();
	});
}

std::uint64_t Scheduler::repeating(double delayMs, std::function<void(const Rearm&)> tick) {
	const auto task = std::make_shared<std::function<void()>>();
	*task = [this, tick = std::move(tick), weak = std::weak_ptr(task)] {
		const Rearm rearm = [this, &weak](double ms) {
			return engine_.loop->setTimer(ms, [self = weak.lock()] { (*self)(); });
		};
		tick(rearm);
	};
	return engine_.loop->setTimer(delayMs, [task] { (*task)(); });
}

// A number in the state moves to "to" over "ms", one frame at a time
void Scheduler::animate(const json::json_pointer& pointer, double from, const json& to, double ms, std::string easing,
                        std::string where) {
	const std::string key = pointer.to_string();
	if(const auto it = animations_.find(key); it != animations_.end()) engine_.loop->cancelTimer(it->second);
	const double start = engine_.now();
	KeptAuthority authority = keptAuthority(engine_);
	const MarkedReads* read = engine_.document.marked();
	const bool marked = read && read->any;          // whether another device's words say where it goes
	if(authority.who) authority.who->run = nullptr; // a run is judged where its steps end, not at each frame
	// NOLINTNEXTLINE(bugprone-exception-escape): only copying the captures can throw, if memory runs out
	animations_[key] = repeating(frameMs, [this, pointer, key, from, to, ms, start, authority, marked,
	                                       easing = std::move(easing), where = std::move(where)](const Rearm& rearm) {
		const AuthorityScope holder(engine_, authority);
		MarkedReads reads{.marks = &engine_.deviceWrites.marks(), .any = marked};
		const DocumentContext::MarkedScope told(engine_.document, &reads);
		const double progress = std::min((engine_.now() - start) * 1000.0 / ms, 1.0);
		try {
			statePlace(engine_.versions.state(), pointer, where) =
			    progress >= 1.0 ? to : json(from + (to.get<double>() - from) * ease(easing, progress));
		} catch(const DocumentError& error) { // not thrown out of the timer, into the event loop
			animations_.erase(key);
			engine_.report(error.what());
			return;
		}
		engine_.document.markStateChanged(pointer);
		engine_.requestStateUpdate();
		if(progress < 1.0) animations_[key] = rearm(frameMs);
		else animations_.erase(key);
	});
}

void Scheduler::cancelAll() {
	*alive_ = false; // the loop may still run the tasks deferred for this runtime
	Loop* loop = engine_.loop;
	if(!loop) return;
	// The timers point at the runtime: stop them, or the loop would run them on freed memory
	for(const auto& [place, timer] : debounces_) loop->cancelTimer(timer);
	for(const auto& [pointer, timer] : animations_) loop->cancelTimer(timer);
	for(const std::uint64_t timer : once_) loop->cancelTimer(timer);
}

} // namespace affresco::format
