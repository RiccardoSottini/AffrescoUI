#pragma once

/// @file
/// A watch as an event stream: what the server tells before the stream is open waits for it, and the watch ends with
/// the stream, whichever way that ends.

#include "affresco/api/Api.hpp"

#include <affresco/http/Answer.hpp>

#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace affresco::api {

/// Where a watch's events go. Thread-safe.
class Relay {
public:
	/// Tells an event: at once, or when the stream opens.
	/// @param event It. @param last Whether the stream ends after it.
	void tell(http::Event event, bool last = false);
	/// The stream is open. @param stream It.
	void open(const std::shared_ptr<http::EventStream>& stream);
	/// Ends the stream, now or as soon as it opens.
	void end();

private:
	/// The most events that wait for a stream to open.
	static constexpr std::size_t maxWaiting = 256;

	std::mutex mutex_;                          ///< Guards the rest.
	std::shared_ptr<http::EventStream> stream_; ///< The stream, once it is open.
	std::vector<http::Event> waiting_;          ///< What was told before.
	bool ended_ = false;                        ///< Nothing more is told.
};

/// Does something once, when it is called or when it goes, whichever comes first.
class Once {
public:
	/// One. @param what What to do.
	explicit Once(std::function<void()> what) : what_(std::move(what)) {}
	~Once();
	Once(const Once&) = delete;
	Once& operator=(const Once&) = delete;
	Once(Once&&) = delete;
	Once& operator=(Once&&) = delete;
	/// Does it, unless it was done.
	void now() noexcept;

private:
	std::mutex mutex_;           ///< Guards what_.
	std::function<void()> what_; ///< What to do; empty once done.
};

/// The answer that opens a stream for a relay.
/// @param relay The relay. @param ended Called once the stream is over, or if it never opens.
/// @return The answer.
[[nodiscard]] http::Answer streamAnswer(std::shared_ptr<Relay> relay, std::function<void()> ended);

} // namespace affresco::api
