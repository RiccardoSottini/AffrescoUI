#pragma once

/// @file
/// The requests people make from the app, kept until they are answered: given out one at a time by wait_for_request,
/// and told to an agent that listens to channel events.

#include <affresco/core/Json.hpp>

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace affresco::mcp {

/// The most requests kept: past it the oldest is let go, so a flood of them can't take the memory.
inline constexpr std::size_t maxRequests = 1000;

/// Makes the request an agent is given from the message the host relayed: its id, who sent it, its text and where
/// from, and, when given, its options, attachments (metadata only), picks and repair.
/// @param message The host's message: untrusted.
/// @param unnamed The number to name it with ("r1") if it has no id.
/// @return The request.
[[nodiscard]] json requestOf(const json& message, std::uint64_t unnamed);
/// Makes the channel event that tells a listening agent of a request: its text, with a line per pick and per mark
/// drawn and the attachments said after it, and what it needs to answer in the meta.
/// @param request The request.
/// @return The event's parameters.
[[nodiscard]] json channelEvent(const json& request);

/// The requests not answered yet. Safe from any thread.
class Requests {
public:
	/// Keeps a request, and wakes who waits for one. One without an id gets a number no other had.
	/// @param message The host's message.
	/// @return The request as kept.
	json add(const json& message);
	/// Waits for the first request not given out yet, and marks it given out.
	/// @param longest The longest wait.
	/// @param stopped Asked whenever wake() is called; true ends the wait.
	/// @return It, or nothing.
	[[nodiscard]] std::optional<json> next(std::chrono::milliseconds longest, const std::function<bool()>& stopped);
	/// Makes the waits ask again whether to stop.
	void wake();
	/// Drops a request: it was answered, or the person cancelled it.
	/// @param id Its id.
	void forget(const std::string& id);
	/// Tells whether a request came from inside the app.
	/// @param id Its id.
	/// @return Whether it did.
	[[nodiscard]] bool fromApp(const std::string& id) const;

private:
	/// A request kept.
	struct Kept {
		std::string id;     ///< Its id.
		json request;       ///< It.
		bool given = false; ///< Whether next() gave it out.
	};
	mutable std::mutex mutex_;        ///< Guards what follows.
	std::condition_variable changed_; ///< Notified of a new one, and by wake().
	std::vector<Kept> kept_;          ///< In the order they came.
	std::uint64_t unnamed_ = 0;       ///< How many came without an id.
};

} // namespace affresco::mcp
