#pragma once

/// @file
/// The time on a wall somewhere: the zones a program names (`"Europe/Rome"`), from the system's zone files.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace affresco::server {

/// A moment as a clock and a calendar show it.
struct WallTime {
	int year = 1970; ///< The year.
	int month = 1;   ///< The month, from 1.
	int day = 1;     ///< The day, from 1.
	int hour = 0;    ///< The hour, 0 to 23.
	int minute = 0;  ///< The minute.
};

/// The time a clock shows. @param moment Milliseconds since 1970, UTC. @param offset Seconds a zone is ahead of UTC.
/// @return It.
[[nodiscard]] WallTime wallTime(std::int64_t moment, std::int64_t offset);
/// The start of a day, in UTC. @param date `YYYY-MM-DD`. @return Milliseconds since 1970, or std::nullopt.
[[nodiscard]] std::optional<std::int64_t> dayStart(std::string_view date);

/// How far a zone is ahead of UTC at a moment.
/// @param zone Its name, `Europe/Rome`, or `UTC`.
/// @param moment Milliseconds since 1970, UTC.
/// @return Seconds, or std::nullopt if this machine knows no such zone.
[[nodiscard]] std::optional<std::int64_t> zoneOffset(const std::string& zone, std::int64_t moment);

/// Reads a zone file (TZif, RFC 9636) for zoneOffset(). Exposed for its tests: the bytes may be anything.
/// @param bytes The file. @param seconds Seconds since 1970, UTC. @return Seconds ahead, or std::nullopt.
[[nodiscard]] std::optional<std::int64_t> offsetIn(std::string_view bytes, std::int64_t seconds);

} // namespace affresco::server
