/// @file
/// The types a contract writes (Types.hpp).

#include "Types.hpp"

#include "affresco/contract/Contract.hpp"

#include <algorithm>
#include <array>
#include <initializer_list>

namespace affresco::contract {

namespace {

/// The types there are: a model's, and a file.
constexpr auto kinds = std::to_array<std::string_view>({"string", "number", "integer", "boolean", "date", "dateTime",
                                                        "enum", "reference", "list", "object", "map", "file"});
constexpr std::size_t enumValues = 1024; ///< The values of one enum.

/// Checks that some keys, where they are given, are of a kind. @param type The type. @param where Its place.
/// @param keys The keys. @param fits Whether a value is. @param what What they must be.
void expect(const json& type, const std::string& where, std::initializer_list<const char*> keys,
            bool (*fits)(const json& value), const char* what) {
	for(const char* key : keys)
		if(const auto found = type.find(key); found != type.end() && !fits(*found))
			wrong(where + "." + key, std::string("expected ") + what);
}

/// Checks an enum's values. @param type The type. @param where Its place.
void checkValues(const json& type, const std::string& where) {
	const json values = type.value("values", json());
	const bool texts = values.is_array() && !values.empty() && values.size() <= enumValues &&
	                   std::ranges::all_of(values, [](const json& one) { return one.is_string(); });
	if(!texts) wrong(where + ".values", "expected a list of texts");
}

/// Checks what a type holds: an enum's values, a list's or a map's own type, an object's fields. It is checked whatever
/// the type is called, as two contracts are compared by what their types hold.
/// @param type The type. @param where Its place. @param depth How deep it is. @param count The names so far.
void checkHeld(const json& type, const std::string& where, int depth, std::size_t& count) {
	const std::string kind = kindOf(type);
	if(kind == "enum" || type.contains("values")) checkValues(type, where);
	if(kind == "list" || kind == "map" || type.contains("of"))
		checkType(type.value("of", json()), where + ".of", depth + 1, count);
	if(kind != "object" && !type.contains("fields")) return;
	const json fields = type.value("fields", json());
	if(!fields.is_object()) wrong(where + ".fields", "expected names and their types");
	for(const auto& [name, inner] : fields.items()) {
		countName(count, where);
		checkType(inner, std::string(where).append(".").append(name), depth + 1, count);
	}
}

} // namespace

void wrong(const std::string& where, const std::string& message) {
	throw DocumentError("contract: " + where + ": " + message);
}

void countName(std::size_t& count, const std::string& where) {
	if(++count > Limits::names) wrong(where, "a contract names at most " + std::to_string(Limits::names) + " things");
}

std::string kindOf(const json& type) {
	const auto kind = type.find("type");
	return kind != type.end() && kind->is_string() ? kind->get<std::string>() : "string";
}

bool flagOf(const json& type, const char* flag) {
	const auto found = type.find(flag);
	return found != type.end() && found->is_boolean() && found->get<bool>();
}

void checkType(const json& type, const std::string& where, int depth, std::size_t& count) {
	if(depth > Limits::depth) wrong(where, "types nest too deeply");
	if(!type.is_object() || !type.contains("type") || !std::ranges::contains(kinds, std::string_view(kindOf(type))) ||
	   !type["type"].is_string())
		wrong(where, "expected a type, (string)");
	expect(type, where, {"required", "private"}, [](const json& value) { return value.is_boolean(); }, "true or false");
	expect(type, where, {"description", "to"}, [](const json& value) { return value.is_string(); }, "a text");
	expect(type, where, {"minimum", "maximum"}, [](const json& value) { return value.is_number(); }, "a number");
	expect(
	    type, where, {"minLength", "maxLength", "minItems", "maxItems"},
	    [](const json& value) { return value.is_number_unsigned() || (value.is_number_integer() && value >= 0); },
	    "a whole number");
	if(kindOf(type) == "reference" && !type.contains("to")) wrong(where, "a reference says its model, :to");
	checkHeld(type, where, depth, count);
}

} // namespace affresco::contract
