/// @file
/// When a job is due (Schedule.hpp).

#include "affresco/server/Schedule.hpp"

#include "affresco/server/Zones.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <system_error>

namespace affresco::server {

namespace {

constexpr std::int64_t dayMs = 86400000;         ///< A day.
constexpr std::int64_t longestMs = 3660 * dayMs; ///< The longest duration there is: about ten years.
constexpr std::int64_t shortestEvery = 1000;     ///< A job runs at most once a second.

/// How far a zone is ahead of UTC. @param zone The zone. @param moment The time. @return Milliseconds, 0 for a zone
/// nobody knows here: the check has said so.
std::int64_t ahead(const std::string& zone, std::int64_t moment) { return zoneOffset(zone, moment).value_or(0) * 1000; }

/// The start of the day that a wall shows, as if the wall were in UTC. @param schedule The wall. @param moment The
/// time.
/// @return Milliseconds.
std::int64_t wallDay(const Schedule& schedule, std::int64_t moment) {
	const std::int64_t wall = moment + ahead(schedule.zone, moment);
	const std::int64_t past = wall % dayMs;
	return wall - (past < 0 ? past + dayMs : past);
}

/// When a wall shows a time. @param zone The wall's zone. @param wall The time it shows, as if it were in UTC.
/// @return The moment.
std::int64_t momentAt(const std::string& zone, std::int64_t wall) {
	const std::int64_t before = ahead(zone, wall - dayMs);
	for(const std::int64_t offset : {before, ahead(zone, wall + dayMs)}) // the one before a change comes first
		if(ahead(zone, wall - offset) == offset) return wall - offset;
	return wall - before; // a time the wall skips
}

} // namespace

std::optional<std::int64_t> durationOf(std::string_view text) {
	static constexpr std::array<std::pair<char, std::int64_t>, 4> units = {
	    {{'s', 1000}, {'m', 60000}, {'h', 3600000}, {'d', dayMs}}};
	if(text.size() < 2 || text.size() > 10) return std::nullopt;
	std::int64_t unit = 0;
	for(const auto& [letter, length] : units)
		if(letter == text.back()) unit = length;
	if(unit == 0) return std::nullopt;
	std::int64_t many = 0;
	const char* const begin = text.data();
	const char* const end = begin + text.size() - 1;
	const auto [read, error] = std::from_chars(begin, end, many);
	if(error != std::errc() || read != end || many <= 0 || many > longestMs / unit) return std::nullopt;
	return many * unit;
}

std::optional<Schedule> scheduleOf(const Definition& job) {
	Schedule schedule;
	schedule.zone = job.options.value("zone", "UTC");
	if(job.options.contains("every")) {
		const std::optional<std::int64_t> every = durationOf(job.options.value("every", ""));
		if(!every || *every < shortestEvery) return std::nullopt;
		schedule.every = *every;
		return schedule;
	}
	const std::string at = job.options.value("at", "");
	const auto digit = [&](std::size_t place) { return at[place] >= '0' && at[place] <= '9'; };
	if(at.size() != 5 || at[2] != ':' || !digit(0) || !digit(1) || !digit(3) || !digit(4)) return std::nullopt;
	const int hour = (at[0] - '0') * 10 + (at[1] - '0');
	const int minute = (at[3] - '0') * 10 + (at[4] - '0');
	if(hour > 23 || minute > 59) return std::nullopt;
	schedule.at = (hour * std::int64_t{60} + minute) * 60000;
	return schedule;
}

std::int64_t dueBefore(const Schedule& schedule, std::int64_t now) {
	if(schedule.every > 0) return now - now % schedule.every;
	const std::int64_t today = wallDay(schedule, now) + schedule.at;
	for(const std::int64_t back : {std::int64_t{0}, dayMs})
		if(const std::int64_t due = momentAt(schedule.zone, today - back); due <= now) return due;
	return momentAt(schedule.zone, today - 2 * dayMs);
}

std::int64_t dueAfter(const Schedule& schedule, std::int64_t now) {
	if(schedule.every > 0) return now - now % schedule.every + schedule.every;
	const std::int64_t today = wallDay(schedule, now) + schedule.at;
	for(const std::int64_t on : {std::int64_t{0}, dayMs})
		if(const std::int64_t due = momentAt(schedule.zone, today + on); due > now) return due;
	return momentAt(schedule.zone, today + 2 * dayMs);
}

} // namespace affresco::server
