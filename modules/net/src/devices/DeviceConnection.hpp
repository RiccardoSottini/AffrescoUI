#pragma once

/// @file
/// One connection to a device server: a request for a file of the page, or a device's link, as a core Channel.

#include "AddressRate.hpp"
#include "devices/DeviceKeys.hpp"
#include "devices/DeviceProtocol.hpp"
#include "devices/DeviceSite.hpp"
#include "Tcp.hpp"
#include "websocket/WebSocketFrames.hpp"

#include "affresco/core/Channel.hpp"
#include "affresco/core/Executor.hpp"
#include "affresco/net/DeviceLink.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace affresco::net::device {

class DeviceConnection;

/// The connections open, in all and by address, and those of them that a file is sent on, which never take every place:
/// some are left for devices' links. Thread-safe.
class OpenConnections {
public:
	/// Counts one more, if there is room.
	/// @param address Its address (countedAddress()).
	/// @return Whether there was room.
	[[nodiscard]] bool enter(const std::string& address);
	/// Counts one less.
	/// @param address Its address.
	void leave(const std::string& address);
	/// Counts a connection that is open already as one a file is sent on, if there is room for another.
	/// @param address Its address.
	/// @return Whether there was room.
	[[nodiscard]] bool enterFile(const std::string& address);
	/// Counts one less that a file is sent on; leave() still follows.
	/// @param address Its address.
	void leaveFile(const std::string& address);

private:
	/// One address's connections.
	struct Counts {
		std::size_t open = 0;  ///< All of them.
		std::size_t files = 0; ///< Those a file is sent on.
	};

	std::mutex mutex_;                                  ///< Guards the counts.
	std::size_t total_ = 0;                             ///< All of them.
	std::size_t files_ = 0;                             ///< Those a file is sent on.
	std::unordered_map<std::string, Counts> byAddress_; ///< Those of each address.
};

/// What the connections of a server share. It may outlive the server: the devices handed over do.
struct DeviceShared {
	/// Sets it up.
	/// @param mainThread See executor.
	/// @param given See options.
	/// @throws std::runtime_error If the site has no page.
	DeviceShared(Executor& mainThread, DeviceServerOptions given);

	/// The addresses the server answers to, as a Host header names them.
	/// @param names Them.
	void setHosts(std::vector<std::string> names);
	/// Whether a Host header names this server. Any other name is a page from elsewhere that made its own name lead
	/// here (DNS rebinding).
	/// @param host The header.
	[[nodiscard]] bool isHost(std::string_view host) const;

	Executor& executor;          ///< Delivers messages; outlives every connection.
	DeviceServerOptions options; ///< Limits and times.
	DeviceSite site;             ///< What is given out.
	DeviceKeys keys;             ///< The codes and the devices.
	AddressRate failures;        ///< Wrong secrets by address.
	OpenConnections connections; ///< What is open now.
	/// The devices handed over and not destroyed yet, by id. Main thread only.
	std::unordered_map<std::string, DeviceConnection*> devices;

private:
	mutable std::mutex mutex_;       ///< Guards hosts_.
	std::vector<std::string> hosts_; ///< See setHosts().
};

/// A connection to a device server. Its reader thread reads the request and answers it; if it is a device's link, it
/// goes on with the opening (DeviceProtocol.hpp) and then reads records, and a writer thread seals and sends what is
/// queued. Messages and the close reach the main thread through the executor.
///
/// While the link opens, only the reader writes; then, only the writer.
class DeviceConnection final : public Channel {
public:
	/// Called once on the reader thread: with true when a device proved it has its secret, with false when the
	/// connection is over (a file was sent, or it was refused).
	using Settled = std::function<void(DeviceConnection& connection, bool accepted)>;

	/// Starts reading the request.
	/// @param shared What the server's connections share.
	/// @param connection The accepted connection, already counted in shared->connections.
	/// @param settled Called when it is known what the connection is.
	DeviceConnection(std::shared_ptr<DeviceShared> shared, std::unique_ptr<tcp::Connection> connection,
	                 Settled settled);
	/// Closes the connection and waits for its threads. On the main thread once handed over: nothing it posted runs
	/// after.
	~DeviceConnection() override;
	DeviceConnection(const DeviceConnection&) = delete;
	DeviceConnection& operator=(const DeviceConnection&) = delete;
	DeviceConnection(DeviceConnection&&) = delete;
	DeviceConnection& operator=(DeviceConnection&&) = delete;

	/// Queues one message (from the main thread); going over the queue's limit closes the link.
	/// @param message The message.
	void send(std::string_view message) override;

	/// The device, once settled as accepted.
	[[nodiscard]] const DeviceInfo& device() const noexcept { return device_; }
	/// Marks it as handed to its owner, on the main thread; the server finds it by its device from now on.
	void handOver();
	/// Closes the link; onClosed follows.
	void hangUp() noexcept { connection_->close(); }
	/// Closes the link and fires onClosed now, on the main thread: the same device connected again, and its old link
	/// is over before the new one is handed over.
	void replace();

private:
	using Clock = std::chrono::steady_clock; ///< For deadlines and silences.

	/// Something to send.
	struct Outgoing {
		/// What it is.
		enum class What : std::uint8_t {
			Message, ///< A message, cut into records.
			Ticket,  ///< The device's new ticket.
			Pong,    ///< The answer to a Ping record.
			Frame,   ///< A WebSocket frame, as it is.
			Close,   ///< A WebSocket frame, then the end.
		};
		What what = What::Message; ///< See What.
		std::string data;          ///< What it carries.
	};

	/// The reader thread.
	void readLoop();
	/// Reads the request and answers it.
	/// @return Whether a device's link opened.
	bool open();
	/// Reads the request's head into input_.
	/// @return Its length, or nullopt if it didn't come (answered, or gone).
	std::optional<std::size_t> readHead();
	/// Answers a request that is refused.
	/// @param status The HTTP status.
	/// @return false.
	bool refuse(int status);
	/// Upgrades the connection to a WebSocket.
	/// @param head The request's head.
	/// @param request What it says.
	/// @return Whether it was upgraded.
	bool upgrade(std::string_view head, const DeviceRequest& request);
	/// Runs the opening.
	/// @param agent The device's User-Agent.
	/// @return Whether the device proved it has its secret.
	bool openLink(std::string_view agent);
	/// Finds what is kept of the secret a Hello names, or refuses it.
	/// @param hello The Hello.
	/// @return It, or nullopt (refused).
	std::optional<Credential> credentialFor(const Hello& hello);
	/// Lets the device in, or refuses it, and starts the link.
	/// @param hello Its Hello.
	/// @param agent Its User-Agent.
	/// @param keys The link's keys.
	/// @return Whether it is in.
	bool letIn(const Hello& hello, std::string_view agent, LinkKeys keys);
	/// Waits for the next message of the opening.
	/// @return It, or nullopt (none came in time, or the protocol was broken: closed).
	std::optional<std::string> openingMessage();
	/// Closes an opening with a close code, and logs why.
	/// @param code The code.
	/// @param reason Why, for the log; never a secret.
	/// @return false.
	bool closeOpening(CloseCode code, std::string_view reason);
	/// Reads and handles records until the link ends.
	void readRecords();
	/// Handles one frame of an open link.
	/// @param event The frame.
	/// @return Whether to go on reading.
	bool handleFrame(FrameEvent& event);
	/// Handles one record.
	/// @param record The record.
	/// @return Whether to go on reading.
	bool handleRecord(const Record& record);
	/// Posts a whole message to the main thread, unless too many wait there.
	/// @param message The message.
	/// @return Whether to go on reading.
	bool deliver(std::string message);
	/// Ends an open link because the device broke the protocol, and logs why.
	/// @param code The close code.
	/// @param reason Why; never a secret.
	/// @return false.
	bool endLink(std::uint16_t code, std::string_view reason);

	/// Queues something for the writer; past the limit, the link closes.
	/// @param outgoing It.
	void queue(Outgoing outgoing);
	/// The writer thread.
	void writeLoop();
	/// Sends one queued thing.
	/// @param outgoing It.
	/// @return Whether to go on.
	bool write(Outgoing& outgoing);
	/// Seals and sends a record.
	/// @param kind What it holds.
	/// @param data What it carries.
	/// @return Whether it was sent.
	bool sendRecord(RecordKind kind, std::string_view data = {});
	/// Sends a Ping if it is time, or finds that the device has been silent for too long.
	/// @return Whether to go on.
	bool beat();
	/// Fires onClosed, the first time only. Main thread.
	void tellClosed();

	std::shared_ptr<DeviceShared> shared_;        ///< See the constructor.
	std::unique_ptr<tcp::Connection> connection_; ///< The socket.
	std::string address_;                         ///< Its address, as counted.
	Settled settled_;                             ///< See the constructor.
	Clock::time_point deadline_;                  ///< When the opening must be done.
	std::string input_;                           ///< Bytes received and not yet read (reader thread).
	FrameReader frames_;                          ///< Reads the device's frames.
	MessageParts parts_;                          ///< The message being received.
	DeviceInfo device_;                           ///< See device().
	std::optional<Opener> opener_;                ///< Opens what the device sends (reader thread).
	std::optional<Sealer> sealer_;                ///< Seals what is sent (writer thread).
	Clock::time_point pingAt_{};                  ///< When the next Ping is due (writer thread).
	std::atomic<Clock::rep> heard_{0};            ///< When the device last said something (Clock's ticks).
	std::atomic<std::size_t> unhandled_{0};       ///< Messages posted and not handled yet.
	std::atomic<std::size_t> unhandledBytes_{0};  ///< Their bytes.
	bool handedOver_ = false;                     ///< See handOver().
	bool toldClosed_ = false;                     ///< onClosed fired (main thread).

	std::mutex mutex_;             ///< Guards the queue.
	std::condition_variable wake_; ///< Wakes the writer.
	std::deque<Outgoing> output_;  ///< What to send, in order.
	std::size_t queuedBytes_ = 0;  ///< Its bytes.
	bool closing_ = false;         ///< A Close is queued: nothing goes after it.
	bool stopping_ = false;        ///< The destructor runs.

	std::shared_ptr<bool> alive_ = std::make_shared<bool>(true); ///< Guards tasks still posted after destruction.
	std::thread writer_;                                         ///< Runs writeLoop(), once the link is open.
	std::thread reader_;                                         ///< Runs readLoop(); started last.
};

} // namespace affresco::net::device
