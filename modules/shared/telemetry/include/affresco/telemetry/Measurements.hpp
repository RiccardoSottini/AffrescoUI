#pragma once

/// @file
/// The measurements every program gives without being asked, their series, and reading them for a rule.

#include "affresco/telemetry/Histogram.hpp"
#include "affresco/telemetry/Vocabulary.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::telemetry {

/// What is measured.
enum class Metric : std::uint8_t {
	calls,              ///< How many were asked, done, refused and failed.
	callDuration,       ///< How long they took.
	watches,            ///< How many are watching a query now.
	watchPatch,         ///< How large the patches they are sent are.
	queueWaiting,       ///< How many messages wait.
	queueOldest,        ///< How long the oldest has waited.
	workerTries,        ///< How many times a worker tried a message.
	workerSetAside,     ///< How many messages it gave up on.
	workflowSteps,      ///< Steps done, failed and taken back.
	connectionCalls,    ///< What other systems answered.
	connectionDuration, ///< How fast.
	modelTokens,        ///< What asking models read and wrote.
	modelCost           ///< What it cost, in the budget's currency.
};
inline constexpr std::size_t metrics = 13; ///< How many metrics there are.

/// How a metric's points are read.
enum class Instrument : std::uint8_t {
	counter,  ///< It only grows, from when the program began to be served.
	gauge,    ///< What it is now.
	histogram ///< How values are spread, from when the program began to be served.
};

/// What a metric is called and what it says.
struct MetricInfo {
	std::string_view name;     ///< For example "affrescoui.calls".
	std::string_view unit;     ///< Its unit as OpenTelemetry writes it: "ms", "By", "{call}".
	std::string_view sentence; ///< What it says.
	Instrument instrument;     ///< How its points are read.
};
/// What a metric is. @param metric The metric. @return It.
[[nodiscard]] const MetricInfo& info(Metric metric) noexcept;

/// One series at one time.
struct Point {
	Metric metric = Metric::calls; ///< What is measured.
	std::vector<std::pair<std::string_view, std::string>>
	    labels;                         ///< Names of the program and words of the fixed lists.
	double value = 0;                   ///< A counter's or a gauge's value.
	std::optional<Histogram> histogram; ///< A histogram's values.
};

/// Every series of a program that has moved, at one time.
struct Snapshot {
	std::string server;          ///< The server's name.
	std::string commit;          ///< The program's commit: a label of every point.
	std::int64_t startNanos = 0; ///< When it began to be served, in nanoseconds since 1970: counters count from here.
	std::int64_t unixNanos = 0;  ///< When it was taken.
	std::vector<Point> points;   ///< The series, in a fixed order.
};

/// How many series a program can make, known when it is built: `check` prints it.
struct SeriesCount {
	std::vector<std::pair<Metric, std::size_t>> metrics; ///< For each metric that has any.
	std::size_t total = 0;                               ///< All of them.
};
inline constexpr std::size_t maxSeries = 4'000'000; ///< The most a program may make; Telemetry::serve() refuses more.
/// Counts a program's series: definitions × roles × bindings × ways to end, as section 14.2 of RFC 0009 lists them.
/// @param vocabulary The program's names.
/// @return The counts.
[[nodiscard]] SeriesCount seriesOf(const Vocabulary& vocabulary);

/// Which program a rule's measurement is about.
enum class Side : std::uint8_t {
	every, ///< Every program that was served in the stretch of time.
	fresh, ///< `new`: the program served last.
	before ///< `old`: the one served before it, while both are.
};

/// What a rule reads of the calls it names.
enum class Statistic : std::uint8_t {
	quantile, ///< `p50`, `p95`, `p99`: milliseconds.
	calls,    ///< `calls`: how many ended.
	done,     ///< `done`: the share that was done.
	refused,  ///< `refused`: the share that was refused.
	failed    ///< `failed`: the share that failed.
};

/// A measurement as a rule names it: `p99.placeOrder`, `new.failed`, `old.p95.watch`, `new.refused.placeOrder`.
struct Measure {
	Side side = Side::every;                ///< Which program.
	Statistic statistic = Statistic::calls; ///< What is read.
	double share = 0;                       ///< A quantile's share: 0.99 for `p99`.
	std::string name; ///< A verb (`watch`), a definition, or empty for every answer given to a caller.
};

/// Reads a measurement's name.
/// @param text For example "new.p95.watch".
/// @return What it names.
/// @throws DocumentError If it isn't one: the message says what may stand there.
[[nodiscard]] Measure parseMeasure(std::string_view text);
/// Checks that a measurement's name is something the program has.
/// @param measure The measurement.
/// @param vocabulary The program's names.
/// @throws DocumentError If nothing called that is measured.
void checkMeasure(const Measure& measure, const Vocabulary& vocabulary);

/// Whether a measurement counts what a span's kind and name are.
/// @param measure The measurement.
/// @param kind The kind.
/// @param name The definition's name, with its owner's.
/// @return true if so.
[[nodiscard]] bool covers(const Measure& measure, Kind kind, std::string_view name) noexcept;

/// How calls ended and how long they took, over a stretch of time.
struct Tally {
	std::uint64_t done = 0;    ///< Those done.
	std::uint64_t refused = 0; ///< Those refused.
	std::uint64_t failed = 0;  ///< Those that failed.
	Histogram durations;       ///< Their durations, in milliseconds.

	/// Adds another tally. @param other The other one.
	void add(const Tally& other) noexcept;
	/// Counts one call. @param outcome How it ended. @param many How many, for ones read back.
	void count(Outcome outcome, std::uint64_t many = 1) noexcept;
};

/// What a measurement is counted in.
enum class Unit : std::uint8_t {
	count,       ///< A number of things.
	share,       ///< From 0 to 1.
	milliseconds ///< A time.
};

/// What a rule reads.
struct Reading {
	double value = 0;          ///< The value.
	Unit unit = Unit::count;   ///< What it is in.
	std::uint64_t samples = 0; ///< How many calls it is read from: a rule may wait for enough of them.
};

/// Reads a measurement from a tally.
/// @param measure The measurement.
/// @param tally What it covers.
/// @return The reading; std::nullopt when there is nothing to read it from (`calls` then reads 0).
[[nodiscard]] std::optional<Reading> readFrom(const Measure& measure, const Tally& tally);

/// The longest stretch of time measurements are kept for in the process, whatever a rule's `:over` says.
inline constexpr std::chrono::hours longestStretch{24 * 31};

} // namespace affresco::telemetry
