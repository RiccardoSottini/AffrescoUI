#pragma once

/// @file
/// Work that waits (RFC 0009 section 3.7): what commands left in the store, delivered to workers, workflows and
/// listeners, and the jobs of the clock.

#include <affresco/data/Delivery.hpp>
#include <affresco/server/CloudEvent.hpp>
#include <affresco/server/Connections.hpp>
#include <affresco/server/Server.hpp>
#include <affresco/telemetry/Telemetry.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace affresco::server {

/// The ways real infrastructure misbehaves, switched on for cases (RFC 0009 section 12.7).
struct Faults {
	bool deliverTwice = false;     ///< Every message is handed over twice.
	bool stopBetweenSteps = false; ///< Every workflow stops once after each step it has kept, and starts again.
	/// Every workflow also stops once after a step was done and before it was kept, as a process that dies then: the
	/// step is done twice, with the same keys.
	bool stopBeforeKeeping = false;
};

/// What work is handed.
struct WorksOptions {
	data::Store* store = nullptr;                   ///< The store the server's records are in. Required.
	std::function<std::int64_t()> clock;            ///< The time, in ms since 1970. Required.
	std::function<std::string()> ids;               ///< A new unguessable text (Environment::ids). Required.
	std::shared_ptr<const Connections> connections; ///< The doors out; none: every request fails.
	std::string source = "http://localhost";        ///< The server's address, in its events.
	/// Takes an event to everyone listening elsewhere: the server's other processes, whose clients each tell with
	/// Server::tell(), and other servers. It throws if it couldn't, and is given the event again later. None: this
	/// server's own watches are told, and nobody else is.
	std::function<void(const CloudEvent&)> bus;
	/// Whom a piece of work runs as; none: the role it names (Server::acting()).
	std::function<Viewer(const Definition& definition)> acting{};
	bool workers = true;                           ///< Whether this process delivers messages and runs workflows.
	bool jobs = true;                              ///< Whether it runs jobs.
	/// The workers, workflows and jobs this process runs, where others run the rest; std::nullopt: all of them. Every
	/// process hands events on, whoever listens.
	std::optional<std::set<std::string>> only{};
	std::string process{}; ///< This process's id, where others share the store (data::holderOf()).
	std::int64_t leaseMs = 60000;                  ///< How long a message is held between two signs of life.
	Faults faults{};                               ///< What goes wrong on purpose.
	telemetry::Telemetry* telemetry = nullptr;     ///< Where work is watched from, or nullptr. Outlives the work.
	std::shared_ptr<telemetry::Program> program{}; ///< The program as telemetry serves it; required with telemetry.
};

/// A workflow that hasn't ended.
struct Flight {
	std::string id;                    ///< Its message's id.
	std::string workflow;              ///< Which.
	std::vector<std::string> finished; ///< Its finished steps, in order.
	std::string back;                  ///< Why it is being taken back, or "".
	bool goesOn = true; ///< Whether a program still has the workflow and every finished step, by their names.
};

/// The workflows in a store that haven't ended, as a review of another program shows them. @param store The store.
/// @param program That program. @return They, oldest first.
[[nodiscard]] std::vector<Flight> inFlight(data::Store& store, const Program& program);

/// Delivers what waits, on the thread that owns the server.
///
/// A worker's calls to other systems are waited for, so a server that also answers people runs its work on a thread
/// with a Server and a store connection of its own, and tells the first what was written with Server::wrote(). Any
/// number of processes may work on one store: each message is one's at a time, under a lease, and each due time of a
/// job is seen to by one.
class Works {
public:
	static constexpr std::int64_t defaultTries = 5;   ///< Before a message is set aside, unless a worker says `:tries`.
	static constexpr std::int64_t firstWaitMs = 5000; ///< After the first failure; four times as long after each.
	static constexpr std::int64_t longestWaitMs = 3600000; ///< The longest wait between two tries.

	/// Begins. @param server The server; outlives this. Its program may be swapped between two turns.
	/// @param options What it is handed.
	/// @throws ProgramError If the program asks its bus for something that isn't kept here (`:keep`).
	Works(Server& server, WorksOptions options);
	~Works();
	Works(const Works&) = delete;
	Works& operator=(const Works&) = delete;
	Works(Works&&) = delete;
	Works& operator=(Works&&) = delete;

	/// Does what is due: a job's due time, then messages, oldest first.
	/// @param most The most messages. @return How many were taken; fewer than `most` means that nothing more is due.
	/// @throws data::DataError If the store fails.
	std::size_t turn(std::size_t most = 64);
	/// When there is something to do next, if nothing new is left meanwhile (Observer::queued()).
	/// @return The time, in ms since 1970; std::nullopt for never.
	[[nodiscard]] std::optional<std::int64_t> next() const;
	/// When the next message is due, the jobs' clock aside. @return The time, or std::nullopt.
	[[nodiscard]] std::optional<std::int64_t> nextMessage() const;

	/// The workflows that haven't ended, as a review of another program shows them. @param program That program.
	/// @return They, oldest first.
	[[nodiscard]] std::vector<Flight> inFlight(const Program& program) const;
	/// Sends a message set aside again (data::setAside()): a worker's as it was, so that what it did isn't done twice;
	/// a workflow that was taken back as a new one. @param sequence The message. @return false if it isn't there.
	bool sendAgain(std::int64_t sequence);
	/// The workers, jobs and workflows that have run, by name. @return They.
	[[nodiscard]] const std::set<std::string>& ran() const noexcept;

	struct Impl; ///< What it holds.

private:
	std::unique_ptr<Impl> impl_; ///< It.
};

/// How long to wait after a failure. @param tries The failures so far, this one among them. @return Milliseconds.
[[nodiscard]] std::int64_t waitAfter(std::int64_t tries) noexcept;

} // namespace affresco::server
