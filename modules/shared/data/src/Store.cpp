/// @file
/// data::Store: opening the database, records, queries and what agents see (Store.hpp).

#include "StoreImpl.hpp"
#include "Places.hpp"

#include <affresco/core/Portable.hpp>

#include <algorithm>
#include <chrono>
#include <format>
#include <string_view>

namespace affresco::data {

namespace {

/// The tables. Every text that reaches SQLite is a constant like this one; values are always bound.
constexpr const char* schema = R"sql(
CREATE TABLE IF NOT EXISTS meta(key TEXT PRIMARY KEY, value TEXT NOT NULL);
CREATE TABLE IF NOT EXISTS collections(name TEXT PRIMARY KEY, version INTEGER NOT NULL, nextId INTEGER NOT NULL,
	created INTEGER NOT NULL, model TEXT NOT NULL);
CREATE TABLE IF NOT EXISTS records(seq INTEGER PRIMARY KEY, collection TEXT NOT NULL, id TEXT NOT NULL,
	created INTEGER NOT NULL, updated INTEGER NOT NULL, body TEXT NOT NULL, UNIQUE(collection, id));
CREATE INDEX IF NOT EXISTS records_order ON records(collection, seq);
CREATE TABLE IF NOT EXISTS journal(seq INTEGER PRIMARY KEY, grp INTEGER NOT NULL, time INTEGER NOT NULL,
	author TEXT NOT NULL, action TEXT NOT NULL, collection TEXT NOT NULL, id TEXT NOT NULL, recordSeq INTEGER,
	version INTEGER NOT NULL, before TEXT, after TEXT, state INTEGER NOT NULL DEFAULT 0);
CREATE INDEX IF NOT EXISTS journal_group ON journal(grp);
CREATE INDEX IF NOT EXISTS journal_redo ON journal(grp) WHERE state = 1;
CREATE INDEX IF NOT EXISTS journal_records ON journal(collection, id) WHERE state < 2;
CREATE TABLE IF NOT EXISTS migrations(seq INTEGER PRIMARY KEY, collection TEXT NOT NULL, fromVersion INTEGER NOT NULL,
	toVersion INTEGER NOT NULL, time INTEGER NOT NULL, author TEXT NOT NULL, kind TEXT NOT NULL,
	definition TEXT NOT NULL, modelBefore TEXT NOT NULL, reverted INTEGER NOT NULL DEFAULT 0);
CREATE TABLE IF NOT EXISTS archive(seq INTEGER PRIMARY KEY, migration INTEGER NOT NULL, collection TEXT NOT NULL,
	id TEXT NOT NULL, recordSeq INTEGER, created INTEGER NOT NULL, updated INTEGER NOT NULL, body TEXT NOT NULL,
	reason TEXT NOT NULL);
CREATE INDEX IF NOT EXISTS archive_lookup ON archive(migration, id);
INSERT INTO meta(key, value) VALUES('format', '1') ON CONFLICT(key) DO NOTHING;
)sql";

/// Fails with an unknown record.
/// @param collection The collection.
/// @param id The record.
[[noreturn]] void notFound(const std::string& collection, const std::string& id) {
	throw DataError("notFound", collection + ": no record '" + id + "'");
}

/// A field of a collection that may refer to records.
struct ReferringField {
	const std::string& collection; ///< The collection it is in.
	const std::string& name;       ///< The field.
	const Field& field;            ///< Its definition.
};

/// The records whose field refers to a record.
/// @param impl The store.
/// @param referring The field.
/// @param id The record referred to.
/// @return Their ids (at most 1,000).
std::vector<std::string> referrers(Store::Impl& impl, const ReferringField& referring, const std::string& id) {
	const bool list = referring.field.type == FieldType::List;
	const sql::Dialect& dialect = impl.db.dialect();
	const Prepared read(
	    impl, "SELECT id FROM records WHERE collection = ?1 AND " +
	              (list ? dialect.has("body", "?2", "?3") : dialect.compare(dialect.field("body", "?2"), "=", "?3")) +
	              " LIMIT 1000");
	read->bind(1, referring.collection).bind(2, "$." + referring.name).bindValue(3, id);
	std::vector<std::string> ids;
	while(read->step()) ids.push_back(read->text(0));
	return ids;
}

/// Lets a record's field let go of a record: a single reference is cleared, a list drops the id.
/// @param body The record's body.
/// @param field The field.
/// @param list Whether it is a list of references.
/// @param id The record let go of.
void letGo(json& body, const std::string& field, bool list, const std::string& id) {
	if(!list) {
		body.erase(field);
		return;
	}
	json kept = json::array();
	for(const json& item : body[field])
		if(item != id) kept.push_back(item);
	body[field] = std::move(kept);
}

/// Lets the records whose field refers to a record about to be deleted let go of it: a list drops the id, a
/// single reference is cleared, if the field's "onDelete" is "nullify"; else the delete is refused.
/// @param impl The store.
/// @param referring The field.
/// @param collection The collection of the record deleted.
/// @param id The record deleted.
/// @param author Who deletes it.
/// @param where Its place, for errors.
/// @return Whether a record changed.
/// @throws DataError "reference" if one refers to it and may not let go.
bool releaseReference(Store::Impl& impl, const ReferringField& referring, const std::string& collection,
                      const std::string& id, const std::string& author, const std::string& where) {
	const bool list = referring.field.type == FieldType::List;
	const Field& target = list ? *referring.field.of : referring.field;
	if(target.type != FieldType::Reference || target.to != collection) return false;
	const std::vector<std::string> ids = referrers(impl, referring, id);
	if(ids.empty()) return false;
	const std::string& name = referring.collection;
	if(target.onDelete != "nullify" || (referring.field.required && !list))
		throw DataError("reference",
		                where + ": '" + name + "' record '" + ids.front() + "' refers to it (" + referring.name + ")");
	for(const std::string& referrer : ids) {
		const std::optional<Row> found = impl.row(name, referrer); // found by the query above, in this transaction
		if(!found) continue;
		Row other = *found;
		const json before = rowJson(other);
		letGo(other.body, referring.name, list, id);
		other.updated = impl.clock();
		impl.writeBody(name, other);
		impl.journal(author, "update", name, referrer, other.sequence, before, rowJson(other));
	}
	return true;
}

} // namespace

json stored(std::string_view text) {
	try {
		return parseUntrusted(text); // the file is the user's: it may have been changed or damaged since
	} catch(const std::exception&) {
		throw DataError("io", "data: the store holds a damaged value (its file was changed outside the app)");
	}
}

json storedObject(std::string_view text) {
	json value = stored(text);
	if(!value.is_object())
		throw DataError("io", "data: the store holds a damaged value (its file was changed outside the app)");
	return value;
}

std::int64_t systemNow() {
	return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
	    .count();
}

json Record::toJson() const {
	json value = {{"id", id}, {"created", created}, {"updated", updated}};
	for(const auto& [name, field] : fields.items()) value[name] = field;
	return value;
}

json JournalEntry::toJson() const {
	return {{"sequence", sequence},     {"group", group}, {"time", time},     {"author", author}, {"action", action},
	        {"collection", collection}, {"id", id},       {"before", before}, {"after", after},   {"undone", undone}};
}

json rowJson(const Row& row) {
	json value = {{"id", row.id}, {"created", row.created}, {"updated", row.updated}};
	for(const auto& [name, field] : row.body.items()) value[name] = field;
	return value;
}

Row rowFrom(const json& value, std::int64_t sequence) {
	Row row{sequence, value.value("id", ""), value.value("created", std::int64_t{0}),
	        value.value("updated", std::int64_t{0}), json::object()};
	for(const auto& [name, field] : value.items())
		if(!isSystemField(name)) row.body[name] = field;
	return row;
}

/* Impl */

Store::Impl::Impl(std::filesystem::path path)
    : db(path), file(std::move(path)), clock(systemNow),
      verify(environmentVariable("AFFRESCOUI_VERIFY_UPDATES") == "1") { // read once, as the store is made
	if(!file.empty()) db.run("PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL;");
	db.run("PRAGMA page_size=4096; PRAGMA max_page_count=262144;"); // 1 GiB: Limits::databaseBytes
	db.run(schema);
	loadModels();
}

Store::Impl::Impl(std::shared_ptr<sql::Engine> engine)
    : db(std::move(engine)), clock(systemNow), verify(environmentVariable("AFFRESCOUI_VERIFY_UPDATES") == "1") {
	const std::string tables = std::string(schema) + db.dialect().recordsToo();
	db.run(tables.c_str());
	loadModels();
}

Prepared::Prepared(Store::Impl& impl, std::string_view text) : statements_(impl.statements) {
	if(const auto kept = statements_.find(text); kept != statements_.end()) kept_ = statements_.extract(kept);
	if(kept_) {
		statement_ = kept_.mapped().get();
		return;
	}
	text_ = text;
	made_ = std::make_unique<sql::Statement>(impl.db, text_);
	statement_ = made_.get();
}

Prepared::~Prepared() {
	statement_->reset();
	if(kept_) {
		statements_.insert(std::move(kept_)); // dropped if a nested use put its own back first
		return;
	}
	try {
		if(statements_.size() >= Store::Impl::maxStatements) statements_.clear();
		statements_.try_emplace(std::move(text_), std::move(made_));
	} catch(...) { // NOLINT(bugprone-empty-catch): out of memory: the statement isn't kept, nothing else changes
	}
}

void Store::Impl::loadModels() {
	sql::Statement read(db, "SELECT value FROM meta WHERE key = 'models'");
	section = read.step() ? storedObject(read.textView(0)) : json::object();
	read.reset();
	models = parseModels(section);
}

const Model& Store::Impl::modelOf(const std::string& collection, const std::string& where) const {
	const auto it = models.find(collection);
	if(it == models.end()) throw DataError("model", where + ": no collection '" + collection + R"(' in "models")");
	return it->second;
}

std::optional<int> Store::Impl::storedVersion(const std::string& collection) {
	const Prepared read(*this, "SELECT version FROM collections WHERE name = ?1");
	read->bind(1, collection);
	if(!read->step()) return std::nullopt;
	return static_cast<int>(read->integer(0));
}

std::optional<Row> Store::Impl::row(const std::string& collection, const std::string& id) {
	const Prepared read(*this, "SELECT seq, id, created, updated, body FROM records WHERE collection = ?1 AND id = ?2");
	read->bind(1, collection).bind(2, id);
	if(!read->step()) return std::nullopt;
	return rowAt(*read);
}

std::vector<Row> Store::Impl::rows(const std::string& collection, std::int64_t after, std::size_t count) {
	const Prepared read(*this, "SELECT seq, id, created, updated, body FROM records WHERE collection = ?1 AND seq > ?2 "
	                           "ORDER BY seq LIMIT ?3");
	read->bind(1, collection).bind(2, after).bind(3, static_cast<std::int64_t>(count));
	std::vector<Row> result;
	while(read->step()) result.push_back(rowAt(*read));
	return result;
}

void Store::Impl::touch(const std::string& collection, const std::string& id, bool moved,
                        std::vector<std::string> fields) {
	touches.push_back({changes, collection, id, moved, std::move(fields), false});
	if(touches.size() <= maxTouches) return;
	touchesFrom = touches.front().change + 1; // the oldest change may have other writes still kept: not all of them
	touches.pop_front();
}

std::optional<std::vector<Store::Impl::Touched>> Store::Impl::touchedSince(const std::string& collection,
                                                                           std::uint64_t since) const {
	if(since < touchesFrom || since > changes) return std::nullopt;
	std::vector<Touched> touched;
	for(auto it = touches.rbegin(); it != touches.rend() && it->change >= since; ++it) {
		if(it->id.empty()) return std::nullopt; // the models followed
		if(it->collection != collection) continue;
		auto record = std::ranges::find(touched, it->id, &Touched::id);
		if(record == touched.end()) {
			if(touched.size() == maxTouched) return std::nullopt;
			touched.emplace_back().id = it->id;
			record = std::prev(touched.end());
		}
		record->moved = record->moved || it->moved;
		record->all = record->all || it->fields.empty();
		if(!record->all) record->fields.insert(record->fields.end(), it->fields.begin(), it->fields.end());
	}
	return touched;
}

void Store::Impl::writeBody(const std::string& collection, const Row& row, std::vector<std::string> fields) {
	const Prepared write(*this, "UPDATE records SET body = ?1, updated = ?2 WHERE collection = ?3 AND id = ?4");
	write->bind(1, (newer.empty() ? row.body : fitNewer(collection, row.body)).dump())
	    .bind(2, row.updated)
	    .bind(3, collection)
	    .bind(4, row.id)
	    .run();
	touch(collection, row.id, false, std::move(fields));
}

bool Store::Impl::taken(std::int64_t sequence) {
	const Prepared read(*this, "SELECT 1 FROM records WHERE seq = ?1");
	read->bind(1, sequence);
	return read->step();
}

void Store::Impl::insertRow(const std::string& collection, Row& row) {
	const bool counts = !db.engine() || counted++ % trimEvery == 0; // a question of its own, to a database elsewhere
	if(counts && rowCount(collection) >= Limits::records)
		throw DataError("limit", std::format("{}: at most {} records", collection, Limits::records));
	const bool placed = row.sequence > 0 && !taken(row.sequence);
	const Prepared write(*this, placed ? "INSERT INTO records(collection, id, created, updated, body, seq) "
	                                     "VALUES(?1, ?2, ?3, ?4, ?5, ?6)"
	                                   : "INSERT INTO records(collection, id, created, updated, body) "
	                                     "VALUES(?1, ?2, ?3, ?4, ?5)" +
	                                         db.dialect().givingBack("seq"));
	write->bind(1, collection).bind(2, row.id).bind(3, row.created).bind(4, row.updated);
	write->bind(5, (newer.empty() ? row.body : fitNewer(collection, row.body)).dump());
	if(placed) write->bind(6, row.sequence).run();
	else row.sequence = numbered(*write);
	touch(collection, row.id, true);
	touches.back().made = true;
}

std::int64_t Store::Impl::numbered(sql::Statement& write) const {
	const std::int64_t given = write.step() ? write.integer(0) : 0;
	write.reset();
	return given > 0 ? given : db.lastRow();
}

void Store::Impl::deleteRow(const std::string& collection, const std::string& id) {
	const Prepared write(*this, "DELETE FROM records WHERE collection = ?1 AND id = ?2");
	write->bind(1, collection).bind(2, id).run();
	touch(collection, id, true);
}

std::size_t Store::Impl::rowCount(const std::string& collection) {
	const Prepared read(*this, "SELECT COUNT(*) FROM records WHERE collection = ?1");
	read->bind(1, collection);
	return read->step() ? static_cast<std::size_t>(read->integer(0)) : 0;
}

Record Store::Impl::recordOf(const Model& model, Row row) {
	Record record{std::move(row.id), row.created, row.updated, json::object()};
	for(const std::string& name : model.order)
		if(const auto it = row.body.find(name); it != row.body.end()) record.fields[name] = std::move(*it);
	return record;
}

json Store::Impl::recordJson(const Model& model, Row row) {
	json value = json::object();
	value["id"] = std::move(row.id);
	value["created"] = row.created;
	value["updated"] = row.updated;
	for(const std::string& name : model.order)
		if(const auto it = row.body.find(name); it != row.body.end()) value[name] = std::move(*it);
	return value;
}

Row Store::Impl::rowAt(const sql::Statement& read) {
	return {read.integer(0), read.text(1), read.integer(2), read.integer(3), storedObject(read.textView(4))};
}

void Store::Impl::checkLinks(const Model& model, const json& fields, const std::string& id, const std::string& where) {
	for(const auto& [name, field] : model.fields) {
		const auto value = fields.find(name);
		if(value == fields.end()) continue;
		const Field* target = &field;
		const bool list = field.type == FieldType::List;
		if(list) target = field.of.get();
		if(target->type == FieldType::Reference) {
			const json ids = list ? *value : json::array({*value});
			for(const json& referred : ids)
				if(!row(target->to, referred.get<std::string>()))
					throw DataError("reference", std::format("{}: no record '{}' in '{}'", placeOf(where, name),
					                                         referred.get<std::string>(), target->to));
		}
		if(field.unique) {
			const sql::Dialect& dialect = db.dialect();
			const Prepared same(*this, "SELECT id FROM records WHERE collection = ?1 AND " +
			                               dialect.compare(dialect.field("body", "?2"), "=", "?3") +
			                               " AND id != ?4 LIMIT 1");
			same->bind(1, model.name).bind(2, "$." + name).bindValue(3, *value).bind(4, id);
			if(same->step())
				throw DataError("unique", std::format("{}: '{}' already has {}", placeOf(where, name), same->text(0),
				                                      value->dump()));
		}
	}
}

void Store::Impl::releaseReferences(const std::string& collection, const std::string& id, const std::string& author,
                                    std::set<std::string>& touched) {
	const std::string where = collection + "[" + id + "]";
	for(const auto& [name, model] : models)
		for(const auto& [fieldName, field] : model.fields)
			if(releaseReference(*this, {name, fieldName, field}, collection, id, author, where)) touched.insert(name);
}

std::string Store::Impl::nextId(const std::string& collection) {
	const Prepared read(*this, "SELECT nextId FROM collections WHERE name = ?1");
	read->bind(1, collection);
	std::int64_t next = read->step() ? read->integer(0) : 1;
	read->reset();
	while(row(collection, idPrefix + std::to_string(next))) ++next;
	const Prepared write(*this, "UPDATE collections SET nextId = ?1 WHERE name = ?2");
	write->bind(1, next + 1).bind(2, collection).run();
	return idPrefix + std::to_string(next);
}

/* Store */

Store::Store(std::filesystem::path file) : impl_(std::make_unique<Impl>(std::move(file))) {}

Store::Store(const sql::Engine& /*engine*/, std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

Store Store::over(std::shared_ptr<sql::Engine> engine) {
	const sql::Engine& connection = *engine;
	return {connection, std::make_unique<Impl>(std::move(engine))};
}

Store::~Store() = default;

const std::filesystem::path& Store::file() const noexcept { return impl_->file; }

void Store::setEvaluator(Evaluator evaluate) { impl_->evaluate = std::move(evaluate); }

void Store::setClock(std::function<std::int64_t()> clock) { impl_->clock = clock ? std::move(clock) : systemNow; }

void Store::setIdPrefix(const std::string& prefix) {
	if(prefix.empty() || (prefix.size() <= 32 && isRecordId(prefix))) impl_->idPrefix = prefix;
}

const Models& Store::models() const noexcept { return impl_->models; }

std::uint64_t Store::changes() const noexcept { return impl_->changes; }

std::int64_t Store::waited() const noexcept {
	const sql::Engine* const engine = impl_->db.engine();
	return engine ? engine->waited() : 0;
}

void Store::notify(const std::string& collection) {
	++impl_->changes;
	if(impl_->holding) impl_->held.insert(collection); // a Unit tells once it is kept
	else onChange.emit(collection);
}

bool Store::differs(const json& section) const {
	return (section.is_null() ? json::object() : section) != impl_->section;
}

Record Store::insert(const std::string& collection, const json& fields, const std::string& author) {
	Impl& impl = *impl_;
	const std::string where = collection + "[new]";
	const Model& model = impl.modelOf(collection, where);
	if(!fields.is_object()) throw DataError("invalid", where + ": expected a record: an object of fields");
	json declared = validateRecord(model, fields, where);
	sql::Transaction transaction(impl.db, sql::Holds::Records);
	std::string id;
	if(const auto given = fields.find("id"); given != fields.end() && !given->is_null()) {
		if(!given->is_string() || !isRecordId(given->get<std::string>()))
			throw DataError("invalid", where + ".id: expected letters, digits, - and _ (at most 64)");
		id = given->get<std::string>();
		if(impl.row(collection, id)) throw DataError("unique", collection + ": a record '" + id + "' is there already");
	} else {
		id = impl.nextId(collection);
	}
	impl.checkLinks(model, declared, id, collection + "[" + id + "]");
	const std::int64_t now = impl.clock();
	Row row{0, id, now, now, std::move(declared)};
	impl.insertRow(collection, row);
	impl.journal(author, "insert", collection, id, row.sequence, nullptr, rowJson(row));
	transaction.commit();
	notify(collection);
	return Impl::recordOf(model, std::move(row));
}

Record Store::update(const std::string& collection, const std::string& id, const json& changes,
                     const std::string& author) {
	Impl& impl = *impl_;
	const std::string where = collection + "[" + id + "]";
	const Model& model = impl.modelOf(collection, where);
	if(!changes.is_object()) throw DataError("invalid", where + ": expected the fields to change");
	std::optional<Row> row = impl.row(collection, id);
	if(!row) notFound(collection, id);
	const json before = rowJson(*row);
	json merged = Impl::recordOf(model, *row).fields;
	for(const auto& [name, value] : changes.items()) {
		if(isSystemField(name)) throw DataError("invalid", std::format("{}: the store gives it", placeOf(where, name)));
		if(value.is_null()) merged.erase(name);
		else merged[name] = value;
	}
	const json declared = validateRecord(model, merged, where);
	std::vector<std::string> written = {"updated"}; // what refresh() checks queries against
	for(const std::string& name : model.order) {
		const auto was = row->body.find(name);
		const auto now = declared.find(name);
		const bool had = was != row->body.end();
		if(had != (now != declared.end()) || (had && !sameValue(*was, *now))) written.push_back(name);
	}
	sql::Transaction transaction(impl.db, sql::Holds::Records);
	impl.checkLinks(model, declared, id, where);
	for(const std::string& name : model.order) row->body.erase(name); // the undeclared ones stay, unread
	for(const auto& [name, value] : declared.items()) row->body[name] = value;
	row->updated = impl.clock();
	impl.writeBody(collection, *row, std::move(written));
	impl.journal(author, "update", collection, id, row->sequence, before, rowJson(*row));
	transaction.commit();
	notify(collection);
	return Impl::recordOf(model, std::move(*row));
}

void Store::remove(const std::string& collection, const std::string& id, const std::string& author) {
	Impl& impl = *impl_;
	const std::string where = collection + "[" + id + "]";
	(void)impl.modelOf(collection, where);
	const std::optional<Row> row = impl.row(collection, id);
	if(!row) notFound(collection, id);
	sql::Transaction transaction(impl.db, sql::Holds::Records);
	std::set<std::string> touched = {collection};
	impl.releaseReferences(collection, id, author, touched);
	impl.deleteRow(collection, id);
	impl.journal(author, "delete", collection, id, row->sequence, rowJson(*row), nullptr);
	transaction.commit();
	for(const std::string& name : touched) notify(name);
}

std::optional<Record> Store::get(const std::string& collection, const std::string& id) const {
	const auto model = impl_->models.find(collection);
	if(model == impl_->models.end()) return std::nullopt;
	std::optional<Row> row = impl_->row(collection, id);
	if(!row) return std::nullopt;
	return Impl::recordOf(model->second, std::move(*row));
}

std::size_t Store::size(const std::string& collection) const { return impl_->rowCount(collection); }

json Store::outline() const {
	json outline = json::object();
	for(const auto& [name, model] : impl_->models) {
		json fields = json::object();
		for(const std::string& field : model.order) fields[field] = model.fields.at(field).written;
		outline[name] = {{"version", model.version}, {"count", impl_->rowCount(name)}, {"fields", fields}};
	}
	return outline;
}

/* LiveQuery */

LiveQuery::LiveQuery(Store& store, json query)
    : store_(store), query_(std::move(query)), results_(store_.run(query_, "query")), since_(store_.changes()) {
	from_ = query_["from"].get<std::string>();
	connection_ = store_.onChange.connect([this](const std::string& collection) {
		if(collection != from_) return;
		bool differs = false;
		try {
			differs = !store_.refresh(query_, results_, since_, "query").empty();
		} catch(const DataError& error) {
			if(error.code() == "check") throw;   // verify mode: a difference is the test's to see
			differs = results_ != json::array(); // its collection is gone from the models
			results_ = json::array();
		}
		since_ = store_.changes();
		if(differs) onResults.emit(results_);
	});
}

LiveQuery::~LiveQuery() { store_.onChange.disconnect(connection_); }

/* Reports */

bool FollowReport::ok() const noexcept {
	return std::ranges::all_of(collections, [](const CollectionReport& c) { return c.failed == 0; });
}

std::size_t FollowReport::changed() const noexcept {
	std::size_t total = 0;
	for(const CollectionReport& c : collections) total += c.changed;
	return total;
}

std::string FollowReport::text() const {
	std::string text;
	for(const CollectionReport& c : collections) {
		if(c.action == "none") continue;
		std::string line = c.collection + ": ";
		if(c.action == "create") line += std::format("a new collection with {} records", c.seeded);
		else if(c.action == "check") line += std::format("{} records checked against the new model", c.records);
		else
			line += std::format("{} of {} records {} ({} to {})", c.changed, c.records,
			                    c.action == "revert" ? "revert" : "migrate", c.from, c.to);
		if(c.archived) line += std::format(", {} archived", c.archived);
		if(c.restoredArchive) line += ", the archive restored";
		if(c.failed) {
			line += std::format(", {} fail", c.failed);
			for(std::size_t i = 0; i < c.failures.size() && i < 3; ++i) line += (i ? "; " : ": ") + c.failures[i];
		}
		text += (text.empty() ? "" : "; ") + line;
	}
	return text;
}

json FollowReport::toJson() const {
	json list = json::array();
	for(const CollectionReport& c : collections)
		list.push_back({{"collection", c.collection},
		                {"action", c.action},
		                {"from", c.from},
		                {"to", c.to},
		                {"records", c.records},
		                {"changed", c.changed},
		                {"failed", c.failed},
		                {"archived", c.archived},
		                {"seeded", c.seeded},
		                {"destructive", c.destructive},
		                {"failures", c.failures}});
	return list;
}

void Store::keep(std::string_view name, const json& value) {
	const std::string key = "kept/" + std::string(name);
	if(value.is_null()) {
		sql::Statement(impl_->db, "DELETE FROM meta WHERE key = ?1").bind(1, key).run();
		return;
	}
	sql::Statement write(impl_->db, "INSERT INTO meta(key, value) VALUES(?1, ?2) "
	                                "ON CONFLICT(key) DO UPDATE SET value = excluded.value");
	write.bind(1, key).bind(2, value.dump()).run();
}

json Store::kept(std::string_view name) const {
	sql::Statement read(impl_->db, "SELECT value FROM meta WHERE key = ?1");
	read.bind(1, "kept/" + std::string(name));
	if(!read.step()) return nullptr;
	const json value = json::parse(read.textView(0), nullptr, false);
	return value.is_discarded() ? json() : value;
}

} // namespace affresco::data
