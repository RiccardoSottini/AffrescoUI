/// @file
/// Telemetry in a SQLite file (TelemetryFile.hpp).

#include "TelemetryFile.hpp"

#include <affresco/data/Sqlite.hpp>

#include <algorithm>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::serving {

namespace {

using data::sql::Statement;

/// The table: one for the three collections, each read by its time or by its trace.
constexpr const char* table = R"sql(
CREATE TABLE IF NOT EXISTS telemetryRecords (sequence INTEGER PRIMARY KEY, collection TEXT NOT NULL, at INTEGER NOT NULL,
	trace TEXT NOT NULL, record TEXT NOT NULL);
CREATE INDEX IF NOT EXISTS telemetryByTime ON telemetryRecords (collection, at);
CREATE INDEX IF NOT EXISTS telemetryByTrace ON telemetryRecords (trace) WHERE trace <> '';
)sql";

/// See openTelemetry().
class TelemetryFile final : public telemetry::Table {
public:
	/// Opens it. @param file The file.
	explicit TelemetryFile(const std::filesystem::path& file) : database_(file) { database_.run(table); }

	/// Adds records. @param collection Of what. @param records They.
	void append(std::string_view collection, const std::vector<json>& records) override {
		const std::scoped_lock lock(mutex_);
		data::sql::Transaction whole(database_);
		Statement put(database_, "INSERT INTO telemetryRecords (collection, at, trace, record) VALUES (?, ?, ?, ?)");
		for(const json& record : records) {
			put.bind(1, collection).bind(2, record.value("at", std::int64_t{0}));
			put.bind(3, record.value("trace", "")).bind(4, record.dump(-1, ' ', false, json::error_handler_t::replace));
			put.run();
			put.reset();
		}
		whole.commit();
	}
	/// Finds records. @param collection Of what. @param query Which. @return They, the newest first.
	std::vector<json> read(std::string_view collection, const telemetry::TableQuery& query) const override {
		const std::scoped_lock lock(mutex_);
		Statement find(database_, "SELECT record FROM telemetryRecords WHERE collection = ? AND at >= ? AND at <= ? "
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
		Statement gone(database_, "DELETE FROM telemetryRecords WHERE collection = ? AND at < ?");
		gone.bind(1, collection).bind(2, before).run();
	}

private:
	mutable std::mutex mutex_;             ///< One call at a time.
	mutable data::sql::Database database_; ///< A connection of its own.
};

} // namespace

std::shared_ptr<telemetry::Table> openTelemetry(const std::filesystem::path& file) {
	return std::make_shared<TelemetryFile>(file);
}

} // namespace affresco::serving
