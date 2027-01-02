#pragma once

/// @file
/// A network of the tests' own for affresco::remote: each WebSocket a client opens is a wire the test speaks on, and
/// time passes only when the test says so.

#include "affresco/core/Json.hpp"
#include "affresco/core/Network.hpp"
#include "affresco/remote/Connection.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::testing {

/// One WebSocket, seen from the server's end.
struct Wire {
	std::string url;                  ///< Where the client connects.
	network::SocketHandlers handlers; ///< What the client hears with.
	std::vector<json> said;           ///< What the client sent.
	bool open = true;                 ///< Neither end closed it.

	/// The server says something. @param message It.
	void say(const json& message) const {
		if(open) handlers.message(message.dump());
	}
	/// The first message of a type the client sent. @param type The type. @return It, or null.
	[[nodiscard]] json heard(std::string_view type) const {
		const auto found = std::ranges::find_if(said, [&](const json& one) { return one.value("type", "") == type; });
		return found == said.end() ? json() : *found;
	}
	/// How many messages of a type the client sent. @param type The type. @return How many.
	[[nodiscard]] std::size_t count(std::string_view type) const {
		return static_cast<std::size_t>(
		    std::ranges::count_if(said, [&](const json& one) { return one.value("type", "") == type; }));
	}
	/// The wire is cut.
	void cut() {
		if(!std::exchange(open, false)) return;
		handlers.closed(network::Failure{.code = "network", .message = "cut", .status = 0, .body = ""});
	}
};

/// A Network whose sockets are Wires.
class WireNetwork final : public network::Network {
public:
	std::vector<std::shared_ptr<Wire>> wires; ///< Every socket opened, in order.

	/// Any place may be reached. @return Nothing against it.
	std::optional<std::string> allow(std::string_view /*origin*/) override { return std::nullopt; }
	/// Any address will do. @return Nothing against it.
	[[nodiscard]] std::optional<std::string> check(std::string_view /*url*/) const override { return std::nullopt; }
	/// Plain requests aren't made here. @return None.
	[[nodiscard]] std::unique_ptr<network::Transfer> start(network::Request /*request*/,
	                                                       network::Handlers /*handlers*/) override {
		return nullptr;
	}
	/// Opens a wire. @param url Its address. @param handlers What it tells. @return The client's end.
	[[nodiscard]] std::unique_ptr<network::WebSocket> connect(std::string url, network::Headers /*headers*/,
	                                                          network::SocketHandlers handlers) override {
		auto wire = std::make_shared<Wire>();
		wire->url = std::move(url);
		wire->handlers = std::move(handlers);
		wires.push_back(wire);
		return std::make_unique<Socket>(std::move(wire));
	}

private:
	/// The client's end.
	class Socket final : public network::WebSocket {
	public:
		/// One end of a wire. @param wire The wire.
		explicit Socket(std::shared_ptr<Wire> wire) : wire_(std::move(wire)) {}
		~Socket() override { wire_->open = false; }
		Socket(const Socket&) = delete;
		Socket& operator=(const Socket&) = delete;
		Socket(Socket&&) = delete;
		Socket& operator=(Socket&&) = delete;
		/// Keeps what the client says. @param message It, as JSON. @return Whether the wire is open.
		bool send(std::string_view message) override {
			if(!wire_->open) return false;
			wire_->said.push_back(json::parse(message));
			return true;
		}

	private:
		std::shared_ptr<Wire> wire_; ///< The wire.
	};
};

/// Time that passes when the test says so.
class Hours {
public:
	/// Runs something later. @param wait In milliseconds. @param task What to run.
	void later(int wait, std::function<void()> task) { tasks_.push_back({now_ + wait, std::move(task)}); }
	/// Lets time pass, running what was due, in order. @param wait In milliseconds.
	void pass(int wait) {
		const int end = now_ + wait;
		while(true) {
			const auto next = std::ranges::min_element(tasks_, {}, &Task::at);
			if(next == tasks_.end() || next->at > end) break;
			now_ = std::max(now_, next->at);
			const std::function<void()> run = std::move(next->run);
			tasks_.erase(next);
			run();
		}
		now_ = end;
	}

private:
	/// Something to run.
	struct Task {
		int at;                    ///< When.
		std::function<void()> run; ///< What.
	};
	int now_ = 0;             ///< The time, in milliseconds.
	std::vector<Task> tasks_; ///< What waits.
};

} // namespace affresco::testing
