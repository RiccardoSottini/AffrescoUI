/// @file
/// data::Store's reads: the query builder, query(), count(), run() and refresh(), which brings a query's
/// results up to date record by record from the touch log (Store.hpp).

#include "StoreImpl.hpp"

#include <algorithm>
#include <format>

namespace affresco::data {

namespace {

/// What a field's value is in SQL, appending its parameters: a column for the record's own fields, else
/// json_extract with the field's path bound.
/// @param field The field.
/// @param parameters The parameters so far.
/// @return The SQL.
std::string fieldSql(const std::string& field, json& parameters) {
	if(field == "id" || field == "created" || field == "updated") return field; // the column's constant name
	parameters.push_back("$." + field); // a name (letters, digits, _): the path is bound, never written into the SQL
	return std::format("json_extract(body, ?{})", parameters.size() + 1);
}

/// What a condition's field is in SQL: the record's own, or that of the record its references lead to, each found by
/// its id (nothing, NULL, where one is missing).
/// @param condition The condition.
/// @param parameters The parameters so far.
/// @return The SQL.
std::string conditionValueSql(const Condition& condition, json& parameters) {
	if(condition.through.empty()) return fieldSql(condition.field, parameters);
	std::string id;
	std::string table = "records";
	for(std::size_t i = 0; i < condition.through.size(); ++i) {
		parameters.push_back("$." + condition.through[i].first);
		const std::string next = std::format("json_extract({}.body, ?{})", table, parameters.size() + 1);
		id = i == 0 ? next : std::format("(SELECT {} FROM records {} WHERE {})", next, table, id);
		table = std::format("r{}", i + 1);
		parameters.push_back(condition.through[i].second);
		id = std::format("{0}.collection = ?{1} AND {0}.id = {2}", table, parameters.size() + 1, id);
	}
	std::string value = table + "." + condition.field;
	if(!isSystemField(condition.field)) {
		parameters.push_back("$." + condition.field);
		value = std::format("json_extract({}.body, ?{})", table, parameters.size() + 1);
	}
	return std::format("(SELECT {} FROM records {} WHERE {})", value, table, id);
}

/// Binds a value: appends it to the parameters.
/// @param value The value.
/// @param parameters The parameters so far.
/// @return Its place in the SQL, "?N".
std::string bound(json value, json& parameters) {
	parameters.push_back(std::move(value));
	return std::format("?{}", parameters.size() + 1);
}

/// A comparison of a field's value with a value, in SQL (a null compared with "==" or "!=" aside).
/// @param op The comparison.
/// @param value The field's value, in SQL.
/// @param operand The value it is compared with.
/// @param parameters The parameters so far.
/// @return The SQL.
/// @throws DataError "invalid" for an unknown comparison.
std::string comparisonSql(const std::string& op, const std::string& value, const json& operand, json& parameters) {
	if(op == "==") return value + " = " + bound(operand, parameters);
	if(op == "!=") return "(" + value + " IS NULL OR " + value + " != " + bound(operand, parameters) + ")";
	if(op == "in") return value + " IN (SELECT value FROM json_each(" + bound(operand, parameters) + "))";
	if(op == "contains") return "instr(" + value + ", " + bound(operand, parameters) + ") > 0";
	if(op == "startsWith") {
		const std::string start = bound(operand, parameters);
		return "substr(" + value + ", 1, length(" + start + ")) = " + start;
	}
	for(const char* constant :
	    {"<", "<=", ">", ">="}) // one of these, written from the constant, never from the document
		if(op == constant) return value + " " + constant + " " + bound(operand, parameters);
	throw DataError("invalid", "unknown comparison");
}

/// A condition in SQL.
/// @param condition The condition.
/// @param model The collection's model.
/// @param parameters The parameters so far.
/// @return The SQL.
std::string conditionSql(const Condition& condition, const Model& model, json& parameters) {
	const bool list =
	    model.fields.contains(condition.field) && model.fields.at(condition.field).type == FieldType::List;
	if(condition.op == "none") {
		const std::string items = conditionValueSql(condition, parameters);
		return "NOT EXISTS (SELECT 1 FROM json_each(" + items +
		       ") AS item WHERE item.value IN (SELECT value FROM json_each(" + bound(condition.value, parameters) +
		       ")))";
	}
	if(condition.op == "contains" && list && condition.through.empty()) {
		const std::string path = bound("$." + condition.field, parameters);
		return "EXISTS (SELECT 1 FROM json_each(body, " + path +
		       ") WHERE value = " + bound(condition.value, parameters) + ")";
	}
	const std::string value = conditionValueSql(condition, parameters);
	if(condition.value.is_null() && (condition.op == "==" || condition.op == "!="))
		return value + (condition.op == "==" ? " IS NULL" : " IS NOT NULL");
	return comparisonSql(condition.op, value, condition.value, parameters);
}

/// A filter in SQL.
/// @param filter The filter.
/// @param model The collection's model.
/// @param parameters The parameters so far.
/// @return The SQL ("1" for none).
std::string filterSql(const Filter& filter, const Model& model, json& parameters) {
	std::string sql;
	for(const Condition& condition : filter.all)
		sql += (sql.empty() ? "" : " AND ") + conditionSql(condition, model, parameters);
	for(const std::vector<Filter>& group : filter.any) {
		std::string either;
		for(const Filter& inner : group) either += (either.empty() ? "" : " OR ") + filterSql(inner, model, parameters);
		sql += (sql.empty() ? "(" : " AND (") + either + ")";
	}
	return sql.empty() ? "1" : "(" + sql + ")";
}

/// Binds a query's parameters: the collection first, then the others.
/// @param statement The statement.
/// @param collection The collection.
/// @param parameters The others.
void bindAll(sql::Statement& statement, const std::string& collection, const json& parameters) {
	statement.bind(1, collection);
	for(std::size_t i = 0; i < parameters.size(); ++i) statement.bindValue(static_cast<int>(i + 2), parameters[i]);
}

/// A field of a record's JSON, as a query reads it.
/// @param record The record.
/// @param field The field (its own or one the model declares).
/// @return Its value, or null if it has none.
const json& fieldOf(const json& record, const std::string& field) {
	static const json none;
	const auto value = record.find(field);
	return value == record.end() ? none : *value;
}

/// The fields a filter reads, appended.
/// @param filter The filter.
/// @param fields The fields so far.
void filterFields(const Filter& filter, std::vector<std::string>& fields) {
	for(const Condition& condition : filter.all) fields.push_back(condition.field);
	for(const std::vector<Filter>& group : filter.any)
		for(const Filter& inner : group) filterFields(inner, fields);
}

/// The statement reading a query's records, in its order and within its limit and offset.
/// @param query The query.
/// @param model Its collection's model.
/// @param parameters Takes the values to bind, from ?2.
/// @return The statement's text: its columns `seq, id, created, updated, body`.
std::string selectSql(const Query& query, const Model& model, json& parameters) {
	std::string text = "SELECT seq, id, created, updated, body FROM records WHERE collection = ?1 AND " +
	                   filterSql(query.where, model, parameters) + " ORDER BY ";
	for(const SortKey& key : query.sort)
		text += fieldSql(key.field, parameters) + (key.descending ? " DESC, " : " ASC, ");
	parameters.push_back(static_cast<std::int64_t>(std::min(query.limit, Limits::queryResults)));
	parameters.push_back(static_cast<std::int64_t>(std::min<std::size_t>(query.offset, 1u << 30)));
	text += std::format("seq LIMIT ?{} OFFSET ?{}", parameters.size(), parameters.size() + 1);
	return text;
}

/// A query's results read whole: what Store::run() gives.
/// @param store The store.
/// @param impl Its implementation.
/// @param query The query.
/// @return The records as JSON, each built once from its row, or their count.
json resultsOf(const Store& store, Store::Impl& impl, const Query& query) {
	if(query.count) return store.count(query);
	const Model& model = impl.modelOf(query.from, "query");
	json parameters = json::array();
	const Prepared read(impl, selectSql(query, model, parameters));
	bindAll(*read, query.from, parameters);
	json records = json::array();
	while(read->step()) records.push_back(Store::Impl::recordJson(model, Store::Impl::rowAt(*read)));
	return records;
}

/// A result's id: its "id" field, first in a store's records (looked for elsewhere too).
/// @param record The result.
/// @return The id, or nullptr if it has no "id" string.
const std::string* idOf(const json& record) {
	if(!record.is_object()) return nullptr;
	const json::object_t& fields = record.get_ref<const json::object_t&>();
	const auto first = fields.begin(); // where the store puts it: found without comparing every key
	const auto id = first != fields.end() && first->first == std::string_view("id") ? first : fields.find("id");
	return id == fields.end() ? nullptr : id->second.get_ptr<const std::string*>();
}

/// Whether two ids are the same, their last characters compared first (ids differ most there).
/// @param a One.
/// @param b The other.
/// @return true if they are equal.
bool sameId(const std::string& a, const std::string& b) noexcept {
	return a.size() == b.size() && (a.empty() || a.back() == b.back()) && a == b;
}

/// What refresh() does to results, record by record.
struct Edits {
	std::vector<std::pair<std::size_t, json>> replaced; ///< Places (before) and their records now.
	std::optional<std::size_t> removed;                 ///< A place (before) to take out.
	std::optional<json> appended;                       ///< A record to add at the end.
};

/// A place in no results: a record followed that isn't in them.
constexpr std::size_t nowhere = static_cast<std::size_t>(-1);

/// Where each record followed is in a query's results.
/// @param results The results (a list).
/// @param touched The records followed.
/// @return Their places (nowhere if not there), or std::nullopt if the results aren't a store's records.
std::optional<std::vector<std::size_t>> placesOf(const json& results,
                                                 const std::vector<Store::Impl::Touched>& touched) {
	std::vector<std::size_t> places(touched.size(), nowhere);
	for(std::size_t place = 0; place < results.size(); ++place) {
		const std::string* id = idOf(results[place]);
		if(!id) return std::nullopt;
		for(std::size_t i = 0; i < touched.size(); ++i)
			if(places[i] == nowhere && sameId(*id, touched[i].id)) {
				places[i] = place;
				break;
			}
	}
	return places;
}

/// A record followed as it is now, if the query matches it.
struct Now {
	json record;               ///< As the results hold records.
	std::int64_t sequence = 0; ///< Its place in the stored order.
};

/// Reads a record followed, if the query matches it now.
/// @param match The query's statement with `AND id = ?N` after its filter.
/// @param query The query.
/// @param model Its collection's model.
/// @param parameters The filter's values, from ?2.
/// @param id The record.
/// @return It, or std::nullopt if it isn't there or doesn't match.
std::optional<Now> nowOf(sql::Statement& match, const Query& query, const Model& model, const json& parameters,
                         const std::string& id) {
	bindAll(match, query.from, parameters);
	match.bind(static_cast<int>(parameters.size() + 2), id);
	std::optional<Now> now;
	if(match.step()) {
		Row row = Store::Impl::rowAt(match);
		const std::int64_t sequence = row.sequence;
		now = Now{Store::Impl::recordJson(model, std::move(row)), sequence};
	}
	match.reset();
	return now;
}

/// A query's results as refresh() follows the records written since, one by one.
struct Following {
	const Query& query;                ///< The query.
	const json& results;               ///< Its results then.
	bool complete = false;             ///< They hold every record that matched (no offset, fewer than the limit).
	std::vector<std::string> read;     ///< The fields its filter and order read.
	Edits edits;                       ///< What changes so far.
	std::int64_t appendedSequence = 0; ///< The stored sequence of the record appended.
};

/// Follows a record that is in the results.
/// @param following The results.
/// @param record The record's writes.
/// @param place Its place in them.
/// @param now It now, if the query matches it.
/// @return false if the results must be read whole.
bool followIn(Following& following, const Store::Impl::Touched& record, std::size_t place, std::optional<Now> now) {
	Edits& edits = following.edits;
	if(!now) { // out now
		if(!following.complete || edits.removed || edits.appended) return false;
		edits.removed = place;
		return true;
	}
	if(record.moved) return false; // stored again: its place in the order may differ
	const json& before = following.results[place];
	for(const SortKey& key : following.query.sort)
		if(!sameValue(fieldOf(before, key.field), fieldOf(now->record, key.field))) return false;
	if(now->record != before) edits.replaced.emplace_back(place, std::move(now->record));
	return true;
}

/// Follows a record that isn't in the results.
/// @param following The results.
/// @param record The record's writes.
/// @param now It now, if the query matches it.
/// @return false if the results must be read whole.
bool followOut(Following& following, const Store::Impl::Touched& record, std::optional<Now> now) {
	Edits& edits = following.edits;
	if(now) { // comes in: only at the end of records in the stored order
		if(!following.complete || !following.query.sort.empty() || edits.removed || edits.appended) return false;
		edits.appended = std::move(now->record);
		following.appendedSequence = now->sequence;
		return true;
	}
	if(following.complete) return true; // every record that matched was in them
	// It was out before if what the query reads of it didn't change
	if(record.all) return false;
	return std::ranges::none_of(record.fields,
	                            [&](const std::string& field) { return std::ranges::contains(following.read, field); });
}

/// Whether a record appended comes after the last of the results, in the stored order.
/// @param impl The store.
/// @param following The results.
/// @param places Where the records followed were in them.
/// @return true if it does.
bool appendsAfterLast(Store::Impl& impl, const Following& following, const std::vector<std::size_t>& places) {
	const json& results = following.results;
	if(results.empty()) return true;
	if(std::ranges::contains(places, results.size() - 1)) return false; // the last moved too
	const Prepared last(impl, "SELECT seq FROM records WHERE collection = ?1 AND id = ?2");
	last->bind(1, following.query.from).bind(2, results.back()["id"].get_ref<const std::string&>());
	return last->step() && last->integer(0) < following.appendedSequence;
}

/// Follows the records of a query's collection written since a change, one by one.
/// @param impl The store.
/// @param model The collection's model.
/// @param query The query (not a count).
/// @param results Its results at that change (a list).
/// @param since The change.
/// @return How the results change, or std::nullopt if the query must be read whole.
std::optional<Edits> editsOf(Store::Impl& impl, const Model& model, const Query& query, const json& results,
                             std::uint64_t since) {
	const std::optional<std::vector<Store::Impl::Touched>> touched = impl.touchedSince(query.from, since);
	if(!touched) return std::nullopt;
	if(touched->empty()) return Edits{};
	const std::optional<std::vector<std::size_t>> places = placesOf(results, *touched);
	if(!places) return std::nullopt; // not a store's records
	Following following{.query = query,
	                    .results = results,
	                    .complete = query.offset == 0 && results.size() < std::min(query.limit, Limits::queryResults),
	                    .read = {},
	                    .edits = {},
	                    .appendedSequence = 0};
	filterFields(query.where, following.read);
	for(const SortKey& key : query.sort) following.read.push_back(key.field);
	json parameters = json::array();
	std::string text = "SELECT seq, id, created, updated, body FROM records WHERE collection = ?1 AND " +
	                   filterSql(query.where, model, parameters);
	text += std::format(" AND id = ?{}", parameters.size() + 2); // the record's id is bound, as every value
	const Prepared match(impl, text);
	for(std::size_t i = 0; i < touched->size(); ++i) {
		const Store::Impl::Touched& record = (*touched)[i];
		std::optional<Now> now = nowOf(*match, query, model, parameters, record.id);
		const bool followed = (*places)[i] != nowhere ? followIn(following, record, (*places)[i], std::move(now))
		                                              : followOut(following, record, std::move(now));
		if(!followed) return std::nullopt;
	}
	if(following.edits.appended && !appendsAfterLast(impl, following, *places)) return std::nullopt;
	return std::move(following.edits);
}

} // namespace

/// Whether two values of a field are the same to a query: of one type and equal, lists and objects as text
/// (as SQL compares and sorts them).
/// @param a One.
/// @param b The other.
/// @return true if they are.
bool sameValue(const json& a, const json& b) {
	if(a.type() != b.type()) return false;
	return a.is_structured() ? a.dump() == b.dump() : a == b;
}

std::vector<Record> Store::query(const Query& query) const {
	const Model& model = impl_->modelOf(query.from, "query");
	json parameters = json::array();
	const Prepared read(*impl_, selectSql(query, model, parameters));
	bindAll(*read, query.from, parameters);
	std::vector<Record> records;
	while(read->step()) records.push_back(Impl::recordOf(model, Impl::rowAt(*read)));
	return records;
}

std::size_t Store::count(const Query& query) const {
	const Model& model = impl_->modelOf(query.from, "query");
	json parameters = json::array();
	const std::string text =
	    "SELECT COUNT(*) FROM records WHERE collection = ?1 AND " + filterSql(query.where, model, parameters);
	const Prepared read(*impl_, text);
	bindAll(*read, query.from, parameters);
	return read->step() ? static_cast<std::size_t>(read->integer(0)) : 0;
}

json Store::run(const json& query, const std::string& where) const {
	return resultsOf(*this, *impl_, parseQuery(query, impl_->models, where));
}

bool ResultChange::empty() const noexcept {
	return whole ? !differs : replaced.empty() && removed.empty() && inserted.empty();
}

ResultChange Store::refresh(const json& query, json& results, std::uint64_t since, const std::string& where) const {
	Impl& impl = *impl_;
	const Query parsed = parseQuery(query, impl.models, where);
	std::optional<Edits> edits;
	if(!parsed.count && results.is_array())
		edits = editsOf(impl, impl.modelOf(parsed.from, where), parsed, results, since);
	ResultChange change;
	if(!edits) {
		json now = resultsOf(*this, *impl_, parsed);
		change.whole = true;
		change.differs = now != results;
		results = std::move(now);
		return change;
	}
	const json before = impl.verify ? results : json(); // put back if the check refuses
	std::ranges::sort(edits->replaced, {}, &std::pair<std::size_t, json>::first);
	for(auto& [place, record] : edits->replaced) {
		results[place] = std::move(record);
		change.replaced.push_back(edits->removed && place > *edits->removed ? place - 1 : place);
	}
	if(edits->removed) {
		results.erase(*edits->removed);
		change.removed.push_back(*edits->removed);
	}
	if(edits->appended) {
		results.push_back(std::move(*edits->appended));
		change.inserted.push_back(results.size() - 1);
	}
	if(impl.verify && results != resultsOf(*this, *impl_, parsed)) {
		results = before;
		throw DataError("check", where + ": refresh check: the results differ from a full read");
	}
	return change;
}

} // namespace affresco::data
