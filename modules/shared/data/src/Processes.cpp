/// @file
/// Several processes on one store (Processes.hpp). What changes their rows holds the records, so that two that come at
/// once are seen one after the other.

#include "affresco/data/Processes.hpp"

#include "Units.hpp"

#include "affresco/data/Changes.hpp"

#include <algorithm>
#include <format>
#include <utility>

namespace affresco::data {

namespace {

constexpr const char* processSchema = R"sql(
CREATE TABLE IF NOT EXISTS processes(id TEXT PRIMARY KEY, name TEXT NOT NULL, program TEXT NOT NULL, models TEXT NOT NULL,
	waiting INTEGER NOT NULL, since INTEGER NOT NULL, until INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS published(seq INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL, body TEXT NOT NULL,
	time INTEGER NOT NULL);
CREATE INDEX IF NOT EXISTS published_time ON published(time);
)sql"; ///< Made when a process comes.

/// The implementation, with the tables of processes. @param store The store. @return It.
Store::Impl& implOf(Store& store) {
	Store::Impl& impl = UnitAccess::of(store);
	if(!impl.processes) impl.db.run(processSchema);
	impl.processes = true;
	return impl;
}

/// How one set of models stands to another: whether records that fit the first fit the second as they are.
/// @param before The first. @param after The second. @return true if they do.
bool fits(const json& before, const json& after) {
	if(before == after) return true;
	return compareModels(parseModels(before), parseModels(after)).worst() == ChangeClass::Compatible;
}

/// Whether some models are older than others: a version is lower, or, the versions being the same, only the others have
/// what was added. @param mine The ones. @param others The others. @return true if so.
bool older(const json& mine, const json& others) {
	const Models one = parseModels(mine);
	const Models other = parseModels(others);
	bool less = false;
	for(const auto& [name, model] : other) {
		const auto own = one.find(name);
		if(own != one.end() && own->second.version > model.version) return false;
		less = less || (own != one.end() && own->second.version < model.version);
	}
	return less || (fits(mine, others) && !fits(others, mine));
}

/// Keeps a process's row. @param impl The store. @param process It.
void keep(Store::Impl& impl, const SharedProcess& process) {
	const Prepared put(impl,
	                   "INSERT INTO processes(id, name, program, models, waiting, since, until) VALUES(?1, ?2, ?3, "
	                   "?4, ?5, ?6, ?7) ON CONFLICT(id) DO UPDATE SET models = excluded.models, waiting = "
	                   "excluded.waiting, until = excluded.until");
	put->bind(1, process.id).bind(2, process.name).bind(3, process.commit).bind(4, process.models.dump());
	put->bind(5, std::int64_t{process.waiting ? 1 : 0}).bind(6, process.since).bind(7, process.until).run();
}

/// Forgets the processes whose lease ran out, and frees the messages they held. @param impl The store. @param now The
/// time.
void bury(Store::Impl& impl, std::int64_t now) {
	std::vector<std::string> dead;
	{
		const Prepared gone(impl, "DELETE FROM processes WHERE until <= ?1 RETURNING id");
		gone->bind(1, now);
		while(gone->step()) dead.push_back(gone->text(0));
	}
	for(const std::string& id : dead) {
		const Prepared free(impl,
		                    "UPDATE messages SET leased = 0, holder = '' WHERE aside = 0 AND substr(holder, 1, ?2) "
		                    "= ?1");
		free->bind(1, id + ".").bind(2, static_cast<std::int64_t>(id.size()) + 1).run();
	}
}

/// How a process that is there is named to a person. @param process It. @return It.
std::string called(const SharedProcess& process) {
	return std::format("{} (program {})", process.name.empty() ? "a process" : process.name, process.commit);
}

/// Decides. @param stored The models the records have. @param process The one that comes. @param others Those there.
/// @return Whether it may begin.
Arrived decided(const json& stored, const SharedProcess& process, std::vector<SharedProcess> others) {
	Arrived arrived;
	const auto serves = [](const SharedProcess& one) { return !one.waiting; };
	const bool newer = std::ranges::any_of(
	    others, [&](const SharedProcess& one) { return serves(one) && older(process.models, one.models); });
	for(const SharedProcess& one : others) {
		if(!serves(one)) continue;
		if(newer && older(process.models, one.models) && !fits(process.models, one.models)) {
			arrived.how = Arrival::Refused;
			arrived.why = called(one) + " has changed the records in a way this program can't read";
			break;
		}
		if(!older(process.models, one.models) && !fits(one.models, process.models)) {
			arrived.how = Arrival::Waits;
			arrived.why = "this program changes the records in a way that " + called(one) +
			              " can't read: it begins when " + "those that run the older one are gone";
			break;
		}
	}
	// With nobody newer there, the records go to this program's models, back to older ones too: that is what undoing a
	// release is. With somebody, they stay
	if(arrived.how == Arrival::Follows && newer && older(process.models, stored)) arrived.how = Arrival::ReadsThrough;
	arrived.others = std::move(others);
	return arrived;
}

} // namespace

Arrived arrive(Store& store, const SharedProcess& process, std::int64_t now) {
	Store::Impl& impl = implOf(store);
	sql::Transaction transaction(impl.db, sql::Holds::Records);
	bury(impl, now);
	impl.loadModels();
	std::vector<SharedProcess> others = processesOf(store, now);
	std::erase_if(others, [&](const SharedProcess& one) { return one.id == process.id; });
	Arrived arrived = decided(impl.section, process, std::move(others));
	SharedProcess kept = process;
	kept.waiting = arrived.how == Arrival::Waits;
	if(arrived.how != Arrival::Refused) keep(impl, kept);
	if(arrived.others.empty())
		Prepared(impl, "UPDATE messages SET leased = 0, holder = '' WHERE aside = 0 AND holder != ''")->run();
	transaction.commit();
	return arrived;
}

void readThrough(Store& store, bool through) { UnitAccess::of(store).readsThrough = through; }

bool renew(Store& store, const std::string& id, std::int64_t now, std::int64_t until) {
	Store::Impl& impl = implOf(store);
	sql::Transaction transaction(impl.db);
	const Prepared write(impl, "UPDATE processes SET until = ?2 WHERE id = ?1");
	write->bind(1, id).bind(2, until).run();
	const bool there = impl.db.changes() == 1;
	bury(impl, now);
	transaction.commit();
	return there;
}

std::string holderOf(const std::string& process, const std::string& once) { return process + "." + once; }

void leave(Store& store, const std::string& id) {
	Store::Impl& impl = implOf(store);
	sql::Transaction transaction(impl.db, sql::Holds::Records); // those that wait for it are told
	Prepared(impl, "DELETE FROM processes WHERE id = ?1")->bind(1, id).run();
	transaction.commit();
}

std::vector<SharedProcess> processesOf(Store& store, std::int64_t now) {
	const Prepared read(implOf(store), "SELECT id, name, program, models, waiting, since, until FROM processes WHERE "
	                                   "until > ?1 ORDER BY since, id");
	read->bind(1, now);
	std::vector<SharedProcess> found;
	while(read->step())
		found.push_back({.id = read->text(0),
		                 .name = read->text(1),
		                 .commit = read->text(2),
		                 .models = storedObject(read->textView(3)),
		                 .waiting = read->integer(4) != 0,
		                 .since = read->integer(5),
		                 .until = read->integer(6)});
	return found;
}

void publish(Store& store, const Published& event, std::int64_t now) {
	Store::Impl& impl = implOf(store);
	sql::Transaction transaction(impl.db, sql::Holds::Records); // their numbers are in the order they are kept
	const Prepared put(impl, "INSERT INTO published(name, body, time) VALUES(?1, ?2, ?3)");
	put->bind(1, event.name).bind(2, json{{"event", event.body}}.dump()).bind(3, now).run();
	Prepared(impl, "DELETE FROM published WHERE time < ?1")->bind(1, now - publishedKeepMs).run();
	transaction.commit();
}

HeardTo heardNow(Store& store) {
	Store::Impl& impl = implOf(store);
	HeardTo heard;
	const Prepared last(impl, "SELECT MAX(seq) FROM published");
	if(last->step()) heard.published = last->integer(0);
	heard.version = versionOf(store);
	return heard;
}

News newsSince(Store& store, HeardTo& heard) {
	Store::Impl& impl = implOf(store);
	News news;
	{ // the events first: a unit they came from is then among those read after
		const Prepared read(impl, "SELECT seq, name, body FROM published WHERE seq > ?1 ORDER BY seq LIMIT 1000");
		read->bind(1, heard.published);
		while(read->step()) {
			heard.published = read->integer(0);
			news.events.push_back(
			    {.name = read->text(1), .body = storedObject(read->textView(2)).value("event", json())});
		}
	}
	const std::uint64_t now = versionOf(store);
	if(now == heard.version) return news;
	const Prepared read(impl,
	                    "SELECT r.version, j.collection, j.id, j.before, j.after FROM runs r JOIN journal j ON "
	                    "j.grp = r.grp WHERE r.version > ?1 AND r.version <= ?2 AND r.grp != 0 ORDER BY r.version, "
	                    "j.seq LIMIT ?3");
	read->bind(1, static_cast<std::int64_t>(heard.version)).bind(2, static_cast<std::int64_t>(now));
	read->bind(3, static_cast<std::int64_t>(toldAtOnce) + 1);
	while(read->step())
		news.written.push_back({.version = static_cast<std::uint64_t>(read->integer(0)),
		                        .collection = read->text(1),
		                        .id = read->text(2),
		                        .before = read->isNull(3) ? json() : storedObject(read->textView(3)),
		                        .after = read->isNull(4) ? json() : storedObject(read->textView(4))});
	if(news.written.size() > toldAtOnce || now < heard.version || now - heard.version > Limits::journalEntries) {
		news.written.clear();
		news.tooMany = true;
	}
	heard.version = now;
	return news;
}

bool wroteItself(Store& store, std::uint64_t version) {
	return std::ranges::contains(UnitAccess::of(store).ownUnits, version);
}

} // namespace affresco::data
