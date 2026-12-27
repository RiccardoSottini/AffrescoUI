/// @file
/// OAuthTimer (OAuthTimer.hpp) in the browser build, which has no threads: each task waits on a timeout of the page.

#include "oauth/OAuthTimer.hpp"

#include <emscripten/eventloop.h>

#include <algorithm>
#include <utility>

namespace affresco::net {

namespace {

/// The longest timeout given to the page: it keeps the delay in 32 bits, and runs a longer one at once.
constexpr std::chrono::milliseconds longestTimeout = std::chrono::hours{24};

/// What a timeout of the page calls when it is due.
using Due = std::function<void()>;

/// Calls what a timeout holds, and frees it.
/// @param due The Due, owned.
void onTimeout(void* due) {
	const std::unique_ptr<Due> owned(static_cast<Due*>(due));
	(*owned)();
}

} // namespace

OAuthTimer::OAuthTimer(Executor& executor) : executor_(executor) {} // thread_ never starts

OAuthTimer::~OAuthTimer() = default; // alive_ goes with it: its timeouts still due do nothing

OAuthTimer::Id OAuthTimer::after(std::chrono::milliseconds delay, std::function<void()> task) {
	const Id id = next_++;
	waiting_.emplace(id, Waiting{std::chrono::steady_clock::now() + delay, std::move(task)});
	arm(id);
	return id;
}

void OAuthTimer::arm(Id id) {
	const auto found = waiting_.find(id);
	if(found == waiting_.end()) return; // cancelled
	const auto left =
	    std::chrono::ceil<std::chrono::milliseconds>(found->second.due - std::chrono::steady_clock::now());
	const auto wait = std::clamp(left, std::chrono::milliseconds{0}, longestTimeout);
	auto due = std::make_unique<Due>([this, alive = std::weak_ptr<bool>(alive_), id, last = left <= wait] {
		if(alive.expired()) return;
		if(!last) return arm(id); // a delay longer than a timeout can be: the rest of it
		// Posted, as on a desktop: the task runs in the loop's turn, and a cancel() before it still stops it
		executor_.post([this, alive, id] {
			if(alive.expired()) return;
			const auto ready = waiting_.find(id);
			if(ready == waiting_.end()) return;
			const std::function<void()> task = std::move(ready->second.task);
			waiting_.erase(ready);
			task();
		});
	});
	emscripten_set_timeout(onTimeout, static_cast<double>(wait.count()), due.release());
}

void OAuthTimer::cancel(Id id) { waiting_.erase(id); }

} // namespace affresco::net
