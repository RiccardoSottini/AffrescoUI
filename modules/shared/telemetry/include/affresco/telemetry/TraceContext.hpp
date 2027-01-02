#pragma once

/// @file
/// Trace and span ids, the `traceparent` text they travel as (W3C Trace Context), and the clock and the source of new
/// ids that telemetry is handed.

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace affresco::telemetry {

/// One trace: what a call caused, wherever it went. All zero for none.
struct TraceId {
	std::array<std::uint64_t, 2> words{}; ///< Its 16 bytes, the first ones in the first word, high to low.

	/// Whether it is an id. @return false for all zero.
	[[nodiscard]] explicit operator bool() const noexcept { return words[0] != 0 || words[1] != 0; }
	/// Equal when every byte is equal.
	bool operator==(const TraceId&) const = default;
	/// Its 32 lower-case hexadecimal digits. @return The text.
	[[nodiscard]] std::string text() const;
};

/// One span of a trace. Zero for none.
struct SpanId {
	std::uint64_t word = 0; ///< Its 8 bytes, high to low.

	/// Whether it is an id. @return false for zero.
	[[nodiscard]] explicit operator bool() const noexcept { return word != 0; }
	/// Equal when every byte is equal.
	bool operator==(const SpanId&) const = default;
	/// Its 16 lower-case hexadecimal digits. @return The text.
	[[nodiscard]] std::string text() const;
};

/// Reads a trace's id. @param text 32 lower-case hexadecimal digits, not all zero. @return The id, or std::nullopt.
[[nodiscard]] std::optional<TraceId> parseTraceId(std::string_view text);

/// Where a call stands in a trace: what `traceparent`, a message's `trace` field and an event carry.
struct TraceContext {
	TraceId trace;        ///< The trace.
	SpanId span;          ///< The span that caused what comes next.
	bool sampled = false; ///< Whether whoever sent it keeps the trace.

	/// Equal when every member is equal.
	bool operator==(const TraceContext&) const = default;
};

/// The length of a `traceparent`, in characters.
inline constexpr std::size_t traceparentLength = 55;

/// Reads a `traceparent`.
///
/// Strict: exactly 55 characters, lower-case hexadecimal, a version other than `ff`, no id all zero. As the standard
/// asks, a later version is read as version 00, and flags other than "sampled" are ignored.
/// @param text The text, from anyone.
/// @return What it says, or std::nullopt if it isn't one: the call then starts a trace of its own.
[[nodiscard]] std::optional<TraceContext> parseTraceparent(std::string_view text);

/// Writes a `traceparent`. @param context What it says. @return Its 55 characters, version 00.
[[nodiscard]] std::string traceparent(const TraceContext& context);

/// The time, as telemetry is handed it. Both are called from any thread.
struct Clock {
	std::function<std::int64_t()> unixNanos;   ///< Nanoseconds since 1970, UTC: when something happened.
	std::function<std::int64_t()> steadyNanos; ///< Nanoseconds that never go back: how long it took.
};

/// The computer's own clock. @return It.
[[nodiscard]] Clock systemClock();

/// A source of new ids: 64 bits at a time, called from any thread.
using Ids = std::function<std::uint64_t()>;

/// Ids that don't repeat: a random start from the system, then a mixed counter. Not secrets.
/// @return The source.
[[nodiscard]] Ids systemIds();

/// Mixes 64 bits so that neighbouring numbers give unrelated ones. @param value The number. @return It, mixed.
[[nodiscard]] constexpr std::uint64_t mixed(std::uint64_t value) noexcept {
	value += 0x9e3779b97f4a7c15u;
	value = (value ^ (value >> 30u)) * 0xbf58476d1ce4e5b9u;
	value = (value ^ (value >> 27u)) * 0x94d049bb133111ebu;
	return value ^ (value >> 31u);
}

/// A time as RFC 3339 text in UTC. @param unixNanos Nanoseconds since 1970. @param milliseconds Whether to give them.
/// @return For example "2027-01-15T19:31:04Z", or "2027-01-15T19:31:04.250Z".
[[nodiscard]] std::string timeText(std::int64_t unixNanos, bool milliseconds);

} // namespace affresco::telemetry
