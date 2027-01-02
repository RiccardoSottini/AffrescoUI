#pragma once

/// @file
/// What a server is handed and never takes for itself: the time, new ids, its records, and who listens to what it does
/// (RFC 0009 sections 3.4, 12.7 and 14). A run is a function of these and its request.

#include <affresco/core/Json.hpp>
#include <affresco/server/Answer.hpp>
#include <affresco/server/Beside.hpp>
#include <affresco/server/Grants.hpp>
#include <affresco/server/Records.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace affresco::server {

class Server;

/// Something the server did, for telemetry: a call, or a stage of one.
struct Span {
	std::string name;                 ///< `run placeOrder`, `may`, `hold`, `query menu`...
	std::string trace;                ///< The trace it is part of.
	std::string about;                ///< The sentence of the definition it is about, or "".
	std::int64_t started = 0;         ///< When, in ms since 1970.
	std::int64_t microseconds = 0;    ///< How long, by the environment's stopwatch.
	json attributes = json::object(); ///< More: `rule`, `kind`, `rows`, `watchers`, `bytes`. Never a private field.
	std::string role{};               ///< A call: the first of the viewer's roles, or "".
	std::string binding{};            ///< A call: the way it came (Request::binding), or "".
	/// Why it failed, for a test or a case that failed; "" if it didn't. It may quote a value: never write it to a log.
	std::string failure{};
	/// Where it failed, for the log: `kind` (`program`, `store` or `engine`), and the `file`, `line` and `definition`
	/// of a program, or the `code` of a store. Null if it didn't. It quotes nothing.
	json failedAt = nullptr;
};

/// Who is told what a server does. Every call does nothing unless overridden; none may call the server back.
class Observer {
public:
	Observer() = default;
	virtual ~Observer() = default;
	Observer(const Observer&) = delete;
	Observer& operator=(const Observer&) = delete;
	Observer(Observer&&) = delete;
	Observer& operator=(Observer&&) = delete;

	/// A span begins, inside those that have begun and haven't ended. @param span It: when, how long and why it failed
	/// aren't known yet.
	/// @return The trace it is part of from here on, in its answer and its journal entry too; "" to leave it as it is.
	virtual std::string began(const Span& span) {
		(void)span;
		return {};
	}
	/// The span begun last ended. @param span It.
	virtual void ended(const Span& span) { (void)span; }
	/// Something happened inside what runs, too small to time.
	/// @param what `rule ownTable`, `store main`, `journal`, `queue tickets`, `topic orderPlaced`.
	/// @param outcome `may`, `holds`, `sent`, or "". @param numbers `reads`, `writes`, `entry`, `messages`.
	virtual void noted(const std::string& what, const std::string& outcome, const json& numbers) {
		(void)what, (void)outcome, (void)numbers;
	}
	/// How many watch a query or a topic now. @param name It. @param count How many.
	virtual void watching(const std::string& name, std::size_t count) { (void)name, (void)count; }
	/// The program wrote a line: `(log :info "A payment arrived." {...})`.
	/// @param level `debug`, `info`, `warn` or `error`. @param message Its sentence. @param fields Its fields.
	/// @param trace The trace.
	virtual void logged(const std::string& level, const std::string& message, const json& fields,
	                    const std::string& trace) {
		(void)level, (void)message, (void)fields, (void)trace;
	}
	/// A unit was committed with messages to deliver: what wakes the workers.
	virtual void queued() {}
};

/// What a watch of Program::ownQueries() looks at: Server::wrote({ownLook}) asks them again.
inline constexpr std::string_view ownLook = "affrescoui.own";

/// What a server is handed.
struct Environment {
	/// Its stores, by the name of their resource (`main`). Every model's `:store` must be here.
	std::map<std::string, std::shared_ptr<Records>> stores;
	std::function<std::int64_t()> clock;     ///< The time, in ms since 1970. Required.
	std::function<std::string()> ids;        ///< A new unguessable text of letters and digits. Required.
	std::function<std::int64_t()> stopwatch; ///< Real time in microseconds, for limits and spans; none: no time limit.
	/// How long the store has kept it waiting so far, in microseconds: a run's time (Bounds::runMs) is what the program
	/// takes, not what another machine or another process does. None: the store is here.
	std::function<std::int64_t()> waited{};
	std::shared_ptr<Observer> observer; ///< Who is told, or none.
	/// Answers one of Program::ownQueries() but `records`, which the server reads itself: its name, its checked
	/// arguments, and who asks, who keeps the program. It gives nothing for what isn't kept here, which is refused by
	/// name; none: all of them.
	std::function<std::optional<json>(const std::string& name, const json& arguments, const Viewer& viewer)> own{};
	std::shared_ptr<Grants> grants{};        ///< Who keeps the grants; none: a viewer who names one is let do nothing.
	std::shared_ptr<Beside> beside{};        ///< The programs that stand beside this one, or none.
	/// For a program that stands beside a server: answers what it names and doesn't define, as whoever its run is for.
	std::function<Answer(const Viewer& viewer, const Request& request)> outside{};
	/// And says which roles somebody has, in place of the program's own `:signIn`.
	std::function<std::vector<std::string>(const Viewer& viewer)> roles{};
	bool paced = true; ///< Whether a viewer's runs are counted (Bounds::runsPerMinute); not where time stands still.
	/// What stands around each Server::call(), or none: it is given the server, the caller, what is asked and what
	/// answers it, asks that once, and gives its answer: what records calls is one. It must not call the server back.
	std::function<Answer(const Server& server, const Viewer& viewer, const Request& request,
	                     const std::function<Answer()>& answer)>
	    around{};
};

/// The real clock, unguessable ids and a real stopwatch.
/// @return An environment with no store.
[[nodiscard]] Environment realEnvironment();

/// A clock that stands still, and ids from a seed: every run gives the same answer (RFC 0009 section 12.7).
/// @param now The time, in ms since 1970; what it points at may change.
/// @param seed The seed.
/// @return An environment with no store.
[[nodiscard]] Environment fixedEnvironment(std::shared_ptr<const std::int64_t> now, std::uint64_t seed);

} // namespace affresco::server
