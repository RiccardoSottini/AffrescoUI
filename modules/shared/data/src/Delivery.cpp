/// @file
/// The delivery of what units leave (Delivery.hpp): each call is one statement, or one transaction that begins with the
/// write that proves the message is still held, so that several processes can share a store.

#include "affresco/data/Delivery.hpp"
#include "Units.hpp"

#include <affresco/core/Sha256.hpp>

#include <algorithm>
#include <utility>

namespace affresco::data {

namespace {

constexpr const char* unitSchema = R"sql(
CREATE TABLE IF NOT EXISTS runs(version INTEGER PRIMARY KEY, time INTEGER NOT NULL, grp INTEGER NOT NULL,
	viewer TEXT NOT NULL, key TEXT NOT NULL, undo TEXT NOT NULL, note TEXT NOT NULL);
CREATE UNIQUE INDEX IF NOT EXISTS runs_key ON runs(viewer, key) WHERE key != '';
CREATE INDEX IF NOT EXISTS runs_undo ON runs(undo) WHERE undo != '';
CREATE TABLE IF NOT EXISTS messages(seq INTEGER PRIMARY KEY AUTOINCREMENT, kind TEXT NOT NULL, name TEXT NOT NULL,
	id TEXT NOT NULL, ord TEXT NOT NULL, time INTEGER NOT NULL, due INTEGER NOT NULL, leased INTEGER NOT NULL DEFAULT 0,
	holder TEXT NOT NULL DEFAULT '', aside INTEGER NOT NULL DEFAULT 0, tries INTEGER NOT NULL DEFAULT 0,
	error TEXT NOT NULL DEFAULT '', back TEXT NOT NULL DEFAULT '', note TEXT NOT NULL);
CREATE INDEX IF NOT EXISTS messages_due ON messages(aside, kind, seq);
CREATE INDEX IF NOT EXISTS messages_order ON messages(kind, name, ord, seq) WHERE ord != '' AND aside = 0;
CREATE TABLE IF NOT EXISTS steps(seq INTEGER PRIMARY KEY AUTOINCREMENT, run TEXT NOT NULL, step TEXT NOT NULL,
	result TEXT NOT NULL, UNIQUE(run, step));
CREATE TABLE IF NOT EXISTS jobs(name TEXT PRIMARY KEY, last INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS sent(name TEXT NOT NULL, body TEXT NOT NULL, until INTEGER NOT NULL, PRIMARY KEY(name, body));
INSERT INTO meta(key, value) VALUES('version', '0') ON CONFLICT(key) DO NOTHING;
)sql"; ///< Made when the first unit is asked for.

/// A message of the current row. @param read Its columns: seq, kind, name, id, ord, time, due, holder, tries, error,
/// back, note. @return The message.
Message messageAt(const sql::Statement& read) {
	const json note = storedObject(read.textView(11));
	Message message;
	message.sequence = read.integer(0);
	message.kind = read.text(1);
	message.name = read.text(2);
	message.id = read.text(3);
	message.order = read.text(4);
	message.time = read.integer(5);
	message.due = read.integer(6);
	message.holder = read.text(7);
	message.tries = read.integer(8);
	message.error = read.text(9);
	message.back = read.text(10);
	message.body = note.value("body", json());
	message.viewer = note.value("viewer", "");
	message.trace = note.value("trace", "");
	message.version = note.value("version", std::uint64_t{0});
	message.part = note.value("part", std::size_t{0});
	return message;
}

/// All the rows of a statement. @param read It, its values bound. @return They.
std::vector<Message> messagesOf(const Prepared& read) {
	std::vector<Message> found;
	while(read->step()) found.push_back(messageAt(*read));
	return found;
}

/// A list as a statement reads it (sql::Dialect::isOneOf()). @param names The names. @return It.
std::string listed(const std::vector<std::string>& names) { return json(names).dump(); }

/// Whether a message `m` is next of its order: those of its name and order before it are gone, or set aside.
constexpr const char* isNext =
    " (m.ord = '' OR NOT EXISTS (SELECT 1 FROM messages e WHERE e.kind = m.kind AND e.name = m.name AND "
    "e.ord = m.ord AND e.ord != '' AND e.aside = 0 AND e.seq < m.seq))";

/// Changes a message its holder still has. @param store The store. @param message It. @param text The statement: its
/// parameters are ?1 the message, ?2 the holder, then the values. @param values They, integers and texts.
/// @return Whether it was still held.
bool change(Store& store, const Message& message, std::string_view text, const std::vector<json>& values = {}) {
	Store::Impl& impl = UnitAccess::of(store);
	const Prepared write(impl, text);
	write->bind(1, message.sequence).bind(2, message.holder);
	int at = 3;
	for(const json& value : values) write->bindValue(at++, value);
	write->run();
	return impl.db.changes() == 1;
}

} // namespace

Store::Impl& UnitAccess::of(Store& store) {
	Store::Impl& impl = *store.impl_;
	if(!impl.units) impl.db.run(unitSchema);
	impl.units = true;
	return impl;
}

void UnitAccess::tell(Store& store) {
	const std::set<std::string> held = std::exchange(store.impl_->held, {});
	for(const std::string& collection : held) store.onChange.emit(collection);
}

void leaveMessage(Store::Impl& impl, const Message& message) {
	if(message.dedupe > 0) {
		Prepared(impl, "DELETE FROM sent WHERE until <= ?1")->bind(1, message.time).run();
		const Prepared once(impl, "INSERT INTO sent(name, body, until) VALUES(?1, ?2, ?3) ON CONFLICT DO NOTHING");
		once->bind(1, message.name).bind(2, sha256::hex(message.body.dump())).bind(3, message.time + message.dedupe);
		once->run();
		if(impl.db.changes() == 0) return;
	}
	const json note = {{"body", message.body},
	                   {"viewer", message.viewer},
	                   {"trace", message.trace},
	                   {"version", message.version},
	                   {"part", message.part}};
	const Prepared leave(impl, "INSERT INTO messages(kind, name, id, ord, time, due, note) VALUES(?1, ?2, ?3, ?4, ?5, "
	                           "?6, ?7)");
	leave->bind(1, message.kind).bind(2, message.name).bind(3, message.id).bind(4, message.order);
	leave->bind(5, message.time).bind(6, message.due).bind(7, note.dump()).run();
}

std::optional<Message> take(Store& store, const Claim& claim) {
	Store::Impl& impl = UnitAccess::of(store);
	const sql::Dialect& dialect = impl.db.dialect();
	const Prepared write(
	    impl, "UPDATE messages SET leased = ?1, holder = ?2 WHERE seq = (SELECT m.seq FROM messages m WHERE "
	          "m.aside = 0 AND " +
	              dialect.isOneOf("m.kind", "?3") + " AND m.due <= ?4 AND m.leased <= ?4 AND NOT " +
	              dialect.isOneOf("m.name", "?5") + " AND" + isNext + " ORDER BY m.seq LIMIT 1" + dialect.skipTaken() +
	              ") RETURNING seq, kind, name, id, ord, time, due, holder, tries, error, back, note");
	write->bind(1, claim.until).bind(2, claim.holder).bind(3, listed(claim.kinds)).bind(4, claim.now);
	write->bind(5, listed(claim.except));
	const std::vector<Message> taken = messagesOf(write);
	return taken.empty() ? std::nullopt : std::optional(taken.front());
}

bool hold(Store& store, const Message& message, std::int64_t until) {
	return change(store, message, "UPDATE messages SET leased = ?3 WHERE seq = ?1 AND holder = ?2", {until});
}

bool putBack(Store& store, const Message& message) {
	return change(store, message, "UPDATE messages SET leased = 0, holder = '' WHERE seq = ?1 AND holder = ?2");
}

bool delivered(Store& store, const Message& message) {
	Store::Impl& impl = UnitAccess::of(store);
	sql::Transaction transaction(impl.db);
	if(!change(store, message, "DELETE FROM messages WHERE seq = ?1 AND holder = ?2")) return false;
	Prepared(impl, "DELETE FROM steps WHERE run = ?1")->bind(1, message.id).run();
	transaction.commit();
	return true;
}

bool postpone(Store& store, const Message& message, const std::string& error, std::int64_t due) {
	return change(store, message,
	              "UPDATE messages SET tries = tries + 1, error = ?3, due = ?4, leased = 0, holder = '' WHERE seq = ?1 "
	              "AND holder = ?2",
	              {error, due});
}

bool giveUp(Store& store, const Message& message, const std::string& error) {
	return change(store, message,
	              "UPDATE messages SET tries = tries + 1, error = ?3, aside = 1, leased = 0, holder = '' WHERE seq = "
	              "?1 AND holder = ?2",
	              {error});
}

bool turnBack(Store& store, const Message& message, const std::string& why) {
	return change(store, message,
	              "UPDATE messages SET tries = 0, back = ?3, leased = 0, holder = '' WHERE seq = ?1 AND holder = ?2",
	              {why});
}

bool fanOut(Store& store, const Message& message, const std::vector<std::string>& listeners, const std::string& order) {
	Store::Impl& impl = UnitAccess::of(store);
	sql::Transaction transaction(impl.db);
	if(!change(store, message, "DELETE FROM messages WHERE seq = ?1 AND holder = ?2")) return false;
	Message heard = message;
	heard.kind = "heard";
	heard.order = order;
	for(const std::string& listener : listeners) {
		heard.name = listener;
		leaveMessage(impl, heard);
	}
	transaction.commit();
	return true;
}

bool keepStep(Store& store, const Message& message, const std::string& step, const json& result) {
	Store::Impl& impl = UnitAccess::of(store);
	sql::Transaction transaction(impl.db);
	if(!change(store, message, "UPDATE messages SET tries = 0 WHERE seq = ?1 AND holder = ?2")) return false;
	const Prepared keep(impl, "INSERT INTO steps(run, step, result) VALUES(?1, ?2, ?3) ON CONFLICT DO NOTHING");
	keep->bind(1, message.id).bind(2, step).bind(3, json{{"result", result}}.dump()).run();
	transaction.commit();
	return true;
}

std::vector<FinishedStep> stepsOf(Store& store, const std::string& id) {
	const Prepared read(UnitAccess::of(store), "SELECT step, result, seq FROM steps WHERE run = ?1 ORDER BY seq");
	read->bind(1, id);
	std::vector<FinishedStep> steps;
	while(read->step())
		steps.push_back({.name = read->text(0),
		                 .result = storedObject(read->textView(1)).value("result", json()),
		                 .at = read->integer(2)});
	return steps;
}

bool dropStep(Store& store, const Message& message, const std::string& step) {
	return change(
	    store, message,
	    "DELETE FROM steps WHERE step = ?3 AND run = (SELECT id FROM messages WHERE seq = ?1 AND holder = ?2)", {step});
}

std::vector<Message> waiting(Store& store, std::int64_t now, std::size_t limit) {
	const Prepared read(UnitAccess::of(store),
	                    "SELECT seq, kind, name, id, ord, time, due, holder, tries, error, back, note FROM messages "
	                    "WHERE aside = 0 AND due <= ?1 ORDER BY seq LIMIT ?2");
	read->bind(1, now).bind(2, static_cast<std::int64_t>(std::min(limit, Limits::queryResults)));
	return messagesOf(read);
}

std::vector<Message> setAside(Store& store, std::size_t limit) {
	const Prepared read(UnitAccess::of(store),
	                    "SELECT seq, kind, name, id, ord, time, due, holder, tries, error, back, note FROM messages "
	                    "WHERE aside = 1 ORDER BY seq DESC LIMIT ?1");
	read->bind(1, static_cast<std::int64_t>(std::min(limit, Limits::queryResults)));
	return messagesOf(read);
}

bool sendAgain(Store& store, std::int64_t sequence, std::int64_t now, const std::string& id) {
	Store::Impl& impl = UnitAccess::of(store);
	const Prepared write(impl, "UPDATE messages SET aside = 0, tries = 0, error = '', due = ?2, "
	                           "back = CASE ?3 WHEN '' THEN back ELSE '' END, id = CASE ?3 WHEN '' THEN id ELSE ?3 END "
	                           "WHERE seq = ?1 AND aside = 1");
	write->bind(1, sequence).bind(2, now).bind(3, id).run();
	return impl.db.changes() == 1;
}

std::optional<std::int64_t> nextDue(Store& store, const Claim& claim) {
	Store::Impl& impl = UnitAccess::of(store);
	const sql::Dialect& dialect = impl.db.dialect();
	const Prepared read(impl, "SELECT MIN(" + dialect.later("m.due", "m.leased") +
	                              ") FROM messages m WHERE m.aside = 0 AND " + dialect.isOneOf("m.kind", "?1") +
	                              " AND NOT " + dialect.isOneOf("m.name", "?2") + " AND" + isNext);
	read->bind(1, listed(claim.kinds)).bind(2, listed(claim.except));
	if(!read->step() || read->isNull(0)) return std::nullopt;
	return read->integer(0);
}

QueueLength lengthOf(Store& store, const std::string& name) {
	const Prepared read(UnitAccess::of(store),
	                    "SELECT COUNT(*), MIN(time) FROM messages WHERE aside = 0 AND kind = 'queue' AND name = ?1");
	read->bind(1, name);
	if(!read->step()) return {};
	QueueLength length{.messages = static_cast<std::size_t>(read->integer(0))};
	if(!read->isNull(1)) length.oldest = read->integer(1);
	return length;
}

std::optional<std::int64_t> lastDue(Store& store, const std::string& job) {
	const Prepared read(UnitAccess::of(store), "SELECT last FROM jobs WHERE name = ?1");
	read->bind(1, job);
	if(!read->step()) return std::nullopt;
	return read->integer(0);
}

bool fire(Store& store, const std::string& job, std::int64_t due, const Message* message) {
	Store::Impl& impl = UnitAccess::of(store);
	sql::Transaction transaction(impl.db);
	const Prepared write(impl, "INSERT INTO jobs(name, last) VALUES(?1, ?2) ON CONFLICT(name) DO UPDATE SET last = "
	                           "excluded.last WHERE excluded.last > jobs.last");
	write->bind(1, job).bind(2, due).run();
	if(impl.db.changes() == 0) return false;
	if(message) leaveMessage(impl, *message);
	transaction.commit();
	return true;
}

} // namespace affresco::data
