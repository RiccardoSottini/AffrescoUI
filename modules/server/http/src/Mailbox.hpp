#pragma once

/// @file
/// What other threads have the loop's thread do, and what a socket or a stream has waiting to be sent.

#include "Pool.hpp"
#include "Sockets.hpp"

#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::http {

/// Tasks for the loop's thread. It may outlive the loop: then nothing runs them.
class Mailbox {
public:
	/// Has the loop's thread run a task. From any thread.
	/// @param task The task.
	void post(Task task) {
		bool first = false;
		{
			const std::scoped_lock lock(mutex_);
			if(closed_) return;
			first = tasks_.empty();
			tasks_.push_back(std::move(task));
		}
		if(first) waker_.wake(); // the loop takes them all at once
	}
	/// Takes the tasks there are. On the loop's thread.
	/// @return They.
	[[nodiscard]] std::vector<Task> take() {
		waker_.clear();
		const std::scoped_lock lock(mutex_);
		return std::exchange(tasks_, {});
	}
	/// Takes no more tasks, and drops those there are.
	void close() {
		std::vector<Task> dropped;
		const std::scoped_lock lock(mutex_);
		closed_ = true;
		dropped.swap(tasks_);
	}
	/// The handle to wait on.
	/// @return It.
	[[nodiscard]] Handle handle() const noexcept { return waker_.handle(); }

private:
	Waker waker_;             ///< Wakes the loop.
	std::mutex mutex_;        ///< Guards what follows.
	std::vector<Task> tasks_; ///< In order.
	bool closed_ = false;     ///< See close().
};

/// What a socket or a stream has waiting to be sent, written by any thread and emptied by the loop's.
class Outbox {
public:
	/// For a connection.
	/// @param mailbox Tells the loop.
	/// @param most The most bytes that may wait.
	/// @param flush What the loop does when there is something to send, or the end.
	Outbox(std::shared_ptr<Mailbox> mailbox, std::size_t most, Task flush)
	    : mailbox_(std::move(mailbox)), most_(most), flush_(std::move(flush)) {}

	/// Adds bytes.
	/// @param bytes They.
	/// @param last Whether nothing follows.
	/// @return false if it has ended, or too much waits: then the connection is cut.
	bool put(std::string_view bytes, bool last = false) {
		bool tell = false, fits = false;
		{
			const std::scoped_lock lock(mutex_);
			if(ended_) return false;
			fits = waiting_.size() + leaving_ + bytes.size() <= most_;
			if(fits) waiting_ += bytes;
			else cut_ = true;
			ended_ = last || !fits;
			tell = !std::exchange(told_, true);
		}
		if(tell) mailbox_->post(flush_);
		return fits;
	}
	/// Takes what waits. On the loop's thread.
	/// @param cut Set when the connection is to be cut.
	/// @param last Set when nothing follows.
	/// @return The bytes.
	[[nodiscard]] std::string take(bool& cut, bool& last) {
		const std::scoped_lock lock(mutex_);
		told_ = false;
		cut = cut_;
		last = ended_;
		leaving_ += waiting_.size();
		return std::exchange(waiting_, std::string());
	}
	/// Says that bytes taken have left. On the loop's thread.
	/// @param bytes How many.
	void left(std::size_t bytes) {
		const std::scoped_lock lock(mutex_);
		leaving_ -= bytes < leaving_ ? bytes : leaving_;
	}
	/// Ends it: nothing more is taken in.
	void end() {
		const std::scoped_lock lock(mutex_);
		ended_ = true;
	}
	/// Whether it takes bytes.
	/// @return true if so.
	[[nodiscard]] bool open() const {
		const std::scoped_lock lock(mutex_);
		return !ended_;
	}

private:
	std::shared_ptr<Mailbox> mailbox_; ///< See the constructor.
	std::size_t most_;                 ///< See the constructor.
	Task flush_;                       ///< See the constructor.
	mutable std::mutex mutex_;         ///< Guards what follows.
	std::string waiting_;              ///< Bytes not taken yet.
	std::size_t leaving_ = 0;          ///< Bytes taken that haven't left.
	bool told_ = false;                ///< The loop knows that there is something.
	bool ended_ = false;               ///< Nothing more is taken in.
	bool cut_ = false;                 ///< Too much waited.
};

} // namespace affresco::http
