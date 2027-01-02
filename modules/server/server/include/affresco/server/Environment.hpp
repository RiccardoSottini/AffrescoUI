#pragma once

/// @file
/// What a server is handed and never takes for itself: the time, new ids, its records, and who listens to what it does
/// (RFC 0009 sections 3.4, 12.7 and 14). A run is a function of these and its request.

#include <affresco/core/Json.hpp>
#include <affresco/server/Records.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>

namespace affresco::server {

/// Something the server did, for telemetry: a call, or a stage of one.
struct Span {
	std::string name;                 ///< `run placeOrder`, `may`, `hold`, `query menu`...
	std::string trace;                ///< The trace it is part of.
	std::string about;                ///< The sentence of the definition it is about, or "".
	std::int64_t started = 0;         ///< When, in ms since 1970.
	std::int64_t microseconds = 0;    ///< How long, by the environment's stopwatch.
	json attributes = json::object(); ///< More: `command`, `rows`, `rule`, `kind`. Never a private field.
	std::string failure{};            ///< Why it failed, for whoever runs the server; "" if it didn't.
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

	/// A span ended. @param span It.
	virtual void ended(const Span& span) { (void)span; }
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

/// What a server is handed.
struct Environment {
	/// Its stores, by the name of their resource (`main`). Every model's `:store` must be here.
	std::map<std::string, std::shared_ptr<Records>> stores;
	std::function<std::int64_t()> clock;     ///< The time, in ms since 1970. Required.
	std::function<std::string()> ids;        ///< A new unguessable text of letters and digits. Required.
	std::function<std::int64_t()> stopwatch; ///< Real time in microseconds, for limits and spans; none: no time limit.
	std::shared_ptr<Observer> observer;      ///< Who is told, or none.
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
