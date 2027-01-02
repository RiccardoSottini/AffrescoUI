#pragma once

/// @file
/// Keeps a device connected to the computer whose app it shows: the first connection with the code, scanned or pasted,
/// then each one after with the ticket the computer gave, tried again with growing waits when the connection is lost (a
/// phone's browser closes its sockets in the background). It decides; the page and the network are functions
/// (MirrorPage), which the browser's page, the player and the launcher give, and tests fake.

#include <affresco/core/Channel.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace host {

/// What the page (or the window) tells the person.
enum class MirrorState : std::uint8_t {
	Connecting, ///< The first connection is under way.
	Open,       ///< The app shows and follows the computer: the page tells nothing.
	Expired,    ///< The code was used or has expired, or the computer forgot this device: a new one is needed.
	Lost        ///< The connection is lost, and is tried again.
};

/// What a MirrorLink works with: a browser's page, or a native window that shows the app. Every function runs on the
/// main thread.
struct MirrorPage {
	std::string url{};    ///< The page's address as opened, the code's secret after its `#` if it had one.
	std::string ticket{}; ///< The ticket kept from an earlier connection; empty for none.
	/// Opens a connection (net::openDeviceLink()): with the code's address and no ticket, or the plain address and one.
	/// Returns nullptr for an address that holds no code.
	std::function<std::unique_ptr<affresco::Channel>(const std::string& url, const std::string& ticket,
	                                                 std::function<void(const std::string&)> onTicket)>
	    open{};
	std::function<void(std::unique_ptr<affresco::Channel>)> use{}; ///< Gives the app a new connection.
	std::function<void(const std::string&)> keepTicket{};          ///< Keeps the ticket for the next visit.
	std::function<void()> forgetTicket{};                          ///< Forgets the ticket kept.
	/// Asks whether the computer still answers at the address (without a code), which tells a refusal from a network
	/// that is away.
	std::function<void(const std::string& address, std::function<void(bool reachable)> answered)> probe{};
	std::function<void(double milliseconds, std::function<void()>)> after{}; ///< Runs a task later.
	std::function<void(MirrorState)> show{};                                 ///< Tells the person.
	bool silent = false; ///< Whether this program opens no sound (a hidden run, a test): MirroredApp gives none.
};

/// The connection of a device to the computer, kept while its page or window is open.
class MirrorLink {
public:
	/// The first wait before trying again, in milliseconds; each one after is twice as long.
	static constexpr double firstWaitMs = 500.0;
	/// The longest wait, in milliseconds.
	static constexpr double longestWaitMs = 15'000.0;
	/// How many times in a row a ticket is refused before it is forgotten: a computer busy once keeps its device.
	static constexpr int mostRefusals = 3;

	/// Connects nothing yet.
	/// @param page What it works with.
	explicit MirrorLink(MirrorPage page);
	/// Drops what is under way.
	~MirrorLink();
	MirrorLink(const MirrorLink&) = delete;            ///< The page's callbacks refer to it.
	MirrorLink& operator=(const MirrorLink&) = delete; ///< The page's callbacks refer to it.

	/// Connects: with the code while it is unused, else with the ticket; without either, a new code is needed.
	void connect();
	/// Hears that the connection given last closed (DeviceMirror::onClosed).
	void closed();
	/// Hears that the app shows for the first time.
	void opened();
	/// Hears, before connect(), that the app shows already, from an earlier link: MirrorState::Open is told once the
	/// computer answers this one.
	void showing();
	/// Hears that the person looks at the page again: a lost connection is tried at once.
	void woken();

private:
	/// Takes a refusal: the code gives way to the ticket if there is one, a ticket is forgotten after mostRefusals.
	void refused();
	/// Tells the person the connection is lost and tries again after the wait, which grows.
	void retry();
	/// Says that nothing here can connect.
	void expire() const;
	/// Runs a task unless another connection was tried meanwhile, or this has gone.
	/// @param task The task.
	/// @return The guarded task.
	[[nodiscard]] std::function<void()> guarded(std::function<void()> task) const;

	MirrorPage page_;              ///< What it works with.
	std::string code_;             ///< The address with the code's secret, until it is used or refused.
	std::string address_;          ///< The address without it.
	std::shared_ptr<int> attempt_; ///< Which connection is under way; tasks hold it weakly.
	double wait_ = firstWaitMs;    ///< The next wait.
	int refusals_ = 0;             ///< Refusals of the ticket in a row.
	bool withCode_ = false;        ///< Whether the connection under way uses the code.
	bool accepted_ = false;        ///< Whether the computer accepted the connection under way.
	bool opened_ = false;          ///< Whether the app has shown.
	bool waiting_ = false;         ///< Whether it waits to try again.
	bool lost_ = false;            ///< Whether the page says so still.
};

} // namespace host
