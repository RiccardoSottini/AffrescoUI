#pragma once

/// @file
/// Reads the requests of one connection: bytes in, requests out, with no socket (fuzzed: tests/fuzz/http_request.cpp).
/// Anything that two readers could understand in two ways is refused, so nothing can hide in a request.

#include "affresco/http/Request.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::http {

/// How long a request may be.
struct RequestLimits {
	std::size_t targetBytes = 2048;                ///< The path and the query; longer: 414.
	std::size_t headBytes = std::size_t{16} << 10; ///< The request line and the headers; longer: 431.
	std::size_t headers = 96;                      ///< Header lines; more: 431.
};

/// Reads requests one after another. It takes HTTP/1.1 only, with a body whose length one Content-Length or
/// "Transfer-Encoding: chunked" says. It refuses, among others: both of them; two of a header that must be alone; a
/// line that ends in a bare line feed; a folded header; a space before a colon; a chunk with an extension, and
/// trailers.
class RequestReader {
public:
	/// How far a request is.
	enum class State : std::uint8_t {
		Head,   ///< Its head isn't there yet.
		Asked,  ///< Its head is read (request()); takeBody() goes on.
		Body,   ///< Its body isn't there yet.
		Whole,  ///< take() has it.
		Refused ///< See status(): nothing more is read.
	};

	/// Starts at the first request.
	/// @param limits How long one may be.
	explicit RequestReader(const RequestLimits& limits = {}) : limits_(limits) {}

	/// Adds the bytes that came, and reads as far as they go. Bytes of the next request are kept until take().
	/// @param bytes The bytes.
	/// @return How far the request is.
	State feed(std::string_view bytes);
	/// How far the request is.
	/// @return It.
	[[nodiscard]] State state() const noexcept { return state_; }
	/// Whether any byte of the request has come.
	/// @return true if so.
	[[nodiscard]] bool begun() const noexcept { return state_ != State::Head || !input_.empty(); }
	/// The request, from Asked on: without its body until it is Whole.
	/// @return It.
	[[nodiscard]] const Request& request() const noexcept { return request_; }
	/// Whether the client waits to be told to send the body (Expect: 100-continue). From Asked on.
	/// @return true if so, and nothing of the body has come.
	[[nodiscard]] bool waitsToSend() const noexcept { return expects_ && input_.empty(); }
	/// Goes on with the body, once the head says whether the request may go on.
	/// @param most The longest body taken; a longer one is refused with 413.
	/// @return How far the request is.
	State takeBody(std::size_t most);
	/// Takes the request that is Whole, and reads the next as far as its bytes are there.
	/// @return It.
	[[nodiscard]] Request take();
	/// Why the request is refused.
	/// @return The HTTP status; 0 if it isn't.
	[[nodiscard]] int status() const noexcept { return status_; }
	/// The bytes that came after the request that was taken: what a WebSocket's first frames are in.
	/// @return They; the reader has them no more.
	[[nodiscard]] std::string takeRest();

private:
	/// Refuses the request.
	/// @param status The HTTP status.
	/// @return Refused.
	State refuse(int status);
	/// Looks for the end of the head.
	/// @return How far the request is.
	State readHead();
	/// Reads the head's lines.
	/// @param head The head, without its blank line.
	/// @return The status of the refusal, or 0.
	int readLines(std::string_view head);
	/// Reads what the headers say of the request as a whole: its framing, its host, whether it asks for a WebSocket.
	/// @return The status of the refusal, or 0.
	int readMeaning();
	/// Reads how long the body is.
	/// @return The status of the refusal, or 0.
	int readFraming();
	/// Reads whether the caller waits to be asked for the body (`Expect: 100-continue`).
	/// @return The status of the refusal, or 0.
	int readExpected();
	/// Reads the body as far as it is there.
	/// @return How far the request is.
	State readBody();
	/// Reads chunks as far as they are there.
	/// @return How far the request is.
	State readChunks();
	/// Takes one line of the chunks' framing.
	/// @param line Receives it, without its end.
	/// @param longest The longest it may be.
	/// @return 1 if it is there, 0 if not yet, -1 if it is malformed.
	int takeLine(std::string_view& line, std::size_t longest);

	/// Where a chunked body is.
	enum class Chunk : std::uint8_t {
		Size, ///< At a chunk's size.
		Data, ///< In its bytes.
		End,  ///< At the line break after them.
		Last  ///< At the blank line after the last one.
	};

	RequestLimits limits_;      ///< See the constructor.
	State state_ = State::Head; ///< See state().
	int status_ = 0;            ///< See status().
	Request request_;           ///< See request().
	std::string input_;         ///< Bytes that came: those from at_ on aren't read yet.
	std::size_t at_ = 0;        ///< See input_.
	std::size_t scanned_ = 0;   ///< How much of input_ was looked at for the head's end.
	std::size_t line_ = 0;      ///< Where the head's line that is being looked at starts.
	std::size_t most_ = 0;      ///< The longest body.
	std::size_t length_ = 0;    ///< The body's length, or what is left of a chunk.
	bool chunked_ = false;      ///< Whether the body comes in chunks.
	bool expects_ = false;      ///< See waitsToSend().
	Chunk chunk_ = Chunk::Size; ///< See Chunk.
};

} // namespace affresco::http
