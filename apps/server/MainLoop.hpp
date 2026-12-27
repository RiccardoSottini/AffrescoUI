#pragma once

/// @file
/// server::MainLoop: the main thread's queue of tasks, and its waits.

#include <affresco/core/Executor.hpp>

#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <utility>

namespace affresco::server {

/// Tasks posted from any thread, run in order on the thread that runs the loop.
class MainLoop final : public Executor {
public:
	/// Queues a task.
	/// @param task The task.
	void post(std::function<void()> task) override {
		{
			const std::scoped_lock lock(mutex_);
			tasks_.push_back(std::move(task));
		}
		ready_.notify_one();
	}
	/// Runs the tasks there are, waiting for the first if there is none.
	/// @param wait How long to wait at most; std::nullopt: until one comes.
	/// @return false once stop() was called.
	bool turn(std::optional<std::chrono::milliseconds> wait) {
		std::deque<std::function<void()>> now;
		{
			std::unique_lock lock(mutex_);
			const auto woken = [this] { return stopped_ || !tasks_.empty(); };
			if(wait) ready_.wait_for(lock, *wait, woken);
			else ready_.wait(lock, woken);
			if(stopped_) return false;
			now.swap(tasks_);
		}
		for(const std::function<void()>& task : now) task();
		return true;
	}
	/// Makes turn() return false.
	void stop() {
		{
			const std::scoped_lock lock(mutex_);
			stopped_ = true;
		}
		ready_.notify_one();
	}

private:
	std::mutex mutex_;                        ///< Guards what follows.
	std::condition_variable ready_;           ///< Signalled on post() and stop().
	std::deque<std::function<void()>> tasks_; ///< Waiting.
	bool stopped_ = false;                    ///< See stop().
};

} // namespace affresco::server
