/// @file
/// The threads handlers run on.

#include "Pool.hpp"

#include <affresco/core/Log.hpp>

#include <algorithm>
#include <exception>
#include <string>
#include <utility>

namespace affresco::http {

namespace {

/// Runs a task; what it throws is logged.
/// @param task The task.
void runLogged(const Task& task) {
	try {
		task();
	} catch(const std::exception& error) {
		log(LogLevel::Error, std::string("http: a handler failed: ") + error.what());
	} catch(...) { // whatever a handler throws, the others go on
		log(LogLevel::Error, "http: a handler failed");
	}
}

} // namespace

Pool::Pool(std::size_t threads) {
	threads_.reserve(std::max<std::size_t>(threads, 1));
	while(threads_.size() < threads_.capacity()) threads_.emplace_back([this] { work(); });
}

void Pool::post(Task task) {
	{
		const std::scoped_lock lock(mutex_);
		if(stopped_) return;
		tasks_.push_back(std::move(task));
	}
	ready_.notify_one();
}

void Pool::stop() {
	std::deque<Task> dropped; // destroyed after the lock: what a task holds may do anything as it goes
	{
		const std::scoped_lock lock(mutex_);
		stopped_ = true;
		dropped.swap(tasks_);
	}
	ready_.notify_all();
	for(std::thread& thread : threads_)
		if(thread.joinable()) thread.join();
}

bool Pool::idle() const {
	const std::scoped_lock lock(mutex_);
	return tasks_.empty() && running_ == 0;
}

void Pool::work() {
	for(;;) {
		Task task;
		{
			std::unique_lock lock(mutex_);
			ready_.wait(lock, [this] { return stopped_ || !tasks_.empty(); });
			if(stopped_) return;
			task = std::move(tasks_.front());
			tasks_.pop_front();
			++running_;
		}
		runLogged(task);
		task = nullptr; // before it counts as done: what it holds may be what somebody waits for
		const std::scoped_lock lock(mutex_);
		--running_;
	}
}

std::size_t Strand::post(Task task) {
	std::size_t waiting = 0;
	bool start = false;
	{
		const std::scoped_lock lock(mutex_);
		tasks_.push_back(std::move(task));
		waiting = tasks_.size() - next_;
		start = !std::exchange(running_, true);
	}
	if(start) pool_.post([self = shared_from_this()] { self->run(); });
	return waiting;
}

std::size_t Strand::waiting() const {
	const std::scoped_lock lock(mutex_);
	return tasks_.size() - next_;
}

void Strand::whenFewer(std::size_t few, Task task) {
	{
		const std::scoped_lock lock(mutex_);
		if(tasks_.size() - next_ > few) {
			few_ = few;
			fewer_ = std::move(task);
			return;
		}
	}
	task();
}

void Strand::run() {
	constexpr int most = 16; // in a row, before another connection's turn
	for(int i = 0; i < most; ++i) {
		Task task, fewer;
		{
			const std::scoped_lock lock(mutex_);
			if(next_ == tasks_.size()) {
				tasks_ = std::vector<Task>(); // a quiet connection holds nothing
				next_ = 0;
				running_ = false;
				return;
			}
			task = std::move(tasks_[next_++]);
			if(fewer_ && tasks_.size() - next_ <= few_) fewer = std::exchange(fewer_, nullptr);
		}
		if(fewer) fewer();
		runLogged(task);
	}
	{
		const std::scoped_lock lock(mutex_);
		tasks_.erase(tasks_.begin(), tasks_.begin() + static_cast<std::ptrdiff_t>(next_));
		next_ = 0;
	}
	pool_.post([self = shared_from_this()] { self->run(); });
}

} // namespace affresco::http
