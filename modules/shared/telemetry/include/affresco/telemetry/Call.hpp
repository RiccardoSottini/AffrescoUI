#pragma once

/// @file
/// telemetry::Call: what one call did, recorded as it runs. It is handed down to whatever the call reaches.

#include "affresco/telemetry/Log.hpp"
#include "affresco/telemetry/TraceContext.hpp"
#include "affresco/telemetry/Vocabulary.hpp"
#include "affresco/telemetry/Words.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::telemetry {

class Telemetry;
struct Recording; // the memory a call is recorded in: the module's own

/// A number a span holds: what it counts, from the fixed list, and how many.
struct Number {
	Count of = Count::none; ///< What it counts.
	std::int64_t value = 0; ///< How many.
};

/// One span: a definition that ran. It holds names of the program, words of the fixed lists and counts, never contents.
struct SpanRecord {
	static constexpr std::size_t maxNumbers = 3;          ///< The most numbers one span holds.
	static constexpr std::int64_t noDuration = -1;        ///< The duration of something noted, not timed.
	static constexpr std::uint32_t noParent = 0xffffffff; ///< The first span's parent.

	std::int64_t start = 0;                 ///< When it began, in nanoseconds after its call did.
	std::int64_t duration = 0;              ///< How long it took, in nanoseconds; noDuration for a note.
	std::array<Number, maxNumbers> numbers; ///< Its numbers, the used ones first.
	Definition definition;                  ///< What ran; none for the journal, `ask`, `propose` and `decide`.
	std::uint32_t parent = noParent;        ///< The place of the span it ran inside.
	Kind kind = Kind::run;                  ///< What it is of.
	Outcome outcome = Outcome::none;        ///< How it ended.

	/// One of its numbers. @param of What it counts. @return It, or std::nullopt.
	[[nodiscard]] std::optional<std::int64_t> number(Count of) const noexcept;
	/// Sets one of its numbers; a fourth is left out. @param of What it counts. @param value How many.
	void set(Count of, std::int64_t value) noexcept;
};

/// Everything one call recorded, as sinks are given it.
struct CallRecord {
	std::shared_ptr<const Vocabulary> vocabulary; ///< The names of the program that was serving, and its commit.
	TraceId trace;                                ///< The trace it is part of.
	SpanId caller;                                ///< The span that caused it; none for a trace that starts here.
	SpanId firstSpan;                             ///< The first span's id; the others' follow from it.
	Role role;                                    ///< The role it was made in; nobody's if nobody was signed in.
	Binding binding = Binding::inside;            ///< The way it arrived.
	Refusal refusal = Refusal::none;              ///< Why it was refused.
	Definition refusedBy;                         ///< The rule or middleware that refused it.
	std::int64_t unixNanos = 0;                   ///< When it began.
	std::vector<SpanRecord> spans;                ///< Its spans in the order they began, the call's own first.
	std::uint32_t droppedSpans = 0;               ///< Spans past the limit, counted and not kept.
	std::uint32_t droppedLines = 0;               ///< Log lines past the limit, counted and not kept.
	bool kept = true;                             ///< Whether its trace was chosen to be kept when it began.

	/// A span's id. @param at Its place. @return The id.
	[[nodiscard]] SpanId spanId(std::size_t at) const noexcept;
};

/// How a call begins.
struct CallStart {
	Kind kind = Kind::run;              ///< What it is.
	Definition definition;              ///< What it runs; none for `ask`, `propose` and `decide`.
	Role role;                          ///< The viewer's role; nobody's if nobody is signed in.
	Binding binding = Binding::inside;  ///< The way it arrived.
	std::optional<TraceContext> caller; ///< Where the caller says it stands in a trace.
	/// Whether the caller is this server itself (a message of its own queue, a workflow's next step). Then whether the
	/// trace is kept was decided when it began. From anyone else, a trace's id is a label and decides nothing.
	bool ours = false;
	bool preview = false; ///< A preview or a replay: nothing is counted, and nothing leaves.
};

/// A span while it runs. It ends when it goes out of scope, before its Call does.
class OpenSpan {
public:
	/// A span of nothing: what a call that isn't watched gives.
	OpenSpan() = default;
	OpenSpan(const OpenSpan&) = delete;            ///< Not copied: a span ends once.
	OpenSpan& operator=(const OpenSpan&) = delete; ///< Not copied: a span ends once.
	/// Takes over a span. @param other Left with none.
	OpenSpan(OpenSpan&& other) noexcept : call_(std::exchange(other.call_, nullptr)), at_(other.at_) {}
	OpenSpan& operator=(OpenSpan&&) = delete; ///< Not assigned: it would end the span it had out of order.
	/// Ends the span.
	~OpenSpan() { end(); }

	/// Says how it ended. @param outcome The outcome.
	void outcome(Outcome outcome) noexcept;
	/// Adds a number. @param of What it counts. @param value How many.
	void number(Count of, std::int64_t value) noexcept;
	/// Ends it now. Ending it again does nothing.
	void end() noexcept;

private:
	friend class Call;
	/// A span of a recording. @param call The recording. @param at The span's place.
	OpenSpan(Recording* call, std::uint32_t at) noexcept : call_(call), at_(at) {}
	Recording* call_ = nullptr; ///< The recording; nullptr for a span of nothing.
	std::uint32_t at_ = 0;      ///< Its place in it.
};

/// One call, watched while it runs.
///
/// Used by one thread at a time, and handed down by reference: there is no current call to look up. A Call made with
/// no Telemetry records nothing, and each of its functions returns at once. It ends when finish() says how, or, if
/// nothing did, when it goes out of scope, as failed. Its Telemetry outlives it, and it outlives its spans.
class Call {
public:
	/// A call nobody watches.
	Call() = default;
	Call(const Call&) = delete;            ///< Not copied: a call ends once.
	Call& operator=(const Call&) = delete; ///< Not copied: a call ends once.
	/// Takes over a call. @param other Left as one nobody watches.
	Call(Call&& other) noexcept = default;
	Call& operator=(Call&&) = delete; ///< Not assigned: it would end the call it had out of order.
	/// Ends the call, as failed if nothing said how it ended.
	~Call();

	/// Whether it is watched. @return false for a call made with no Telemetry.
	[[nodiscard]] bool watched() const noexcept { return recording_ != nullptr; }

	/// Begins a span inside the one that is open.
	/// @param kind What it is of.
	/// @param definition What runs.
	/// @return The span; past the limit, one that is only counted.
	[[nodiscard]] OpenSpan open(Kind kind, Definition definition = {});
	/// Notes something that takes no time of its own: a message sent, an event published.
	/// @param kind What it is of.
	/// @param definition What it is.
	/// @param outcome How it went.
	/// @param numbers Its numbers.
	void note(Kind kind, Definition definition, Outcome outcome, std::initializer_list<Number> numbers = {});
	/// Adds a number to the call itself. @param of What it counts. @param value How many.
	void number(Count of, std::int64_t value) noexcept;
	/// Says why the call is refused. @param refusal Why. @param by The rule or the middleware, if one did.
	void refuse(Refusal refusal, Definition by = {}) noexcept;

	/// Holds a log line until the call ends, when it leaves with the call's outcome.
	/// @param level How much it matters.
	/// @param message Its sentence, never built from values.
	/// @param fields What its author declares; private ones are dropped.
	/// @param definition The definition it is written in; none for the call's own.
	void log(Level level, std::string_view message, const json& fields = json::object(), Definition definition = {});
	/// The lines held so far, for a preview to show. @return Them.
	[[nodiscard]] std::vector<LogLine> lines() const;

	/// What to send on with whatever this call causes next: its trace and the open span.
	/// @return It; std::nullopt for a call nobody watches.
	[[nodiscard]] std::optional<TraceContext> context() const noexcept;
	/// The trace's id, for an answer to carry. @return Its text; empty for a call nobody watches.
	[[nodiscard]] std::string trace() const;

	/// Ends the call: spans still open end with it, its numbers are counted, its lines leave, and its trace is kept if
	/// it was chosen or if it failed. Ending it again does nothing.
	/// @param outcome How it ended.
	void finish(Outcome outcome) noexcept;

private:
	friend class Telemetry;
	/// Gives a recording back to its Telemetry.
	struct Return {
		/// Gives it back. @param recording The recording.
		void operator()(Recording* recording) const noexcept;
	};
	/// A call being recorded. @param recording Where.
	explicit Call(Recording* recording) noexcept : recording_(recording) {}
	/// Adds a span. @param kind Its kind. @param definition What runs. @return Its place, or noParent past the limit.
	std::uint32_t add(Kind kind, Definition definition);

	std::unique_ptr<Recording, Return> recording_; ///< Where it is recorded; nullptr for nobody's.
};

} // namespace affresco::telemetry
