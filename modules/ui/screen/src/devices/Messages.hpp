#pragma once

/// @file
/// devices: the messages between an app's home and its devices (modules/ui/screen/README.md, "One app on several
/// devices"): their limits, long ones sent in parts, and what a record looks like in one.

#include "affresco/core/Channel.hpp"
#include "affresco/core/Json.hpp"
#include "affresco/data/Store.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::devices {

inline constexpr int protocolVersion = 1; ///< The messages' version: both ends speak the same one.

/// The author of a change of the app made on a device (Repository::submit()).
inline constexpr std::string_view deviceAuthor = "device";

/// What the home accepts from a device, which it treats as anyone's. A device's own end stays well inside.
struct HomeLimits {
	static constexpr std::size_t messageBytes = std::size_t{8} << 20; ///< One message, its parts joined.
	static constexpr std::size_t stateChanges = 512;                  ///< State places in one write.
	static constexpr std::size_t recordChanges = 512;                 ///< Records in one write.
	static constexpr double placesAtOnce = 8192.0;    ///< State places one write after the other: twice a backlog.
	static constexpr double placesPerSecond = 1000.0; ///< State places on average.
	static constexpr double recordsAtOnce = 8192.0;   ///< Records one write after the other.
	static constexpr double recordsPerSecond = 500.0; ///< Records on average.
	static constexpr std::size_t membersPassed = std::size_t{16} << 20; ///< membersAround() one write's places.
	static constexpr double workAtOnce = 2.0;       ///< Seconds of work its messages give, one after the other.
	static constexpr double workPerSecond = 0.25;   ///< The same, on average: the rest is the person's at the home.
	static constexpr std::size_t smallBytes = 4096; ///< One message, but for a write, a change, a request and a part.
	static constexpr std::size_t revisionBytes = std::size_t{4} << 20; ///< One change of the app.
	static constexpr std::size_t heldMessages = 64; ///< Messages held while the home looks at another version.
	static constexpr std::size_t heldBytes = std::size_t{16} << 20; ///< Their size in all.
	static constexpr double messagesAtOnce = 1000.0;                ///< Messages one after the other.
	static constexpr double messagesPerSecond = 300.0;              ///< Messages on average.
	static constexpr double bytesAtOnce = 64.0 * 1024.0 * 1024.0;   ///< Bytes one after the other.
	static constexpr double bytesPerSecond = 8.0 * 1024.0 * 1024.0; ///< Bytes on average.
	static constexpr double requestsAtOnce = 10.0;   ///< Requests to the assistant, or changes of the app, at once.
	static constexpr double requestsPerSecond = 0.5; ///< The same, on average.
	static constexpr std::size_t openRequests = 4;   ///< Requests to the assistant a device has open.
	static constexpr std::size_t askBytes = 16384;   ///< A request's text.
	static constexpr std::size_t askDetails = 65536; ///< Its options and picks, as JSON.
	static constexpr std::size_t nameBytes = 128;    ///< What a part shown alone is called.
	static constexpr std::size_t offerText = 80;     ///< The beginning of the text an offer to go on tells of, bytes.
};

/// How much is on its way before the sender waits to hear it arrived.
struct FlowLimits {
	static constexpr std::size_t messages = 8;                        ///< Messages.
	static constexpr std::size_t partBytes = std::size_t{256} << 10;  ///< A message longer than this goes in parts.
	static constexpr std::size_t waitingChanges = 4096;               ///< A device's changes waiting to go.
	static constexpr std::size_t waitingBytes = std::size_t{4} << 20; ///< Their size, about.
};

/// What the person is in the middle of, as one message takes it to another device.
struct ContinueLimits {
	static constexpr std::size_t places = 512;                        ///< State places.
	static constexpr std::size_t stateBytes = std::size_t{512} << 10; ///< Their size in all, about.
	static constexpr std::size_t messageBytes = std::size_t{2} << 20; ///< The message.
};

/// What an end of the link can do that older ones can't, as it says when it begins ("can"): the other end sends it
/// nothing else of the kind.
inline constexpr const char* canContinue = "continue"; ///< Goes on with what the person was in the middle of.
inline constexpr const char* canShowPart = "show";     ///< Shows a part of the app alone.

/// Whether an end said it can do something.
/// @param message Its first message.
/// @param what One of the above.
/// @return Whether it did.
[[nodiscard]] bool can(const json& message, const char* what);

/// The files of an app a device may fetch.
struct FileLimits {
	static constexpr std::size_t files = 1024;                        ///< Files offered.
	static constexpr std::size_t looked = 8192;                       ///< Names looked up, and files of folders seen.
	static constexpr std::size_t bytes = std::size_t{32} << 20;       ///< One file.
	static constexpr std::size_t allBytes = std::size_t{96} << 20;    ///< All of them.
	static constexpr std::size_t chunkBytes = std::size_t{192} << 10; ///< One piece of a file, before base64.
};

/// Sends a message, in parts when it is long: `{"type": "part", "last", "text"}`, the text cut between characters.
/// @param channel The channel.
/// @param message The message.
void sendMessage(Channel& channel, const json& message);

/// Joins the parts of long messages back.
class Assembler {
public:
	/// How long a message may be, from how it begins.
	using Longest = std::size_t (*)(std::string_view beginning);
	/// An assembler of messages of at most a size.
	/// @param most The most bytes of one message, parts joined.
	/// @param allowed What a message's own kind allows, asked before it is read; nullptr: `most` for each.
	explicit Assembler(std::size_t most, Longest allowed = nullptr) noexcept : most_(most), longest_(allowed) {}
	/// Takes what a channel delivered.
	/// @param text The text, from the other end: anything.
	/// @return A whole message, or std::nullopt when more of it is to come.
	/// @throws DocumentError If it isn't a message, or is longer than allowed.
	[[nodiscard]] std::optional<json> take(const std::string& text);

private:
	/// Reads a whole message, or a part.
	/// @param text The text.
	/// @return It.
	/// @throws DocumentError If it isn't a message, or is longer than its kind may be.
	[[nodiscard]] json read(const std::string& text) const;
	/// How long a text may be.
	/// @param text The text, or its beginning.
	/// @return It.
	[[nodiscard]] std::size_t longest(std::string_view text) const;

	std::size_t most_;   ///< See the constructor.
	Longest longest_;    ///< See the constructor.
	std::string joined_; ///< The parts so far.
};

/// How long a message from a device may be: a few KB, but for a write, a change of the app and a part of one, and a
/// request to the assistant. The kind comes first in a message, as sendMessage() writes one.
/// @param beginning How the message begins.
/// @return The most bytes.
[[nodiscard]] std::size_t longestFrom(std::string_view beginning);

/// A budget that fills with time: so many at once, so many a second.
class Allowance {
public:
	/// A full one.
	/// @param most The most it holds.
	/// @param perSecond How much it gains a second.
	Allowance(double most, double perSecond) noexcept : most_(most), perSecond_(perSecond), left_(most) {}
	/// Spends some of it.
	/// @param amount How much.
	/// @param now The time, in seconds of any steady clock.
	/// @return Whether there was enough.
	[[nodiscard]] bool spend(double amount, double now) noexcept;

private:
	double most_;       ///< See the constructor.
	double perSecond_;  ///< See the constructor.
	double left_;       ///< What it holds.
	double at_ = 0.0;   ///< When it was last brought up to date.
	bool used_ = false; ///< Whether at_ is set.
};

/// A record as a message carries it.
/// @param record The record.
/// @return `{"id", "created", "updated", "at", "fields"}`, "at" being its place in the stored order.
[[nodiscard]] json toMessage(const data::PlacedRecord& record);

/// Reads a record a message carries.
/// @param value The value, from the home.
/// @return It.
/// @throws DocumentError If it isn't one.
[[nodiscard]] data::PlacedRecord recordIn(const json& value);

/// The value of a member, whatever the value is.
/// @param value The value, from the other end.
/// @param key The member.
/// @return It; null if there is none.
[[nodiscard]] const json& member(const json& value, const char* key);
/// The text of a member.
/// @param value The value.
/// @param key The member.
/// @return It; empty if there is none, or it isn't text.
[[nodiscard]] std::string textOf(const json& value, const char* key);
/// The whole number of a member.
/// @param value The value.
/// @param key The member.
/// @return It; 0 if there is none, or it isn't one.
[[nodiscard]] std::uint64_t numberOf(const json& value, const char* key);

/// Letters and digits nobody can guess.
/// @return 32 of them.
[[nodiscard]] std::string randomName();

} // namespace affresco::devices
