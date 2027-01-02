/// @file
/// Registered operations and uses in a store's database (Operations.hpp).

#include "affresco/graphql/Operations.hpp"

#include <affresco/data/Sqlite.hpp>

#include <algorithm>
#include <mutex>

namespace affresco::graphql {

namespace {

using data::sql::Statement;

/// The tables.
constexpr const char* tables = R"sql(
CREATE TABLE IF NOT EXISTS graphqlOperations (role TEXT NOT NULL, hash TEXT NOT NULL, text TEXT NOT NULL,
	author TEXT NOT NULL, time INTEGER NOT NULL, PRIMARY KEY (role, hash)) WITHOUT ROWID;
CREATE TABLE IF NOT EXISTS graphqlUses (part TEXT NOT NULL, day INTEGER NOT NULL, role TEXT NOT NULL,
	caller TEXT NOT NULL, count INTEGER NOT NULL, PRIMARY KEY (part, day, role, caller)) WITHOUT ROWID;
)sql";

/// See openLedger().
class StoredLedger final : public Ledger {
public:
	/// Opens it. @param where Where.
	explicit StoredLedger(const data::Where& where) : database_(where.connect()) { database_.run(tables); }

	bool keep(const Registered& operation) override {
		const std::scoped_lock lock(mutex_);
		if(stored(operation.role, operation.hash)) return true;
		Statement count(database_, "SELECT COUNT(*) FROM graphqlOperations");
		if(count.step() && count.integer(0) >= static_cast<std::int64_t>(maxRegistered)) return false;
		Statement put(database_, "INSERT INTO graphqlOperations VALUES (?, ?, ?, ?, ?) ON CONFLICT (role, hash) DO "
		                         "NOTHING");
		put.bind(1, operation.role).bind(2, operation.hash).bind(3, operation.text).bind(4, operation.by);
		put.bind(5, operation.at).run();
		return true;
	}
	std::optional<Registered> find(const std::string& role, const std::string& hash) override {
		const std::scoped_lock lock(mutex_);
		return stored(role, hash);
	}
	std::vector<Registered> registered() override {
		const std::scoped_lock lock(mutex_);
		Statement find(database_,
		               "SELECT role, hash, text, author, time FROM graphqlOperations ORDER BY role, time, hash");
		std::vector<Registered> all;
		while(find.step()) all.push_back(read(find));
		return all;
	}
	bool remove(const std::string& role, const std::string& hash) override {
		const std::scoped_lock lock(mutex_);
		Statement gone(database_, "DELETE FROM graphqlOperations WHERE role = ? AND hash = ?");
		gone.bind(1, role).bind(2, hash).run();
		return database_.changes() > 0;
	}

	void add(const std::vector<Use>& uses) override {
		const std::scoped_lock lock(mutex_);
		data::sql::Transaction whole(database_);
		for(const Use& use : uses) {
			Statement more(database_,
			               "UPDATE graphqlUses SET count = count + ? WHERE part = ? AND day = ? AND role = ? "
			               "AND caller = ?");
			const auto count = static_cast<std::int64_t>(use.count);
			more.bind(1, count).bind(2, use.part).bind(3, use.day).bind(4, use.role).bind(5, use.caller).run();
			if(database_.changes() > 0) continue;
			Statement put(database_, "INSERT INTO graphqlUses VALUES (?, ?, ?, ?, ?) ON CONFLICT (part, day, role, "
			                         "caller) DO UPDATE SET count = graphqlUses.count + excluded.count");
			put.bind(1, use.part).bind(2, use.day).bind(3, use.role);
			put.bind(4, isFull(use) ? std::string_view("") : std::string_view(use.caller)).bind(5, count).run();
		}
		whole.commit();
	}
	std::vector<Use> usesOf(const std::string& part, std::int64_t since) override {
		const std::scoped_lock lock(mutex_);
		Statement find(database_, "SELECT role, caller, MAX(day), SUM(count) AS total FROM graphqlUses "
		                          "WHERE (part = ? OR (part > ? AND part < ?)) AND day >= ? "
		                          "GROUP BY role, caller ORDER BY total DESC, role, caller LIMIT 1000");
		find.bind(1, part).bind(2, part + "/").bind(3, part + "0").bind(4, since); // "0" comes right after "/"
		std::vector<Use> all;
		while(find.step())
			all.push_back({.part = part,
			               .role = find.text(0),
			               .caller = find.text(1),
			               .day = find.integer(2),
			               .count = static_cast<std::uint64_t>(std::max<std::int64_t>(find.integer(3), 0))});
		return all;
	}
	void forget(std::int64_t before) override {
		const std::scoped_lock lock(mutex_);
		Statement gone(database_, "DELETE FROM graphqlUses WHERE day < ?");
		gone.bind(1, before).run();
	}

private:
	/// The operation of a row. @param row It. @return The operation.
	static Registered read(const Statement& row) {
		return {.hash = row.text(1), .role = row.text(0), .text = row.text(2), .by = row.text(3), .at = row.integer(4)};
	}
	/// An operation, the lock held. @param role The role. @param hash Its hash. @return It, or std::nullopt.
	std::optional<Registered> stored(const std::string& role, const std::string& hash) {
		Statement find(database_,
		               "SELECT role, hash, text, author, time FROM graphqlOperations WHERE role = ? AND hash = ?");
		find.bind(1, role).bind(2, hash);
		return find.step() ? std::optional(read(find)) : std::nullopt;
	}
	/// Whether a part has as many callers in a day as are told apart. @param use Whose. @return true if so.
	bool isFull(const Use& use) {
		Statement count(database_, "SELECT COUNT(*) FROM graphqlUses WHERE part = ? AND day = ? AND role = ?");
		count.bind(1, use.part).bind(2, use.day).bind(3, use.role);
		return count.step() && count.integer(0) >= static_cast<std::int64_t>(maxCallersOfAPart);
	}

	std::mutex mutex_;             ///< One call at a time.
	data::sql::Database database_; ///< A connection of its own.
};

} // namespace

std::unique_ptr<Ledger> openLedger(const data::Where& where) { return std::make_unique<StoredLedger>(where); }

std::optional<std::string> hashOf(std::string_view id) {
	constexpr std::string_view way = "sha256:";
	if(!id.starts_with(way) || id.size() != way.size() + 64) return std::nullopt;
	const std::string_view digits = id.substr(way.size());
	if(digits.find_first_not_of("0123456789abcdef") != std::string_view::npos) return std::nullopt;
	return std::string(digits);
}

} // namespace affresco::graphql
