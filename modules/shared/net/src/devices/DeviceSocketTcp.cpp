/// @file
/// A device's WebSocket over TCP, outside a browser.

#include "devices/DeviceSocket.hpp"

#include "devices/DeviceAddress.hpp"
#include "devices/DeviceProtocol.hpp"
#include "http/Http.hpp"
#include "affresco/net/Random.hpp"
#include "Tcp.hpp"
#include "websocket/WebSocketFrames.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <span>
#include <thread>
#include <utility>

#ifdef __APPLE__
#include <TargetConditionals.h>
#if TARGET_OS_IPHONE
#include <cstdlib>
#include <sys/sysctl.h>
#endif
#elif defined(__ANDROID__) // NOLINT(readability-use-concise-preprocessor-directives): #elifdef is C++23
#include <sys/system_properties.h>
#endif

namespace affresco::net::device {

namespace {

constexpr int noClose = 1006;                    ///< The close code when the connection just went away.
constexpr std::size_t maxAnswerBytes = 8192;     ///< The longest answer to the upgrade.
constexpr std::chrono::seconds writeTimeout{15}; ///< The longest one message may take to send.

/// Random bytes as text.
/// @tparam Count How many.
template <std::size_t Count> std::string randomText() {
	std::string text(Count, '\0');
	fillRandom(std::as_writable_bytes(std::span(text)));
	return text;
}

/// A frame from a client: masked with a random key, as the protocol asks of one.
/// @param opcode Its opcode.
/// @param payload Its payload.
std::string clientFrame(Opcode opcode, std::string_view payload) {
	std::array<std::uint8_t, 4> mask{};
	fillRandom(std::as_writable_bytes(std::span(mask)));
	return encodeFrame(opcode, payload, mask);
}

/// What this end says it runs on, as a browser does: the kind of device alone (deviceName() reads it), never its name,
/// its model or its person's.
/// @return A User-Agent.
std::string_view systemAgent() {
#if defined(__APPLE__) && TARGET_OS_IPHONE
	std::array<char, 64> model{};
	std::size_t size = model.size() - 1U;
	const char* simulated = std::getenv("SIMULATOR_MODEL_IDENTIFIER"); // NOLINT(concurrency-mt-unsafe): only read
	if(!simulated && sysctlbyname("hw.machine", model.data(), &size, nullptr, 0) != 0) model.fill('\0');
	const std::string_view machine = simulated ? simulated : model.data();
	return machine.starts_with("iPad") ? "AffrescoUI (iPad)" : "AffrescoUI (iPhone)";
#elif defined(__APPLE__) // NOLINT(readability-use-concise-preprocessor-directives): #elifdef is C++23
	return "AffrescoUI (Macintosh)";
#elif defined(__ANDROID__) // NOLINT(readability-use-concise-preprocessor-directives): #elifdef is C++23
	std::array<char, PROP_VALUE_MAX> kind{};
	static_cast<void>(__system_property_get("ro.build.characteristics", kind.data()));
	return std::string_view(kind.data()).contains("tablet") ? "AffrescoUI (Android)" : "AffrescoUI (Android; Mobile)";
#elif defined(_WIN32) // NOLINT(readability-use-concise-preprocessor-directives): #elifdef is C++23
	return "AffrescoUI (Windows)";
#else
	return "AffrescoUI (Linux)";
#endif
}

/// The connection: a thread that opens and reads it, and one that writes.
class TcpDeviceSocket final : public DeviceSocket {
public:
	/// Starts opening.
	/// @param executor See openDeviceSocket().
	/// @param address See openDeviceSocket().
	/// @param port See openDeviceSocket().
	/// @param events See openDeviceSocket().
	TcpDeviceSocket(Executor& executor, std::string address, std::uint16_t port, DeviceSocketEvents events)
	    : executor_(executor), address_(std::move(address)), port_(port),
	      told_(std::make_shared<Told>(std::move(events))) {
		reader_ = std::thread([this] { run(); });
	}
	/// Closes it and waits for its threads.
	~TcpDeviceSocket() override {
		told_->over = true;
		end();
		reader_.join(); // first: it is what starts the writer
		if(writer_.joinable()) writer_.join();
	}
	TcpDeviceSocket(const TcpDeviceSocket&) = delete;
	TcpDeviceSocket& operator=(const TcpDeviceSocket&) = delete;
	TcpDeviceSocket(TcpDeviceSocket&&) = delete;
	TcpDeviceSocket& operator=(TcpDeviceSocket&&) = delete;

	bool send(std::string_view bytes) override { return queue(clientFrame(Opcode::Binary, bytes)); }

	void close() override {
		told_->deaf = true;
		end();
	}

private:
	/// What the tasks posted to the main thread share with the socket. Its fields but `backlog` belong to the main
	/// thread.
	struct Told {
		/// Keeps the handlers.
		/// @param handlers Them.
		explicit Told(DeviceSocketEvents handlers) : events(std::move(handlers)) {}
		DeviceSocketEvents events;           ///< The handlers.
		bool over = false;                   ///< The socket is gone, or `closed` was told: nothing more is.
		bool deaf = false;                   ///< close() was called: only `closed` is told.
		std::atomic<std::size_t> backlog{0}; ///< Bytes of the messages posted and not told.
	};

	/// Posts an event.
	/// @param tell Tells it, unless the socket is over by then.
	void post(std::function<void(Told&)> tell) {
		executor_.post([told = told_, tell = std::move(tell)] {
			if(!told->over) tell(*told);
		});
	}

	/// The reader thread: opens, reads, and tells the end.
	void run() {
		int code = noClose;
		if(upgrade()) {
			writer_ = std::thread([this] { writeLoop(); });
			post([](const Told& told) {
				if(!told.deaf) told.events.opened();
			});
			code = readLoop();
		}
		end();
		post([code](Told& told) {
			told.over = true;
			told.events.closed(code);
		});
	}

	/// Connects and asks for the WebSocket.
	/// @return Whether the server agreed.
	bool upgrade() {
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{openTimeoutSeconds};
		auto opened = tcp::Connection::open(address_, port_, std::chrono::seconds{openTimeoutSeconds}, ending_);
		if(!opened) return false;
		{
			const std::scoped_lock lock(mutex_);
			connection_ = std::move(opened);
		}
		if(ending_) return false;
		const std::string host = authorityOf(address_, port_);
		const std::string key = base64(randomText<16>());
		const std::string request = "GET " + std::string(linkPath) + " HTTP/1.1\r\nHost: " + host +
		                            "\r\nOrigin: http://" + host + "\r\nUser-Agent: " + std::string(systemAgent()) +
		                            "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\n" +
		                            "Sec-WebSocket-Key: " + key + "\r\n\r\n";
		if(!connection_->send(request, writeTimeout)) return false;
		std::size_t end = std::string::npos;
		while((end = input_.find("\r\n\r\n")) == std::string::npos) {
			const auto left =
			    std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
			if(input_.size() > maxAnswerBytes || left.count() <= 0) return false;
			if(connection_->receive(input_, left) != tcp::Received::Data) return false;
		}
		const auto answer = parseHeaderBlock(std::string_view(input_).substr(0, end + 4));
		input_.erase(0, end + 4);
		return answer && parseStatusLine(answer->firstLine) == 101 &&
		       findHeader(answer->headers, "sec-websocket-accept") == acceptKey(key);
	}

	/// Reads messages until the connection ends.
	/// @return The close code.
	int readLoop() {
		FrameReader frames(false, maxSealedBytes, Opcode::Binary);
		for(;;) {
			frames.feed(input_);
			input_.clear();
			while(auto event = frames.next())
				if(const auto code = handle(std::move(*event))) return *code;
			if(connection_->receive(input_, silenceLimit) != tcp::Received::Data)
				return noClose; // or silent for too long
		}
	}

	/// Handles a frame.
	/// @param event The frame.
	/// @return The close code, if it ends the connection.
	std::optional<int> handle(FrameEvent event) {
		switch(event.kind) {
		case FrameEvent::Kind::Message: {
			const std::size_t size = event.data.size();
			if(told_->backlog.fetch_add(size) + size > maxSocketBacklog) return noClose;
			post([message = std::move(event.data)](Told& told) {
				told.backlog -= message.size();
				if(told.deaf) return;
				const auto tell = told.events.message; // a copy: the handler may destroy the socket
				tell(message);
			});
			return std::nullopt;
		}
		case FrameEvent::Kind::Ping:
			static_cast<void>(queue(clientFrame(Opcode::Pong, event.data)));
			return std::nullopt;
		case FrameEvent::Kind::Pong:
			return std::nullopt;
		case FrameEvent::Kind::Close:
		case FrameEvent::Kind::Error:
			return event.code;
		}
		return noClose;
	}

	/// Queues bytes for the writer.
	/// @param bytes The bytes.
	/// @return false if it is ending, or too much is queued.
	bool queue(std::string bytes) {
		{
			const std::scoped_lock lock(mutex_);
			if(ending_ || queuedBytes_ + bytes.size() > maxSocketBacklog) return false;
			queuedBytes_ += bytes.size();
			output_.push_back(std::move(bytes));
		}
		wake_.notify_one();
		return true;
	}

	/// The writer thread: sends what is queued, in order.
	void writeLoop() {
		for(;;) {
			std::string bytes;
			{
				std::unique_lock lock(mutex_);
				wake_.wait(lock, [this] { return ending_ || !output_.empty(); });
				if(ending_) return;
				bytes = std::move(output_.front());
				output_.pop_front();
				queuedBytes_ -= bytes.size();
			}
			if(!connection_->send(bytes, writeTimeout)) end();
		}
	}

	/// Ends the connection, from any thread: both threads return.
	void end() {
		{
			const std::scoped_lock lock(mutex_);
			ending_ = true;
			if(connection_) connection_->close();
		}
		wake_.notify_all();
	}

	Executor& executor_;         ///< See the constructor.
	std::string address_;        ///< See the constructor.
	std::uint16_t port_;         ///< See the constructor.
	std::shared_ptr<Told> told_; ///< See Told.
	std::string input_;          ///< Bytes received and not read yet (reader thread).

	std::mutex mutex_;                            ///< Guards what follows.
	std::condition_variable wake_;                ///< Wakes the writer.
	std::atomic<bool> ending_{false};             ///< end() was called.
	std::unique_ptr<tcp::Connection> connection_; ///< The connection, once made; never replaced.
	std::deque<std::string> output_;              ///< Frames to send.
	std::size_t queuedBytes_ = 0;                 ///< Their bytes.

	std::thread writer_; ///< Runs writeLoop(), once open.
	std::thread reader_; ///< Runs run(); started last.
};

} // namespace

std::unique_ptr<DeviceSocket> openDeviceSocket(Executor& executor, const std::string& address, std::uint16_t port,
                                               DeviceSocketEvents events) {
	return std::make_unique<TcpDeviceSocket>(executor, address, port, std::move(events));
}

} // namespace affresco::net::device
