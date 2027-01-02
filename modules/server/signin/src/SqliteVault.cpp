/// @file
/// Grants and sessions in a SQLite file (Vault.hpp).

#include <affresco/data/Sqlite.hpp>

#include "affresco/signin/Vault.hpp"

#include <affresco/core/Sha256.hpp>

#include <cstddef>
#include <mutex>

namespace affresco::signin {

Kept kept(const std::string& secret) {
	const std::string hash = sha256::hex(secret);
	return {.place = hash.substr(0, 16), .hash = hash};
}

bool sameText(const std::string& one, const std::string& other) noexcept {
	if(one.size() != other.size()) return false;
	unsigned differs = 0;
	for(std::size_t i = 0; i < one.size(); ++i)
		differs |= static_cast<unsigned>(static_cast<unsigned char>(one[i]) ^ static_cast<unsigned char>(other[i]));
	return differs == 0;
}

namespace {

using data::sql::Statement;

/// The tables. `signinEndings` holds one row: how many times something was ended.
constexpr const char* tables = R"sql(
CREATE TABLE IF NOT EXISTS signinGrants (place TEXT PRIMARY KEY, hash TEXT NOT NULL, way TEXT NOT NULL, id TEXT NOT NULL,
	roles TEXT NOT NULL, names TEXT NOT NULL, until INTEGER NOT NULL, note TEXT NOT NULL) WITHOUT ROWID;
CREATE TABLE IF NOT EXISTS signinSessions (place TEXT PRIMARY KEY, hash TEXT NOT NULL, granted TEXT NOT NULL,
	until INTEGER NOT NULL, latest INTEGER NOT NULL) WITHOUT ROWID;
CREATE INDEX IF NOT EXISTS signinSessionsOf ON signinSessions (granted);
CREATE TABLE IF NOT EXISTS signinEndings (one INTEGER PRIMARY KEY, count INTEGER NOT NULL);
INSERT OR IGNORE INTO signinEndings VALUES (1, 0);
)sql";

/// See openVault().
class SqliteVault final : public Vault {
public:
	/// Opens it. @param file The file.
	explicit SqliteVault(const std::filesystem::path& file) : database_(file) { database_.run(tables); }

	void keep(const Grant& grant) override {
		const std::scoped_lock lock(mutex_);
		Statement put(database_, "INSERT OR REPLACE INTO signinGrants VALUES (?, ?, ?, ?, ?, ?, ?, ?)");
		put.bind(1, grant.secret.place).bind(2, grant.secret.hash).bind(3, grant.way).bind(4, grant.id);
		put.bind(5, json(grant.roles).dump()).bind(6, grant.names.dump()).bind(7, grant.until).bind(8, grant.note);
		put.run();
	}
	std::optional<Grant> grant(const std::string& place) override {
		const std::scoped_lock lock(mutex_);
		Statement find(database_,
		               "SELECT place, hash, way, id, roles, names, until, note FROM signinGrants WHERE place = ?");
		find.bind(1, place);
		return find.step() ? std::optional(read(find)) : std::nullopt;
	}
	std::vector<Grant> grants() override {
		const std::scoped_lock lock(mutex_);
		Statement find(database_, "SELECT place, hash, way, id, roles, names, until, note FROM signinGrants "
		                          "ORDER BY way, id LIMIT 10000");
		std::vector<Grant> all;
		while(find.step()) all.push_back(read(find));
		return all;
	}
	bool takeBack(const std::string& place) override {
		const std::scoped_lock lock(mutex_);
		data::sql::Transaction whole(database_);
		remove("DELETE FROM signinSessions WHERE granted = ?", place);
		const bool there = remove("DELETE FROM signinGrants WHERE place = ?", place);
		count();
		whole.commit();
		return there;
	}

	void keep(const Session& session) override {
		const std::scoped_lock lock(mutex_);
		Statement put(database_, "INSERT OR REPLACE INTO signinSessions VALUES (?, ?, ?, ?, ?)");
		put.bind(1, session.secret.place).bind(2, session.secret.hash).bind(3, session.grant);
		put.bind(4, session.until).bind(5, session.latest);
		put.run();
	}
	std::optional<Session> session(const std::string& place) override {
		const std::scoped_lock lock(mutex_);
		Statement find(database_, "SELECT hash, granted, until, latest FROM signinSessions WHERE place = ?");
		find.bind(1, place);
		if(!find.step()) return std::nullopt;
		return Session{.secret = {.place = place, .hash = find.text(0)},
		               .grant = find.text(1),
		               .until = find.integer(2),
		               .latest = find.integer(3)};
	}
	void end(const std::string& place) override {
		const std::scoped_lock lock(mutex_);
		data::sql::Transaction whole(database_);
		if(remove("DELETE FROM signinSessions WHERE place = ?", place)) count();
		whole.commit();
	}
	std::int64_t endings() override {
		const std::scoped_lock lock(mutex_);
		Statement find(database_, "SELECT count FROM signinEndings");
		return find.step() ? find.integer(0) : 0;
	}
	void forget(std::int64_t now) override {
		const std::scoped_lock lock(mutex_);
		data::sql::Transaction whole(database_);
		Statement sessions(database_, "DELETE FROM signinSessions WHERE until < ?");
		sessions.bind(1, now).run();
		Statement grants(database_, "DELETE FROM signinGrants WHERE until > 0 AND until < ?");
		grants.bind(1, now).run();
		whole.commit();
	}

private:
	/// The grant of a row. @param row It. @return The grant.
	static Grant read(const Statement& row) {
		Grant grant;
		grant.secret = {.place = row.text(0), .hash = row.text(1)};
		grant.way = row.text(2);
		grant.id = row.text(3);
		grant.roles = json::parse(row.text(4)).get<std::vector<std::string>>();
		grant.names = json::parse(row.text(5));
		grant.until = row.integer(6);
		grant.note = row.text(7);
		return grant;
	}
	/// Deletes rows. @param statement The statement, with one parameter. @param value It. @return Whether some went.
	bool remove(std::string_view statement, const std::string& value) {
		Statement gone(database_, statement);
		gone.bind(1, value).run();
		return database_.changes() > 0;
	}
	/// Notes that something ended.
	void count() { database_.run("UPDATE signinEndings SET count = count + 1"); }

	std::mutex mutex_;             ///< One call at a time.
	data::sql::Database database_; ///< A connection of its own.
};

} // namespace

std::unique_ptr<Vault> openVault(const std::filesystem::path& file) { return std::make_unique<SqliteVault>(file); }

} // namespace affresco::signin
