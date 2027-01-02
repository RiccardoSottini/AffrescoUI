#pragma once

/// @file
/// What a server is given where it runs (RFC 0009 sections 12 and 15): the store's file, the address, the entry, the
/// secrets, where telemetry goes. It is worked out from the app's infrastructure (modules/server/infrastructure).

#include <affresco/ask/Asking.hpp>
#include <affresco/data/Where.hpp>
#include <affresco/http/Server.hpp>
#include <affresco/infrastructure/Provided.hpp>
#include <affresco/server/Connections.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace affresco::serving {

struct ServerApp;

/// Where a server runs.
struct Infrastructure {
	std::string name = "laptop";             ///< Its name.
	data::Where store;                       ///< Where the server's records are; by itself, memory.
	std::string signing;                     ///< What signs who may enter; "" for a key beside the store's file.
	std::string listen = "127.0.0.1:7420";   ///< The address it listens on.
	/// Whether that may be another than this computer's own: what the person who starts it says, never the app.
	bool allowRemote = false;
	http::Entry entry{};                     ///< Where requests come in.
	std::chrono::milliseconds drain{30'000}; ///< How long stopping may take (`:drain`).
	double sample = 1;                       ///< The share of traces kept (`:sample`).
	std::int64_t keepMs = 86'400'000;        ///< How long telemetry is kept here (`:keep`).
	std::string collector{};                 ///< The collector telemetry is sent to as well, or "".
	std::function<std::optional<std::string>(const std::string& name)> secret{}; ///< A secret's value, by its name.
	std::map<std::string, std::string> connections{}; ///< Where a connection leads here instead: a provider's sandbox.
	std::map<std::string, std::filesystem::path> recorded{}; ///< The connections a file of answers stands in for.
	std::map<std::string, std::string> refused{}; ///< The connections nothing calls from here, and why (Provided).
	std::set<std::string> privateHosts{}; ///< The hosts on a private network that may be called: `printer.local`.
	std::shared_ptr<ask::Model> model{};  ///< Who answers what people ask (`:ask :answers`); null: nobody does here.
	std::string modelUrl{}; ///< Else, where a model answers over HTTP: modelOf() reaches it; "" for nowhere.
	std::optional<ask::Price> modelPrice{}; ///< What it costs, for the resource's `:budget`.
	server::Exchange exchange{}; ///< What answers every call to another system, none leaving; empty: connectionsOf().
	bool frozen = false;         ///< The app changes only through the infrastructure's rollout (`:changes frozen`).
	/// Whether it may be changed while it runs. Where several processes share the records, none is: each would go on
	/// with a history of its own, and the next to start would run another program than the rest.
	/// @return true if so.
	[[nodiscard]] bool mayChange() const noexcept { return !frozen && !store.isShared(); }
	/// Whether a GraphQL operation nobody registered is answered: only where nobody else can reach the server.
	bool openGraphql = false;
	bool recordCalls = true; ///< Whether calls are recorded, to be asked of a change to the program (callsFile()).
	bool everySecret = true; ///< Whether it refuses to start while one is missing; if not, it says which and starts.
	std::vector<std::string> notes{}; ///< What the infrastructure asks for and doesn't get here, said as it starts.
	/// All an infrastructure gives, for the parts: its connections, models, files and faults. Never null once made by
	/// infrastructureOf() or laptop().
	std::shared_ptr<const infrastructure::Provided> provided{};
};

/// An app's infrastructure, by its name. One that other machines reach has every secret's value, or the server
/// doesn't start; one that only this computer reaches says which is missing.
/// @param app The app. @param name The name. @param process Which of its processes this is; "" for the only one.
/// @param outside The folders outside the app's that the infrastructure may lead to (infrastructure::ProvideOptions).
/// @return What it gives.
/// @throws std::runtime_error If there is none of that name, it is wrong, or it can't be served from here.
[[nodiscard]] Infrastructure infrastructureOf(const ServerApp& app, const std::string& name,
                                              const std::string& process = "",
                                              const std::vector<std::filesystem::path>& outside = {});
/// The usual laptop, for an app that says nothing: one process, one SQLite file, this computer only, and the secrets in
/// `.secrets.lisp`, a map of their names that only its owner may read.
/// @param folder Where its files are. @param program The server. @return What it gives.
/// @throws std::runtime_error If the secrets can't be read, or others may read them.
[[nodiscard]] Infrastructure laptop(const std::filesystem::path& folder, const server::Program& program);

/// Where requests come in, with whom a proxy's word is taken from (http::Entry::from) where nobody said: this computer,
/// and the networks nobody is on from outside where the server listens beyond it, as in a container. Nobody's where no
/// proxy is in front. @param infrastructure Where the server runs. @return It.
[[nodiscard]] http::Entry entryOf(const Infrastructure& infrastructure);

/// Who answers what people ask, reached the way every other system is (connectionsOf()): with answers read from files,
/// nothing leaves for it either. @param infrastructure Where the server runs. @param program The server.
/// @return It, or nullptr where nobody answers.
[[nodiscard]] std::shared_ptr<ask::Model> modelOf(const Infrastructure& infrastructure, const server::Program& program);

/// What calls other systems from an infrastructure: the network, but for the connections a file of answers stands in
/// for, and those it refuses. @param infrastructure Where the server runs. @param program The server.
/// @return They, for one thread. @throws std::runtime_error If a file of answers can't be read.
[[nodiscard]] std::shared_ptr<const server::Connections> connectionsOf(const Infrastructure& infrastructure,
                                                                       const server::Program& program);

/// Where a server's calls are recorded (evidence::Runs), for as long and as many as evidence::Runs::Keep says: a file
/// of their own, so that they can be handed over without the records, or deleted.
/// @param store The file of the records: `osteria.sqlite`. @return It: `osteria.calls.sqlite`.
[[nodiscard]] std::filesystem::path callsFile(const std::filesystem::path& store);

} // namespace affresco::serving
