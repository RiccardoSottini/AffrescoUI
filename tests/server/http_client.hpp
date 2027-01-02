#pragma once

/// @file
/// A client that sends bytes as they are, for the listener's tests: what a browser or a library would never send
/// must be tried too.

#include "Tcp.hpp"

#include <affresco/http/Server.hpp>
#include <affresco/net/WebSocketFrames.hpp>

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace affresco::test {

/// How long a test waits for what must happen.
inline constexpr std::chrono::seconds patience{20};

/// Waits until something is so.
/// @param so Whether it is.
/// @return Whether it was in time.
inline bool until(const std::function<bool()>& so) {
	const auto end = std::chrono::steady_clock::now() + patience;
	while(!so()) {
		if(std::chrono::steady_clock::now() > end) return false;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	return true;
}

/// One connection.
class HttpClient {
public:
	/// Connects.
	/// @param port The server's.
	explicit HttpClient(std::uint16_t port) : port_(port), connection_(net::tcp::Connection::open("127.0.0.1", port)) {}

	/// Sends bytes.
	/// @param bytes They.
	/// @return Whether they were taken.
	bool send(std::string_view bytes) { return connection_ && connection_->send(bytes, patience); }
	/// Sends a request, and reads its answer.
	/// @param method Its method.
	/// @param target Its target.
	/// @param lines More header lines, each with its line break.
	/// @param body Its body, with its length if there is one.
	/// @return The answer.
	std::string ask(const std::string& method, const std::string& target, const std::string& lines = {},
	                const std::string& body = {}) {
		send(request(method, target, lines, body));
		return answer(method == "HEAD");
	}
	/// A request's bytes.
	/// @param method Its method.
	/// @param target Its target.
	/// @param lines More header lines, each with its line break.
	/// @param body Its body, with its length if there is one.
	/// @return They.
	[[nodiscard]] std::string request(const std::string& method, const std::string& target,
	                                  const std::string& lines = {}, const std::string& body = {}) const {
		return method + " " + target + " HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(port_) + "\r\n" + lines +
		       (body.empty() ? "" : "Content-Length: " + std::to_string(body.size()) + "\r\n") + "\r\n" + body;
	}
	/// Reads bytes until some are there.
	/// @param end What to wait for.
	/// @return The bytes up to and with it; what there was, if the connection closed before.
	std::string readTo(std::string_view end) {
		while(!input_.contains(end) && more()) {
		}
		const std::size_t at = input_.find(end);
		return takeInput(at == std::string::npos ? input_.size() : at + end.size());
	}
	/// Reads one answer.
	/// @param headOnly Whether it has no body, whatever its length says.
	/// @return Its head and its body.
	std::string answer(bool headOnly = false) {
		std::string head = readTo("\r\n\r\n");
		constexpr std::string_view name = "Content-Length: ";
		const std::size_t length = head.find(name);
		if(headOnly || length == std::string::npos) return head;
		return head + bytes(std::stoul(head.substr(length + name.size())));
	}
	/// Reads some bytes.
	/// @param count How many.
	/// @return They, or fewer if the connection closed.
	std::string bytes(std::size_t count) {
		while(input_.size() < count && more()) {
		}
		return takeInput(std::min(count, input_.size()));
	}
	/// Whether the server closes the connection, after what is still to be read.
	/// @return true if so.
	bool closed() {
		if(!connection_) return true;
		while(more()) {
		}
		return state_ == net::tcp::Received::Closed || state_ == net::tcp::Received::Failed;
	}
	/// Asks for a WebSocket.
	/// @param target Its target.
	/// @param lines More header lines, each with its line break.
	/// @return The answer's head.
	std::string upgrade(const std::string& target, const std::string& lines = {}) {
		send(request("GET", target,
		             "Connection: Upgrade\r\nUpgrade: websocket\r\nSec-WebSocket-Version: 13\r\n"
		             "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n" +
		                 lines));
		return answer();
	}
	/// Sends a frame, masked as a client's is.
	/// @param opcode Its kind. @param payload What it holds.
	/// @return Whether it was taken.
	bool frame(net::Opcode opcode, std::string_view payload) {
		return send(net::encodeFrame(opcode, payload, std::array<std::uint8_t, 4>{1, 2, 3, 4}));
	}
	/// Waits for the next frame.
	/// @return It; nothing if the connection closed.
	std::optional<net::FrameEvent> next() {
		for(;;) {
			frames_.feed(std::exchange(input_, {}));
			if(auto event = frames_.next()) return event;
			if(!more()) return std::nullopt;
		}
	}
	/// Closes the connection.
	void close() { connection_.reset(); }

private:
	/// Waits for bytes.
	/// @return Whether some came.
	bool more() {
		if(!connection_) return false;
		state_ = connection_->receive(input_, patience);
		return state_ == net::tcp::Received::Data;
	}
	/// Takes bytes that came.
	/// @param count How many.
	/// @return They.
	std::string takeInput(std::size_t count) {
		std::string taken = input_.substr(0, count);
		input_.erase(0, count);
		return taken;
	}

	std::uint16_t port_;                                    ///< See the constructor.
	std::unique_ptr<net::tcp::Connection> connection_;      ///< Null once closed.
	std::string input_;                                     ///< What came and wasn't read.
	net::tcp::Received state_ = net::tcp::Received::Data;   ///< How the last wait ended.
	net::FrameReader frames_{false, std::size_t{16} << 20}; ///< A WebSocket's.
};

} // namespace affresco::test
