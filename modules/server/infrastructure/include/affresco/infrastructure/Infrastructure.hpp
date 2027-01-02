#pragma once

/// @file
/// Where a server runs, as a document (README.md, RFC 0009 section 12): read from Lisp files, checked against the
/// server's program, and what each process may reach, which nobody writes: it follows from what the process runs.

#include <affresco/core/Json.hpp>
#include <affresco/server/Program.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::infrastructure {

using server::Finding;
using server::ProgramError;

/// The format of an infrastructure's document.
inline constexpr std::string_view infrastructureFormat = "affrescoui-infrastructure";

/// The bounds of an infrastructure's source, checked before anything is read further.
struct SourceLimits {
	static constexpr std::size_t files = 64;            ///< Files of one infrastructure.
	static constexpr std::size_t fileBytes = 1U << 20U; ///< One file.
	static constexpr std::size_t definitions = 4096;    ///< Definitions in all of them.
	static constexpr int depth = 16;                    ///< How deep a value goes, the names it follows included.
};

/// Puts the infrastructure's def-forms (`defprocess`, `defentry`) in the language's table. Again, it changes nothing.
/// readInfrastructure() and Infrastructure do it themselves.
/// @throws std::logic_error If another module gave an infrastructure's document one of these words.
void registerInfrastructureForms();

/// Reads an infrastructure from its file (`aws.infrastructure.lisp`) and those it requires, which are beside it.
/// @param file The file.
/// @return The document's source: `{"format": "affrescoui-infrastructure", "version": 1, "program": {file: {name:
/// text}}}`.
/// @throws ProgramError If a file can't be read, a required one isn't there, or they require each other in a circle.
[[nodiscard]] json readInfrastructure(const std::filesystem::path& file);

/// What an infrastructure is when an app has no file for it: `laptop`, a store in a file beside the app and everything
/// else in it; `memory`, nothing real.
/// @param name `laptop` or `memory`.
/// @param program The server.
/// @return Its source, as readInfrastructure() gives one; null for another name.
[[nodiscard]] json usualInfrastructure(std::string_view name, const server::Program& program);

/// What one of the server's resources is here.
struct Resource {
	std::string name;           ///< Its name, the server's: `tickets`.
	std::string about;          ///< Its sentence, here.
	std::string kind;           ///< What the server says it is: `store`, `queue`, `bus`, `files`, `cache`, `model`,
	                            ///< `telemetry`.
	std::string product;        ///< The word of the product: `sqlite`, `sqs`.
	json is = json::object();   ///< The product and its options: `{"type": "sqs", "fifo": true}`.
	json asks = json::object(); ///< The promise the server asks for: `{"orderBy": "table"}`.
	bool existing = false;      ///< It is there already: used, and never created, changed or destroyed.
	double sample = 1;          ///< Telemetry: the share of traces kept.
	std::int64_t keepMs = 0;    ///< Telemetry: how long it is kept; 0: as long as the product keeps it.
};

/// What runs together.
struct Process {
	std::string name;                   ///< Its name: `web`.
	std::string about;                  ///< Its sentence.
	std::set<std::string> bindings;     ///< The bindings it answers: `live`, `http`, `graphql`, `mcp`, `clients`.
	std::vector<std::string> workers;   ///< The workers it runs.
	std::vector<std::string> workflows; ///< The workflows whose steps it runs.
	std::vector<std::string> jobs;      ///< The jobs it runs.
	std::size_t least = 1;              ///< The fewest of it.
	std::size_t most = 1;               ///< The most of it.
	std::string growsOn;                ///< What makes it grow: `connections`, `waiting tickets`, or "".
	std::size_t growsPer = 0;           ///< One more of it for each so many.
};

/// Where requests come in.
struct Entry {
	std::string name;             ///< Its name: `front`.
	std::string about;            ///< Its sentence.
	std::string listen;           ///< An address and a port to listen on, or "".
	bool loopback = false;        ///< Clients are in the same process: no socket.
	bool behindProxy = false;     ///< A proxy in front of it holds the certificate, and says who is calling.
	json balancer;                ///< The provider's balancer, or null.
	std::string host;             ///< Its host name, or "".
	std::string tls;              ///< `managed`: the provider renews its certificate; or "".
	std::string health;           ///< The path that says whether it can be asked: `/readyz`.
	std::int64_t idleMs = 0;      ///< How long the entry leaves a silent connection open; 0: not said.
	std::int64_t cutAfterMs = 0;  ///< When it cuts a connection whatever is said; 0: never.
	std::int64_t drainMs = 30000; ///< How long a process told to stop may take.
};

/// What it gives back, once it is applied.
struct Output {
	std::string name;  ///< Its name: `address`.
	std::string about; ///< Its sentence.
	std::string from;  ///< The entry or the resource it is read from: `front`.
	std::string value; ///< What of it: `address`.
};

/// What must hold: while a new program is let in, or while the server runs.
struct Expectation {
	std::string name;        ///< Its name: `ordersAnswerFast`.
	std::string about;       ///< Its sentence.
	std::string on;          ///< `rollout` or `server`.
	std::int64_t overMs = 0; ///< How far back it looks; 0: as it is now.
	json always;             ///< Its test as a tree: `["<=", {"read": "p99.placeOrder"}, 300]`.
	bool never = false;      ///< The test must not hold, instead.
};

/// How a new program is let in.
struct Rollout {
	std::vector<int> steps;        ///< The share of requests at each step, in percent: the last is 100.
	std::int64_t holdMs = 0;       ///< How long each step is held.
	std::vector<std::string> keep; ///< The rules that must hold meanwhile.
};

/// What a process may reach, by what it runs.
struct Grant {
	/// Each resource, and what is done with it: `read`, `write`, `send`, `receive`, `ask`.
	std::map<std::string, std::set<std::string>> resources;
	std::set<std::string> secrets;    ///< The secrets it is given.
	std::set<std::string> operations; ///< The operations of connections it may call: `payments.charge`.

	/// Whether two are the same. @return true if so.
	friend bool operator==(const Grant&, const Grant&) = default;
};

/// An infrastructure, checked against its server. Immutable.
class Infrastructure {
public:
	/// Builds one. @param source readInfrastructure()'s document: only `format`, `version` and `program` are read.
	/// @param program The server it is for.
	/// @throws ProgramError With everything that is wrong: a resource left out, a promise its product can't keep.
	Infrastructure(const json& source, const server::Program& program);

	/// The built document: its own keys, then `resources`, `processes`, `entries`, `outputs`, `rules`, and `program`.
	/// What was left to its default is in it. @return It.
	[[nodiscard]] const json& document() const noexcept { return document_; }
	/// What `check` warns of. @return The findings, none of them an error.
	[[nodiscard]] const std::vector<Finding>& warnings() const noexcept { return warnings_; }

	/// Its name. @return It: `aws`.
	[[nodiscard]] const std::string& name() const noexcept { return name_; }
	/// Its sentence. @return It.
	[[nodiscard]] const std::string& about() const noexcept { return about_; }
	/// The provider. @return Its name, or "" for a machine or a container of one's own.
	[[nodiscard]] const std::string& provider() const noexcept { return provider_; }
	/// Its resources, in the server's order; telemetry is last. @return Them.
	[[nodiscard]] const std::vector<Resource>& resources() const noexcept { return resources_; }
	/// A resource. @param name Its name. @return It, or nullptr.
	[[nodiscard]] const Resource* resource(std::string_view name) const noexcept;
	/// Its processes, in the order written. @return Them.
	[[nodiscard]] const std::vector<Process>& processes() const noexcept { return processes_; }
	/// Its entries, in the order written; the first is the one it is known by. @return Them.
	[[nodiscard]] const std::vector<Entry>& entries() const noexcept { return entries_; }
	/// Its outputs. @return Them.
	[[nodiscard]] const std::vector<Output>& outputs() const noexcept { return outputs_; }
	/// Every rule of it, by name. @return Them.
	[[nodiscard]] const std::map<std::string, Expectation, std::less<>>& expectations() const noexcept {
		return expectations_;
	}
	/// The rules that hold while the server runs here (`:objectives`). @return Their names.
	[[nodiscard]] const std::vector<std::string>& objectives() const noexcept { return objectives_; }
	/// How a new program is let in. @return It, or std::nullopt: at once.
	[[nodiscard]] const std::optional<Rollout>& rollout() const noexcept { return rollout_; }
	/// Whether a change may land while it runs: `live` or `frozen`. @return It.
	[[nodiscard]] const std::string& changes() const noexcept { return changes_; }

	/// What each process may reach, by its name. @return Them.
	[[nodiscard]] const std::map<std::string, Grant, std::less<>>& grants() const noexcept { return grants_; }

private:
	friend class Builder;
	json document_;                                                ///< See document().
	std::vector<Finding> warnings_;                                ///< See warnings().
	std::string name_;                                             ///< See name().
	std::string about_;                                            ///< See about().
	std::string provider_;                                         ///< See provider().
	std::vector<Resource> resources_;                              ///< See resources().
	std::vector<Process> processes_;                               ///< See processes().
	std::vector<Entry> entries_;                                   ///< See entries().
	std::vector<Output> outputs_;                                  ///< See outputs().
	std::map<std::string, Expectation, std::less<>> expectations_; ///< See expectations().
	std::vector<std::string> objectives_;                          ///< See objectives().
	std::optional<Rollout> rollout_;                               ///< See rollout().
	std::string changes_;                                          ///< See changes().
	std::map<std::string, Grant, std::less<>> grants_;             ///< See grants().
};

/// What a definition of a server reaches: the review shows it, and a process's grant is made of it.
/// @param program The server.
/// @param definition One of its definitions with a body: a command, a worker, a job.
/// @return It.
[[nodiscard]] Grant reachOf(const server::Program& program, const server::Definition& definition);

} // namespace affresco::infrastructure
