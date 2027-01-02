#pragma once

/// @file
/// The live binding's messages (RFC 0009 section 5), apart from any socket: a caller's text in, what it asks out; what
/// the server says in, its text out. One message is one JSON object, on one line.

#include <affresco/core/Json.hpp>
#include <affresco/server/Answer.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace affresco::live {

/// The version of the live binding this server speaks.
inline constexpr int protocol = 1;

/// The most bytes of a name, a key, an id or a sign-in's text in a message.
inline constexpr std::size_t maxTextBytes = 512;

/// The first message: which client it is, and how it signs in.
struct Hello {
	int protocol = 0;       ///< The version it speaks.
	std::string client{};   ///< The client of the app: `guest`.
	std::string contract{}; ///< The commit of the contract it was made for, or "".
	std::string uses{};     ///< The hash of the list of what it uses, or "".
	std::string device{};   ///< `phone`, `tablet`, `desktop`..., as it says.
	std::string locale{};   ///< The person's language, as it says.
	std::string code{};     ///< Signs in with a code, or "".
	std::string token{};    ///< What the device would send over HTTP as `Bearer`: its token, or "".
	std::string session{};  ///< Goes on with a session it was given, or "".
};

/// Reads, watches or runs.
struct Call {
	std::uint64_t id = 0;    ///< The caller's number for it; a watch keeps it as long as it lasts.
	server::Request request; ///< What it asks.
	bool topic = false;      ///< Watch: `topic` names it, not `query`.
};

/// Takes back a run.
struct Undo {
	std::uint64_t id = 0; ///< The caller's number for it.
	std::string token;    ///< What `done` gave as `undo`.
	std::string key;      ///< The caller's key, as a run's.
	std::string trace;    ///< The trace it is part of, or "".
};

/// Ends a watch.
struct Unwatch {
	std::uint64_t id = 0; ///< The watch's number.
};

/// Ends the session, on every connection that has it.
struct SignOut {};

/// The list of what a client uses, whose hash its hello named: a `welcome` that wants it is why it is sent.
struct Used {
	std::optional<std::uint64_t> id; ///< The caller's number, if it wants an answer.
	std::string hash;                ///< Its hash, as the caller says.
	json uses;                       ///< It, unread: remote::Uses::fromJson().
};

/// A verb that a package adds: `ask`, `propose`, `review`, `decide`, `space`.
struct Other {
	std::uint64_t id = 0; ///< The caller's number for it.
	std::string verb;     ///< The verb.
	json message;         ///< What it says besides these two: bounded, and otherwise unread.
};

/// What a message couldn't be read as.
struct Fault {
	std::optional<std::uint64_t> id; ///< The caller's number, if that could be read.
	server::Refusal refusal;         ///< The answer.
};

/// A caller's message, read.
using Incoming = std::variant<Hello, Call, Undo, Unwatch, SignOut, Used, Other, Fault>;

/// Reads a caller's message. What it holds is data: nothing in it is evaluated.
/// @param text The message, from anyone.
/// @return What it asks, or why it can't be read. It throws nothing.
[[nodiscard]] Incoming readMessage(std::string_view text);

/// Who the connection speaks for from now on, and what it is told once.
struct Welcome {
	const server::Viewer* viewer = nullptr; ///< Who.
	std::string contract;                   ///< The commit of the contract it is given.
	std::uint64_t version = 0;              ///< The version of the records now.
	std::string session{};                  ///< A device: the session to come back with, or "".
	std::int64_t until = 0;                 ///< With `session`: when it ends unless it is used, in ms since 1970.
	bool behind = false;                    ///< The contract it came with is too old: it takes the one it is given.
	bool wantsUses = false;                 ///< The list whose hash it named isn't known here: it sends it.
};

/// Writes a welcome. @param welcome It. @return The message.
[[nodiscard]] std::string welcomeText(const Welcome& welcome);
/// Writes a call's answer: `result` for a read, `done` for a run, `refused` for a refusal.
/// @param id The caller's number. @param verb What it asked. @param answer The answer. @return The message.
[[nodiscard]] std::string answerText(std::uint64_t id, server::Verb verb, const server::Answer& answer);
/// Writes a watch's first answer: a `result`, or, when what the caller has from `since` is still so, a `change` that
/// changes nothing.
/// @param id The watch. @param result The answer. @return The message.
[[nodiscard]] std::string watchText(std::uint64_t id, const server::Result& result);
/// Writes a refusal. @param id The caller's number, if there is one. @param refusal It. @return The message.
[[nodiscard]] std::string refusedText(std::optional<std::uint64_t> id, const server::Refusal& refusal);
/// Writes the part of a `change` or an `event` that is the same for all who are told it, once for them all.
/// @param version The version of the records. @param key `patch` or `value`. @param value It.
/// @return The end of a message.
[[nodiscard]] std::string sharedText(std::uint64_t version, std::string_view key, const json& value);
/// Writes a `change`. @param id The watch. @param shared What sharedText() gave for its patch. @return The message.
[[nodiscard]] std::string changeText(std::uint64_t id, std::string_view shared);
/// Writes an `event`. @param id The watch. @param topic The topic. @param shared What sharedText() gave for its value.
/// @return The message.
[[nodiscard]] std::string eventText(std::uint64_t id, std::string_view topic, std::string_view shared);
/// Writes a notice that the server is stopping: ask another process, or come back. @return The message.
[[nodiscard]] std::string_view movingText();

} // namespace affresco::live
