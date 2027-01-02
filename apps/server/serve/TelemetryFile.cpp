/// @file
/// Telemetry in a SQLite file (TelemetryFile.hpp).

#include "TelemetryFile.hpp"

#include <affresco/data/Sqlite.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::serving {

namespace {

using data::sql::Statement;

/// The table: one for the three collections, each read by its time or by its trace, and made smaller by its age among
/// those that matter as much. The one before it said no sizes; what it held is a day old at most.
constexpr const char* table = R"sql(
DROP TABLE IF EXISTS telemetryRecords;
CREATE TABLE IF NOT EXISTS telemetryKept (sequence INTEGER PRIMARY KEY, collection TEXT NOT NULL, at INTEGER NOT NULL,
	trace TEXT NOT NULL, importance INTEGER NOT NULL, size INTEGER NOT NULL, record TEXT NOT NULL);
CREATE INDEX IF NOT EXISTS telemetryKeptByTime ON telemetryKept (collection, at);
CREATE INDEX IF NOT EXISTS telemetryKeptByTrace ON telemetryKept (trace) WHERE trace <> '';
CREATE INDEX IF NOT EXISTS telemetryKeptByAge ON telemetryKept (collection, importance, sequence, size);
)sql";

constexpr std::int64_t besides = 200; ///< What a record takes beside its text, about: its columns, and the indexes.

/// See openTelemetry().
class TelemetryFile final : public telemetry::Table {
public:
	/// Opens it. @param file The file.
	explicit TelemetryFile(const std::filesystem::path& file) : database_(file) { database_.run(table); }

	/// Adds records. @param collection Of what. @param records They.
	void append(std::string_view collection, const std::vector<json>& records) override {
		const std::scoped_lock lock(mutex_);
		data::sql::Transaction whole(database_);
		Statement put(database_, "INSERT INTO telemetryKept (collection, at, trace, importance, size, record) "
		                         "VALUES (?, ?, ?, ?, ?, ?)");
		for(const json& record : records) {
			const std::string text = record.dump(-1, ' ', false, json::error_handler_t::replace);
			put.bind(1, collection).bind(2, record.value("at", std::int64_t{0})).bind(3, record.value("trace", ""));
			put.bind(4, static_cast<std::int64_t>(telemetry::importanceOf(record)));
			put.bind(5, static_cast<std::int64_t>(text.size()) + besides).bind(6, text);
			put.run();
			put.reset();
		}
		whole.commit();
	}
	/// Finds records. @param collection Of what. @param query Which. @return They, the newest first.
	std::vector<json> read(std::string_view collection, const telemetry::TableQuery& query) const override {
		const std::scoped_lock lock(mutex_);
		Statement find(database_, "SELECT record FROM telemetryKept WHERE collection = ? AND at >= ? AND at <= ? "
		                          "AND (?4 = '' OR trace = ?4) ORDER BY at DESC, sequence DESC LIMIT ?5");
		find.bind(1, collection).bind(2, query.from).bind(3, query.to).bind(4, query.trace);
		find.bind(5, static_cast<std::int64_t>(std::min<std::size_t>(query.limit, 100'000)));
		std::vector<json> records;
		while(find.step()) records.push_back(json::parse(find.textView(0)));
		return records;
	}
	/// Forgets the oldest. @param collection Of what. @param before The time of the first that stays.
	void forget(std::string_view collection, std::int64_t before) override {
		const std::scoped_lock lock(mutex_);
		Statement gone(database_, "DELETE FROM telemetryKept WHERE collection = ? AND at < ?");
		gone.bind(1, collection).bind(2, before).run();
	}
	/// Forgets the oldest beyond what there is room for. @param collection Of what. @param records The most of each
	/// importance. @param bytes The most bytes of each.
	void keepWithin(std::string_view collection, std::size_t records, std::size_t bytes) override {
		const std::scoped_lock lock(mutex_);
		data::sql::Transaction whole(database_);
		Statement kept(database_, "SELECT importance, COUNT(*), SUM(size) FROM telemetryKept WHERE collection = ? "
		                          "GROUP BY importance");
		kept.bind(1, collection);
		std::vector<std::array<std::int64_t, 3>> each;
		while(kept.step()) each.push_back({kept.integer(0), kept.integer(1), kept.integer(2)});
		kept.reset();
		for(const auto& [importance, count, size] : each)
			shrink(collection, importance, count - static_cast<std::int64_t>(records),
			       size - static_cast<std::int64_t>(bytes));
		whole.commit();
	}

private:
	/// Forgets the oldest of an importance. @param collection Of what. @param importance Which. @param records How many
	/// at least. @param bytes How many bytes at least.
	void shrink(std::string_view collection, std::int64_t importance, std::int64_t records, std::int64_t bytes) {
		if(records <= 0 && bytes <= 0) return;
		Statement oldest(database_, "SELECT sequence, size FROM telemetryKept WHERE collection = ? AND importance = ? "
		                            "ORDER BY sequence");
		oldest.bind(1, collection).bind(2, importance);
		std::int64_t last = 0;
		while((records > 0 || bytes > 0) && oldest.step()) {
			last = oldest.integer(0);
			--records;
			bytes -= oldest.integer(1);
		}
		oldest.reset();
		Statement gone(database_,
		               "DELETE FROM telemetryKept WHERE collection = ? AND importance = ? AND sequence <= ?");
		gone.bind(1, collection).bind(2, importance).bind(3, last).run();
	}

	mutable std::mutex mutex_;             ///< One call at a time.
	mutable data::sql::Database database_; ///< A connection of its own.
};

} // namespace

std::shared_ptr<telemetry::Table> openTelemetry(const std::filesystem::path& file) {
	return std::make_shared<TelemetryFile>(file);
}

} // namespace affresco::serving
