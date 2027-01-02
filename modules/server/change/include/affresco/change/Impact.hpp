#pragma once

/// @file
/// What a change of an app does, layer by layer (RFC 0009 section 10.1).

#include <affresco/change/Access.hpp>
#include <affresco/change/Uses.hpp>
#include <affresco/core/Json.hpp>
#include <affresco/data/Store.hpp>
#include <affresco/server/Program.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::change {

/// What a review asks when `fits` is false. It says something of the records, so not everybody is told it.
inline constexpr std::string_view recordsDontFit =
    "Some records don't fit the new models: it can't be accepted as it is.";

/// Two versions of an app, to be compared.
struct Compare {
	const json& before;         ///< The app that runs, as versioned (App.hpp).
	const json& after;          ///< The app proposed.
	const server::Program& old; ///< The first, built.
	const server::Program& now; ///< The second, built.
	const data::Store* records; ///< The records the change would meet, or nullptr: the data isn't counted then.
	const Uses& uses;           ///< Who uses what.
	std::int64_t time;          ///< The time, in ms since 1970.
	std::uint64_t seed;         ///< Where samples come from.
};

/// What a change does.
struct Impact {
	json layers;   ///< `{"view", "logic", "state", "model", "data", "server", "access", "contract", "infrastructure"}`.
	Access access; ///< The access layer, whole: what `layers` says of it and how sure that is.
	/// What a person should think of before they decide, as sentences: a new field that a rule hides from its readers,
	/// a value that is taken away, clients that break.
	std::vector<std::string> asks;
	bool loses = false;  ///< It takes values away from records (kept aside, not destroyed).
	bool breaks = false; ///< Someone known to call would be left without an answer.
	bool fits = true;    ///< The records can follow it. If not, it can't be accepted.
};

/// Compares two versions of an app.
/// @param compare They.
/// @return What the change does.
[[nodiscard]] Impact impactOf(const Compare& compare);

/// What a change does to a server's queries, commands, routes, checks and work, each by its sentence.
/// @param before The server that runs. @param after The server proposed.
/// @return `{"queries": [line], "commands", "routes", "middleware", "work", "connections"}`: `menu: a new argument,
/// 'without'`.
[[nodiscard]] json servedLines(const server::Program& before, const server::Program& after);

} // namespace affresco::change
