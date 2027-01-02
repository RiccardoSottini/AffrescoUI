#pragma once

/// @file
/// Answers to requests: what a handler returns, and the bytes they become. What guards a browser is written by the
/// engine, and no answer replaces it.

#include "affresco/http/Request.hpp"

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::http {

/// A cookie to set. Scripts can't read it, and it is marked Secure whenever the server is reached over TLS.
struct Cookie {
	/// Which requests from other sites carry it.
	enum class SameSite : std::uint8_t {
		Lax,   ///< Following a link to the server, and no other.
		Strict ///< None.
	};

	std::string name{};                         ///< Its name (a token).
	std::string value{};                        ///< Its value: visible ASCII without quotes, commas or semicolons.
	std::optional<std::chrono::seconds> keep{}; ///< How long it is kept; nothing: until the browser is closed. 0
	                                            ///< takes it away.
	SameSite sameSite = SameSite::Lax;          ///< See SameSite.
};

/// Something told on an event stream.
struct Event {
	std::string data{}; ///< What; a line break in it starts another "data:" line.
	std::string id{};   ///< Where the stream is now, for it to come back with (Call::lastEvent); empty for none.
	std::string name{}; ///< Its type; empty for "message".
};

/// An event stream under way. Thread-safe; held by whoever tells its events. Letting go of it doesn't end it.
class EventStream {
public:
	virtual ~EventStream() = default;
	/// Tells an event. A reader too slow to take what waits for it is cut, and comes back with its last id.
	/// @param event The event.
	/// @return false if the stream has ended, or an id or a name holds a line break.
	virtual bool send(const Event& event) = 0;
	/// Ends the stream, once what was sent has left.
	virtual void close() = 0;
	/// Whether it goes on.
	/// @return true if so.
	[[nodiscard]] virtual bool open() const = 0;
};

/// What an event stream does, from its first moment.
struct StreamEvents {
	/// Called once when the stream has ended, whoever ended it: whoever tells its events stops. Not called when the
	/// server itself is destroyed.
	std::function<void()> closed{};
};

/// The answer to a request.
struct Answer {
	int status = 200;                          ///< The HTTP status.
	std::string type{};                        ///< Content-Type; empty for none.
	std::shared_ptr<const std::string> body{}; ///< The body; null for none.
	std::string encoding{};                    ///< Content-Encoding of the body; empty for none.
	std::string cache = "no-store";            ///< Cache-Control.
	std::string tag{}; ///< ETag, with its quotes; empty for none. A caller that has it gets 304.
	/// Content-Security-Policy; empty for one that allows nothing. For the engine's own pages: a program has no way to
	/// it, as `headers` refuses the name.
	std::string policy{};
	std::vector<Header> headers{}; ///< Others. One of the engine's names, or a value with a line break, is refused.
	std::vector<Cookie> cookies{}; ///< Cookies to set.
	/// Answers with an event stream in place of a body: called once, on the handlers' threads, when the stream is open.
	std::function<StreamEvents(std::shared_ptr<EventStream> stream)> stream{};
};

/// An answer with a text.
/// @param status The HTTP status.
/// @param type Its Content-Type.
/// @param body The text.
/// @return The answer.
[[nodiscard]] Answer textAnswer(int status, std::string type, std::string body);

/// A plain answer that says only its status.
/// @param status The HTTP status.
/// @return The answer.
[[nodiscard]] Answer plainAnswer(int status);

/// The same, asking to come back a little later.
/// @param status The HTTP status.
/// @return The answer.
[[nodiscard]] Answer laterAnswer(int status);

/// Why an answer can't be sent: a header of the engine's own, a malformed name, a line break or another control
/// character in a value, a cookie that isn't one. A program's answer is checked with this before a byte of it leaves.
/// @param answer The answer.
/// @return The reason; nothing if it can be sent.
[[nodiscard]] std::optional<std::string> answerFault(const Answer& answer);

/// How an answer is sent.
struct Sending {
	bool keepAlive = true;       ///< Whether the connection stays open after it.
	bool secure = false;         ///< Whether cookies are marked Secure.
	std::vector<Header> cross{}; ///< The engine's own headers for pages of other websites.
};

/// The status line and the headers of an answer, with those every answer has (nosniff, no referrer, no framing, a
/// policy that allows nothing unless it has its own).
/// @param answer The answer; answerFault() found nothing in it.
/// @param sending How it is sent.
/// @return The bytes, up to and with the blank line.
[[nodiscard]] std::string answerHead(const Answer& answer, const Sending& sending);

/// The Set-Cookie header's value for a cookie.
/// @param cookie The cookie.
/// @param secure Whether it is marked Secure.
/// @return It; nothing if the cookie is malformed.
[[nodiscard]] std::optional<std::string> cookieText(const Cookie& cookie, bool secure);

/// An event as a stream carries it.
/// @param event The event.
/// @return The bytes; empty if its id or its name can't be written.
[[nodiscard]] std::string eventText(const Event& event);

/// The reason phrase of a status.
/// @param status The status.
/// @return It; "Error" for one that isn't known.
[[nodiscard]] std::string_view reasonPhrase(int status) noexcept;

} // namespace affresco::http
