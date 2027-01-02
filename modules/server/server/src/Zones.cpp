/// @file
/// Zones of time (Zones.hpp): a reader of the system's zone files, and on Windows the standard library's own.

#include "affresco/server/Zones.hpp"

#include <array>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace affresco::server {

namespace {

constexpr std::int64_t daySeconds = 86400; ///< Of a day.

/// Divides, rounding down. @param a What. @param b By what. @return It.
constexpr std::int64_t floorDivide(std::int64_t a, std::int64_t b) { return a / b - (a % b < 0 ? 1 : 0); }

/// Days from 1970 to a date. @param year The year. @param month The month. @param day The day. @return They.
std::int64_t daysTo(int year, int month, int day) {
	const std::chrono::sys_days days =
	    std::chrono::year_month_day(std::chrono::year(year), std::chrono::month(static_cast<unsigned>(month)),
		                            std::chrono::day(static_cast<unsigned>(day)));
	return days.time_since_epoch().count();
}

/// Reads the rule a zone file ends with: `CET-1CEST,M3.5.0,M10.5.0/3`.
class ZoneRule {
public:
	/// Reads one. @param text The rule.
	explicit ZoneRule(std::string_view text) : text_(text) {}
	/// The offset it gives. @param seconds Seconds since 1970, UTC. @return It, or std::nullopt if it can't be read.
	std::optional<std::int64_t> offset(std::int64_t seconds) {
		if(!name()) return std::nullopt;
		const std::int64_t standard = -time().value_or(0);
		if(text_.empty()) return standard;
		if(!name()) return std::nullopt;
		std::int64_t summer = standard + 3600;
		if(!text_.empty() && text_.front() != ',') summer = -time().value_or(0);
		const int year = wallTime(seconds * 1000, standard).year;
		const std::optional<std::int64_t> starts = change(year);
		const std::optional<std::int64_t> ends = change(year);
		if(!starts || !ends) return std::nullopt;
		const std::int64_t start = *starts - standard;
		const std::int64_t end = *ends - summer;
		const bool isSummer = start < end ? seconds >= start && seconds < end : seconds >= start || seconds < end;
		return isSummer ? summer : standard;
	}

private:
	/// Reads a zone's short name. @return Whether there is one.
	bool name() {
		const bool quoted = text_.starts_with('<');
		const std::size_t end = quoted ? text_.find('>') : text_.find_first_of("+-,0123456789");
		if(quoted && end == std::string_view::npos) return false;
		const std::size_t length = end == std::string_view::npos ? text_.size() : end + (quoted ? 1 : 0);
		text_.remove_prefix(length);
		return length > 0;
	}
	/// Reads a number. @return It.
	std::optional<int> number() {
		int value = 0;
		const auto [end, error] = std::from_chars(text_.data(), text_.data() + text_.size(), value);
		if(error != std::errc()) return std::nullopt;
		text_.remove_prefix(static_cast<std::size_t>(end - text_.data()));
		return value;
	}
	/// Whether a character comes next, which is then passed. @param c The character. @return It.
	bool next(char c) {
		if(!text_.starts_with(c)) return false;
		text_.remove_prefix(1);
		return true;
	}
	/// Reads `[+-]hh[:mm[:ss]]`. @return Seconds.
	std::optional<std::int64_t> time() {
		const bool negative = next('-');
		if(!negative) next('+');
		const std::optional<int> hours = number();
		if(!hours) return std::nullopt;
		std::int64_t seconds = std::int64_t{*hours} * 3600;
		if(next(':')) seconds += std::int64_t{number().value_or(0)} * 60;
		if(next(':')) seconds += number().value_or(0);
		return negative ? -seconds : seconds;
	}
	/// Reads `,M3.5.0/2`: a month, a week of it (5: the last) and a weekday, and the time. @param year Of which year.
	/// @return The moment on the wall, in seconds since 1970.
	std::optional<std::int64_t> change(int year) {
		if(!next(',') || !next('M')) return std::nullopt;
		const int month = number().value_or(0);
		const int week = next('.') ? number().value_or(0) : 0;
		const int weekday = next('.') ? number().value_or(-1) : -1;
		if(month < 1 || month > 12 || week < 1 || week > 5 || weekday < 0 || weekday > 6) return std::nullopt;
		const std::int64_t at = next('/') ? time().value_or(7200) : 7200;
		const std::int64_t first = daysTo(year, month, 1);
		const std::int64_t length = (month == 12 ? daysTo(year + 1, 1, 1) : daysTo(year, month + 1, 1)) - first;
		const std::int64_t firstWeekday = (first + 4) % 7 + ((first + 4) % 7 < 0 ? 7 : 0); // 1970-01-01 was a Thursday
		std::int64_t day = (weekday - firstWeekday + 7) % 7 + (week - 1) * std::int64_t{7};
		while(day >= length) day -= 7;
		return (first + day) * daySeconds + at;
	}

	std::string_view text_; ///< What is left to read.
};

/// Reads big-endian numbers from a zone file, never past its end.
struct Bytes {
	std::string_view bytes; ///< The file.
	/// A signed number. @param at Where. @param size Its bytes: 4 or 8. @return It; 0 past the end.
	[[nodiscard]] std::int64_t number(std::size_t at, std::size_t size) const {
		if(at > bytes.size() || bytes.size() - at < size) return 0;
		std::uint64_t value = 0;
		for(std::size_t i = 0; i < size; ++i) value = value << 8U | static_cast<unsigned char>(bytes[at + i]);
		return size == 4 ? static_cast<std::int32_t>(static_cast<std::uint32_t>(value))
		                 : static_cast<std::int64_t>(value);
	}
	/// A count of the header, bounded by the file's size. @param at Where. @return It.
	[[nodiscard]] std::size_t count(std::size_t at) const {
		const std::int64_t value = number(at, 4);
		return value < 0 || static_cast<std::uint64_t>(value) > bytes.size() ? bytes.size()
		                                                                     : static_cast<std::size_t>(value);
	}
};

constexpr std::size_t headerBytes = 44; ///< Of a zone file.

} // namespace

WallTime wallTime(std::int64_t moment, std::int64_t offset) {
	const std::int64_t seconds = floorDivide(moment, 1000) + offset;
	const std::int64_t days = floorDivide(seconds, daySeconds);
	const std::chrono::year_month_day date{std::chrono::sys_days(std::chrono::days(days))};
	const std::int64_t left = seconds - days * daySeconds;
	return {static_cast<int>(date.year()), static_cast<int>(static_cast<unsigned>(date.month())),
	        static_cast<int>(static_cast<unsigned>(date.day())), static_cast<int>(left / 3600),
	        static_cast<int>(left % 3600 / 60)};
}

std::optional<std::int64_t> dayStart(std::string_view date) {
	if(date.size() != 10 || date[4] != '-' || date[7] != '-') return std::nullopt;
	const auto part = [&](std::size_t from, std::size_t size) {
		int value = -1;
		std::from_chars(date.data() + from, date.data() + from + size, value);
		return value;
	};
	const int year = part(0, 4);
	const int month = part(5, 2);
	const int day = part(8, 2);
	if(year < 0 || month < 1 || month > 12 || day < 1 || day > 31) return std::nullopt;
	return daysTo(year, month, day) * daySeconds * 1000;
}

std::optional<std::int64_t> offsetIn(std::string_view bytes, std::int64_t seconds) {
	if(bytes.size() < headerBytes || !bytes.starts_with("TZif")) return std::nullopt;
	Bytes file{bytes};
	std::size_t start = 0;
	std::size_t size = 4;
	const auto length = [&](std::size_t from, std::size_t wide) { // header and body
		return headerBytes + file.count(from + 32) * (wide + 1) + file.count(from + 36) * 6 + file.count(from + 40) +
		       file.count(from + 28) * (wide + 4) + file.count(from + 24) + file.count(from + 20);
	};
	if(bytes[4] >= '2') { // the same again with 8-byte times, then the rule for what comes after
		start = length(0, 4);
		size = 8;
		if(start > bytes.size() || bytes.size() - start < headerBytes) return std::nullopt;
	}
	const std::size_t times = file.count(start + 32);
	const std::size_t body = start + headerBytes;
	const std::size_t kinds = body + times * (size + 1);
	const auto offset = [&](std::size_t kind) { return file.number(kinds + kind * 6, 4); };
	if(times == 0 || seconds >= file.number(body + (times - 1) * size, size)) {
		const std::size_t end = size == 8 ? start + length(start, 8) : bytes.size();
		if(end < bytes.size()) {
			std::string_view rule = bytes.substr(end + 1);
			rule = rule.substr(0, rule.find('\n'));
			if(const std::optional<std::int64_t> said = ZoneRule(rule).offset(seconds)) return said;
		}
	}
	std::size_t kind = 0;
	for(std::size_t i = 0; i < times && file.number(body + i * size, size) <= seconds; ++i)
		if(body + times * size + i < bytes.size()) kind = static_cast<unsigned char>(bytes[body + times * size + i]);
	return offset(kind);
}

#ifdef _WIN32

std::optional<std::int64_t> zoneOffset(const std::string& zone, std::int64_t moment) {
	if(zone == "UTC") return 0;
	try {
		const std::chrono::sys_seconds at{std::chrono::seconds(floorDivide(moment, 1000))};
		return std::chrono::locate_zone(zone)->get_info(at).offset.count();
	} catch(const std::exception&) {
		return std::nullopt;
	}
}

#else

std::optional<std::int64_t> zoneOffset(const std::string& zone, std::int64_t moment) {
	if(zone == "UTC") return 0;
	constexpr std::string_view letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_+-/";
	if(zone.empty() || zone.size() > 64 || zone.front() == '/' || zone.find_first_not_of(letters) != std::string::npos)
		return std::nullopt; // no dots, so no way out of the folder
	for(const char* folder : {"/usr/share/zoneinfo/", "/usr/lib/zoneinfo/", "/etc/zoneinfo/"}) {
		std::ifstream in(folder + zone, std::ios::binary);
		if(!in) continue;
		std::string bytes(std::size_t{1} << 17U, '\0');
		in.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
		bytes.resize(static_cast<std::size_t>(in.gcount()));
		if(const std::optional<std::int64_t> offset = offsetIn(bytes, floorDivide(moment, 1000))) return offset;
	}
	return std::nullopt;
}

#endif

} // namespace affresco::server
