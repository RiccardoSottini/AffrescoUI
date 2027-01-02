#pragma once

/// @file
/// Counting what one program's calls did: its fixed series, and the stretches of time that rules read.

#include "affresco/telemetry/Call.hpp"
#include "affresco/telemetry/Measurements.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace affresco::telemetry {

/// The calls of one definition over the last hour, two days and month, in slots of a minute, an hour and a day.
class Stretches {
public:
	/// Nothing counted yet.
	Stretches();
	/// Counts a call. @param unixNanos When it ended. @param outcome How. @param milliseconds How long it took.
	void add(std::int64_t unixNanos, Outcome outcome, double milliseconds);
	/// Adds what another one counted, slot by slot. @param other The other one.
	void add(const Stretches& other);
	/// Adds up the calls since a time, rounded out to a whole slot.
	/// @param unixNanos The time now.
	/// @param over How far back, in nanoseconds.
	/// @param into What they are added to.
	void read(std::int64_t unixNanos, std::int64_t over, Tally& into) const;

private:
	/// The calls of one slot of time.
	struct Slot {
		std::int64_t place = -1;              ///< Which slot since 1970; -1 for one never used.
		std::array<std::uint32_t, 3> ended{}; ///< Those done, refused and failed.
		float sum = 0, least = 0, most = 0;   ///< The extent of their durations, in milliseconds.
		std::vector<std::uint32_t> buckets;   ///< Their durations, as Histogram's buckets; empty until the first.
	};
	/// Slots of one width.
	struct Tier {
		std::int64_t width;      ///< A slot's width, in nanoseconds.
		std::vector<Slot> slots; ///< One for each width in reach, and one more, in a ring.
	};
	/// The slot for a time. @param tier The tier. @param place Which slot since 1970.
	/// @return It, emptied if it was an older one's; nullptr if it holds a later one.
	static Slot* slotAt(Tier& tier, std::int64_t place);

	std::array<Tier, 3> tiers_; ///< Minutes, hours and days.
};

/// Counts for one program. Not safe between threads by itself: its Program locks it.
class Meter {
public:
	/// Makes room for a program's series.
	/// @param vocabulary Its names.
	/// @param startNanos When it began to be served.
	Meter(std::shared_ptr<const Vocabulary> vocabulary, std::int64_t startNanos);

	/// Counts a call that ended. @param record What it recorded. @param unixNanos When it ended.
	void count(const CallRecord& record, std::int64_t unixNanos);
	/// Says how many are watching. @param query The query or the topic. @param watching How many.
	void watching(Definition query, std::uint64_t watching);
	/// Says what waits in a queue. @param queue The queue. @param waiting How many messages.
	/// @param oldestNanos When the oldest was put there. @param unixNanos The time now.
	void queued(Definition queue, std::uint64_t waiting, std::optional<std::int64_t> oldestNanos,
	            std::int64_t unixNanos);

	/// What was last said of a queue.
	struct QueueState {
		Definition queue;                        ///< The queue.
		std::uint64_t waiting = 0;               ///< How many wait.
		std::optional<std::int64_t> oldestNanos; ///< Since when the oldest has.
		std::int64_t saidNanos = 0;              ///< When it was said; 0 for never.
	};
	/// Finds a queue by its name. @param name The name. @return What was last said of it; nullptr if nothing was.
	[[nodiscard]] const QueueState* queue(std::string_view name) const;

	/// Adds up what a measurement covers. @param measure The measurement. @param unixNanos The time now.
	/// @param over How far back, in nanoseconds. @param into What it is added to.
	void read(const Measure& measure, std::int64_t unixNanos, std::int64_t over, Tally& into) const;
	/// Every series that has moved. @param unixNanos The time now. @return Them.
	[[nodiscard]] Snapshot snapshot(std::int64_t unixNanos) const;

	/// Gives each definition's stretches of time to a function, with its kind and its name.
	/// @tparam Take Called with a Kind, a name and a `const Stretches&`.
	/// @param take The function.
	template <typename Take> void eachStretch(const Take& take) const {
		for(const Entry& entry : entries_)
			if(entry.stretches) take(entry.kind, vocabulary_->name(entry.definition), *entry.stretches);
	}

private:
	/// What is counted of one definition, run as one kind.
	struct Entry {
		Kind kind = Kind::run;                         ///< As what.
		Definition definition;                         ///< Which; none for `ask`, `propose` and `decide`.
		std::vector<std::uint64_t> ended;              ///< For a call: by role, binding and ending; else by outcome.
		std::unique_ptr<Histogram> durations;          ///< Their durations; nullptr until one ends.
		std::unique_ptr<Histogram> patches;            ///< For a watch: the sizes of its patches.
		std::unique_ptr<Stretches> stretches;          ///< The last month's; nullptr until one ends.
		std::vector<std::uint64_t> tokens, costMicros; ///< For a model: by role.
		std::uint64_t watching = 0;                    ///< For a watch: how many are.
	};
	/// Finds an entry. @param kind Its kind. @param definition Its definition. @return It, or nullptr.
	Entry* find(Kind kind, Definition definition);
	/// Counts one span. @param record Its call. @param at Its place. @param unixNanos When the call ended.
	void count(const CallRecord& record, std::size_t at, std::int64_t unixNanos);
	/// Where a call's ending is counted. @param entry Its entry. @param record The call. @param outcome Its outcome.
	/// @return The place in Entry::ended.
	[[nodiscard]] std::size_t endingOf(const Entry& entry, const CallRecord& record, Outcome outcome) const;
	/// Adds an entry's series to a snapshot. @param entry The entry. @param snapshot The snapshot.
	void addPoints(const Entry& entry, Snapshot& snapshot) const;
	/// Adds a call's endings to a snapshot. @param entry Its entry. @param snapshot The snapshot.
	void addCalls(const Entry& entry, Snapshot& snapshot) const;
	/// Adds a worker's, a step's or a connection's endings to a snapshot. @param entry Its entry.
	/// @param snapshot The snapshot.
	void addWork(const Entry& entry, Snapshot& snapshot) const;

	std::shared_ptr<const Vocabulary> vocabulary_; ///< The program's names.
	std::int64_t startNanos_;                      ///< When it began to be served.
	std::vector<Entry> entries_;                   ///< In the program's order.
	std::vector<QueueState> queues_;               ///< In the program's order.
};

/// The kinds a definition's own series are counted under. @param sort What it is.
/// @return At most two: a query is read and watched; none for what has no series of its own.
[[nodiscard]] std::vector<Kind> measuredAs(Sort sort);

} // namespace affresco::telemetry
