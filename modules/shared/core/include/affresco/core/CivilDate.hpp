#pragma once

/// @file
/// CivilDate and TimeOfDay: a day of the proleptic Gregorian calendar and a time within a day, with no time
/// zone, their arithmetic, and their ISO 8601 text ("2026-10-22", "07:30").

#include <algorithm>
#include <array>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace affresco {

/// A day of the proleptic Gregorian calendar, with no time zone: what a date picker shows and a schedule
/// keeps. Years run from 1 to 9999, as ISO 8601 writes them with four digits.
struct CivilDate {
	int year = 1970; ///< 1 to 9999.
	int month = 1;   ///< 1 (January) to 12.
	int day = 1;     ///< 1 to daysInMonth(year, month).

	/// Orders dates by time.
	auto operator<=>(const CivilDate&) const = default;
};

/// A time within a day, to the second, with no time zone.
struct TimeOfDay {
	int hour = 0;   ///< 0 to 23.
	int minute = 0; ///< 0 to 59.
	int second = 0; ///< 0 to 59.

	/// Orders times within a day.
	auto operator<=>(const TimeOfDay&) const = default;
};

/// The first and last years a CivilDate holds.
inline constexpr int firstYear = 1, lastYear = 9999; ///< firstYear, then lastYear.

/// Tells whether a year has 29 February.
/// @param year The year.
/// @return True every 4 years, except centuries not divisible by 400.
[[nodiscard]] bool isLeapYear(int year) noexcept;

/// The number of days in a month.
/// @param year The year.
/// @param month 1 to 12.
/// @return 28 to 31; 0 for a month out of range.
[[nodiscard]] int daysInMonth(int year, int month) noexcept;

/// Tells whether a date is in range and its day exists.
/// @param date The date.
/// @return True for a real day from 0001-01-01 to 9999-12-31.
[[nodiscard]] bool isValid(CivilDate date) noexcept;

/// The days from 1970-01-01 to a date.
/// @param date A valid date.
/// @return The count, negative before 1970.
[[nodiscard]] std::int64_t daysSinceEpoch(CivilDate date) noexcept;

/// The date a number of days after 1970-01-01, kept within the years CivilDate holds.
/// @param days The count, negative before 1970.
/// @return The date.
[[nodiscard]] CivilDate dateFromDays(std::int64_t days) noexcept;

/// A date some days later, kept within the years CivilDate holds.
/// @param date A valid date.
/// @param days How many days; negative for earlier.
/// @return The date.
[[nodiscard]] CivilDate addDays(CivilDate date, std::int64_t days) noexcept;

/// A date some months later, its day clamped to the new month's last (31 January plus a month is 28 or 29
/// February), kept within the years CivilDate holds.
/// @param date A valid date.
/// @param months How many months; negative for earlier.
/// @return The date.
[[nodiscard]] CivilDate addMonths(CivilDate date, std::int64_t months) noexcept;

/// The day of the week.
/// @param date A valid date.
/// @return 0 for Sunday to 6 for Saturday.
[[nodiscard]] int weekday(CivilDate date) noexcept;

/// The first day of the week a date is in.
/// @param date A valid date.
/// @param firstDayOfWeek 0 for Sunday to 6 for Saturday (1, Monday, in most of Europe).
/// @return The date, the same or earlier.
[[nodiscard]] CivilDate startOfWeek(CivilDate date, int firstDayOfWeek) noexcept;

/// Reads an ISO 8601 calendar date, "YYYY-MM-DD"; a longer text such as "2026-10-22T07:30" is read up to its
/// date.
/// @param text The text.
/// @return The date, or std::nullopt if the text doesn't start with a valid one.
[[nodiscard]] std::optional<CivilDate> parseIsoDate(std::string_view text) noexcept;

/// Writes a date as ISO 8601, "YYYY-MM-DD".
/// @param date A valid date.
/// @return The text.
[[nodiscard]] std::string isoDate(CivilDate date);

/// Reads a time of day, "HH:MM" or "HH:MM:SS", on the 24-hour clock.
/// @param text The text.
/// @return The time, or std::nullopt if the text isn't one.
[[nodiscard]] std::optional<TimeOfDay> parseTimeOfDay(std::string_view text) noexcept;

/// Writes a time of day, "HH:MM", with ":SS" when the seconds aren't 0.
/// @param time A valid time.
/// @return The text.
[[nodiscard]] std::string isoTime(TimeOfDay time);

/// The seconds from midnight to a time of day.
/// @param time A valid time.
/// @return 0 to 86399.
[[nodiscard]] int secondsSinceMidnight(TimeOfDay time) noexcept;

/// The time of day a number of seconds after midnight, wrapping around the clock.
/// @param seconds The count; any value, negative counting back from midnight.
/// @return The time.
[[nodiscard]] TimeOfDay timeFromSeconds(std::int64_t seconds) noexcept;

namespace civil {

inline constexpr std::int64_t secondsPerDay = 86400; ///< The seconds in a day.

/// Reads a run of decimal digits.
/// @param text The text.
/// @param at Where the digits start; moved past them.
/// @param count How many digits there must be.
/// @return Their value, or std::nullopt if there aren't that many digits.
inline std::optional<int> digits(std::string_view text, std::size_t& at, std::size_t count) noexcept {
	if(at + count > text.size()) return std::nullopt;
	int value = 0;
	for(std::size_t index = 0; index < count; ++index) {
		const char c = text[at + index];
		if(c < '0' || c > '9') return std::nullopt;
		value = value * 10 + (c - '0');
	}
	at += count;
	return value;
}

/// Reads one character.
/// @param text The text.
/// @param at Where it should be; moved past it.
/// @param expected The character.
/// @return Whether it was there.
inline bool literal(std::string_view text, std::size_t& at, char expected) noexcept {
	if(at >= text.size() || text[at] != expected) return false;
	++at;
	return true;
}

/// The days from 1970-01-01 to 0001-01-01 and to 9999-12-31, the range CivilDate holds.
/// @return The first and last day counts.
[[nodiscard]] inline std::pair<std::int64_t, std::int64_t> dayRange() noexcept {
	return {daysSinceEpoch({firstYear, 1, 1}), daysSinceEpoch({lastYear, 12, 31})};
}

} // namespace civil

inline bool isLeapYear(int year) noexcept { return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0); }

inline int daysInMonth(int year, int month) noexcept {
	static constexpr std::array<int, 12> lengths = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
	if(month < 1 || month > 12) return 0;
	return month == 2 && isLeapYear(year) ? 29 : lengths[static_cast<std::size_t>(month - 1)];
}

inline bool isValid(CivilDate date) noexcept {
	return date.year >= firstYear && date.year <= lastYear && date.day >= 1 &&
	       date.day <= daysInMonth(date.year, date.month);
}

inline std::int64_t daysSinceEpoch(CivilDate date) noexcept {
	const std::int64_t year = date.month <= 2 ? date.year - 1 : date.year;
	const std::int64_t era = (year >= 0 ? year : year - 399) / 400;
	const std::int64_t yearOfEra = year - era * 400;
	const std::int64_t month = date.month > 2 ? date.month - 3 : date.month + 9;
	const std::int64_t dayOfYear = (153 * month + 2) / 5 + date.day - 1;
	const std::int64_t dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
	return era * 146097 + dayOfEra - 719468;
}

inline CivilDate dateFromDays(std::int64_t days) noexcept {
	const auto [first, last] = civil::dayRange();
	const std::int64_t shifted = std::clamp(days, first, last) + 719468;
	const std::int64_t era = (shifted >= 0 ? shifted : shifted - 146096) / 146097;
	const std::int64_t dayOfEra = shifted - era * 146097;
	const std::int64_t yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
	const std::int64_t dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
	const std::int64_t monthIndex = (5 * dayOfYear + 2) / 153;
	const auto day = static_cast<int>(dayOfYear - (153 * monthIndex + 2) / 5 + 1);
	const auto month = static_cast<int>(monthIndex < 10 ? monthIndex + 3 : monthIndex - 9);
	const auto year = static_cast<int>(yearOfEra + era * 400 + (month <= 2 ? 1 : 0));
	return {year, month, day};
}

inline CivilDate addDays(CivilDate date, std::int64_t days) noexcept {
	const auto [first, last] = civil::dayRange();
	const std::int64_t from = daysSinceEpoch(date);
	return dateFromDays(std::clamp(days, first - from, last - from) + from); // no overflow for any count
}

inline CivilDate addMonths(CivilDate date, std::int64_t months) noexcept {
	constexpr std::int64_t firstMonth = std::int64_t{firstYear} * 12, lastMonth = std::int64_t{lastYear} * 12 + 11;
	const std::int64_t from = std::int64_t{date.year} * 12 + (date.month - 1);
	const std::int64_t to = from + std::clamp(months, firstMonth - from, lastMonth - from);
	const auto year = static_cast<int>(to / 12), month = static_cast<int>(to % 12) + 1;
	return {year, month, std::min(date.day, daysInMonth(year, month))};
}

inline int weekday(CivilDate date) noexcept {
	const std::int64_t days = daysSinceEpoch(date);
	return static_cast<int>(((days + 4) % 7 + 7) % 7); // 1970-01-01 was a Thursday
}

inline CivilDate startOfWeek(CivilDate date, int firstDayOfWeek) noexcept {
	const int back = ((weekday(date) - firstDayOfWeek) % 7 + 7) % 7;
	return addDays(date, -back);
}

inline std::optional<CivilDate> parseIsoDate(std::string_view text) noexcept {
	std::size_t at = 0;
	const std::optional<int> year = civil::digits(text, at, 4);
	if(!year || !civil::literal(text, at, '-')) return std::nullopt;
	const std::optional<int> month = civil::digits(text, at, 2);
	if(!month || !civil::literal(text, at, '-')) return std::nullopt;
	const std::optional<int> day = civil::digits(text, at, 2);
	if(!day) return std::nullopt;
	const CivilDate date{*year, *month, *day};
	if(!isValid(date)) return std::nullopt;
	return date;
}

inline std::string isoDate(CivilDate date) { return std::format("{:04}-{:02}-{:02}", date.year, date.month, date.day); }

inline std::optional<TimeOfDay> parseTimeOfDay(std::string_view text) noexcept {
	std::size_t at = 0;
	const std::optional<int> hour = civil::digits(text, at, 2);
	if(!hour || !civil::literal(text, at, ':')) return std::nullopt;
	const std::optional<int> minute = civil::digits(text, at, 2);
	if(!minute) return std::nullopt;
	std::optional<int> second = 0;
	if(civil::literal(text, at, ':')) second = civil::digits(text, at, 2);
	if(!second || at != text.size() || *hour > 23 || *minute > 59 || *second > 59) return std::nullopt;
	return TimeOfDay{*hour, *minute, *second};
}

inline std::string isoTime(TimeOfDay time) {
	if(time.second == 0) return std::format("{:02}:{:02}", time.hour, time.minute);
	return std::format("{:02}:{:02}:{:02}", time.hour, time.minute, time.second);
}

inline int secondsSinceMidnight(TimeOfDay time) noexcept { return time.hour * 3600 + time.minute * 60 + time.second; }

inline TimeOfDay timeFromSeconds(std::int64_t seconds) noexcept {
	const auto wrapped =
	    static_cast<int>((seconds % civil::secondsPerDay + civil::secondsPerDay) % civil::secondsPerDay);
	return {wrapped / 3600, wrapped / 60 % 60, wrapped % 60};
}

} // namespace affresco
