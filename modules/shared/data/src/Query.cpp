/// @file
/// Reading queries (Query.hpp).

#include "affresco/data/Query.hpp"
#include "Places.hpp"

#include <algorithm>
#include <format>

namespace affresco::data {

namespace {

/// Fails with an invalid query.
/// @param where The place.
/// @param message What is wrong.
[[noreturn]] void invalid(const std::string& where, const std::string& message) {
	throw DataError("invalid", where + ": " + message);
}

/// Checks that a field can be compared or sorted by.
/// @param model The collection's model.
/// @param field The field.
/// @param where Its place.
void expectField(const Model& model, const std::string& field, const std::string& where) {
	if(isSystemField(field)) return;
	if(!model.fields.contains(field))
		throw DataError("model", where + ": '" + model.name + "' has no field '" + field + "'");
	const FieldType type = model.fields.at(field).type;
	if(type == FieldType::Object || type == FieldType::Map) invalid(where, "an object or map field can't be compared");
}

/// What is said of a comparison there is none of. @param op It. @return The message.
std::string unknownComparison(const std::string& op) {
	return "unknown comparison '" + op + "' (==, !=, <, <=, >, >=, in, contains, startsWith)";
}

/// Reads one comparison of a field.
/// @param model The collection's model.
/// @param field The field.
/// @param op The operator.
/// @param compared The value compared with.
/// @param place The field's place.
/// @return The condition.
Condition conditionOf(const Model& model, const std::string& field, std::string op, json compared,
                      const std::string& place) {
	if(op == "none") {
		if(!compared.is_array() || compared.size() > 1000) invalid(place, R"("none" takes a list of at most 1000)");
		return {field, std::move(op), std::move(compared)};
	}
	if(!std::ranges::contains(conditionOperators(), op)) invalid(place, unknownComparison(op));
	const bool in = op == "in";
	if(compared.is_structured() && !in) invalid(place, "expected a single value");
	if(in && (!compared.is_array() || compared.size() > 1000)) invalid(place, R"("in" takes a list of at most 1000)");
	const bool list = model.fields.contains(field) && model.fields.at(field).type == FieldType::List;
	const bool textual = op == "startsWith" || (op == "contains" && !list);
	if(textual && !compared.is_string()) invalid(place, R"(")" + op + R"(" takes a text)");
	return {field, std::move(op), std::move(compared)};
}

/// What reading a filter needs to know besides its place.
struct Reading {
	const Models& models;     ///< The models, to follow references.
	Reach reach = Reach::Own; ///< What conditions may read.
	std::size_t count = 0;    ///< Conditions so far.

	/// How deep filters nest at most. @return It.
	[[nodiscard]] int depth() const noexcept { return reach == Reach::Own ? 4 : 16; }
	/// How many conditions there may be. @return It.
	[[nodiscard]] std::size_t conditions() const noexcept {
		return reach == Reach::Own ? Limits::conditions : Limits::conditions * 8; // the rules' come on top
	}
};

Filter parseFilter(const json& where, const Model& model, const std::string& place, Reading& reading, int depth);

/// Reads a filter's "any" (groups of filters, one of which must hold) or "all".
/// @param value The list.
/// @param model The collection's model.
/// @param place Its place.
/// @param reading What was read so far.
/// @param depth Filters inside filters so far.
/// @return The group.
std::vector<Filter> parseAny(const json& value, const Model& model, const std::string& place, Reading& reading,
                             int depth) {
	if(!value.is_array() || value.empty()) invalid(place, "expected a list of filters");
	std::vector<Filter> group;
	group.reserve(value.size());
	for(std::size_t i = 0; i < value.size(); ++i)
		group.push_back(parseFilter(value[i], model, std::format("{}[{}]", place, i), reading, depth + 1));
	return group;
}

/// A condition's field followed through references, as "order.table" says.
struct Followed {
	const Model* model;                                       ///< The model that has the field.
	std::string field;                                        ///< The field.
	std::vector<std::pair<std::string, std::string>> through; ///< The references on the way.
};

/// Follows a condition's field to the model that has it.
/// @param model The collection's model.
/// @param field The field, or a path through references.
/// @param reading What may be read.
/// @param place Its place.
/// @return Where it leads.
Followed follow(const Model& model, const std::string& field, const Reading& reading, const std::string& place) {
	Followed at{&model, field, {}};
	if(reading.reach == Reach::Own) return at;
	for(std::size_t dot = at.field.find('.'); dot != std::string::npos; dot = at.field.find('.')) {
		const std::string reference = at.field.substr(0, dot);
		const auto found = at.model->fields.find(reference);
		if(found == at.model->fields.end() || found->second.type != FieldType::Reference)
			throw DataError("model", std::format("{}: '{}' is no reference of '{}'", place, reference, at.model->name));
		if(at.through.size() == 4) invalid(place, "at most 4 references are followed");
		at.through.emplace_back(reference, found->second.to);
		at.model = &reading.models.at(found->second.to);
		at.field.erase(0, dot + 1);
	}
	return at;
}

/// Reads a filter.
/// @param where The filter: field -> value or {op: value}, and "any": [filters].
/// @param model The collection's model.
/// @param place Its place.
/// @param reading What was read so far.
/// @param depth Filters inside filters so far.
/// @return The filter.
Filter parseFilter(const json& where, const Model& model, const std::string& place, Reading& reading, int depth) {
	if(depth > reading.depth()) invalid(place, std::format(R"("any" nests at most {} deep)", reading.depth()));
	if(!where.is_object()) invalid(place, R"(expected an object: field -> value, or field -> {"op": value})");
	Filter filter;
	for(const auto& [field, value] : where.items()) {
		if(field == "any") {
			filter.any.push_back(parseAny(value, model, placeOf(place, "any"), reading, depth));
			continue;
		}
		if(field == "all" && reading.reach == Reach::References) {
			for(Filter& inner : parseAny(value, model, placeOf(place, "all"), reading, depth))
				filter.any.push_back({std::move(inner)}); // a group of one: it must hold
			continue;
		}
		const Followed at = follow(model, field, reading, placeOf(place, field));
		expectField(*at.model, at.field, placeOf(place, field));
		const json comparisons = value.is_object() && !value.empty() ? value : json{{"==", value}};
		for(const auto& [op, compared] : comparisons.items()) {
			if(++reading.count > reading.conditions())
				invalid(place, std::format("at most {} conditions", reading.conditions()));
			if(op == "none" && reading.reach == Reach::Own) invalid(placeOf(place, field), unknownComparison(op));
			filter.all.push_back(conditionOf(*at.model, at.field, op, compared, placeOf(place, field)));
			filter.all.back().through = at.through;
		}
	}
	return filter;
}

/// Reads a query's "sort": one key or a list of them.
/// @param sort The value.
/// @param model The collection's model.
/// @param where Its place.
/// @return The keys.
std::vector<SortKey> parseSort(const json& sort, const Model& model, const std::string& where);

/// Reads a sort key.
/// @param key "title", or {"field": "title", "descending": true}.
/// @param model The collection's model.
/// @param where Its place.
/// @return The key.
SortKey parseSortKey(const json& key, const Model& model, const std::string& where) {
	SortKey sort;
	if(key.is_string()) {
		sort.field = key.get<std::string>();
	} else if(key.is_object() && key.contains("field") && key["field"].is_string()) {
		sort.field = key["field"].get<std::string>();
		if(key.contains("descending"))
			sort.descending = expect::boolean(key["descending"], placeOf(where, "descending"));
	} else {
		invalid(where, R"(expected a field's name, or {"field", "descending"})");
	}
	expectField(model, sort.field, where);
	return sort;
}

std::vector<SortKey> parseSort(const json& sort, const Model& model, const std::string& where) {
	const json keys = sort.is_array() ? sort : json::array({sort});
	if(keys.size() > 8) invalid(where, "at most 8 sort keys");
	std::vector<SortKey> read;
	read.reserve(keys.size());
	for(std::size_t i = 0; i < keys.size(); ++i)
		read.push_back(parseSortKey(keys[i], model, std::format("{}[{}]", where, i)));
	return read;
}

/// Reads a count that may be null (the default).
/// @param value The value.
/// @param fallback The default.
/// @param where Its place.
/// @return The count.
std::size_t countOr(const json& value, std::size_t fallback, const std::string& where) {
	if(value.is_null()) return fallback;
	if(!value.is_number() || value.get<double>() < 0) invalid(where, "expected a whole number from 0");
	return static_cast<std::size_t>(std::min(value.get<double>(), 1e15));
}

} // namespace

const std::vector<std::string>& conditionOperators() {
	static const std::vector<std::string> ops = {"==", "!=", "<", "<=", ">", ">=", "in", "contains", "startsWith"};
	return ops;
}

Query parseQuery(const json& query, const Models& models, const std::string& where, Reach reach) {
	static constexpr std::array<std::string_view, 7> keys = {"from",   "where", "sort", "limit",
	                                                         "offset", "count", "note"};
	if(!query.is_object()) invalid(where, R"(expected {"from", "where", "sort", "limit", "offset", "count"})");
	for(const auto& [key, value] : query.items())
		if(!std::ranges::contains(keys, key)) invalid(placeOf(where, key), "unknown key");
	Query read;
	const json from = query.value("from", json());
	if(!from.is_string()) invalid(placeOf(where, "from"), "expected a collection's name");
	read.from = from.get<std::string>();
	const auto model = models.find(read.from);
	if(model == models.end())
		throw DataError("model", where + ".from: no collection '" + read.from + R"(' in "models")");
	Reading reading{models, reach};
	if(const json filter = query.value("where", json()); !filter.is_null())
		read.where = parseFilter(filter, model->second, placeOf(where, "where"), reading, 0);
	if(const json sort = query.value("sort", json()); !sort.is_null())
		read.sort = parseSort(sort, model->second, placeOf(where, "sort"));
	read.limit = std::min(countOr(query.value("limit", json()), Limits::queryResults, placeOf(where, "limit")),
	                      Limits::queryResults);
	read.offset = countOr(query.value("offset", json()), 0, placeOf(where, "offset"));
	if(query.contains("count")) read.count = expect::boolean(query["count"], placeOf(where, "count"));
	return read;
}

} // namespace affresco::data
