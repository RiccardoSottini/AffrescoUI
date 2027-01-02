#pragma once

/// @file
/// What a server is given where it runs (RFC 0009 sections 12 and 15): the store's file, the address, the entry, how
/// long telemetry is kept. laptop() gives the defaults; an infrastructure's document fills the same few members.

#include <affresco/http/Server.hpp>
#include <affresco/server/Connections.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>

namespace affresco::serving {

/// Where a server runs.
struct Infrastructure {
	std::string name = "laptop";             ///< Its name.
	std::filesystem::path store;             ///< The SQLite file of `main`.
	std::string listen = "127.0.0.1:7420";   ///< The address it listens on.
	bool allowRemote = false;                ///< Whether that may be another than this computer's own.
	http::Entry entry{};                     ///< Where requests come in.
	std::chrono::milliseconds drain{30'000}; ///< How long stopping may take (`:drain`).
	double sample = 1;                       ///< The share of traces kept (`:sample`).
	std::int64_t keepMs = 86'400'000;        ///< How long telemetry is kept (`:keep`).
	std::function<std::optional<std::string>(const std::string& name)> secret{}; ///< A secret's value, by its name.
	std::map<std::string, std::string> connections{}; ///< Where a connection leads here instead: a provider's sandbox.
	std::set<std::string> privateHosts{}; ///< The hosts on a private network that may be called: `printer.local`.
	server::Exchange exchange{};          ///< What sends the calls to other systems; empty: the network.
	bool openGraphql = false; ///< Whether a GraphQL operation nobody registered is answered (`:graphql {:open true}`).
	bool recordCalls = true;  ///< Whether calls are recorded, to be asked of a change to the program (callsFile()).
	bool everySecret = true; ///< Whether it refuses to start while one is missing; if not, it says which and starts.
};

/// The laptop's defaults: one process, one SQLite file beside the app, this computer only. The secrets are in
/// `.secrets.lisp` beside the app, a map of their names, which only its owner may read; one that is missing is said,
/// and the server starts.
/// @param app The app's folder. @param id The app's id, which the file is named by. @return They.
/// @throws std::runtime_error If the secrets can't be read, or others may read them.
[[nodiscard]] Infrastructure laptop(const std::filesystem::path& app, const std::string& id);

/// Where a server's calls are recorded (evidence::Runs), for as long and as many as evidence::Runs::Keep says: a file
/// of their own, so that they can be handed over without the records, or deleted.
/// @param store The file of the records: `osteria.sqlite`. @return It: `osteria.calls.sqlite`.
[[nodiscard]] std::filesystem::path callsFile(const std::filesystem::path& store);

} // namespace affresco::serving
