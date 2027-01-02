#pragma once

/// @file
/// The live binding's messages from a client's side, apart from any socket: what a server says, read into plain
/// values, and what the client says, written.

#include "affresco/core/Json.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace affresco::remote {

/// The version of the live binding this client speaks.
inline constexpr int protocol = 1;

/// The largest message read from a server.
inline constexpr std::size_t maxMessageBytes = std::size_t{8} << 20U;

/// Why a server didn't do what it was asked.
struct Refusal {
	std::string kind;    ///< `shape`, `signIn`, `rule`, `missing`, `limit`, `behind` or `failed`; or `offline`.
	std::string message; ///< A sentence for people: a rule's own.
	std::string rule{};  ///< The rule or the middleware that refused, or "".
	std::string at{};    ///< The place: `with.lines[0].dish`, or "".
	std::string trace{}; ///< What to quote for a `failed`, or "".
	json instead{};      ///< What to ask instead, or null.

	/// It as data, without what is empty. @return `{"kind", "message", ...}`.
	[[nodiscard]] json toJson() const;
};

/// Who the server says is speaking.
struct Welcome {
	json viewer;               ///< `{"id", "roles", ...}`: what the sign-in named.
	std::string contract;      ///< The commit of the contract the server gives this viewer.
	std::uint64_t version = 0; ///< The version of its records.
	std::string session;       ///< The session to come back with, or "".
	bool wantsUses = false;    ///< It hasn't seen the hash of what this client uses: say the list.
	bool behind = false;       ///< It doesn't know the contract this client holds, so it answers as the one it gives.
};

/// The contract the server gives a role now: a notice that there is another, or the contract that was asked for.
struct Offer {
	std::optional<std::uint64_t> id; ///< The question it answers; none for a notice.
	std::string role;                ///< The role it is for, or "".
	std::string commit;              ///< Its commit.
	json contract;                   ///< The contract as data; null in a notice.
};

/// The answer to a read, a watch or a run.
struct Result {
	std::uint64_t id = 0;      ///< The call.
	std::uint64_t version = 0; ///< How fresh it is.
	json value;                ///< The answer.
	std::string undo;          ///< A run: takes it back, or "".
};

/// What changed in a watch's answer.
struct Changed {
	std::uint64_t id = 0;      ///< The watch.
	std::uint64_t version = 0; ///< How fresh the answer is with it.
	json patch;                ///< Additions, removals and replacements (RFC 6902); empty for nothing.
};

/// An event of a topic.
struct Event {
	std::uint64_t id = 0; ///< The watch.
	json value;           ///< What it says.
};

/// A refusal.
struct Refused {
	std::optional<std::uint64_t> id; ///< The call; none for the connection itself.
	Refusal refusal;                 ///< Why.
};

/// The server is stopping: connect again.
struct Moving {};

/// A message this client doesn't know, or can't read: it is passed over.
struct Unknown {};

/// A message from a server, read.
using Incoming = std::variant<Unknown, Welcome, Offer, Result, Changed, Event, Refused, Moving>;

/// Reads a message from a server. It is data: nothing in it is evaluated, and what can't be read is Unknown.
/// @param text The message.
/// @return What it says. It throws nothing.
[[nodiscard]] Incoming readMessage(std::string_view text);

/// Applies a change to an answer: every one from a server comes through here. `copy` and `move` are refused, since a
/// few of them can make a value of any size, and so is a patch after which the answer nests deeper than
/// maxDocumentNesting, since many of them can make one that no stack can walk.
/// @param value The answer, changed in place; left as it was if the patch doesn't fit it.
/// @param patch The patch.
/// @return Whether it fitted.
[[nodiscard]] bool applyPatch(json& value, const json& patch);

/// Who a client is, and how it signs in.
struct Hello {
	std::string client;   ///< Which client of the app: `guest`.
	std::string contract; ///< The commit of the contract it was made with, or "".
	std::string uses;     ///< The hash of what it uses, or "".
	std::string device;   ///< `phone`, `tablet`, `desktop`, or "".
	std::string locale;   ///< The person's language, or "".
	std::string way;      ///< `code`, `token` or `session`; "" to say none.
	std::string secret;   ///< The code, the token or the session.
};

/// Writes a hello. @param hello It. @return The message.
[[nodiscard]] std::string helloText(const Hello& hello);
/// Writes JSON on one line, as every message goes. @param message It. @return The text.
[[nodiscard]] std::string messageText(const json& message);

} // namespace affresco::remote
