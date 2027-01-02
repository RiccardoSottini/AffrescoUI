#pragma once

/// @file
/// The threads handlers run on, and the order of what one connection is told.

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace affresco::http {

/// Something to run.
using Task = std::function<void()>;

/// A few threads that run tasks, the first given first. A task that throws is logged, and ends nothing else.
class Pool {
public:
	/// Starts the threads.
	/// @param threads How many; at least one.
	explicit Pool(std::size_t threads);
	/// Waits for the tasks that run, and drops those that wait.
	~Pool() { stop(); }
	Pool(const Pool&) = delete;
	Pool& operator=(const Pool&) = delete;
	Pool(Pool&&) = delete;
	Pool& operator=(Pool&&) = delete;

	/// Runs a task on one of the threads. Its caller bounds how many there are.
	/// @param task The task.
	void post(Task task);
	/// Waits for the tasks that run, drops those that wait, and takes no more.
	void stop();
	/// Whether no task runs or waits.
	/// @return true if so.
	[[nodiscard]] bool idle() const;

private:
	/// Runs tasks until stop().
	void work();

	mutable std::mutex mutex_;         ///< Guards what follows.
	std::condition_variable ready_;    ///< Announces a task, or the end.
	std::deque<Task> tasks_;           ///< Waiting.
	std::size_t running_ = 0;          ///< Those that run.
	bool stopped_ = false;             ///< stop() was called.
	std::vector<std::thread> threads_; ///< They.
};

/// Tasks that run one at a time and in order, on a pool's threads. Held by shared pointers: it lives while one runs.
class Strand : public std::enable_shared_from_this<Strand> {
public:
	/// On a pool.
	/// @param pool It; outlives every task.
	explicit Strand(Pool& pool) : pool_(pool) {}

	/// Runs a task after those posted before.
	/// @param task The task.
	/// @return How many wait now, this one included.
	std::size_t post(Task task);
	/// How many wait.
	/// @return The count.
	[[nodiscard]] std::size_t waiting() const;
	/// Calls something once when few enough tasks wait again. On the thread that ran the last of the others.
	/// @param few How many are few enough.
	/// @param task What to call; at once if few enough wait already.
	void whenFewer(std::size_t few, Task task);

private:
	/// Runs some of the tasks, then lets others have the thread.
	void run();

	Pool& pool_;               ///< See the constructor.
	mutable std::mutex mutex_; ///< Guards what follows.
	std::vector<Task> tasks_;  ///< In order; those before next_ ran.
	std::size_t next_ = 0;     ///< See tasks_.
	bool running_ = false;     ///< run() is posted, or runs.
	std::size_t few_ = 0;      ///< See whenFewer().
	Task fewer_;               ///< See whenFewer(); empty for none.
};

} // namespace affresco::http
