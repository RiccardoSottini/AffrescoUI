/// @file
/// A device's WebSocket in a page: the browser's, with binary messages, on the main thread.

#include "devices/DeviceSocket.hpp"

#include "devices/DeviceAddress.hpp"
#include "devices/DeviceProtocol.hpp"

#include <emscripten.h>

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>

// clang-format off

/// Opens a browser WebSocket; what happens goes to the affresco_device_* functions below, under its handle.
/// @param handle The connection's number (never 0).
/// @param url The ws:// URL.
/// @param maxBytes The largest message it takes: a larger one closes it.
/// @param timeout The milliseconds it may take to open.
/// @param silence The milliseconds it may receive nothing for, once open.
EM_JS(void, affresco_device_open, (unsigned handle, const char* url, double maxBytes, double timeout, double silence), {
	const sockets = globalThis.affrescoDeviceSockets = globalThis.affrescoDeviceSockets || new Map();
	let socket;
	try {
		socket = new WebSocket(UTF8ToString(url));
	} catch (error) {
		setTimeout(() => _affresco_device_closed(handle, 1006), 0);
		return;
	}
	socket.binaryType = "arraybuffer";
	const state = { socket, watch: 0 };
	sockets.set(handle, state);
	const over = code => {
		if (sockets.get(handle) !== state) return;
		sockets.delete(handle);
		clearInterval(state.watch);
		_affresco_device_closed(handle, code);
	};
	// The clock, not a timer per message: a phone that slept finds at once how long it heard nothing
	let heard = Date.now();
	state.watch = setInterval(() => {
		if (Date.now() - heard < (socket.readyState === WebSocket.CONNECTING ? timeout : silence)) return;
		socket.close();
		over(1006);
	}, 1000);
	socket.onopen = () => {
		heard = Date.now();
		if (sockets.get(handle) === state) _affresco_device_opened(handle);
	};
	socket.onmessage = event => {
		if (sockets.get(handle) !== state) return;
		heard = Date.now();
		const size = event.data instanceof ArrayBuffer ? event.data.byteLength : maxBytes + 1;
		if (size <= maxBytes) {
			HEAPU8.set(new Uint8Array(event.data), _affresco_device_buffer());
			if (_affresco_device_message(handle, size)) return;
		}
		socket.close();
		over(1006);
	};
	socket.onclose = event => over(event.code);
});

/// Sends a binary message on an open connection.
/// @param handle The connection.
/// @param bytes The message.
/// @param size Its size.
/// @param maxQueued The most bytes the browser may hold unsent, this message included.
/// @return 0 if it was refused (not open, or too much is queued).
EM_JS(int, affresco_device_send, (unsigned handle, const void* bytes, int size, double maxQueued), {
	const state = globalThis.affrescoDeviceSockets && globalThis.affrescoDeviceSockets.get(handle);
	if (!state || state.socket.readyState !== WebSocket.OPEN) return 0;
	if (state.socket.bufferedAmount + size > maxQueued) return 0;
	state.socket.send(HEAPU8.slice(bytes, bytes + size));
	return 1;
});

/// Closes a connection: nothing more is told about it.
/// @param handle The connection.
EM_JS(void, affresco_device_close, (unsigned handle), {
	const sockets = globalThis.affrescoDeviceSockets;
	const state = sockets && sockets.get(handle);
	if (!state) return;
	sockets.delete(handle);
	clearInterval(state.watch);
	state.socket.close(1000);
});

/// The runtime functions the socket code above calls, which the linker must keep.
EM_JS_DEPS(affresco_device, "$UTF8ToString");

// clang-format on

namespace affresco::net::device {

namespace {

/// What the tasks posted to the main loop share with the socket.
struct Told {
	/// Keeps the handlers.
	/// @param handlers Them.
	explicit Told(DeviceSocketEvents handlers) : events(std::move(handlers)) {}
	DeviceSocketEvents events; ///< The handlers.
	bool over = false;         ///< The socket is gone, or `closed` was told: nothing more is.
	std::size_t backlog = 0;   ///< Bytes of the messages posted and not told.
};

class BrowserDeviceSocket;

/// The open connections, by handle.
/// @return The map.
std::unordered_map<std::uint32_t, BrowserDeviceSocket*>& deviceSockets() {
	static std::unordered_map<std::uint32_t, BrowserDeviceSocket*> map;
	return map;
}

/// A connection through the browser's WebSocket. Everything is told through the executor, never inside a call.
class BrowserDeviceSocket final : public DeviceSocket {
public:
	/// Starts connecting.
	/// @param executor See openDeviceSocket().
	/// @param url The WebSocket's address.
	/// @param events See openDeviceSocket().
	BrowserDeviceSocket(Executor& executor, const std::string& url, DeviceSocketEvents events)
	    : executor_(executor), told_(std::make_shared<Told>(std::move(events))) {
		static std::uint32_t lastHandle = 0;
		if(++lastHandle == 0) ++lastHandle; // 0 is no handle
		handle_ = lastHandle;
		deviceSockets()[handle_] = this;
		constexpr double second = 1000;
		affresco_device_open(handle_, url.c_str(), static_cast<double>(maxSealedBytes), openTimeoutSeconds * second,
		                     static_cast<double>(silenceLimit.count()) * second);
	}
	/// Closes it.
	~BrowserDeviceSocket() override {
		told_->over = true;
		deviceSockets().erase(handle_);
		affresco_device_close(handle_);
	}
	BrowserDeviceSocket(const BrowserDeviceSocket&) = delete;
	BrowserDeviceSocket& operator=(const BrowserDeviceSocket&) = delete;
	BrowserDeviceSocket(BrowserDeviceSocket&&) = delete;
	BrowserDeviceSocket& operator=(BrowserDeviceSocket&&) = delete;

	bool send(std::string_view bytes) override {
		return !ended_ && affresco_device_send(handle_, bytes.data(), static_cast<int>(bytes.size()),
		                                       static_cast<double>(maxSocketBacklog)) != 0;
	}

	void close() override {
		if(ended_) return;
		affresco_device_close(handle_);
		closed(1000);
	}

	/// The browser opened it.
	void opened() {
		post([](const Told& told) { told.events.opened(); });
	}

	/// The browser received a message.
	/// @param message The message.
	/// @return false if too much waits to be handled: the browser closes it.
	bool message(std::string message) {
		if(told_->backlog + message.size() > maxSocketBacklog) return false;
		told_->backlog += message.size();
		post([this, message = std::move(message)](Told& told) {
			told.backlog -= message.size();
			if(ended_) return;
			const auto tell = told.events.message; // a copy: the handler may destroy the socket
			tell(message);
		});
		return true;
	}

	/// The browser closed it.
	/// @param code The close code.
	void closed(int code) {
		if(std::exchange(ended_, true)) return;
		post([code](Told& told) {
			told.over = true;
			told.events.closed(code);
		});
	}

private:
	/// Posts an event.
	/// @param tell Tells it, unless the socket is over by then.
	void post(std::function<void(Told&)> tell) {
		executor_.post([told = told_, tell = std::move(tell)] {
			if(!told->over) tell(*told);
		});
	}

	Executor& executor_;         ///< See the constructor.
	std::shared_ptr<Told> told_; ///< See Told.
	std::uint32_t handle_ = 0;   ///< The browser's connection.
	bool ended_ = false;         ///< It closed: `closed` is posted, and no message is told any more.
};

/// Where the page puts a message for affresco_device_message(): one at a time, on the one thread there is.
/// @return The bytes: as many as the longest message.
std::array<char, maxSealedBytes>& messageBuffer() {
	static std::array<char, maxSealedBytes> buffer{};
	return buffer;
}

/// The connection of a handle, if it is still there.
/// @param handle The handle.
/// @return It, or nullptr.
BrowserDeviceSocket* deviceSocketOf(std::uint32_t handle) {
	const auto it = deviceSockets().find(handle);
	return it == deviceSockets().end() ? nullptr : it->second;
}

} // namespace

} // namespace affresco::net::device

/// A device's browser WebSocket opened.
/// @param handle The connection.
extern "C" EMSCRIPTEN_KEEPALIVE void affresco_device_opened(std::uint32_t handle) {
	if(auto* socket = affresco::net::device::deviceSocketOf(handle)) socket->opened();
}

/// Where the page puts the next message it received.
/// @return messageBuffer().
extern "C" EMSCRIPTEN_KEEPALIVE char* affresco_device_buffer() { return affresco::net::device::messageBuffer().data(); }

/// A device's browser WebSocket received a message, now in affresco_device_buffer().
/// @param handle The connection.
/// @param size Its size, within the buffer's.
/// @return 0 if it can't be taken: the connection closes.
extern "C" EMSCRIPTEN_KEEPALIVE int affresco_device_message(std::uint32_t handle, int size) {
	auto* socket = affresco::net::device::deviceSocketOf(handle);
	const char* const bytes = affresco::net::device::messageBuffer().data();
	return socket && socket->message(std::string(bytes, static_cast<std::size_t>(size))) ? 1 : 0;
}

/// A device's browser WebSocket closed (or couldn't open).
/// @param handle The connection.
/// @param code Its close code.
extern "C" EMSCRIPTEN_KEEPALIVE void affresco_device_closed(std::uint32_t handle, int code) {
	if(auto* socket = affresco::net::device::deviceSocketOf(handle)) socket->closed(code);
}

namespace affresco::net::device {

std::unique_ptr<DeviceSocket> openDeviceSocket(Executor& executor, const std::string& address, std::uint16_t port,
                                               DeviceSocketEvents events) {
	const std::string url = "ws://" + authorityOf(address, port) + std::string(linkPath);
	return std::make_unique<BrowserDeviceSocket>(executor, url, std::move(events));
}

} // namespace affresco::net::device
