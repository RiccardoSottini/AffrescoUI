/// @file
/// Askings in a store's database (Ledger.hpp).

#include "affresco/ask/Ledger.hpp"

#include <affresco/data/Sqlite.hpp>

#include <algorithm>
#include <mutex>
#include <utility>

namespace affresco::ask {

namespace {

using data::sql::Statement;

constexpr std::int64_t minute = 60'000;  ///< In ms.
constexpr std::int64_t day = 86'400'000; ///< In ms.
constexpr std::size_t mostGiven = 1000;  ///< The most askings given at once.

/// The tables. `body` holds everything that is somebody's words, so that forgetting them is one column. `askingTurn` is
/// one row that whoever begins an asking writes first, in any process, so that they are counted one after another.
constexpr const char* tables = R"sql(
CREATE TABLE IF NOT EXISTS askings (number INTEGER PRIMARY KEY AUTOINCREMENT, at INTEGER NOT NULL, viewer TEXT NOT NULL,
	kind TEXT NOT NULL, wanted INTEGER NOT NULL, tokens INTEGER NOT NULL, cost INTEGER NOT NULL, body TEXT);
CREATE INDEX IF NOT EXISTS askingsOf ON askings (viewer, at);
CREATE INDEX IF NOT EXISTS askingsAt ON askings (at);
CREATE TABLE IF NOT EXISTS askingTurn (one INTEGER PRIMARY KEY, last INTEGER NOT NULL);
INSERT INTO askingTurn VALUES (1, 0) ON CONFLICT DO NOTHING;
)sql";
/// The columns, as read() takes them.
constexpr const char* columns = "SELECT number, at, viewer, kind, wanted, tokens, cost, body FROM askings ";

/// The words of an asking. @param asked It. @return Its `body`.
std::string bodyOf(const Asked& asked) {
	return json{{"agent", asked.agent},     {"role", asked.role},         {"words", asked.words},
	            {"picks", asked.picks},     {"commit", asked.commit},     {"version", asked.version},
	            {"message", asked.message}, {"proposal", asked.proposal}, {"said", asked.said}}
	    .dump(-1, ' ', false, json::error_handler_t::replace);
}

/// See openLedger().
class StoredLedger final : public Ledger {
public:
	/// Opens it. @param where Where.
	explicit StoredLedger(const data::Where& where) : database_(where.connect()) { database_.run(tables); }

	bool begin(Asked& asked, std::size_t perMinute) override {
		const std::scoped_lock lock(mutex_);
		// Two that count at once would each let the last one in: the second waits here for the first
		data::sql::Transaction whole(database_);
		Statement turn(database_, "UPDATE askingTurn SET last = ? WHERE one = 1");
		turn.bind(1, asked.at).run();
		Statement put(database_, "INSERT INTO askings (at, viewer, kind, wanted, tokens, cost, body) "
		                         "VALUES (?, ?, '', 0, 0, 0, ?)" +
		                             database_.dialect().givingBack("number"));
		put.bind(1, asked.at).bind(2, asked.viewer).bind(3, bodyOf(asked));
		const std::int64_t given = put.step() ? put.integer(0) : 0;
		put.reset();
		const std::int64_t number = given > 0 ? given : database_.lastRow();
		Statement count(database_, "SELECT COUNT(*) FROM askings WHERE viewer = ? AND at > ?");
		count.bind(1, asked.viewer).bind(2, asked.at - minute);
		if(count.step() && std::cmp_greater(count.integer(0), perMinute)) return false; // taken back
		count.reset();
		whole.commit();
		asked.number = number;
		return true;
	}
	void write(const Asked& asked) override {
		const std::scoped_lock lock(mutex_);
		Statement put(database_,
		              "UPDATE askings SET kind = ?, wanted = ?, tokens = ?, cost = ?, body = ? WHERE number = ?");
		put.bind(1, asked.kind).bind(2, std::int64_t{asked.wanted}).bind(3, static_cast<std::int64_t>(asked.tokens));
		put.bind(4, static_cast<std::int64_t>(asked.cost)).bind(5, bodyOf(asked)).bind(6, asked.number);
		put.run();
	}
	Used used(const std::string& viewer, std::int64_t now) override {
		const std::scoped_lock lock(mutex_);
		Statement mine(database_, "SELECT COALESCE(SUM(tokens), 0) FROM askings WHERE viewer = ? AND at > ?");
		mine.bind(1, viewer).bind(2, now - day);
		Statement every(database_, "SELECT COALESCE(SUM(cost), 0) FROM askings WHERE at > ?");
		every.bind(1, now - day);
		Used used;
		if(mine.step()) used.tokens = static_cast<std::uint64_t>(mine.integer(0));
		if(every.step()) used.cost = static_cast<std::uint64_t>(every.integer(0));
		return used;
	}
	std::vector<Asked> all(const std::string& viewer, bool onlyWanted, std::size_t most) override {
		const std::scoped_lock lock(mutex_);
		Statement find(database_, std::string(columns) +
		                              "WHERE body IS NOT NULL AND (? = '' OR viewer = ?) AND wanted >= ? "
		                              "ORDER BY number DESC LIMIT ?");
		find.bind(1, viewer).bind(2, viewer).bind(3, std::int64_t{onlyWanted});
		find.bind(4, static_cast<std::int64_t>(std::min(most, mostGiven)));
		std::vector<Asked> found;
		while(find.step()) found.push_back(read(find));
		return found;
	}
	std::optional<Asked> one(std::int64_t number) override {
		const std::scoped_lock lock(mutex_);
		Statement find(database_, std::string(columns) + "WHERE body IS NOT NULL AND number = ?");
		find.bind(1, number);
		return find.step() ? std::optional(read(find)) : std::nullopt;
	}
	void forget(std::int64_t before, std::int64_t now) override {
		const std::scoped_lock lock(mutex_);
		data::sql::Transaction whole(database_);
		Statement blank(database_, "UPDATE askings SET body = NULL WHERE at < ? AND body IS NOT NULL");
		blank.bind(1, before).run();
		Statement gone(database_, "DELETE FROM askings WHERE body IS NULL AND at < ?");
		gone.bind(1, now - day).run();
		whole.commit();
	}

private:
	/// The asking of a row. @param row It. @return It.
	static Asked read(const Statement& row) {
		const json body = json::parse(row.text(7)); // what bodyOf() wrote
		Asked asked;
		asked.number = row.integer(0);
		asked.at = row.integer(1);
		asked.viewer = row.text(2);
		asked.kind = row.text(3);
		asked.wanted = row.integer(4) != 0;
		asked.tokens = static_cast<std::uint64_t>(row.integer(5));
		asked.cost = static_cast<std::uint64_t>(row.integer(6));
		asked.agent = body["agent"];
		asked.role = body["role"];
		asked.words = body["words"];
		asked.picks = body["picks"];
		asked.commit = body["commit"];
		asked.version = body["version"];
		asked.message = body["message"];
		asked.proposal = body["proposal"];
		asked.said = body["said"].get<std::vector<std::string>>();
		return asked;
	}

	std::mutex mutex_;             ///< Guards the connection.
	data::sql::Database database_; ///< A connection of its own.
};

} // namespace

json Asked::toJson() const {
	json made = {{"number", number}, {"at", at},           {"viewer", viewer}, {"role", role},    {"words", words},
	             {"kind", kind},     {"message", message}, {"wanted", wanted}, {"tokens", tokens}};
	if(!agent.empty()) made["agent"] = agent;
	if(!picks.empty()) made["picks"] = picks;
	if(!proposal.empty()) made["proposal"] = proposal;
	return made;
}

std::shared_ptr<Ledger> openLedger(const data::Where& where) { return std::make_shared<StoredLedger>(where); }

} // namespace affresco::ask
