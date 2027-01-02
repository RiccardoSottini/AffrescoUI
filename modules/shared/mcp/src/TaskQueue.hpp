#pragma once

/// @file
/// An Executor of its own, for the channels' readers: the tasks they post run on the thread that serves the queue.

#include <affresco/core/Executor.hpp>

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <utility>

namespace affresco::mcp {

/// Tasks posted from any thread, run in order by the one that calls serve().
class TaskQueue final : public Executor {
public:
	/// Adds a task.
	/// @param task What to run.
	void post(std::function<void()> task) override {
		const std::scoped_lock lock(mutex_);
		tasks_.push_back(std::move(task));
		changed_.notify_one();
	}

	/// Runs the tasks, waiting for more, until stop() is called; those posted before it still run.
	void serve() {
		std::unique_lock lock(mutex_);
		while(true) {
			changed_.wait(lock, [this] { return stopped_ || !tasks_.empty(); });
			if(tasks_.empty()) return;
			const std::function<void()> task = std::move(tasks_.front());
			tasks_.pop_front();
			lock.unlock();
			task();
			lock.lock();
		}
	}

	/// Makes serve() return once the tasks already posted have run.
	void stop() {
		const std::scoped_lock lock(mutex_);
		stopped_ = true;
		changed_.notify_all();
	}

private:
	std::mutex mutex_;                        ///< Guards the rest.
	std::condition_variable changed_;         ///< Notified of a task, and of stop().
	std::deque<std::function<void()>> tasks_; ///< Not run yet, in order.
	bool stopped_ = false;                    ///< Whether stop() was called.
};

} // namespace affresco::mcp
