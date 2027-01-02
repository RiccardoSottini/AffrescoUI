/// @file
/// Grants and sessions in a store's database (Vault.hpp).

#include <affresco/data/Sqlite.hpp>

#include "affresco/signin/Vault.hpp"

#include <affresco/core/Sha256.hpp>
#include <affresco/net/Random.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <system_error>
#include <tuple>
#include <utility>

#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

namespace affresco::signin {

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
CREATE TABLE IF NOT EXISTS signinGiven (place TEXT PRIMARY KEY, parent TEXT NOT NULL, record TEXT NOT NULL,
	signature TEXT NOT NULL, until INTEGER NOT NULL, used INTEGER NOT NULL DEFAULT 0) WITHOUT ROWID;
CREATE INDEX IF NOT EXISTS signinGivenOf ON signinGiven (parent) WHERE parent != '';
CREATE TABLE IF NOT EXISTS signinSessions (place TEXT PRIMARY KEY, hash TEXT NOT NULL, granted TEXT NOT NULL,
	until INTEGER NOT NULL, latest INTEGER NOT NULL) WITHOUT ROWID;
CREATE INDEX IF NOT EXISTS signinSessionsOf ON signinSessions (granted);
CREATE TABLE IF NOT EXISTS signinEndings (one INTEGER PRIMARY KEY, count INTEGER NOT NULL);
INSERT INTO signinEndings VALUES (1, 0) ON CONFLICT (one) DO NOTHING;
)sql";

/// See openVault().
class StoredVault final : public Vault {
public:
	/// Opens it. @param where Where. @param key See key().
	StoredVault(const data::Where& where, std::string key) : key_(std::move(key)), database_(where.connect()) {
		database_.run(tables);
	}

	const std::string& key() const noexcept override { return key_; }
	void keep(const Grant& grant) override {
		const std::scoped_lock lock(mutex_);
		Statement put(database_,
		              "INSERT INTO signinGiven (place, parent, record, signature, until) VALUES (?, ?, ?, ?, ?)");
		put.bind(1, grant.secret.place).bind(2, grant.parent).bind(3, recordOf(grant).dump());
		put.bind(4, grant.signature).bind(5, grant.until);
		put.run();
	}
	std::optional<Grant> grant(const std::string& place) override {
		const std::scoped_lock lock(mutex_);
		Statement find(database_, "SELECT record, signature FROM signinGiven WHERE place = ?");
		find.bind(1, place);
		return find.step() ? read(find) : std::nullopt;
	}
	std::vector<Grant> grants() override {
		const std::scoped_lock lock(mutex_);
		Statement find(database_, "SELECT record, signature FROM signinGiven LIMIT 10000");
		std::vector<Grant> all;
		while(find.step())
			if(std::optional<Grant> one = read(find)) all.push_back(std::move(*one));
		std::ranges::sort(all, [](const Grant& one, const Grant& other) {
			return std::tie(one.way, one.id, one.made) < std::tie(other.way, other.id, other.made);
		});
		return all;
	}
	std::size_t handedOn(const std::string& place) override {
		const std::scoped_lock lock(mutex_);
		Statement count(database_, "SELECT count(*) FROM signinGiven WHERE parent = ? AND parent != ''");
		count.bind(1, place);
		return count.step() ? static_cast<std::size_t>(count.integer(0)) : 0;
	}
	bool spend(const std::vector<Count>& counts) override {
		const std::scoped_lock lock(mutex_);
		data::sql::Transaction whole(database_);
		for(const Count& count : counts) {
			Statement one(database_, "UPDATE signinGiven SET used = used + 1 WHERE place = ? AND used < ?");
			one.bind(1, count.place).bind(2, count.most).run();
			if(database_.changes() == 0) return false; // the transaction goes back
		}
		whole.commit();
		return true;
	}
	void giveBack(const std::vector<Count>& counts) override {
		const std::scoped_lock lock(mutex_);
		data::sql::Transaction whole(database_);
		for(const Count& count : counts) {
			Statement one(database_, "UPDATE signinGiven SET used = used - 1 WHERE place = ? AND used > 0");
			one.bind(1, count.place).run();
		}
		whole.commit();
	}
	std::int64_t used(const std::string& place) override {
		const std::scoped_lock lock(mutex_);
		Statement find(database_, "SELECT used FROM signinGiven WHERE place = ?");
		find.bind(1, place);
		return find.step() ? find.integer(0) : 0;
	}
	bool takeBack(const std::string& place) override {
		const std::scoped_lock lock(mutex_);
		data::sql::Transaction whole(database_);
		// Those handed on from it, however far. They begin at its row: a bare text has no collation for a PostgreSQL
		const std::string below =
		    "WITH RECURSIVE below(place) AS (SELECT place FROM signinGiven WHERE place = ?1 UNION "
		    "SELECT signinGiven.place FROM signinGiven JOIN below ON signinGiven.parent = "
		    "below.place) ";
		const std::string ofThem = "IN (SELECT place FROM below)";
		remove(below + "DELETE FROM signinSessions WHERE granted = ?1 OR granted " + ofThem, place);
		const bool there = remove(below + "DELETE FROM signinGiven WHERE place " + ofThem, place);
		count();
		whole.commit();
		return there;
	}

	void keep(const Session& session) override {
		const std::scoped_lock lock(mutex_);
		Statement put(database_, "INSERT INTO signinSessions VALUES (?, ?, ?, ?, ?) ON CONFLICT (place) DO UPDATE SET "
		                         "hash = excluded.hash, granted = excluded.granted, until = excluded.until, latest = "
		                         "excluded.latest");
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
	bool keepTo(const std::string& grant, std::int64_t most) override {
		const std::scoped_lock lock(mutex_);
		data::sql::Transaction whole(database_);
		Statement gone(database_, "DELETE FROM signinSessions WHERE granted = ? AND place NOT IN (SELECT place FROM "
		                          "signinSessions WHERE granted = ? ORDER BY until DESC, place LIMIT ?)");
		gone.bind(1, grant).bind(2, grant).bind(3, most).run();
		const bool some = database_.changes() > 0;
		if(some) count();
		whole.commit();
		return some;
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
		Statement grants(database_, "DELETE FROM signinGiven WHERE until > 0 AND until < ?"); // ended, so not counted
		grants.bind(1, now).run();
		whole.commit();
	}

private:
	/// The grant of a row. @param row It: the record and its signature. @return It, or std::nullopt for what isn't one.
	static std::optional<Grant> read(const Statement& row) {
		try {
			return readRecord(row.text(0), row.text(1));
		} catch(const DocumentError&) {
			return std::nullopt;
		}
	}
	/// Deletes rows. @param statement The statement, with one parameter. @param value It. @return Whether some went.
	bool remove(std::string_view statement, const std::string& value) {
		Statement gone(database_, statement);
		gone.bind(1, value).run();
		return database_.changes() > 0;
	}
	/// Notes that something ended.
	void count() { database_.run("UPDATE signinEndings SET count = count + 1"); }

	std::string key_;              ///< See key().
	std::mutex mutex_;             ///< One call at a time.
	data::sql::Database database_; ///< A connection of its own.
};

/// A new key: 256 random bits, as hexadecimal digits. @return It.
std::string newKey() {
	std::array<std::byte, 32> random{};
	net::fillRandom(random);
	std::string key;
	for(const std::byte byte : random) key += std::format("{:02x}", std::to_integer<unsigned>(byte));
	return key;
}

/// Reads a key from its file. @param file The file. @return It. @throws std::runtime_error If it isn't one, or others
/// may read it.
std::string keyIn(const std::filesystem::path& file) {
#ifndef _WIN32
	constexpr auto others = std::filesystem::perms::group_all | std::filesystem::perms::others_all;
	if((std::filesystem::status(file).permissions() & others) != std::filesystem::perms::none)
		throw std::runtime_error(file.string() + " may be read by others: chmod 600 makes it yours only");
#endif
	std::ifstream in(file, std::ios::binary);
	std::string key(64, '\0');
	in.read(key.data(), static_cast<std::streamsize>(key.size()));
	const bool digits =
	    std::ranges::all_of(key, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
	if(!in || !digits)
		throw std::runtime_error(file.string() + " isn't the key it was: every grant must be given again");
	return key;
}

/// Writes a new key where there is none, whole or not at all. @param file Its file.
/// @throws std::runtime_error If it can't be written.
void makeKey(const std::filesystem::path& file) {
	const std::string key = newKey();
	std::filesystem::path beside = file;
	beside += "." + newKey().substr(0, 8); // a name of its own, of none of the key: two processes may begin at once
	bool written = false;
#ifndef _WIN32
	const int descriptor = ::open(beside.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
	if(descriptor >= 0) {
		written = ::write(descriptor, key.data(), key.size()) == static_cast<ssize_t>(key.size());
		written = ::close(descriptor) == 0 && written;
	}
#else
	std::ofstream out(beside, std::ios::binary);
	out << key;
	out.close();
	written = !out.fail();
#endif
	std::error_code error;
	if(written) std::filesystem::create_hard_link(beside, file, error); // it doesn't replace one that is there
	if(error && !std::filesystem::exists(file)) std::filesystem::rename(beside, file, error); // where nothing links
	std::error_code ignored;
	std::filesystem::remove(beside, ignored);
	if(!written || (error && !std::filesystem::exists(file)))
		throw std::runtime_error("can't write " + file.string() + ", which signs who may enter");
}

/// The key that goes with a file. @param file The vault's file. @return It.
std::string keyBeside(std::filesystem::path file) {
	file += ".key";
	if(!std::filesystem::exists(file)) makeKey(file);
	return keyIn(file);
}

} // namespace

std::unique_ptr<Vault> openVault(const data::Where& where, std::string key) {
	if(key.empty() && where.isShared())
		throw std::runtime_error("who may enter is kept in " + where.text() +
		                         ", and no key is given to sign it with: name a secret with :signing beside its :url");
	if(key.empty()) key = where.file.empty() ? newKey() : keyBeside(where.file);
	return std::make_unique<StoredVault>(where, std::move(key));
}

} // namespace affresco::signin
