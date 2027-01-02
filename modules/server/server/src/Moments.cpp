/// @file
/// Writes and reads moments (Moments.hpp).

#include "affresco/server/Moments.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>

namespace affresco::server {

namespace {

constexpr std::int64_t dayMs = 86'400'000; ///< A day.

/// Reads digits. @param text Begins with them, and is moved past them. @param count How many. @param out Gets the
/// number. @return Whether they are there.
bool digits(std::string_view& text, std::size_t count, int& out) {
	if(text.size() < count) return false;
	out = 0;
	for(const char c : text.substr(0, count)) {
		if(c < '0' || c > '9') return false;
		out = out * 10 + (c - '0');
	}
	text.remove_prefix(count);
	return true;
}

/// Goes past a character. @param text Begins with it, and is moved past it. @param one It, or the other case of it.
/// @param other Another it may be. @return Whether it is there.
bool past(std::string_view& text, char one, char other) {
	if(text.empty() || (text.front() != one && text.front() != other)) return false;
	text.remove_prefix(1);
	return true;
}

/// Reads the part of a second. @param text Begins with it, or doesn't, and is moved past it. @param out Gets the
/// milliseconds; what is finer is left out. @return false if it is malformed.
bool fraction(std::string_view& text, int& out) {
	out = 0;
	if(!past(text, '.', '.')) return true;
	int count = 0;
	for(; !text.empty() && text.front() >= '0' && text.front() <= '9'; text.remove_prefix(1), ++count)
		if(count < 3) out = out * 10 + (text.front() - '0');
	for(int i = count; i < 3; ++i) out *= 10;
	return count > 0;
}

/// Reads the offset from UTC, to the end. @param text It. @param out Gets the minutes. @return Whether it is one.
bool offset(std::string_view text, int& out) {
	out = 0;
	if(past(text, 'Z', 'z')) return text.empty();
	const bool behind = !text.empty() && text.front() == '-';
	int hours = 0;
	int minutes = 0;
	if(!past(text, '+', '-') || !digits(text, 2, hours) || !past(text, ':', ':') || !digits(text, 2, minutes))
		return false;
	out = (hours * 60 + minutes) * (behind ? -1 : 1);
	return text.empty() && hours < 24 && minutes < 60;
}

/// Reads a date. @param text Begins with it, and is moved past it. @return Its days since 1970, or std::nullopt.
std::optional<std::int64_t> dateOf(std::string_view& text) {
	int year = 0;
	int month = 0;
	int day = 0;
	if(!digits(text, 4, year) || !past(text, '-', '-') || !digits(text, 2, month) || !past(text, '-', '-') ||
	   !digits(text, 2, day))
		return std::nullopt;
	const std::chrono::year_month_day date{std::chrono::year{year}, std::chrono::month{static_cast<unsigned>(month)},
	                                       std::chrono::day{static_cast<unsigned>(day)}};
	if(!date.ok()) return std::nullopt;
	return std::chrono::sys_days{date}.time_since_epoch().count();
}

/// Reads a time of the day, to the second. @param text Begins with it, and is moved past it.
/// @return Its milliseconds since midnight, or std::nullopt.
std::optional<std::int64_t> clockOf(std::string_view& text) {
	int hour = 0;
	int minute = 0;
	int second = 0;
	if(!digits(text, 2, hour) || !past(text, ':', ':') || !digits(text, 2, minute) || !past(text, ':', ':') ||
	   !digits(text, 2, second))
		return std::nullopt;
	if(hour > 23 || minute > 59 || second > 59) return std::nullopt;
	return ((static_cast<std::int64_t>(hour) * 60 + minute) * 60 + second) * 1'000;
}

} // namespace

std::string momentText(std::int64_t milliseconds) {
	std::int64_t days = milliseconds / dayMs;
	std::int64_t rest = milliseconds % dayMs;
	if(rest < 0) {
		rest += dayMs;
		--days;
	}
	constexpr std::int64_t farthest = 11'000'000; // days: about 30,000 years, which year_month_day holds
	const std::chrono::year_month_day day{
	    std::chrono::sys_days{std::chrono::days{static_cast<int>(std::clamp(days, -farthest, farthest))}}};
	const auto part = [&](std::int64_t unit, std::int64_t most) { return static_cast<int>(rest / unit % most); };
	std::array<char, 48> text{};
	(void)std::snprintf(text.data(), text.size(), "%04d-%02u-%02uT%02d:%02d:%02d", static_cast<int>(day.year()),
	                    static_cast<unsigned>(day.month()), static_cast<unsigned>(day.day()), part(3'600'000, 24),
	                    part(60'000, 60), part(1'000, 60));
	std::string made = text.data();
	if(const int fine = part(1, 1'000); fine != 0) {
		(void)std::snprintf(text.data(), text.size(), ".%03d", fine);
		made += text.data();
	}
	return made + "Z";
}

std::optional<std::int64_t> momentOf(std::string_view text) {
	const auto days = dateOf(text);
	if(!days || !past(text, 'T', 't')) return std::nullopt;
	const auto clock = clockOf(text);
	int fine = 0;
	int away = 0;
	if(!clock || !fraction(text, fine) || !offset(text, away)) return std::nullopt;
	return *days * dayMs + *clock - static_cast<std::int64_t>(away) * 60'000 + fine;
}

} // namespace affresco::server
