#pragma once

/// @file
/// telemetry::Trace: a trace read back, as data and as sentences for a person and an agent.

#include "affresco/telemetry/Call.hpp"

#include <affresco/core/Json.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::telemetry {

/// A span read back: a SpanRecord whose names are written out, since the program that ran may be gone.
struct SpanText {
	Kind kind = Kind::run;           ///< What it is of.
	std::string name;                ///< The definition's name, with its owner's; empty for none.
	std::string sentence;            ///< The definition's sentence.
	Outcome outcome = Outcome::none; ///< How it ended.
	std::int64_t start = 0;          ///< When it began, in nanoseconds after its call did.
	std::int64_t duration = 0;       ///< How long it took, in nanoseconds; SpanRecord::noDuration for a note.
	std::uint32_t parent = SpanRecord::noParent; ///< The place of the span it ran inside.
	std::vector<Number> numbers;                 ///< Its numbers.

	/// One of its numbers. @param of What it counts. @return It, or std::nullopt.
	[[nodiscard]] std::optional<std::int64_t> number(Count of) const noexcept;
};

/// A call read back.
struct CallText {
	std::string trace;                 ///< Its trace's id.
	std::string span;                  ///< Its own span's id.
	std::string caller;                ///< The span that caused it; empty for a trace that starts here.
	std::string commit;                ///< The commit that served it.
	std::string role;                  ///< The viewer's role; empty for nobody's.
	Binding binding = Binding::inside; ///< The way it arrived.
	std::string refusal;               ///< Why it was refused; empty if it wasn't.
	std::string refusedBy;             ///< The rule or middleware that refused it; empty for none.
	std::int64_t unixNanos = 0;        ///< When it began.
	std::vector<SpanText> spans;       ///< Its spans in the order they began, its own first.
	std::uint32_t droppedSpans = 0;    ///< Spans past the limit.
};

/// Writes out a call's names. @param record What it recorded. @return The call, on its own.
[[nodiscard]] CallText textOf(const CallRecord& record);

/// A call as the record a table keeps. @param call The call. @return The record's fields (traceModel()).
[[nodiscard]] json toJson(const CallText& call);
/// Reads a table's record back.
/// @param record The record, from a table anyone who may write to the store could have changed.
/// @return The call; std::nullopt if it isn't one: no spans, a word that isn't in its list, a parent after its child.
[[nodiscard]] std::optional<CallText> callFrom(const json& record);

/// A trace as sentences.
///
/// A line for the trace, then each call after an empty line: its definition and its sentence, what ran inside it two
/// spaces further in, how each ended, and how long it took, in columns. Calls are given in any order and written in the
/// order they began. A trace has the id, the commit, the role and the binding of the first of them; a later call that
/// another commit served says so.
/// @param calls The calls of one trace.
/// @return The text, each line ended by a line break; empty for no calls.
[[nodiscard]] std::string traceText(std::span<const CallText> calls);

} // namespace affresco::telemetry
