#pragma once

/// @file
/// The running app at the other end of its agent socket: connecting to it, asking it, and the news it sends.

#include <affresco/core/Channel.hpp>
#include <affresco/core/Executor.hpp>
#include <affresco/core/Json.hpp>

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <filesystem>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::mcp {

/// The news kept for take(): an agent that never asks would otherwise keep all of it.
inline constexpr std::size_t maxNews = 1000;
/// The runs that waited whose later outcome is kept, the newest (as many as the host keeps).
inline constexpr std::size_t maxRuns = 64;

/// Refuses a socket folder another user could control (its path in /tmp is easy to guess and take first).
/// @param folder The folder; one that isn't there passes.
/// @throws std::runtime_error If it isn't a folder of this user's own that no other may enter (POSIX), or isn't a
///         folder (Windows, where the default one is private by its access list).
void checkSocketFolder(const std::filesystem::path& folder);

/// How a link reaches its host.
struct HostOptions {
	std::filesystem::path socket;                ///< The host's agent socket.
	std::string launchName = {};                 ///< The program `launch` starts, for the log; "" for none.
	std::function<void()> launch = {};           ///< Starts a host when none listens; may throw. Empty for none.
	std::chrono::milliseconds timeout{10000};    ///< The longest wait for an answer.
	std::function<void(const json&)> request;    ///< Told of a person's request, or their cancelling one.
	std::function<void(std::string_view)> log;   ///< Writes a line of the log.
	/// Connects, delivering through the executor; throws if it can't.
	std::function<std::unique_ptr<Channel>(Executor&)> connect;
};

/// The running app: connects (again) when needed, and may be used from any thread at once.
class HostLink {
public:
	/// Makes a link that isn't connected yet.
	/// @param options How to reach the host.
	explicit HostLink(HostOptions options);
	/// Stops it (stop()) and closes the connection.
	~HostLink();
	HostLink(const HostLink&) = delete;
	HostLink& operator=(const HostLink&) = delete;

	/// Connects unless connected, starting a host first when none listens and one can be started. Calls that find no
	/// connection at once wait for one of them to make it.
	/// @throws std::runtime_error Saying why there is no host.
	void ensure();
	/// Sends a message, connecting first if needed.
	/// @param message The message.
	/// @throws std::runtime_error If there is no host.
	void send(const json& message);
	/// Sends a message and waits for the answer that carries its id.
	/// @param message The message; it is given an id.
	/// @return The answer.
	/// @throws std::runtime_error If there is no host, it doesn't answer in time, or it goes away.
	[[nodiscard]] json request(json message);
	/// Waits for the outcome of a run the host said is waiting for a yes. One that comes later is news.
	/// @param run The run's number.
	/// @param wait The longest wait.
	/// @return The outcome ("ran" or "rejected"), or nothing if none came.
	[[nodiscard]] std::optional<json> awaitRun(const json& run, std::chrono::milliseconds wait);
	/// Takes the news since the last call.
	/// @return A list, oldest first.
	[[nodiscard]] json takeNews();
	/// Ends every wait, now and from now on: they fail with "stopped".
	void stop();

private:
	/// One connection and the thread that takes its messages.
	struct Connection;
	/// A request waiting for its answer.
	struct Waiter {
		bool answered = false; ///< Whether it came.
		bool lost = false;     ///< Whether the connection ended before it did.
		json answer;           ///< It.
	};
	/// A run that waits for a yes.
	struct Run {
		std::int64_t number = 0;    ///< Its number.
		std::optional<json> outcome; ///< Its outcome, once it came.
	};

	/// Starts a host and waits up to 5 seconds for its socket.
	void launchHost();
	/// Takes a line the host sent.
	/// @param line The line.
	void receive(const std::string& line);
	/// Takes the end of a connection.
	/// @param connection The connection.
	void closed(const Connection* connection);
	/// Gives an answer to who waits for it: a request, or a run's outcome.
	/// @param message The message.
	/// @return Whether somebody did.
	bool settle(const json& message);
	/// Says what a message nobody waits for tells the agent.
	/// @param message The message.
	/// @return The news, or null if it tells nothing.
	[[nodiscard]] json newsOf(const json& message);
	/// Says what a change of the review's rules tells the agent.
	/// @param message A "review" message, which the host sends on every connection.
	/// @return The news, or null if nothing changed.
	[[nodiscard]] json reviewNews(const json& message);

	const HostOptions options_;                       ///< How to reach the host.
	std::mutex connecting_;                           ///< Held while connecting (and starting a host), before mutex_.
	mutable std::mutex mutex_;                        ///< Guards what follows.
	std::condition_variable changed_;                 ///< Notified of an answer, an outcome, an end and stop().
	std::shared_ptr<Connection> connection_;          ///< The open one, or null.
	std::vector<std::shared_ptr<Connection>> ended_;  ///< Closed ones, freed off their own threads.
	std::map<std::string, std::shared_ptr<Waiter>, std::less<>> waiting_; ///< By the message's id.
	std::list<Run> runs_;                             ///< The runs that wait, oldest first.
	std::deque<json> news_;                           ///< What happened since the agent last asked.
	std::size_t dropped_ = 0;                         ///< Older news let go since then.
	bool committed_ = false;                          ///< A commit came since then: the commands may have changed.
	json rules_ = json::array({"default", json::array()}); ///< The review's mode and grants last reported.
	std::uint64_t nextId_ = 1;                        ///< Numbers the messages.
	bool stopped_ = false;                            ///< Whether stop() was called.
};

} // namespace affresco::mcp
