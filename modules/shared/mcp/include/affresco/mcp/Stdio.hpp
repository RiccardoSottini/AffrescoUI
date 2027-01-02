#pragma once

/// @file
/// The stdio transport of a Model Context Protocol server: one client, the program that started this one, a message a
/// line. And the threads that let a call wait while the next message is read, for any transport.

#include "affresco/mcp/Server.hpp"

#include <functional>
#include <memory>
#include <string_view>

namespace affresco::mcp {

/// Runs each piece of work on a thread of its own, for ServerOptions::runner. The destructor waits for all of them:
/// close the session first, which cancels its calls.
class CallThreads {
public:
	CallThreads();
	~CallThreads();
	CallThreads(const CallThreads&) = delete;
	CallThreads& operator=(const CallThreads&) = delete;

	/// Starts some work. If no thread can be started, it is dropped (its request is then answered with an error).
	/// @param work The work; what it throws is lost.
	void run(std::function<void()> work);

private:
	struct State;                  ///< What the threads share.
	std::shared_ptr<State> state_; ///< Counts the running ones.
};

/// This process's stdin and stdout as a transport. Nothing else may read or write them while one lives; the log goes to
/// stderr.
class Stdio {
public:
	Stdio();
	~Stdio();
	Stdio(const Stdio&) = delete;
	Stdio& operator=(const Stdio&) = delete;

	/// Gives what a session sends through.
	/// @return It; good while this lives.
	[[nodiscard]] Session::Send sender();

	/// Reads the client's messages, on this thread, until it closes stdin.
	/// @param receive Takes each message, e.g. Session::receive(); blank lines are left out.
	void run(const std::function<void(std::string_view)>& receive);

private:
	struct Impl;                 ///< The channel and its queue.
	std::unique_ptr<Impl> impl_; ///< The channel and its queue.
};

} // namespace affresco::mcp
