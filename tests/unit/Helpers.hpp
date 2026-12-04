#pragma once

/// @file
/// @brief What several unit tests share: a small screen with permissions, a Channel kept in memory, an Executor
/// that runs posted tasks when a test asks, and the measures, waits and folder names that hold on a busy machine.

#include "../perf/InstructionCounter.hpp"

#include <affresco/core/Channel.hpp>
#include <affresco/core/Executor.hpp>
#include <affresco/core/Json.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <cstddef>
#include <deque>
#include <filesystem>
#include <functional>
#include <limits>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace affresco::test {

/// @brief A screen with three nodes and permissions: the studio changes anything and reviews; the agent may change
/// `#board` only; nobody may change `#statusBar`.
/// @return The document.
inline json permissionsScreen() {
	return json::parse(R"json({
		"format": "affrescoui-screen",
		"version": 2,
		"state": { "count": 0 },
		"permissions": {
			"allow": ["studio", "agent(#board)"],
			"deny": ["*(#statusBar)"],
			"reviewers": ["studio"]
		},
		"root": { "type": "panel", "id": "main", "children": [
			{ "type": "panel", "id": "board", "color": "#ffffff" },
			{ "type": "label", "id": "title", "text": "Tasks" },
			{ "type": "panel", "id": "statusBar", "color": "#202020" }
		] }
	})json");
}

/// @brief A Channel that keeps what is sent, for a test to read; receive() plays a message from the other end.
class MemoryChannel final : public Channel {
public:
	/// @brief Keeps a message.
	/// @param message The message.
	void send(std::string_view message) override { sent.push_back(json::parse(message)); }

	/// @brief Delivers a message as if the other end had sent it.
	/// @param line The message, without a line break.
	void receive(const std::string& line) { onMessage(line); }

	std::vector<json> sent; ///< Every message sent, parsed, oldest first.
};

/// @brief An Executor for tests without an Application: tasks wait until runPosted(). Main thread only.
class QueueExecutor final : public Executor {
public:
	/// @brief Keeps a task.
	/// @param task The task.
	void post(std::function<void()> task) override { tasks_.push_back(std::move(task)); }

	/// @brief Runs the tasks posted so far, and those they post.
	void runPosted() {
		while(!tasks_.empty()) {
			std::vector<std::function<void()>> tasks;
			tasks.swap(tasks_);
			for(auto& task : tasks) task();
		}
	}

private:
	std::vector<std::function<void()>> tasks_; ///< Posted, not yet run.
};

/// @brief Whether this build runs under a sanitizer, which checks memory or threads but slows the code down: timing
/// checks skip it. UndefinedBehaviorSanitizer, which barely slows anything, isn't counted: its timing checks keep
/// running.
/// @return True under AddressSanitizer or ThreadSanitizer (GCC or clang), or MemorySanitizer (clang).
constexpr bool underSanitizer() {
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
	return true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
	return true;
#else
	return false;
#endif
#else
	return false;
#endif
}

/// @brief Whether this build's times mean anything: an optimised build (NDEBUG) without a sanitizer. A Debug build,
/// such as the quality report's with coverage, runs several times slower.
/// @return true if a test may hold the build to a time.
constexpr bool timedBuild() {
#ifdef NDEBUG
	return !underSanitizer();
#else
	return false;
#endif
}

/// @brief The time limit of a test that checks its cost grows no faster than its size: the seconds given in an
/// optimised build, 24 times as many in a debug or sanitized one, which runs up to 40 times slower (where the cost the
/// test guards against takes many minutes).
/// @param seconds The limit in an optimised build.
/// @return The limit in this build.
constexpr double timeLimit(double seconds) {
#ifdef NDEBUG
	return underSanitizer() ? seconds * 24 : seconds;
#else
	return seconds * 24;
#endif
}

/// @brief How many times longer a piece of work takes at four times a size: about 4 when its cost follows the size,
/// 16 when it grows with its square. Each size takes the fastest of a few runs, and a loaded or instrumented machine
/// slows both sizes alike, so the ratio holds where a wall-clock limit fails.
/// @param seconds Runs the work at a size, and says how many seconds what it measures took.
/// @param size The larger size.
/// @param runs Runs at each size.
/// @return The larger size's time over the smaller's.
inline double growthOfFour(const std::function<double(std::size_t)>& seconds, std::size_t size, int runs = 3) {
	const auto fastest = [&](std::size_t at) {
		double best = std::numeric_limits<double>::max();
		for(int run = 0; run < runs; ++run) best = std::min(best, seconds(at));
		return std::max(best, 1e-9);
	};
	return fastest(size) / fastest(size / 4U);
}

/// @brief growthOfFour(), measured again, at most twice, while it isn't below a limit, keeping the lowest. A machine
/// busy for a moment (another job on a shared runner) gives one high ratio; work that grows faster than its size gives
/// a high one every time, so it still fails.
/// @param limit The ratio it must stay below.
/// @param seconds Runs the work at a size, and says how many seconds what it measures took.
/// @param size The larger size.
/// @param runs Runs at each size.
/// @return The lowest ratio measured.
inline double growthBelow(double limit, const std::function<double(std::size_t)>& seconds, std::size_t size,
                          int runs = 3) {
	double growth = growthOfFour(seconds, size, runs);
	for(int again = 0; again < 2 && growth >= limit; ++again)
		growth = std::min(growth, growthOfFour(seconds, size, runs));
	return growth;
}

/// @brief How long something takes, in seconds.
/// @param work It.
/// @return The seconds.
inline double secondsOf(const std::function<void()>& work) {
	const auto started = std::chrono::steady_clock::now();
	work();
	return std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
}

/// @brief What a piece of work costs, for growth checks (growthBelow(), growthOfFour()): the instructions the processor
/// retired doing it where the hardware counter can be read (InstructionCounter.hpp), else its seconds. Instructions
/// barely move on a busy machine, where seconds vary by 5 to 17%. Whether the counter is read is decided once per
/// process, so the two costs of one ratio are always in the same measure; never compare a cost with a fixed limit.
/// @param work It.
/// @return Its cost, in instructions or seconds.
inline double costOf(const std::function<void()>& work) {
	if(!affresco::perf::instructionCounterAvailable()) return secondsOf(work);
	const std::uint64_t before = affresco::perf::retiredInstructions().value_or(0U);
	work();
	const std::uint64_t after = affresco::perf::retiredInstructions().value_or(before);
	return static_cast<double>(after - before);
}

/// @brief Waits until a condition holds, checking it every millisecond at first and less often (up to every 20 ms) as
/// the wait goes on. The deadline is a hang guard: the wait returns as soon as the condition holds, so a generous one
/// costs nothing, and it is scaled by timeLimit() for slower builds.
/// @param done The condition, checked on the calling thread.
/// @param seconds The longest wait in an optimised build.
/// @return Whether the condition holds.
inline bool waitUntil(const std::function<bool()>& done, double seconds = 30.0) {
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::duration<double>(timeLimit(seconds));
	auto pause = std::chrono::milliseconds(1);
	while(!done()) {
		if(std::chrono::steady_clock::now() >= deadline) return done();
		std::this_thread::sleep_for(pause);
		pause = std::min(pause * 2, std::chrono::milliseconds(20));
	}
	return true;
}

/// @brief The deadline of a wait that ends as soon as its condition holds (an executor's pump). One of a second or
/// more is a hang guard: timeLimit()'s longer one in a Debug or sanitized build, where tasks run many times slower.
/// A shorter one is a window a test watches to see that nothing more comes, and stays as given.
/// @param wait The deadline in an optimised build.
/// @return The deadline in this build.
inline std::chrono::milliseconds scaledWait(std::chrono::milliseconds wait) {
	if(wait < std::chrono::seconds(1)) return wait;
	return std::chrono::milliseconds(static_cast<std::int64_t>(timeLimit(static_cast<double>(wait.count()))));
}

/// @brief An Executor any thread may post to, whose tasks the test's thread runs while it waits for a condition. The
/// command, board, network and agent tests share it; a test file may still keep its own.
class PumpedExecutor : public Executor {
public:
	/// @brief When the condition is asked.
	enum class Check : std::uint8_t {
		AfterBatch, ///< After every task posted so far has run (and before those they post).
		AfterTask,  ///< After each task: what was posted after the one that made it hold waits for the next pump.
	};

	/// @brief An executor that asks its condition after each batch, or after each task.
	/// @param check When the condition is asked.
	explicit PumpedExecutor(Check check = Check::AfterBatch) : check_(check) {}

	/// @brief Keeps a task (from any thread).
	/// @param task The task.
	void post(std::function<void()> task) override {
		{
			const std::scoped_lock lock(mutex_);
			tasks_.push_back(std::move(task));
		}
		posted_.notify_all();
	}

	/// @brief Runs the tasks posted, and those they post, until a condition holds.
	/// @param done The condition; none to run only what is posted already (and what that posts).
	/// @param limit The longest to wait in an optimised build; one of a second or more is longer in a slower build
	/// (scaledWait()).
	/// @return Whether the condition holds (with no condition, true once nothing is left to run).
	bool pumpUntil(const std::function<bool()>& done = {}, std::chrono::milliseconds limit = std::chrono::seconds(10)) {
		const auto end = std::chrono::steady_clock::now() + scaledWait(limit);
		while(!done || !done()) {
			std::deque<std::function<void()>> tasks;
			{
				std::unique_lock lock(mutex_);
				if(!done && tasks_.empty()) return true;
				if(!posted_.wait_until(lock, end, [this] { return !tasks_.empty(); })) return done();
				if(check_ == Check::AfterTask) {
					tasks.push_back(std::move(tasks_.front()));
					tasks_.pop_front();
				} else tasks.swap(tasks_);
			}
			for(const auto& task : tasks) task();
		}
		return true;
	}

	/// @brief The same as pumpUntil(), under the name the network and agent tests use.
	/// @param done The condition.
	/// @param limit The longest to wait in an optimised build (scaledWait()).
	/// @return Whether the condition holds.
	bool runUntil(const std::function<bool()>& done, std::chrono::milliseconds limit = std::chrono::seconds(10)) {
		return pumpUntil(done, limit);
	}

	/// @brief Runs what is posted within a short time (to see that nothing more comes).
	/// @param time How long.
	void runFor(std::chrono::milliseconds time) {
		static_cast<void>(pumpUntil([] { return false; }, time));
	}

private:
	Check check_ = Check::AfterBatch;              ///< When the condition is asked.
	std::mutex mutex_;                             ///< Guards tasks_.
	std::condition_variable posted_;               ///< Told when a task comes.
	std::deque<std::function<void()>> tasks_ = {}; ///< The tasks not run yet.
};

/// @brief A path under the system's temporary folder that no other test, and no other process, uses: the prefix, the
/// process's id, a count of the names made and the steady clock. Two runs of the tests at once never share a folder.
/// @param prefix What the folder is for, e.g. "affrescoui-history-test".
/// @return The path; nothing is created.
inline std::filesystem::path uniqueTemporaryPath(std::string_view prefix) {
	static std::atomic<std::uint64_t> count = 0;
#ifdef _WIN32
	const auto process = static_cast<std::int64_t>(_getpid());
#else
	const auto process = static_cast<std::int64_t>(getpid());
#endif
	return std::filesystem::temp_directory_path() /
	       (std::string(prefix) + "-" + std::to_string(process) + "-" + std::to_string(count++) + "-" +
	        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
}

/// @brief Turns verify mode on or off for the runtimes made next: each reads AFFRESCOUI_VERIFY_UPDATES as it starts.
/// @param on Whether it is on.
inline void verifyNextRuntimes(bool on) {
#ifdef _WIN32
	_putenv_s("AFFRESCOUI_VERIFY_UPDATES", on ? "1" : ""); // an empty value unsets it
#else
	if(on) ::setenv("AFFRESCOUI_VERIFY_UPDATES", "1", 1);
	else ::unsetenv("AFFRESCOUI_VERIFY_UPDATES");
#endif
}

} // namespace affresco::test
