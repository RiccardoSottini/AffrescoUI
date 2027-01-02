#pragma once

/// @file
/// What sends the calls of a server's connections (Connections.hpp): the network, or answers written down beforehand,
/// for the memory infrastructure and its cases (RFC 0009 section 12.7).

#include <affresco/server/Connections.hpp>

#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace affresco::server {

/// How calls go over the network.
struct NetworkOptions {
	/// The hosts on a private network that may be reached (ConnectionOptions::privateHosts). A public name that leads
	/// to a private address is refused as it is connected.
	std::set<std::string> privateHosts;
	std::string caFile;               ///< A PEM file of extra certificate authorities, or "".
	std::optional<std::string> proxy; ///< A proxy every call goes through, which then finds the hosts; none: none.
};

/// Sends calls over the network, one at a time, over TLS. It waits for each: a server that also answers people runs its
/// work on another thread, with a Server and a store connection of that thread's own.
/// @param options How. @return What sends them.
[[nodiscard]] Exchange networkExchange(const NetworkOptions& options);

/// Answers written down beforehand, for one connection or several. No call leaves the process, and one nobody wrote
/// an answer for fails and says so.
class Answers {
public:
	/// Adds the answers of a file: `{:connection payments :answers [{:operation charge :when {:amount 0} :nth 3
	/// :answer {:status 200 :body {...}}}]}`. The first that fits a call answers it.
	/// @param file The file.
	/// @throws ProgramError If it can't be read, or says something else.
	void read(const std::string& file);
	/// Answers a call. @param call It. @return The answer. @throws CallFailed If none was written for it.
	[[nodiscard]] Reply answer(const OutgoingCall& call);
	/// The calls answered so far, in order. @return They.
	[[nodiscard]] const std::vector<OutgoingCall>& calls() const noexcept { return calls_; }
	/// How often each operation did something elsewhere: calls that aren't a GET and were answered below 400, those
	/// that carry the same `Idempotency-Key` counted once, as whoever is called does. @return By `payments.charge`.
	[[nodiscard]] std::map<std::string, std::size_t> effects() const;
	/// How often each operation was called. @return By `payments.charge`.
	[[nodiscard]] const std::map<std::string, std::size_t>& counts() const noexcept { return counts_; }

private:
	/// One answer.
	struct Written {
		json when = json::object(); ///< What the program must have given, at least.
		std::size_t nth = 0;        ///< Which call of the operation it is for, from 1; 0: any.
		Reply reply;                ///< The answer.
	};
	std::map<std::string, std::vector<Written>> written_; ///< By `payments.charge`.
	std::vector<OutgoingCall> calls_;                     ///< See calls().
	std::map<std::string, std::vector<std::string>> did_; ///< See effects(): the keys, "" for a call with none.
	std::map<std::string, std::size_t> counts_;           ///< See counts().
};

/// Reads a file of Lisp data, at most 1 MiB. @param file The file. @return It.
/// @throws ProgramError If it can't be read, or holds anything but data.
[[nodiscard]] json readData(const std::string& file);

} // namespace affresco::server
