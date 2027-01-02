#pragma once

/// @file
/// When a job is due (RFC 0009 section 3.7): once a day at a time on the wall of a zone, or every so often.

#include <affresco/server/Definition.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace affresco::server {

/// Reads how long something lasts. @param text A whole number and its unit: `30s`, `5m`, `12h`, `30d`.
/// @return Milliseconds, or std::nullopt.
[[nodiscard]] std::optional<std::int64_t> durationOf(std::string_view text);

/// When a job is due.
struct Schedule {
	std::int64_t every = 0; ///< Every so many ms, counted from 1970; 0: once a day.
	std::int64_t at = 0;    ///< Once a day: ms after midnight on the wall.
	std::string zone{};     ///< Once a day: the wall's zone, `Europe/Rome`; `UTC` unless the job says another.
};

/// Reads a job's. @param job Its definition: `:at "03:00" :zone "Europe/Rome"`, or `:every "5m"`.
/// @return It, or std::nullopt if it says neither, or something else.
[[nodiscard]] std::optional<Schedule> scheduleOf(const Definition& job);

/// The last time a job was due. @param schedule When it is. @param now The time, in ms since 1970. @return The latest
/// due time that isn't after it.
///
/// A time the wall skips, as clocks go forward, is due as long after the change; one it shows twice, the first time.
[[nodiscard]] std::int64_t dueBefore(const Schedule& schedule, std::int64_t now);
/// The next time a job is due. @param schedule When it is. @param now The time, in ms since 1970.
/// @return The earliest due time after it.
[[nodiscard]] std::int64_t dueAfter(const Schedule& schedule, std::int64_t now);

} // namespace affresco::server
