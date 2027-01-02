/// @file
/// The stdio transport, and a thread per call (Stdio.hpp).

#include "affresco/mcp/Stdio.hpp"

#include "TaskQueue.hpp"

#include <affresco/channel/Channels.hpp>
#include <affresco/core/Log.hpp>

#include <condition_variable>
#include <exception>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>

namespace affresco::mcp {

/// What the threads share.
struct CallThreads::State {
	std::mutex mutex;              ///< Guards running.
	std::condition_variable ended; ///< Notified as a thread ends.
	std::size_t running = 0;       ///< How many run.
};

CallThreads::CallThreads() : state_(std::make_shared<State>()) {}

CallThreads::~CallThreads() {
	std::unique_lock lock(state_->mutex);
	state_->ended.wait(lock, [this] { return state_->running == 0; });
}

void CallThreads::run(std::function<void()> work) {
	{
		const std::scoped_lock lock(state_->mutex);
		++state_->running;
	}
	const auto ended = [](State& state) {
		const std::scoped_lock lock(state.mutex);
		--state.running;
		state.ended.notify_all();
	};
	try {
		std::thread([state = state_, ended, work = std::move(work)] mutable {
			try {
				work();
			} catch(const std::exception& failure) {
				log(LogLevel::Error, std::string("AffrescoUI: a call failed: ") + failure.what());
			}
			work = nullptr; // what it holds goes before the wait for it ends
			ended(*state);
		}).detach();
	} catch(const std::system_error& failure) {
		ended(*state_);
		log(LogLevel::Error, std::string("AffrescoUI: no thread for a call: ") + failure.what());
	}
}

/// The channel and its queue.
struct Stdio::Impl {
	TaskQueue& queue;              ///< Where the messages come in.
	channel::StdioChannel channel; ///< stdin and stdout.

	/// Opens the channel.
	/// @param tasks Its queue.
	explicit Impl(TaskQueue& tasks) : queue(tasks), channel(tasks) {}
};

namespace {

/// Makes the queue the channel's reader posts to. The reader can't be stopped while it waits for stdin, so what it
/// posts to is never destroyed: one queue for the process, as there is one stdin.
/// @return The queue.
TaskQueue& stdinQueue() {
	// NOLINTNEXTLINE(cppcoreguidelines-owning-memory): kept for the reader, which ends with the process
	static TaskQueue& queue = *new TaskQueue;
	return queue;
}

} // namespace

Stdio::Stdio() : impl_(std::make_unique<Impl>(stdinQueue())) {}

Stdio::~Stdio() = default;

Session::Send Stdio::sender() {
	return [this](std::string_view message, const json&) { impl_->channel.send(message); };
}

void Stdio::run(const std::function<void(std::string_view)>& receive) {
	impl_->channel.onMessage.connect([&receive](std::string_view line) {
		if(line.find_first_not_of(" \t\r\f\v") != std::string_view::npos) receive(line);
	});
	impl_->channel.onClosed.connect([this] { impl_->queue.stop(); });
	impl_->queue.serve();
}

} // namespace affresco::mcp
