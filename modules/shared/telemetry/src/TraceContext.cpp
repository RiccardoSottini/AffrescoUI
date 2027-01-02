/// @file
/// Reading and writing ids and `traceparent`, and the system's clock and ids.

#include "affresco/telemetry/TraceContext.hpp"

#include <affresco/core/Portable.hpp>

#include <atomic>
#include <chrono>
#include <format>
#include <memory>
#include <random>

namespace affresco::telemetry {

namespace {

/// Reads lower-case hexadecimal digits. @param text At most 16 of them. @return The number, or std::nullopt.
std::optional<std::uint64_t> hex(std::string_view text) noexcept {
	std::uint64_t value = 0;
	for(const char c : text) {
		std::uint64_t digit = 0;
		if(c >= '0' && c <= '9') digit = static_cast<std::uint64_t>(c - '0');
		else if(c >= 'a' && c <= 'f') digit = static_cast<std::uint64_t>(c - 'a') + 10u;
		else return std::nullopt;
		value = (value << 4u) | digit;
	}
	return value;
}

} // namespace

std::string TraceId::text() const { return std::format("{:016x}{:016x}", words[0], words[1]); }

std::string SpanId::text() const { return std::format("{:016x}", word); }

std::optional<TraceId> parseTraceId(std::string_view text) {
	if(text.size() != 32) return std::nullopt;
	const auto high = hex(text.substr(0, 16));
	const auto low = hex(text.substr(16));
	if(!high || !low || (*high == 0 && *low == 0)) return std::nullopt;
	return TraceId{{*high, *low}};
}

std::optional<TraceContext> parseTraceparent(std::string_view text) {
	if(text.size() != traceparentLength || text[2] != '-' || text[35] != '-' || text[52] != '-') return std::nullopt;
	const auto version = hex(text.substr(0, 2));
	const auto trace = parseTraceId(text.substr(3, 32));
	const auto span = hex(text.substr(36, 16));
	const auto flags = hex(text.substr(53, 2));
	if(!version || *version == 0xffu || !trace || !span || *span == 0 || !flags) return std::nullopt;
	return TraceContext{*trace, SpanId{*span}, (*flags & 1u) != 0};
}

std::string traceparent(const TraceContext& context) {
	return std::format("00-{}-{}-{}", context.trace.text(), context.span.text(), context.sampled ? "01" : "00");
}

Clock systemClock() {
	using std::chrono::duration_cast;
	using std::chrono::nanoseconds;
	return {[] {
		        return static_cast<std::int64_t>(
		            duration_cast<nanoseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
	        },
	        [] {
		        return static_cast<std::int64_t>(
		            duration_cast<nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
	        }};
}

Ids systemIds() {
	std::random_device device;
	const auto draw = [&device] { return (std::uint64_t{device()} << 32u) ^ device(); };
	const std::uint64_t key = draw();
	const auto next = std::make_shared<std::atomic<std::uint64_t>>(draw());
	return [key, next] { return mixed(key ^ mixed(next->fetch_add(1, std::memory_order_relaxed))); };
}

std::string timeText(std::int64_t unixNanos, bool milliseconds) {
	constexpr std::int64_t second = 1'000'000'000;
	std::int64_t seconds = unixNanos / second;
	std::int64_t rest = unixNanos % second;
	if(rest < 0) { // before 1970
		rest += second;
		--seconds;
	}
	const std::tm at = utcTime(static_cast<std::time_t>(seconds));
	std::string text = std::format("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}", at.tm_year + 1900, at.tm_mon + 1, at.tm_mday,
	                               at.tm_hour, at.tm_min, at.tm_sec);
	if(milliseconds) text += std::format(".{:03}", rest / 1'000'000);
	return text + "Z";
}

} // namespace affresco::telemetry
