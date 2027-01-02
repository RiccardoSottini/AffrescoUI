#pragma once

/// @file
/// Who is asking, what they ask and what they are answered (RFC 0009 sections 5 and 9): the words every binding
/// translates to and from its own.

#include <affresco/core/Json.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace affresco::server {

/// Who a connection speaks for. A binding fixes it from the sign-in; no message can change it.
struct Viewer {
	std::string id;                 ///< Who: `table-7`. "" when nobody is signed in.
	std::vector<std::string> roles; ///< Its roles (Server::rolesOf()).
	std::string way;                ///< How it signed in: `code`, `token`, `account`...
	std::string agent{};            ///< The agent it acts through, or "". An agent reads no private field.
	json names = json::object();    ///< What its sign-in names, which programs read as `viewer.table`.
	/// The grant it came with, or "": the server asks what it allows on every call (Grants.hpp). No program reads it.
	std::string grant{};
	/// Whether that grant lets them read less than their roles do: it has a `:when`, or doesn't say `read`. What no
	/// rule narrows, such as the program's text or who ran what, isn't for them (Server::asNow() says it).
	bool part = false;
	/// Whether it lets them do all that their roles do: no `:may`, `:when` or `:runs` (Server::asNow() says it).
	bool whole = true;
	/// Whether it lets them propose a change of the app: one with a `:may` has to name `propose` (Server::asNow()).
	bool proposes = true;

	/// Whether it has one of some roles. @param some The roles. @return true if it does.
	[[nodiscard]] bool hasOneOf(const std::vector<std::string>& some) const;
	/// It as a program reads it. @return `{"id", "roles", "way", "agent", ...names}`.
	[[nodiscard]] json toJson() const;
};

/// Why a call was refused (RFC 0009 section 5).
enum class RefusalKind : std::uint8_t {
	Shape,   ///< An argument is missing or of the wrong type.
	SignIn,  ///< Nobody is signed in on this connection.
	Rule,    ///< A rule or a middleware refused it.
	Missing, ///< No such query, command, record or field for this viewer.
	Limit,   ///< Too large, too often, too slow.
	Behind,  ///< The caller's contract is too old and no bridge covers it.
	Failed   ///< The server's own fault; nothing was written.
};

/// A kind as the wire writes it. @param kind The kind. @return `shape`, `signIn`...
[[nodiscard]] std::string_view nameOf(RefusalKind kind) noexcept;

/// The one answer for every refusal, in words.
struct Refusal {
	RefusalKind kind = RefusalKind::Failed; ///< Why.
	std::string message;                    ///< A sentence for a person.
	std::string at{};                       ///< The place in the request: `with.lines[0].dish`, or "".
	std::string rule{};                     ///< The rule or middleware that refused it, or "".
	bool mustHold = false;                  ///< The rule says what must hold (409 over HTTP), not who may (403).
	json instead = nullptr;                 ///< What to do instead, or null.
	std::string trace{};                    ///< Failed: the trace a person can quote.
	bool later = false;                     ///< Limit: it may do the same later (429 over HTTP), not with less (413).

	/// It as the wire writes it, without `type` and `id`. @return `{"kind", "message", "at", ...}`.
	[[nodiscard]] json toJson() const;
};

/// What a call does.
enum class Verb : std::uint8_t {
	Read,  ///< Ask once.
	Watch, ///< Ask, and be told when it changes.
	Run    ///< Do something, within the rules.
};

/// A verb as the wire writes it. @param verb The verb. @return `read`, `watch` or `run`.
[[nodiscard]] std::string_view nameOf(Verb verb) noexcept;

/// One call. A binding fills it from its message; everything in it but the verb is untrusted.
struct Request {
	Verb verb = Verb::Read;             ///< What it does.
	std::string name{};                 ///< The query, command or topic; "" when it names a node.
	std::string node{};                 ///< Read: one record by its id, instead of a query.
	json with = json::object();         ///< The arguments.
	json pull = nullptr;                ///< Read, Watch: what to take of the answer, narrower than the query's.
	std::string key{};                  ///< Run: the caller's key. The same key gets the first answer again.
	std::optional<std::uint64_t> since{}; ///< Watch: the version last seen.
	std::string trace{};                  ///< The trace it is part of, or "".
	/// The versions of the models in the contract the caller holds, where its bridges are asked for: a model that has
	/// moved on since is given as it was. None: as they are.
	std::shared_ptr<const std::map<std::string, int>> knows{};
	std::string binding{};                ///< The way it came (`live`, `http`...), for telemetry; "": from the server.
};

/// What a call that wasn't refused is answered.
struct Result {
	json value = nullptr;      ///< The value.
	std::uint64_t version = 0; ///< The version of the records it was read from, or that it wrote.
	std::string undo{};        ///< Run: the token that takes it back (Server::undo()), or "".
	/// Run: the first answer to this key, given again; nothing ran. Watch: what the caller has from `since` is still
	/// so.
	bool again = false;
	std::string model{}; ///< Read of a node: whose record it is.
};

/// What a call is answered.
using Answer = std::variant<Result, Refusal>;

/// The largest message a binding hands over is the server's `:bodyKb`; its depth is this.
inline constexpr int maxRequestDepth = 32;

} // namespace affresco::server
