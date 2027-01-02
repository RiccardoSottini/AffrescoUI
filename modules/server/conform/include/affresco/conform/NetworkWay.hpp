#pragma once

/// @file
/// The way to a server at an address, over an application's network.

#include "affresco/conform/Player.hpp"

#include <affresco/core/Network.hpp>

#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>

namespace affresco::conform {

/// What a NetworkWay is handed.
struct NetworkWayOptions {
	std::string address{};                       ///< `https://osteria.example`: its origin, already allowed.
	std::map<std::string, std::string> tokens{}; ///< Whom it speaks for, and the token that says so.
	std::set<std::string> has{};                 ///< What is already so, of what a file needs.
	std::chrono::milliseconds patience{10'000};  ///< The longest wait for an answer or an event.
	std::chrono::milliseconds quiet{1'000};      ///< How long a stream may say nothing before it is taken as open:
	                                             ///< a client isn't told that one has begun.
};

/// Asks a server at an address. Used on the thread that runs the network's handlers.
class NetworkWay final : public Way {
public:
	/// Runs what the network left for this thread, waiting for it a while at most.
	using Turn = std::function<void(std::chrono::milliseconds)>;

	/// Starts. @param network Reaches it; it outlives this. @param turn See Turn. @param options What it is handed.
	NetworkWay(network::Network& network, Turn turn, NetworkWayOptions options);

	/// Whether it has a token for somebody. @param who They. @return true if so.
	[[nodiscard]] bool speaksFor(const std::string& who) const override { return options_.tokens.contains(who); }
	/// Whether what a file needs is already so; it brings nothing about. @param need It. @return true if so.
	bool arrange(const std::string& need) override { return options_.has.contains(need); }
	/// Sends a request, and waits for its answer. @param asked It. @return The answer; for a stream that says nothing
	/// for a while, a 200 whose headers aren't known.
	/// @throws std::runtime_error With a sentence, if there is none.
	Said ask(const Asked& asked) override;
	/// Waits for a stream's next event. @param stream The exchange's name for it. @return It, or std::nullopt.
	std::optional<Told> next(const std::string& stream) override;

private:
	/// A request under way.
	struct Exchanged {
		std::optional<Said> said;                    ///< Its answer, or a stream's end.
		std::string failure;                         ///< Why there is none.
		std::deque<Told> events;                     ///< A stream's events that nobody took yet.
		std::unique_ptr<network::Transfer> transfer; ///< It.
	};
	/// Waits until something is so. @param so Whether it is. @param most The longest wait. @return Whether it was.
	bool until(const std::function<bool()>& so, std::chrono::milliseconds most) const;

	network::Network& network_;                                 ///< Reaches the server.
	Turn turn_;                                                 ///< See Turn.
	NetworkWayOptions options_;                                 ///< What it was handed.
	std::map<std::string, std::shared_ptr<Exchanged>> streams_; ///< The streams, by the exchange's name for them.
};

} // namespace affresco::conform
