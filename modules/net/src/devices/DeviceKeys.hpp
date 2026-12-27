#pragma once

/// @file
/// What a device server knows of codes and devices: the one code that works now, each device's tickets, and which
/// devices are connected. In memory only, and never a secret itself: ids and derived keys (DeviceProtocol.hpp).

#include "devices/DeviceProtocol.hpp"

#include "affresco/net/DeviceLink.hpp"

#include <chrono>
#include <cstddef>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::net::device {

/// The codes and the devices of one server. Thread-safe.
class DeviceKeys {
public:
	/// What take() decided for a device that proved it has its secret.
	enum class Taken : std::uint8_t {
		Yes,  ///< It is in: `device` and `ticket` are set.
		Gone, ///< Its secret stopped working meanwhile.
		Full, ///< As many devices as allowed are connected; its secret still works.
	};
	/// The answer of take().
	struct Take {
		Taken taken = Taken::Gone; ///< See Taken.
		DeviceInfo device;         ///< The device.
		Secret ticket;             ///< The ticket to give it.
	};

	/// Starts with no code and no device.
	/// @param codeLifetime How long a code works.
	/// @param maxConnected Devices connected at once.
	DeviceKeys(std::chrono::milliseconds codeLifetime, std::size_t maxConnected) noexcept
	    : codeLifetime_(codeLifetime), maxConnected_(maxConnected) {}

	/// Makes a new code; the one before stops working.
	/// @return Its secret, for the address on the screen. It isn't kept.
	[[nodiscard]] Secret newCode();
	/// Makes the current code useless.
	void endCode();
	/// Whether the current code still works.
	[[nodiscard]] bool codeLive() const;

	/// Finds what is kept of the secret a Hello names.
	/// @param hello The Hello.
	/// @return It, or nullopt if no such code or ticket works now.
	[[nodiscard]] std::optional<Credential> find(const Hello& hello) const;
	/// Whether an id is that of a code this server made earlier: a page left open, not someone guessing.
	/// @param hello The Hello.
	[[nodiscard]] bool wasCode(const Hello& hello) const;
	/// Counts a wrong proof for the current code; a few of them end it. Anything else that was named doesn't count: an
	/// id is 128 random bits, so only an attempt that names the code's own is one at the code.
	/// @param hello What the attempt named.
	void failed(const Hello& hello);
	/// Lets in a device that proved it has its secret: uses the code up, or makes the ticket's device current.
	/// @param hello The Hello it opened with.
	/// @param name What to call it, if it is new.
	/// @return What it decided. After Yes, release() must follow once its connection ends.
	[[nodiscard]] Take take(const Hello& hello, std::string_view name);
	/// The device has its new ticket: the one before stops working.
	/// @param id The device.
	void ticketKept(std::string_view id);
	/// A device's connection ended.
	/// @param id The device.
	void release(std::string_view id);
	/// Forgets a device and its tickets.
	/// @param id The device; an unknown one is ignored.
	void forget(std::string_view id);
	/// Whether a device is known: it connected, and wasn't forgotten.
	/// @param id The device.
	[[nodiscard]] bool knows(std::string_view id) const;
	/// Forgets every code and device.
	void forgetAll();

private:
	using Clock = std::chrono::steady_clock; ///< The time codes run out by.

	/// The code on the screen.
	struct Code {
		Credential credential;     ///< What is kept of it.
		Clock::time_point until{}; ///< When it stops working.
		int failures = 0;          ///< Wrong proofs so far.
	};
	/// A device that connected.
	struct Device {
		DeviceInfo info;                ///< What the application knows of it.
		Credential current;             ///< Its ticket.
		std::optional<Credential> next; ///< The one it was given last, until it is known to have it.
		int connections = 0;            ///< Its connections open (two for a moment, when it connects again).
	};

	/// Ends the current code; the caller holds the lock.
	void retireCode();
	/// The current code, if it still works; the caller holds the lock.
	[[nodiscard]] const Code* liveCode() const;
	/// The device a ticket belongs to; the caller holds the lock.
	/// @param id The ticket's id.
	/// @return It, or nullptr.
	[[nodiscard]] Device* deviceOf(const SecretId& id);
	/// Whether one more device may be connected; the caller holds the lock.
	/// @param device The one that connects, or nullptr for a new one.
	[[nodiscard]] bool hasRoom(const Device* device) const;
	/// Adds a device; the caller holds the lock.
	/// @param name What to call it.
	/// @return It.
	Device& addDevice(std::string_view name);

	std::chrono::milliseconds codeLifetime_; ///< See the constructor.
	std::size_t maxConnected_;               ///< See the constructor.
	mutable std::mutex mutex_;               ///< Guards what follows.
	std::optional<Code> code_;               ///< The code on the screen.
	std::deque<SecretId> oldCodes_;          ///< The ids of the last codes that stopped working.
	std::vector<Device> devices_;            ///< The devices, the oldest first.
	std::uint64_t lastDevice_ = 0;           ///< The number in the last device's id.
};

/// What to call a device, from the User-Agent of its browser or program: one of a few fixed names, never the header's
/// own text.
/// @param agent The header; anything.
/// @return "iPhone", "iPad", "Android phone", "Android tablet", "Mac", "Windows computer", "Linux computer" or
/// "Device".
[[nodiscard]] std::string_view deviceName(std::string_view agent) noexcept;

} // namespace affresco::net::device
