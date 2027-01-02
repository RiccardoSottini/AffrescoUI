#pragma once

/// @file
/// What an infrastructure gives a server that runs on this machine (RFC 0009 sections 12.7 and 15): where its records
/// and files are, what it listens on, its secrets, its clock and what goes wrong on purpose. Plain data: whoever serves
/// it, checks it or plays its cases opens what it names.

#include <affresco/data/Store.hpp>
#include <affresco/data/Where.hpp>
#include <affresco/infrastructure/Infrastructure.hpp>
#include <affresco/server/Environment.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace affresco::infrastructure {

/// Where telemetry goes.
struct Telemetered {
	/// How.
	enum class To : std::uint8_t {
		Memory, ///< Kept in memory, where a case can look at it.
		Table,  ///< Kept in tables of a store's file.
		Otlp    ///< Sent to a collector.
	};
	To to = To::Table;                ///< How.
	std::filesystem::path file;       ///< Table: the store's file.
	std::string address;              ///< Otlp: the collector's.
	double sample = 1;                ///< The share of traces kept.
	std::int64_t keepMs = 86'400'000; ///< How long it is kept here.
};

/// Where another system, or a model, answers from.
struct Answering {
	std::string url;               ///< The address it is reached at here; "" for its own.
	std::filesystem::path answers; ///< A file of answers written down, instead of an address; empty for none.
	bool isPrivate = false;        ///< Whether it may be on a private network (`:private true`).
	bool isRecorded = false;       ///< Whether it answers only what is written down: nothing leaves the process.
};

/// What goes wrong on purpose.
struct Faults {
	bool deliverTwice = false;     ///< Every message is handed over twice.
	bool stopBetweenSteps = false; ///< Every workflow is stopped after each step, and started again.
};

/// What a server is given, on this machine.
struct Provided {
	std::string name;                                    ///< The infrastructure's name.
	Process process;                                     ///< What this process runs.
	std::map<std::string, data::Where> stores;           ///< Where each store's records are.
	std::map<std::string, std::filesystem::path> files;  ///< Each folder of files; an empty path is memory.
	Entry entry;                                         ///< Where requests come in; its `:listen` or its `:loopback`.
	/// Whether the document has it listen to other machines. It is only what the document asks for: whoever serves it
	/// decides.
	bool allowRemote = false;
	Telemetered telemetry;                               ///< Where telemetry goes.
	std::map<std::string, Answering, std::less<>> connections; ///< The connections it says something of.
	/// The connections nothing calls from here, each with why and the line that would allow it. Where only this machine
	/// reaches the server (a laptop, a run in memory), a system outside it is called only if the document says so: at
	/// another address, from answers written down, or at its own address, written on purpose.
	std::map<std::string, std::string> refused;
	std::map<std::string, Answering, std::less<>> models; ///< The models, by their resource.
	std::shared_ptr<std::int64_t> clock; ///< The time, where it stands still, for a case to move; else nullptr.
	std::uint64_t seed = 0;              ///< Where the clock stands still, what new ids are made from.
	Faults faults;                       ///< What goes wrong on purpose.
	bool isLive = false;                 ///< Whether a change may land while it runs (`:changes live`).
	bool openGraphql = false;            ///< Whether an operation nobody registered is answered.
	std::int64_t deleteAfterMs = 0;      ///< How long what is taken away is set aside.
	std::int64_t replayKeepMs = 0;       ///< How long recorded requests are kept.
	std::vector<Expectation> objectives; ///< What must hold while the server runs here (`:objectives`).
	bool hasRollout = false;             ///< Whether a new program is to be let in by steps (`:rollout`).
	/// A secret's value, by its name; std::nullopt if it has none, or the server has no such secret. Safe on any
	/// thread.
	std::function<std::optional<std::string>(const std::string& name)> secret;
	std::string secretsFrom; ///< Where secrets are read from, for a person; "" for values made of their names.
	/// The key it signs with who may enter, where its processes share their store (`:signing`); "" for one of its own.
	std::string signing;
	/// The server's secrets with no value, each in a sentence: a server that is served refuses to start with one.
	std::vector<std::string> missing;

	/// The clock, new ids and a stopwatch: the real ones, or the ones that never differ. @return An environment with no
	/// store.
	[[nodiscard]] server::Environment environment() const;
};

/// What gives an app's files their places.
struct ProvideOptions {
	std::filesystem::path app;  ///< The app's folder: what a path of the infrastructure is from.
	std::filesystem::path file; ///< The infrastructure's own file, which its answers are beside; empty for none.
	std::filesystem::path data; ///< Where records and files go instead of the app's folder; empty for the app's.
	std::string process;        ///< Which process this is; "" for the only one.
	/// The folders outside the app's that the person who runs it, and never the app, lets its infrastructure lead to.
	std::vector<std::filesystem::path> outside = {};
};

/// Works out what an infrastructure gives a process on this machine. It opens nothing but the secrets' file. An app's
/// own infrastructure isn't trusted with the computer: its secrets, records, files and written answers are in the app's
/// folder, in ProvideOptions::data or in a folder of ProvideOptions::outside, wherever links lead.
/// @param infrastructure The infrastructure.
/// @param program The server.
/// @param options Where things are.
/// @return It.
/// @throws DocumentError If a resource is something this build can't run on, named; if there is no such process; if a
/// path leads elsewhere, with the option that would allow it; or if the secrets' file can be read by others, or git
/// tracks it.
[[nodiscard]] Provided provide(const Infrastructure& infrastructure, const server::Program& program,
                               const ProvideOptions& options);

/// The stores of a server, opened, for whoever keeps them on one thread: `check`, a case, a tool.
class OpenStores {
public:
	/// Opens them. @param provided What names them. @throws data::DataError "io" if one can't be opened.
	explicit OpenStores(const Provided& provided);
	/// Puts them in an environment. @param environment It; must not outlive this.
	void addTo(server::Environment& environment);
	/// One. @param name Its resource. @return It. @throws std::out_of_range If there is none.
	[[nodiscard]] data::Store& at(const std::string& name) { return *stores_.at(name); }

private:
	std::map<std::string, std::unique_ptr<data::Store>> stores_; ///< They.
};

/// An app's infrastructure by its name: the file `app.lisp` names under `:infrastructure`, the usual one for `laptop`
/// and `memory` if it names none.
struct Found {
	json source;                ///< Its source (readInfrastructure()).
	std::filesystem::path file; ///< Its file; empty for a usual one.
};
/// Finds one. @param app The app's folder. @param name Its name. @param program The server. @return It.
/// @throws DocumentError If the app has none of that name, naming those it has.
[[nodiscard]] Found findInfrastructure(const std::filesystem::path& app, std::string_view name,
                                       const server::Program& program);

/// All of it at once: an app's infrastructure, and what it gives.
struct Opened {
	Infrastructure infrastructure; ///< The infrastructure.
	Provided provided;             ///< What it gives.
};
/// What `serve`, `check` and the cases call. @param app The app's folder. @param name The infrastructure's name.
/// @param program The server. @param data See ProvideOptions::data. @param process See ProvideOptions::process.
/// @param outside See ProvideOptions::outside. @return It. @throws DocumentError As findInfrastructure(),
/// Infrastructure and provide() do.
[[nodiscard]] Opened openInfrastructure(const std::filesystem::path& app, std::string_view name,
                                        const server::Program& program, const std::filesystem::path& data = {},
                                        const std::string& process = {},
                                        const std::vector<std::filesystem::path>& outside = {});

} // namespace affresco::infrastructure
