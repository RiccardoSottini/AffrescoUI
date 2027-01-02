#pragma once

/// @file
/// telemetry::LogLine: a sentence and its fields, with what the engine adds, and the JSON it leaves as.

#include "affresco/telemetry/TraceContext.hpp"
#include "affresco/telemetry/Vocabulary.hpp"

#include <affresco/core/Json.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace affresco::telemetry {

/// One line, as it leaves.
struct LogLine {
	std::int64_t unixNanos = 0;      ///< When it was said.
	Level level = Level::info;       ///< How much it matters.
	std::string message;             ///< Its sentence.
	std::string definition;          ///< The definition it was said in, or that it is about; empty for none.
	std::string file;                ///< The file that definition is written in; empty for none.
	Outcome outcome = Outcome::none; ///< How the run it was said in ended; none for a line of no run.
	TraceId trace;                   ///< The trace of that run; none for a line of no run.
	SpanId span;                     ///< The run's span; none for a line of no run.
	std::string commit;              ///< The commit that was serving.
	std::string event;               ///< The change it marks, for a line made by Telemetry::mark(); else empty.
	json fields = json::object();    ///< What its author declared, without private fields.
};

/// A line as one JSON object, with only what it has: time, level, message, definition, file, outcome, trace, commit,
/// event, fields.
/// @param line The line.
/// @return The object.
[[nodiscard]] json toJson(const LogLine& line);

/// JSON as text on one line, with bytes that aren't UTF-8 replaced. @param value The value. @return The text.
[[nodiscard]] std::string oneLineText(const json& value);

/// A line's fields as they may leave: the private ones dropped at any depth, and all of them if they are too large.
/// @param fields What the author declared; anything but an object gives no fields.
/// @param vocabulary Says which fields are private.
/// @param maxBytes The most bytes they take, as JSON.
/// @return The fields; `{"tooLarge": true}` in place of ones over the limit.
[[nodiscard]] json publicFields(const json& fields, const Vocabulary& vocabulary, std::size_t maxBytes);

} // namespace affresco::telemetry
