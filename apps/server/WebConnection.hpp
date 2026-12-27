#pragma once

/// @file
/// One connection to a WebListener: requests one after the other, or a WebSocket, as a core Channel.

#include "WebListener.hpp"

#include "AddressRate.hpp" // the net module's own: connections counted by address
#include "Tcp.hpp"
#include "websocket/WebSocketFrames.hpp"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace affresco::server {

/// What the connections of a listener share. It may outlive the listener: the WebSockets handed over do.
struct WebShared {
	/// Sets it up.
	/// @param mainThread See executor.
	/// @param asked See handlers.
	/// @param given See limits.
	WebShared(Executor& mainThread, WebHandlers asked, WebLimits given)
	    : executor(mainThread), handlers(std::move(asked)), limits(given),
	      rate(given.requestBurst, given.requestsPerSecond) {}

	/// Counts one more connection of an address, if there is room.
	/// @param address The address.
	/// @return Whether there was.
	[[nodiscard]] bool enter(const std::string& address);
	/// Counts one less.
	/// @param address Its address.
	void leave(const std::string& address);
	/// Whether a Host header names this server: any other is a page from elsewhere that made its own name lead here.
	/// @param host The header, in lower case.
	/// @return true if so.
	[[nodiscard]] bool isHost(std::string_view host) const;
	/// Whether an Origin header is this server's own.
	/// @param origin The header.
	/// @return true if so.
	[[nodiscard]] bool isOrigin(std::string_view origin) const;

	Executor& executor;             ///< Delivers messages; outlives every connection.
	WebHandlers handlers;           ///< What the owner answers.
	WebLimits limits;               ///< What is taken.
	net::AddressRate rate;          ///< Requests by address.
	std::vector<std::string> hosts; ///< What a Host header may be. Set once, before the first connection.
	std::string publicUrl;          ///< WebAddress::url, without a slash at its end; empty for none. Set once.
	mutable std::mutex mutex;       ///< Guards the counts.
	std::size_t total = 0;          ///< The connections open.
	std::unordered_map<std::string, std::size_t> byAddress; ///< Those of each address.
};

/// A connection. Its reader thread reads requests and sends their answers; once one is a WebSocket, the reader reads
/// its frames and a writer thread sends what is queued. Messages and the close reach the main thread through the
/// executor.
class WebConnection final : public Channel {
public:
	/// Called once on the reader thread, as its last act on a connection that isn't handed over: true when it became a
	/// WebSocket.
	using Settled = std::function<void(WebConnection& connection, bool socket)>;

	/// Starts reading.
	/// @param shared What the listener's connections share.
	/// @param connection The accepted connection, already counted.
	/// @param settled Called when it is known what it is.
	WebConnection(std::shared_ptr<WebShared> shared, std::unique_ptr<net::tcp::Connection> connection, Settled settled);
	/// Closes it and waits for its threads. On the main thread once handed over: nothing it posted runs after.
	~WebConnection() override;
	WebConnection(const WebConnection&) = delete;
	WebConnection& operator=(const WebConnection&) = delete;
	WebConnection(WebConnection&&) = delete;
	WebConnection& operator=(WebConnection&&) = delete;

	/// Queues one message; going over the queue's limit closes the connection.
	/// @param message The message.
	void send(std::string_view message) override;

	/// What it asked for, once it is a WebSocket.
	/// @return The path.
	[[nodiscard]] const std::string& path() const noexcept { return path_; }
	/// What the owner gave with its admission (WebAdmission::pass).
	/// @return It.
	[[nodiscard]] const std::string& pass() const noexcept { return pass_; }
	/// Whom it comes from.
	/// @return It.
	[[nodiscard]] const WebClient& client() const noexcept { return client_; }

private:
	using Clock = std::chrono::steady_clock; ///< For deadlines and silences.

	/// The reader thread.
	void readLoop();
	/// Reads requests and answers them.
	/// @return Whether the last one is a WebSocket now.
	bool serve();
	/// Whether a request may be answered: well made, for this server, within the rate, and from a page of its own when
	/// it changes something. One that may not is refused here.
	/// @param request The request.
	/// @return Whether it may.
	bool admits(const HttpRequest& request);
	/// Waits until the bytes received hold a whole head, or so many bytes.
	/// @param bytes How many bytes, or 0 for a head.
	/// @param first Whether nothing of the request has come yet, which may take idleTime.
	/// @return How many bytes it takes, or 0 (it didn't come: answered, or gone).
	std::size_t readUntil(std::size_t bytes, bool first);
	/// Answers a request.
	/// @param request The request.
	/// @param body Its body.
	/// @param last Whether the connection closes after it.
	/// @return Whether the connection goes on.
	bool answer(const HttpRequest& request, const std::string& body, bool last);
	/// Sends an answer.
	/// @param answer The answer.
	/// @param request What it answers.
	/// @param keepAlive Whether the connection goes on.
	/// @return Whether it was sent.
	bool sendAnswer(const HttpAnswer& answer, const HttpRequest& request, bool keepAlive);
	/// Turns the connection into a WebSocket.
	/// @param request The request.
	/// @return Whether it is one now; else it was refused.
	bool upgrade(const HttpRequest& request);
	/// Notes whom a request comes from.
	/// @param request The request.
	void readClient(const HttpRequest& request);
	/// Reads frames until the connection ends.
	void readFrames();
	/// Handles one frame.
	/// @param event The frame.
	/// @return Whether to go on.
	bool handle(net::FrameEvent& event);
	/// Queues bytes for the writer.
	/// @param bytes The bytes.
	/// @param last Close the connection once they are sent.
	void queue(std::string bytes, bool last = false);
	/// The writer thread: sends what is queued, and a ping now and then.
	void writeLoop();
	/// Runs a task on the main thread, unless the connection is gone by then.
	/// @param task The task.
	void post(std::function<void(WebConnection&)> task);

	std::shared_ptr<WebShared> shared_;                          ///< See the constructor.
	std::unique_ptr<net::tcp::Connection> connection_;           ///< The socket.
	std::string counted_;                                        ///< The address it is counted by (the socket's own).
	Settled settled_;                                            ///< See the constructor.
	WebClient client_;                                           ///< See client().
	std::string path_;                                           ///< See path().
	std::string pass_;                                           ///< See pass().
	std::string input_;                                          ///< Bytes received and not yet read (reader thread).
	std::optional<net::FrameReader> frames_;                     ///< Reads the page's frames.
	std::atomic<std::size_t> unhandled_{0};                      ///< Messages posted and not handled yet.
	std::mutex mutex_;                                           ///< Guards the queue and the flags below.
	std::condition_variable wake_;                               ///< Wakes the writer.
	std::deque<std::string> output_;                             ///< Bytes to send, in order.
	std::size_t queuedBytes_ = 0;                                ///< Their size.
	bool finishing_ = false;                                     ///< Close once the queue is sent.
	bool stopping_ = false;                                      ///< The destructor runs: send nothing more.
	std::shared_ptr<bool> alive_ = std::make_shared<bool>(true); ///< Guards tasks still queued after destruction.
	std::thread writer_;                                         ///< Runs writeLoop(); started by an upgrade.
	std::thread reader_;                                         ///< Runs readLoop(); started last.
};

} // namespace affresco::server
