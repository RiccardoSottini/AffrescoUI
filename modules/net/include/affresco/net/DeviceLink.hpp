#pragma once

/// @file
/// The link between this machine and the person's other devices (a phone's browser): a DeviceServer that gives out the
/// browser build on the local network and accepts the devices that scanned its code, and openDeviceLink(), the
/// device's end. Every message is encrypted and authenticated with a key both ends derive from a secret that only
/// the code on the screen carries, so the network between them reads and changes nothing.

#include "affresco/core/Channel.hpp"
#include "affresco/core/Executor.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::net {

/// What a DeviceServer accepts.
struct DeviceServerOptions {
	std::filesystem::path site; ///< The folder of the browser build (its page `device.html`, the program, its data).
	std::uint16_t port = 0;     ///< The port; 0 for any free one.
	bool loopbackOnly = false;  ///< Listen on 127.0.0.1 only (tests).
	std::size_t maxDevices = 4; ///< Devices connected at once; more are refused.
	std::chrono::milliseconds codeLifetime{120'000};     ///< How long a code can be used, once.
	std::chrono::milliseconds handshakeTimeout{10'000};  ///< From a connection to its proof of the secret.
	std::size_t maxMessageBytes = std::size_t{32} << 20; ///< The longest message a device may send.
	/// How often a link is checked: a device that says nothing for two and a half times that is gone.
	std::chrono::milliseconds heartbeat{10'000};
};

/// A device that connected.
struct DeviceInfo {
	std::string id;   ///< Unique while the server lives; the same when the device connects again.
	std::string name; ///< What to call it, from what its browser says ("iPhone", "Android phone"); never trusted.
};

/// Gives out the browser build and accepts devices, while it exists: made when the person asks to open an app on
/// another device, never by a document, a peer or an agent. It keeps nothing on disk, so ending it (or the app)
/// forgets every device. Threads: its own; every callback runs through the executor.
class DeviceServer {
public:
	/// Receives each device that proved it has the secret, with its encrypted channel. A device that connects again
	/// has its old channel closed first (onClosed), if that was still open.
	using Connected = std::function<void(std::unique_ptr<Channel> channel, DeviceInfo device)>;

	/// Listens on the local network.
	/// @param executor Delivers devices and their messages on the main thread; outlives the server.
	/// @param onConnected Receives each device.
	/// @param options What it accepts.
	/// @throws std::runtime_error If the site's page is missing or the port can't be listened on.
	DeviceServer(Executor& executor, Connected onConnected, DeviceServerOptions options);
	/// Stops listening and forgets every device (channels already given out belong to their owner).
	~DeviceServer();
	DeviceServer(const DeviceServer&) = delete;
	DeviceServer& operator=(const DeviceServer&) = delete;
	DeviceServer(DeviceServer&&) = delete;
	DeviceServer& operator=(DeviceServer&&) = delete;

	/// A new code: the address to open on the device, with a new secret after its `#` (a browser never sends that
	/// part). It works once, for codeLifetime; the code before it stops working.
	/// @return "http://192.168.1.4:49200/device.html#...", or empty when the machine has no local network address.
	[[nodiscard]] std::string newCode();
	/// Makes the current code useless, as when the person closes the panel that shows it.
	void endCode();
	/// Whether the current code can still be used.
	[[nodiscard]] bool codeLive() const;
	/// Forgets a device: it can't connect again without a new code. Its channel, if open, closes.
	/// @param id Its DeviceInfo::id.
	void forget(std::string_view id);
	/// The port it listens on.
	[[nodiscard]] std::uint16_t port() const noexcept;

private:
	class State;
	std::shared_ptr<State> state_; ///< Shared with its threads and the posted tasks.
};

/// The device's end: connects to the DeviceServer that gave out the page.
/// @param executor Delivers messages on the main thread; outlives the channel.
/// @param url The page's address as opened, its secret after the `#`; or without one, to connect again with @p ticket.
/// @param ticket What an earlier connection was given (@p onTicket), or empty.
/// @param onTicket Receives the secret this device connects again with, for the page to keep (never logged): a new one
/// after every connection, in place of the last. Empty if the server doesn't take @p ticket any more: the page forgets
/// it, and only a new code helps. onClosed follows.
/// @return The channel (messages sent before the handshake wait for it; a refusal closes it), or nullptr if the
/// address or the secret isn't one a DeviceServer makes.
[[nodiscard]] std::unique_ptr<Channel> openDeviceLink(Executor& executor, std::string_view url, std::string_view ticket,
                                                      std::function<void(const std::string&)> onTicket);

} // namespace affresco::net
