/// @file
/// @brief Expression functions: lists, objects and their parts (len, concat, join, slice, contains, keys, merge, ...).

#include "ExpressionFunctions.hpp"

#include <algorithm>
#include <array>

namespace affresco::format::detail {
namespace {

/// @brief `length(x)`: a text's bytes, a list's items, an object's fields; 0 for null.
/// @param call [x].
/// @return The length.
Value length(const Call& call) {
	const Value& value = call[0];
	if(value.isText()) return Value::fromInteger(static_cast<std::int64_t>(value.text().size()));
	if(value.isList() || value.isObject()) return Value::fromInteger(static_cast<std::int64_t>(value.size()));
	if(value.isNull()) return Value::fromInteger(0);
	call.fail("expected a string, a list or an object");
}

/// @brief `concat(a, b, ...)`: lists joined into one if all are lists, else texts joined.
/// @param call The parts.
/// @return The list or the text.
Value concat(const Call& call) {
	if(std::ranges::all_of(call.values(), &Value::isList)) {
		std::vector<Value> items;
		for(const Value& part : call.values())
			for(std::size_t i = 0; i < part.size(); ++i) items.push_back(part.item(i));
		return Value::fromList(std::move(items));
	}
	std::string result;
	for(const Value& part : call.values()) call.appendText(result, part.toText());
	return Value::fromText(std::move(result));
}

/// @brief `flat(list)`: the items of a list of lists in one list, one level deep, so a map that gives a list per item
/// (the matches of each file) becomes one list to repeat over. Items that aren't lists are kept as they are.
/// @param call [list].
/// @return The list.
Value flat(const Call& call) {
	const Value& value = call[0];
	if(!value.isList()) call.fail("expected a list");
	std::vector<Value> items;
	for(std::size_t i = 0; i < value.size(); ++i) {
		const Value& part = value.item(i);
		if(!part.isList()) {
			items.push_back(part);
			continue;
		}
		for(std::size_t j = 0; j < part.size(); ++j) items.push_back(part.item(j));
	}
	return Value::fromList(std::move(items));
}

/// @brief `join(list, separator)`: the items as text, e.g. "#board, /state/cards". Separators go between texts
/// written so far and the next item, so empty items at the start add none.
/// @param call [list, separator].
/// @return The text.
Value join(const Call& call) {
	if(!call[0].isList()) call.fail("expected a list first");
	const std::string separator = call[1].toText();
	std::string result;
	for(std::size_t i = 0; i < call[0].size(); ++i) {
		if(!result.empty()) call.appendText(result, separator);
		call.appendText(result, call[0].item(i).toText());
	}
	return Value::fromText(std::move(result));
}

/// @brief `slice(list or text, from, to?)`: negative positions count from the end; a text is cut by bytes.
/// @param call [list or text, from, to?].
/// @return The part.
Value slice(const Call& call) {
	const Value& whole = call[0];
	const auto size = static_cast<std::int64_t>(whole.isText()   ? whole.text().size()
	                                            : whole.isList() ? whole.size()
	                                                             : 0);
	const auto position = [&](std::size_t argument) {
		std::int64_t i = saturated(call.number(argument));
		if(i < 0) i += size;
		return std::clamp<std::int64_t>(i, 0, size);
	};
	const std::int64_t from = position(1), to = call.size() > 2 ? position(2) : size;
	if(whole.isText())
		return to > from ? Value::fromText(
		                       whole.text().substr(static_cast<std::size_t>(from), static_cast<std::size_t>(to - from)))
		                 : Value::fromText(std::string_view());
	if(!whole.isList()) call.fail("expected a list or a text first");
	std::vector<Value> items;
	for(std::int64_t i = from; i < to; ++i) items.push_back(whole.item(static_cast<std::size_t>(i)));
	return Value::fromList(std::move(items));
}

/// @brief Finds a part: a text in a text (its byte position), a value in a list, a key in an object (0).
/// @param call [where, what].
/// @return Its position, or -1.
std::int64_t position(const Call& call) {
	const Value& where = call[0];
	const Value& what = call[1];
	if(where.isText()) { // a text read where it is; another value as its text
		const std::size_t i = what.isText() ? where.text().find(what.text()) : where.text().find(what.toText());
		return i == std::string_view::npos ? -1 : static_cast<std::int64_t>(i);
	}
	if(where.isList()) {
		for(std::size_t i = 0; i < where.size(); ++i)
			if(where.item(i) == what) return static_cast<std::int64_t>(i);
		return -1;
	}
	if(where.isObject()) return (what.isText() ? where.member(what.text()) : where.member(what.toText())) ? 0 : -1;
	return -1;
}

/// @brief `contains(list, text or object, value)`.
/// @param call [where, what].
/// @return Whether it is there.
Value contains(const Call& call) { return Value::fromBoolean(position(call) >= 0); }

/// @brief `indexOf(list or text, value)`.
/// @param call [where, what].
/// @return Its position, or -1.
Value indexOf(const Call& call) { return Value::fromInteger(position(call)); }

/// @brief `keys(object)`.
/// @param call [object].
/// @return Its keys in order ([] for anything else).
Value keys(const Call& call) {
	const Value& object = call[0];
	const std::size_t size = object.isObject() ? object.size() : 0;
	std::vector<Value> result;
	result.reserve(size);
	for(std::size_t i = 0; i < size; ++i) result.push_back(Value::fromText(object.keyAt(i)));
	return Value::fromList(std::move(result));
}

/// @brief `values(object)`.
/// @param call [object].
/// @return Its values, by key ([] for anything else).
Value values(const Call& call) {
	const Value& object = call[0];
	const std::size_t size = object.isObject() ? object.size() : 0;
	std::vector<Value> result;
	result.reserve(size);
	for(std::size_t i = 0; i < size; ++i) result.push_back(object.valueAt(i));
	return Value::fromList(std::move(result));
}

/// @brief `entries(object)`: `{a: 1}` gives `[{key: "a", value: 1}]`, to repeat over an object.
/// @param call [object].
/// @return The entries ([] for anything else).
Value entries(const Call& call) {
	const Value& object = call[0];
	const std::size_t size = object.isObject() ? object.size() : 0;
	std::vector<Value> result;
	result.reserve(size);
	for(std::size_t i = 0; i < size; ++i)
		result.push_back(Value::fromObject({{"key", Value::fromText(object.keyAt(i))}, {"value", object.valueAt(i)}}));
	return Value::fromList(std::move(result));
}

/// @brief `fromEntries(list)`: an object from `{key, value}` items, what entries() gives (later keys win), e.g. to
/// set a key an expression names: `merge(notes, fromEntries([{key: day, value: text}]))`.
/// @param call [list].
/// @return The object.
Value fromEntries(const Call& call) {
	const Value& list = call[0];
	if(!list.isList()) call.fail("expected a list of {key, value}");
	std::vector<Value::Field> fields;
	fields.reserve(list.size());
	for(std::size_t i = 0; i < list.size(); ++i) {
		const Value item = list.item(i);
		const std::optional<Value> key = item.isObject() ? item.member("key") : std::nullopt;
		if(!key || !(key->isText() || key->isNumber())) call.fail("expected items {key, value}, the key a text");
		const std::optional<Value> value = item.member("value");
		fields.push_back({key->isText() ? std::string(key->text()) : key->toText(), value.value_or(Value())});
	}
	return Value::fromObject(std::move(fields));
}

/// @brief `merge(a, b, ...)`: objects, later keys win; null is skipped.
/// @param call The objects.
/// @return The merged object.
Value merge(const Call& call) {
	std::vector<Value::Field> fields;
	for(const Value& part : call.values()) {
		if(part.isNull()) continue;
		if(!part.isObject()) call.fail("expected objects");
		for(std::size_t i = 0; i < part.size(); ++i) fields.push_back({std::string(part.keyAt(i)), part.valueAt(i)});
	}
	return Value::fromObject(std::move(fields)); // of equal keys, the later stays
}

/// @brief `reverse(list or text)`: a text by characters, so "é" stays whole.
/// @param call [list or text].
/// @return It reversed.
Value reverse(const Call& call) {
	const Value& value = call[0];
	if(value.isText()) {
		const std::string_view text = value.text();
		std::string result(text.size(), '\0');
		for(std::size_t i = 0; i < text.size();) {
			const std::size_t size = std::min(utf8CharacterSize(static_cast<unsigned char>(text[i])), text.size() - i);
			text.copy(result.data() + (text.size() - i - size), size, i);
			i += size;
		}
		return Value::fromText(std::move(result));
	}
	if(!value.isList()) call.fail("expected a list");
	std::vector<Value> items;
	items.reserve(value.size());
	for(std::size_t i = value.size(); i > 0; --i) items.push_back(value.item(i - 1));
	return Value::fromList(std::move(items));
}

/// @brief `range(n)`: 0, 1, ... n - 1.
/// @param call [n].
/// @return The list.
Value range(const Call& call) {
	const std::int64_t n = saturated(call.number(0));
	if(n > 10000) call.fail("range too long");
	std::vector<Value> items;
	items.reserve(static_cast<std::size_t>(std::max<std::int64_t>(n, 0)));
	for(std::int64_t i = 0; i < n; ++i) items.push_back(Value::fromInteger(i));
	return Value::fromList(std::move(items));
}

/// @brief The table.
constexpr auto table = std::to_array<Function>({
    {.name = "length",
	 .arguments = "value",
	 .about = "A text's bytes, a list's items, an object's fields; 0 for null",
	 .takes = Takes::One,
	 .apply = length},
    {.name = "concat",
	 .arguments = "a, b, ...",
	 .about = "Lists joined into one, or else texts joined",
	 .apply = concat},
    {.name = "flat",
	 .arguments = "list",
	 .about = "A list of lists as one list, one level deep",
	 .takes = Takes::One,
	 .apply = flat},
    {.name = "join",
	 .arguments = "list, separator",
	 .about = "The items as text, with the separator between them",
	 .fewest = 2,
	 .most = 2,
	 .apply = join},
    {.name = "slice",
	 .arguments = "list or text, from, to?",
	 .about = "The part from one position to another (negative counts from the end)",
	 .fewest = 2,
	 .most = 3,
	 .apply = slice},
    {.name = "contains",
	 .arguments = "list or text or object, value",
	 .about = "Whether the list holds the value, the text holds the text, or the object has the key",
	 .fewest = 2,
	 .most = 2,
	 .apply = contains},
    {.name = "indexOf",
	 .arguments = "list or text, value",
	 .about = "Where the value is, or -1",
	 .fewest = 2,
	 .most = 2,
	 .apply = indexOf},
    {.name = "keys", .arguments = "object", .about = "The object's keys", .takes = Takes::One, .apply = keys},
    {.name = "values", .arguments = "object", .about = "The object's values", .takes = Takes::One, .apply = values},
    {.name = "entries",
	 .arguments = "object",
	 .about = "The object's fields as {key, value} objects, to repeat over",
	 .takes = Takes::One,
	 .apply = entries},
    {.name = "fromEntries",
	 .arguments = "list",
	 .about = "An object from {key, value} items, as entries() gives them; later keys win",
	 .takes = Takes::One,
	 .apply = fromEntries},
    {.name = "merge", .arguments = "a, b, ...", .about = "The objects merged; later keys win", .apply = merge},
    {.name = "reverse",
	 .arguments = "list or text",
	 .about = "The items, or the characters, in reverse order",
	 .takes = Takes::One,
	 .apply = reverse},
    {.name = "range",
	 .arguments = "count",
	 .about = "0, 1, ... count - 1",
	 .takes = Takes::One,
	 .apply = range,
	 .remark = "count up to 10000"},
});

} // namespace

std::span<const Function> listFunctions() { return table; }

} // namespace affresco::format::detail
