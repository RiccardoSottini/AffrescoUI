#pragma once

/// @file
/// telemetry::Telemetry: where calls are watched from, measurements are read, and everything leaves through sinks.

#include "affresco/telemetry/Call.hpp"
#include "affresco/telemetry/Measurements.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::telemetry {

class Meter;
class Stretches;

/// Where traces, measurements and log lines go.
///
/// record() and line() are called on the thread a call ended on, from several at once, and return at once: what takes
/// time (a disk, a network) waits for flush(). A sink that throws loses what it was given, and the call goes on.
class Sink {
public:
	Sink() = default;
	Sink(const Sink&) = delete;            ///< Not copied: it may own a file or a queue.
	Sink& operator=(const Sink&) = delete; ///< Not copied: it may own a file or a queue.
	virtual ~Sink() = default;

	/// A call ended, and its trace is kept. @param call What it recorded; its memory is used again afterwards.
	virtual void record(const CallRecord& call) = 0;
	/// A line leaves. @param line The line.
	virtual void line(const LogLine& line) = 0;
	/// A program's measurements, at each Telemetry::flush(). @param snapshot The series that have moved.
	virtual void measured(const Snapshot& snapshot) = 0;
	/// Writes or sends what waits. @param unixNanos The time now.
	virtual void flush(std::int64_t unixNanos) = 0;
};

/// What bounds telemetry, and how much of it is kept.
struct Options {
	double sample = 1;            ///< The share of traces kept, from 0 to 1. One that failed is always kept.
	std::size_t spans = 256;      ///< The most spans one call records, at least 1; the rest are counted.
	std::size_t lines = 64;       ///< The most log lines one call holds; the rest are counted.
	std::size_t lineBytes = 4096; ///< The most bytes of one line's fields, as JSON.
	Level least = Level::info;    ///< Lines below this level are left out.
};

/// What was lost, for the owner to be told.
struct Losses {
	std::uint64_t spans = 0; ///< Spans past the limit of their call.
	std::uint64_t lines = 0; ///< Log lines past the limit of their call.
	std::uint64_t sinks = 0; ///< Times a sink threw.
};

/// A program being served: its names, and its counts. Two are served at once during a rollout.
class Program {
public:
	/// Begins to count: Telemetry::serve() makes one. @param vocabulary The program's names. @param clock The time.
	Program(std::shared_ptr<const Vocabulary> vocabulary, const Clock& clock);
	Program(const Program&) = delete;            ///< Not copied: calls point at it.
	Program& operator=(const Program&) = delete; ///< Not copied: calls point at it.
	~Program();

	/// Its names. @return Them.
	[[nodiscard]] const Vocabulary& vocabulary() const noexcept { return *vocabulary_; }

	/// Says how many are watching. @param query The query or the topic. @param watching How many.
	void watching(Definition query, std::uint64_t watching);
	/// Says what waits in a queue, each time it changes. @param queue The queue. @param waiting How many messages.
	/// @param oldestNanos When the oldest was put there, in nanoseconds since 1970; std::nullopt for an empty queue.
	void queued(Definition queue, std::uint64_t waiting, std::optional<std::int64_t> oldestNanos);
	/// Serves it no more. Its calls still running end as they would; what it counted stays in every stretch of time
	/// that rules read, and its last measurements leave with the next Telemetry::flush().
	void retire();

private:
	friend class Telemetry;
	std::shared_ptr<const Vocabulary> vocabulary_; ///< See vocabulary().
	Clock clock_;                                  ///< The time.
	mutable std::mutex mutex_;                     ///< Guards the members below.
	std::unique_ptr<Meter> meter_;                 ///< Its counts.
	std::size_t running_ = 0;                      ///< Its calls that haven't ended.
	bool retired_ = false;                         ///< Whether it is served no more.
};

/// A change of what is served: a mark on every chart, beside the line it bent.
enum class Change : std::uint8_t {
	revision,      ///< A revision landed.
	rolloutStep,   ///< A rollout went a step on.
	revert,        ///< A change was taken back.
	infrastructure ///< The infrastructure changed.
};

/// Watches the calls of the programs a server runs.
///
/// Safe to use from any thread. It has no thread or timer of its own: whoever owns it calls flush() every few seconds.
/// It outlives the calls it began.
class Telemetry {
public:
	/// Watches nothing yet.
	/// @param options The bounds.
	/// @param clock The time.
	/// @param ids New ids.
	explicit Telemetry(Options options = {}, Clock clock = systemClock(), Ids ids = systemIds());
	Telemetry(const Telemetry&) = delete;            ///< Not copied: calls point at it.
	Telemetry& operator=(const Telemetry&) = delete; ///< Not copied: calls point at it.
	~Telemetry();

	/// Adds a sink. Every sink is added before the first call. @param sink The sink.
	void add(std::shared_ptr<Sink> sink);

	/// Begins to serve a program: it is `new` in a rollout's rules, and the one served before it, `old`.
	/// @param vocabulary The program's names.
	/// @return The program, for begin().
	/// @throws DocumentError If its measurements would make more than maxSeries series.
	std::shared_ptr<Program> serve(std::shared_ptr<const Vocabulary> vocabulary);

	/// Begins to watch a call.
	/// @param program The program that serves it.
	/// @param start What it is, and where it came from.
	/// @return The call.
	[[nodiscard]] Call begin(const std::shared_ptr<Program>& program, const CallStart& start);

	/// Says something about the server itself, outside any call: a start, a resource that stopped answering.
	/// @param level How much it matters.
	/// @param message Its sentence, never built from values.
	/// @param fields Its fields.
	/// @param commit The commit it is about; empty for none.
	void say(Level level, std::string_view message, json fields = json::object(), std::string commit = {});
	/// Marks a change of what is served. @param change What changed. @param commit The commit it brought.
	void mark(Change change, std::string commit);

	/// Reads a measurement, for a rule of an objective or a rollout.
	/// @param measure Which.
	/// @param over How far back, at most longestStretch; rounded out to a minute, an hour or a day.
	/// @return It; std::nullopt when there is nothing to read it from.
	[[nodiscard]] std::optional<Reading> read(const Measure& measure, std::chrono::seconds over) const;
	/// How many messages wait: a rule's `(waiting tickets)`. @param queue The queue's name.
	/// @return The number; std::nullopt when nobody said.
	[[nodiscard]] std::optional<Reading> waiting(std::string_view queue) const;
	/// How long the oldest message has waited: a rule's `(oldest tickets)`. @param queue The queue's name.
	/// @return Milliseconds, 0 for an empty queue; std::nullopt when nobody said.
	[[nodiscard]] std::optional<Reading> oldest(std::string_view queue) const;
	/// Every program's measurements now. @return Them, oldest program first.
	[[nodiscard]] std::vector<Snapshot> snapshots() const;

	/// Gives the measurements to the sinks and has them write what waits. Sinks may take their time here.
	void flush();

	/// What bounds it. @return The options.
	[[nodiscard]] const Options& options() const noexcept { return options_; }
	/// The time it is handed. @return The clock.
	[[nodiscard]] const Clock& clock() const noexcept { return clock_; }
	/// What was lost so far. @return The counts.
	[[nodiscard]] Losses losses() const;
	/// How many calls' worth of memory was made: it stops growing once as many as run at once were. @return The number.
	[[nodiscard]] std::size_t recordingsMade() const;

private:
	friend class Call;
	/// Counts an ended call and gives it to the sinks. @param recording The call.
	void end(Recording& recording) noexcept;
	/// Keeps a call's memory for the next one. @param recording Its memory.
	void recycle(Recording* recording) noexcept;
	/// Memory for a call. @return Used memory if there is any, else new.
	std::unique_ptr<Recording> memory();
	/// Has every sink do something, and counts those that throw. @tparam Do Called with each. @param act What.
	template <typename Do> void eachSink(const Do& act) noexcept;
	/// Takes every program's measurements, then adds what the ones served no more counted to the past, once their calls
	/// have ended.
	/// @param unixNanos The time now.
	/// @return The measurements, the last ones of those programs among them.
	std::vector<Snapshot> settle(std::int64_t unixNanos);
	/// What was last said of a queue, by whichever program said it last. @param name Its name.
	/// @return How many wait and since when the oldest has; std::nullopt when nobody said.
	[[nodiscard]] std::optional<std::pair<std::uint64_t, std::optional<std::int64_t>>>
	queue(std::string_view name) const;

	static constexpr std::size_t maxSpare = 64;  ///< The most calls' memory kept for later.
	static constexpr std::size_t maxPast = 4096; ///< The most definitions the past keeps.

	Options options_;                                ///< See options().
	Clock clock_;                                    ///< See clock().
	Ids ids_;                                        ///< New ids.
	std::vector<std::shared_ptr<Sink>> sinks_;       ///< Where things go.
	mutable std::mutex mutex_;                       ///< Guards the members below.
	std::vector<std::shared_ptr<Program>> programs_; ///< Those served, and those retired and not settled.
	std::map<std::pair<Kind, std::string>, std::unique_ptr<Stretches>> past_; ///< What retired programs counted.
	std::vector<std::unique_ptr<Recording>> spare_;                           ///< Calls' memory, for later ones.
	std::size_t made_ = 0;                                                    ///< See recordingsMade().
	Losses losses_;                                                           ///< See losses().
};

} // namespace affresco::telemetry
