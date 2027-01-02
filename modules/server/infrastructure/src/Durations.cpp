/// @file
/// Reading lengths of time and moments (Durations.hpp).

#include "Durations.hpp"

#include <array>
#include <charconv>
#include <chrono>
#include <string_view>

namespace affresco::infrastructure {

namespace {

constexpr std::int64_t second = 1000;                           ///< One, in ms.
constexpr std::int64_t longest = second * 86400 * 36500;        ///< The longest length of time: a hundred years.
constexpr std::string_view momentForm = "0000-00-00T00:00:00Z"; ///< A moment, a 0 where a digit goes.

/// Reads a whole number. @param text Digits only. @return It, or std::nullopt.
std::optional<std::int64_t> wholeOf(std::string_view text) noexcept {
	std::int64_t value = 0;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
	if(text.empty() || text.front() == '-' || error != std::errc{} || end != text.data() + text.size()) return {};
	return value;
}

/// How long a unit is. @param unit `s`, `m`, `h` or `d`. @return It in ms, or 0.
constexpr std::int64_t lengthOf(char unit) noexcept {
	switch(unit) {
	case 's':
		return second;
	case 'm':
		return 60 * second;
	case 'h':
		return 3600 * second;
	case 'd':
		return 86400 * second;
	default:
		return 0;
	}
}

} // namespace

std::optional<std::int64_t> millisecondsOf(std::string_view text) {
	if(text.size() < 2) return std::nullopt;
	const std::int64_t unit = lengthOf(text.back());
	const std::optional<std::int64_t> count = wholeOf(text.substr(0, text.size() - 1));
	if(unit == 0 || !count || *count > longest / unit) return std::nullopt;
	return *count * unit;
}

std::optional<std::int64_t> momentOf(std::string_view text) {
	if(text.size() != momentForm.size()) return std::nullopt;
	for(std::size_t i = 0; i < text.size(); ++i) {
		const bool digit = text[i] >= '0' && text[i] <= '9';
		if(momentForm[i] == '0' ? !digit : text[i] != momentForm[i]) return std::nullopt;
	}
	const auto part = [&](std::size_t from, std::size_t size) {
		return static_cast<int>(wholeOf(text.substr(from, size)).value_or(0));
	};
	const std::chrono::year_month_day day{std::chrono::year(part(0, 4)),
	                                      std::chrono::month(static_cast<unsigned>(part(5, 2))),
	                                      std::chrono::day(static_cast<unsigned>(part(8, 2)))};
	const std::array<int, 3> clock = {part(11, 2), part(14, 2), part(17, 2)};
	if(!day.ok() || clock[0] > 23 || clock[1] > 59 || clock[2] > 59) return std::nullopt;
	const auto time = std::chrono::sys_days(day) + std::chrono::hours(clock[0]) + std::chrono::minutes(clock[1]) +
	                  std::chrono::seconds(clock[2]);
	return std::chrono::duration_cast<std::chrono::milliseconds>(time.time_since_epoch()).count();
}

} // namespace affresco::infrastructure
