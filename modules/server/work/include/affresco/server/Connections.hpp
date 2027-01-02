#pragma once

/// @file
/// The doors out of a server (RFC 0009 section 3.6): `(request "payments.charge" :with {...})` made into an HTTP call
/// as its `defconnection` says, handed to whatever sends it, and its answer read. What sends it is handed in: the
/// network, or answers written down beforehand (Answers.hpp).

#include <affresco/core/Json.hpp>
#include <affresco/server/Program.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace affresco::server {

/// A call to another system, built and checked.
struct OutgoingCall {
	std::string connection{};                                   ///< The connection: `payments`.
	std::string operation{};                                    ///< The operation: `charge`.
	json with = json::object();                                 ///< What the program gave it.
	std::string method{};                                       ///< `GET`, `POST`...
	std::string url{};                                          ///< Where, whole.
	std::vector<std::pair<std::string, std::string>> headers{}; ///< Its headers. One may hold a secret: never logged.
	std::string body{};                                         ///< JSON, or "".
	std::int64_t timeoutMs = 10000;                             ///< How long it may take.
	std::size_t maxBytes = 0;                                   ///< The largest answer read.
	bool privateAllowed = false;                                ///< Whether its host may be on a private network.
};

/// What another system answered.
struct Reply {
	int status = 0;     ///< The status.
	std::string body{}; ///< The body.
};

/// A call to another system that gave no answer to go on with. Its sentence names the operation and why, and nothing
/// of what was sent or answered.
class CallFailed : public std::runtime_error {
public:
	/// One. @param message The sentence. @param again Whether the same call may do better later. @param status The
	/// status answered, or 0.
	CallFailed(const std::string& message, bool again, int status = 0)
	    : std::runtime_error(message), again_(again), status_(status) {}
	/// Whether to try again: the network, a timeout, a system that is down or busy. @return true if so.
	[[nodiscard]] bool again() const noexcept { return again_; }
	/// The status answered. @return It, or 0 if nothing was.
	[[nodiscard]] int status() const noexcept { return status_; }

private:
	bool again_; ///< See again().
	int status_; ///< See status().
};

/// Sends a call and waits for its answer, on the thread that asks. It throws CallFailed if none came.
using Exchange = std::function<Reply(const OutgoingCall&)>;

/// What an infrastructure says of the connections.
struct ConnectionOptions {
	std::map<std::string, std::string> urls; ///< Where a connection leads here instead: a provider's sandbox.
	std::set<std::string> privateHosts;      ///< The hosts on a private network that may be called: `printer.local`.
	bool anyHost = false; ///< Whether every host may be called: only for answers that never leave the process.
	/// The value of a secret, by its name; none: there are no secrets.
	std::function<std::optional<std::string>(const std::string& name)> secret;
};

/// A program's connections.
class Connections {
public:
	static constexpr std::size_t maxAnswerBytes = std::size_t{1} << 20U; ///< The largest answer read.
	static constexpr std::int64_t defaultTimeoutMs = 10000;              ///< How long a call may take.
	static constexpr std::int64_t longestTimeoutMs = 120000;             ///< Whatever its connection says.

	/// Opens them. @param options What the infrastructure says. @param exchange What sends a call.
	Connections(ConnectionOptions options, Exchange exchange);

	/// Builds a call. @param program The program. @param operation `payments.charge`. @param with What the program
	/// gives. @param traceparent The trace, sent only if the connection says `:trace true`; or "".
	/// @return It.
	/// @throws CallFailed If it can't be sent: no such operation, a value that is missing or doesn't fit, a secret
	/// nobody gives, a private address that isn't allowed.
	[[nodiscard]] OutgoingCall build(const Program& program, const std::string& operation, const json& with,
	                                 const std::string& traceparent = "") const;
	/// Calls, and reads the answer. @param program The program. @param operation `payments.charge`. @param with What
	/// it gives. @param traceparent The trace, or "". @param status Gets the status answered, or 0.
	/// @return The answer's body: what its JSON says, a text, or null for none.
	/// @throws CallFailed If it can't be sent, or its answer isn't a success.
	[[nodiscard]] json call(const Program& program, const std::string& operation, const json& with,
	                        const std::string& traceparent, int& status) const;
	/// How long a call may take. @param program The program. @param operation `payments.charge`. @return It, in ms.
	[[nodiscard]] static std::int64_t timeoutOf(const Program& program, const std::string& operation);
	/// Sends a call that was made elsewhere, the way the others go: to a model that answers people. @param call It.
	/// @return The answer, as it came. @throws CallFailed If it can't be sent.
	[[nodiscard]] Reply send(const OutgoingCall& call) const { return exchange_(call); }

private:
	ConnectionOptions options_; ///< See the constructor.
	Exchange exchange_;         ///< See the constructor.
};

/// Reads an answer: bytes from another system. @param operation The operation, for errors. @param reply It.
/// @param maxBytes The most it may hold. @return What it says.
/// @throws CallFailed If its status isn't a success, or it is too large, or too deep, or says it is JSON and isn't.
[[nodiscard]] json readReply(const std::string& operation, const Reply& reply, std::size_t maxBytes);

/// The names a program can't give a header: they are the engine's. @param name The name, in any case.
/// @return true if it is one.
[[nodiscard]] bool isReservedHeader(std::string_view name);

} // namespace affresco::server
