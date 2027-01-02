#pragma once

/// @file
/// telemetry::TableSink: traces, measurements and log lines as records of a store, and reading them back.

#include "affresco/telemetry/Telemetry.hpp"
#include "affresco/telemetry/Trace.hpp"

#include <affresco/core/Json.hpp>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::telemetry {

inline constexpr std::string_view tracesTable = "telemetryTraces";             ///< The calls, one record each.
inline constexpr std::string_view measurementsTable = "telemetryMeasurements"; ///< What each series moved by.
inline constexpr std::string_view logsTable = "telemetryLogs";                 ///< The log lines.

/// Which records to read.
struct TableQuery {
	std::int64_t from = 0;                                      ///< At this time or later, in milliseconds since 1970.
	std::int64_t to = std::numeric_limits<std::int64_t>::max(); ///< At this time or earlier.
	std::string trace;                                          ///< Of this trace only; empty for every one.
	std::size_t limit = 1000;                                   ///< The most records, the latest first.
};

/// Where records are kept: a server's store implements it. Every record has an `at`, in milliseconds since 1970.
class Table {
public:
	Table() = default;
	Table(const Table&) = delete;            ///< Not copied: it owns records.
	Table& operator=(const Table&) = delete; ///< Not copied: it owns records.
	virtual ~Table() = default;

	/// Adds records, all of them or none. @param collection One of the three tables. @param records The records.
	virtual void append(std::string_view collection, const std::vector<json>& records) = 0;
	/// Reads records. @param collection One of the three tables. @param query Which. @return Them, the latest first.
	[[nodiscard]] virtual std::vector<json> read(std::string_view collection, const TableQuery& query) const = 0;
	/// Forgets old records. @param collection One of the three tables. @param before Those before this time, in
	/// milliseconds since 1970.
	virtual void forget(std::string_view collection, std::int64_t before) = 0;
};

/// The three tables as a "models" section (the data module's), for a store to follow. @return The section.
[[nodiscard]] json tableModels();

/// Writes telemetry into a table, at each flush.
class TableSink final : public Sink {
public:
	/// Bounds of what it keeps.
	struct Bounds {
		std::int64_t keepNanos = 86'400'000'000'000; ///< How long records are kept: `:keep`, a day.
		std::size_t waiting = 10000; ///< The most calls, lines and measurements waiting for a flush, each.
	};

	/// Writes into a table. @param table The table. @param bounds How long, and how much may wait.
	explicit TableSink(std::shared_ptr<Table> table, Bounds bounds);
	/// Writes into a table, kept for a day. @param table The table.
	explicit TableSink(std::shared_ptr<Table> table) : TableSink(std::move(table), Bounds()) {}

	void record(const CallRecord& call) override;
	void line(const LogLine& line) override;
	void measured(const Snapshot& snapshot) override;
	/// Writes what waits, and forgets what is too old. What the table refuses waits for the next flush.
	/// @param unixNanos The time now.
	void flush(std::int64_t unixNanos) override;
	/// How many calls, lines and measurements were lost because too many waited. @return The number.
	[[nodiscard]] std::uint64_t lost() const;

private:
	/// Writes what waits for one table. @param collection The table. @param waiting The records; emptied once written.
	void write(std::string_view collection, std::vector<json>& waiting);
	/// Has a record wait for the next flush. @param waiting Where. @param record The record.
	void wait(std::vector<json>& waiting, json record);

	std::shared_ptr<Table> table_;      ///< Where records go.
	Bounds bounds_;                     ///< See the constructor.
	std::mutex flushing_;               ///< One flush at a time.
	mutable std::mutex mutex_;          ///< Guards the members below but the records.
	std::deque<CallRecord> calls_;      ///< Calls waiting: written out at the flush, not while they end.
	std::deque<LogLine> lines_;         ///< Lines waiting.
	std::map<std::string, Point> last_; ///< Each series as it was last written, by commit, metric and labels.
	std::vector<json> measurements_;    ///< What series moved by, waiting.
	std::uint64_t lost_ = 0;            ///< See lost().
	std::vector<json> callRecords_;     ///< Calls written out, until the table takes them; the flush's own.
	std::vector<json> lineRecords_;     ///< Lines written out, until the table takes them; the flush's own.
	std::vector<json> measuredRecords_; ///< Measurements, until the table takes them; the flush's own.
	std::int64_t forgotNanos_ = 0;      ///< When it last forgot; the flush's own.
};

/// The calls among records of the traces' table. @param table The table. @param query Which.
/// @return Them, the latest first; a record that isn't a call is left out.
[[nodiscard]] std::vector<CallText> readCalls(const Table& table, const TableQuery& query);
/// The log lines among records, as they were written. @param table The table. @param query Which.
/// @return Them, the latest first, each as toJson(const LogLine&) gives it.
[[nodiscard]] std::vector<json> readLines(const Table& table, const TableQuery& query);
/// Reads a measurement from a table: for a stretch longer than the process has run, or by another program.
/// @param table The table.
/// @param measure Which; its side is left out, since a commit says it.
/// @param query The stretch of time; the limit is of records, one for each series that moved in each flush.
/// @param commit The commit it is about; empty for every one.
/// @return It; std::nullopt when there is nothing to read it from.
[[nodiscard]] std::optional<Reading> readMeasure(const Table& table, const Measure& measure, const TableQuery& query,
                                                 std::string_view commit = {});

} // namespace affresco::telemetry
