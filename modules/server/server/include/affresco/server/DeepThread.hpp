#pragma once

/// @file
/// A thread with the stack of a program's first one: a program is read and built on it, and elsewhere than on the first
/// thread systems give as little as half a mebibyte.

#include <functional>
#include <memory>

namespace affresco::server {

/// A running thread. It is joined before it is destroyed.
class DeepThread {
public:
	/// Starts it. @param body What it does; throws nothing.
	/// @throws std::runtime_error If the system gives no thread.
	explicit DeepThread(std::function<void()> body);
	/// Waits for it, if nobody has.
	~DeepThread();
	DeepThread(const DeepThread&) = delete;
	DeepThread& operator=(const DeepThread&) = delete;
	DeepThread(DeepThread&&) = delete;
	DeepThread& operator=(DeepThread&&) = delete;
	/// Waits for it to end. Again, it does nothing.
	void join();

private:
	struct Handle;                   ///< The system's.
	std::unique_ptr<Handle> handle_; ///< Null once joined.
};

} // namespace affresco::server
