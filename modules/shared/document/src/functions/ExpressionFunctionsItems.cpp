/// @file
/// Expression functions of a list and an expression evaluated once per item, which sees the item as `it` and
/// its position as `index`: filter, map, count, sum, find, some, every, sort, groupBy, distinct.

#include "ExpressionFunctions.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace affresco::format::detail {
namespace {

/// Evaluates the list, the first argument.
/// @param call [list, expression, ...].
/// @return The list, or std::nullopt if it is null (each function then gives its own empty result).
/// @throws DocumentError If it is neither a list nor null.
std::optional<Value> listOf(const Call& call) {
	Value list = call.evaluate(0);
	if(list.isNull()) return std::nullopt;
	if(!list.isList()) call.fail("expected a list, got " + list.dump());
	return list;
}

/// The expression's value for an item already read, or the item itself if there is no expression.
/// @param call [list, expression?, ...].
/// @param item The item.
/// @param index Its position.
/// @return The value.
Value valueFor(const Call& call, const Value& item, std::size_t index) {
	return call.size() < 2 ? item : call.evaluateFor(1, item, index);
}

/// The expression's value for one item, or the item itself if there is no expression.
/// @param call [list, expression?, ...].
/// @param list The list.
/// @param index The item's position.
/// @return The value.
Value each(const Call& call, const Value& list, std::size_t index) {
	const Value item = list.item(index);
	return valueFor(call, item, index);
}

/// `filter(list, condition)`.
/// @param call [list, condition].
/// @return The items for which it is true.
Value filter(const Call& call) {
	const std::optional<Value> list = listOf(call);
	std::vector<Value> result;
	for(std::size_t i = 0; list && i < list->size(); ++i) { // each item read once
		Value item = list->item(i);
		if(truthy(valueFor(call, item, i))) result.push_back(std::move(item));
	}
	return Value::fromList(std::move(result));
}

/// `map(list, expression)`.
/// @param call [list, expression].
/// @return Its value for every item.
Value map(const Call& call) {
	const std::optional<Value> list = listOf(call);
	std::vector<Value> result;
	if(list) result.reserve(list->size());
	for(std::size_t i = 0; list && i < list->size(); ++i) result.push_back(each(call, *list, i));
	return Value::fromList(std::move(result));
}

/// `count(list, condition?)`.
/// @param call [list, condition?].
/// @return How many items it is true for (all of them without one).
Value count(const Call& call) {
	const std::optional<Value> list = listOf(call);
	if(!list) return Value::fromInteger(0);
	if(call.size() < 2) return Value::fromInteger(static_cast<std::int64_t>(list->size()));
	std::int64_t n = 0;
	for(std::size_t i = 0; i < list->size(); ++i)
		if(truthy(each(call, *list, i))) ++n;
	return Value::fromInteger(n);
}

/// `sum(list, expression?)`.
/// @param call [list, expression?].
/// @return The sum of the expression's values (of the items without one).
Value sum(const Call& call) {
	const std::optional<Value> list = listOf(call);
	if(!list) return Value::fromInteger(0);
	double total = 0.0;
	bool integral = true;
	for(std::size_t i = 0; i < list->size(); ++i) {
		const Value value = each(call, *list, i);
		if(!value.isNumber()) call.fail("expected a number, got " + value.dump());
		total += value.number();
		integral = integral && value.isInteger();
	}
	return numeric(total, integral);
}

/// `find(list, condition)`.
/// @param call [list, condition].
/// @return The first item it is true for, or null.
Value find(const Call& call) {
	const std::optional<Value> list = listOf(call);
	for(std::size_t i = 0; list && i < list->size(); ++i) { // each item read once
		Value item = list->item(i);
		if(truthy(valueFor(call, item, i))) return item;
	}
	return {};
}

/// `some(list, condition)` or `every(list, condition)`.
/// @param call [list, condition].
/// @param some true for some, false for every.
/// @return Whether it is true for some item, or for every one; [] for a null list.
Value any(const Call& call, bool some) {
	const std::optional<Value> list = listOf(call);
	if(!list) return Value::fromList({});
	for(std::size_t i = 0; i < list->size(); ++i)
		if(truthy(each(call, *list, i)) == some) return Value::fromBoolean(some);
	return Value::fromBoolean(!some);
}

/// `some(list, condition)`.
/// @param call [list, condition].
/// @return Whether it is true for some item.
Value some(const Call& call) { return any(call, true); }

/// `every(list, condition)`.
/// @param call [list, condition].
/// @return Whether it is true for every item.
Value every(const Call& call) { return any(call, false); }

/// An item's sort key, with the item's position in the list.
using SortKey = std::pair<Value, std::size_t>;

/// Writes the keys that aren't text as JSON text, once, not at every comparison: a list of objects sorts in
/// n log n, not n log n dumps.
/// @param keys The keys.
/// @return The texts by the items' positions (they stay beside the keys as these move while sorting), "" for a key
/// that is text; none if every key is a number, as numbers compare by size and no comparison reads them.
std::vector<std::string> keyTexts(const std::vector<SortKey>& keys) {
	if(std::ranges::all_of(keys, [](const SortKey& key) { return key.first.isNumber(); })) return {};
	std::vector<std::string> texts(keys.size());
	for(const auto& [key, i] : keys)
		if(!key.isText()) texts[i] = key.dump();
	return texts;
}

/// Compares two sort keys: numbers by size and before anything else, anything else by its text. Numbers never
/// compare by their text with the rest: 9 < 10 by size, 10 < "1z" and "1z" < 9 by text would be a circle, and a
/// sort over a circle depends on the order the items came in.
/// @param a A key.
/// @param b Another.
/// @param texts The keys' texts, from keyTexts().
/// @return Less than 0 if a comes first, 0 if they are equal, more than 0 if b does.
int compareKeys(const SortKey& a, const SortKey& b, const std::vector<std::string>& texts) {
	if(a.first.isNumber() != b.first.isNumber()) return a.first.isNumber() ? -1 : 1;
	if(a.first.isNumber()) {
		const double x = a.first.number(), y = b.first.number();
		return x < y ? -1 : x > y ? 1 : 0;
	}
	const auto text = [&](const SortKey& key) {
		return key.first.isText() ? key.first.text() : std::string_view(texts[key.second]);
	};
	return text(a).compare(text(b));
}

/// `sort`: stable; numbers by size first, then the rest by its text (texts alphabetically). It is called as `sort(list,
/// key?, 'desc'?)`.
/// @param call [list, key?, direction?].
/// @return The items, sorted by the key's value (by themselves without one).
Value sort(const Call& call) {
	const std::optional<Value> list = listOf(call);
	if(!list) return Value::fromList({});
	std::vector<SortKey> keys;
	keys.reserve(list->size());
	for(std::size_t i = 0; i < list->size(); ++i) keys.emplace_back(each(call, *list, i), i);
	const std::vector<std::string> texts = keyTexts(keys);
	const bool descending = call.size() > 2 && call.evaluate(2).toText() == "desc";
	std::ranges::stable_sort(keys, [&](const SortKey& a, const SortKey& b) {
		const int c = compareKeys(a, b, texts);
		return descending ? c > 0 : c < 0;
	});
	std::vector<Value> result;
	result.reserve(keys.size());
	for(const auto& key : keys) result.push_back(list->item(key.second));
	return Value::fromList(std::move(result));
}

/// Writes a value as a text that two values share exactly when they are equal, as `==` compares them: numbers by
/// value (1 and 1.0 meet), lists item by item and objects field by field in order. Each text and key carries its
/// length, so no two different values write the same text.
/// @param value The value.
/// @param into Where it is written.
void writeEqualityKey(const Value& value, std::string& into) {
	switch(value.type()) {
	case Value::Type::Null:
		into += 'z';
		return;
	case Value::Type::Boolean:
		into += value.boolean() ? "b1" : "b0";
		return;
	case Value::Type::Number: {
		const double number = value.number();
		// A whole double within an integer's range writes as that integer, so 2.0 meets 2
		const bool whole = value.isInteger() || (std::trunc(number) == number && std::abs(number) < 9.0e18);
		into += whole ? std::format("n{}", value.isInteger() ? value.integer() : static_cast<std::int64_t>(number))
		              : std::format("n{}", number);
		return;
	}
	case Value::Type::Text:
		into += std::format("t{}:{}", value.text().size(), value.text());
		return;
	case Value::Type::List:
		into += '[';
		for(std::size_t i = 0; i < value.size(); ++i) writeEqualityKey(value.item(i), into);
		into += ']';
		return;
	case Value::Type::Object:
		into += '{';
		for(std::size_t i = 0; i < value.size(); ++i) {
			into += std::format("{}:{}", value.keyAt(i).size(), value.keyAt(i));
			writeEqualityKey(value.valueAt(i), into);
		}
		into += '}';
		return;
	}
}

/// The key of an item for groupBy and distinct: its field, when the key is written as a text (`'status'`), else the
/// key expression's value for it (`it.status`), else the item itself.
/// @param call [list, key?].
/// @param item The item.
/// @param index Its position.
/// @return The key.
Value keyOf(const Call& call, const Value& item, std::size_t index) {
	if(call.size() < 2) return item;
	if(const Value* written = call.literal(1); written && written->isText())
		return item.member(written->text()).value_or(Value());
	return call.evaluateFor(1, item, index);
}

/// Values with their first-seen order, found by equality in constant time: groupBy's groups and distinct's values.
class FirstSeen {
public:
	/// Finds a value's place, adding it if it is new.
	/// @param value The value.
	/// @return Its place, in first-seen order, and whether it was new.
	std::pair<std::size_t, bool> place(const Value& value) {
		text_.clear();
		writeEqualityKey(value, text_);
		const auto [found, added] = places_.try_emplace(text_, places_.size());
		return {found->second, added};
	}

private:
	std::unordered_map<std::string, std::size_t> places_; ///< Each value's equality key to its place.
	std::string text_;                                    ///< The key being written, kept to reuse its memory.
};

/// `groupBy(list, key)`: the items in groups of equal keys.
/// @param call [list, key].
/// @return `[{key, items}]`, the groups in the order their first item comes, each group's items in theirs.
Value groupBy(const Call& call) {
	const std::optional<Value> list = listOf(call);
	if(!list) return Value::fromList({});
	call.spend(list->size()); // each item's equality key
	FirstSeen seen;
	std::vector<Value> keys;
	std::vector<std::vector<Value>> groups;
	for(std::size_t i = 0; i < list->size(); ++i) {
		Value item = list->item(i);
		Value key = keyOf(call, item, i);
		const auto [at, added] = seen.place(key);
		if(added) {
			keys.push_back(std::move(key));
			groups.emplace_back();
		}
		groups[at].push_back(std::move(item));
	}
	std::vector<Value> result;
	result.reserve(groups.size());
	for(std::size_t at = 0; at < groups.size(); ++at)
		result.push_back(Value::fromObject({{.key = "key", .value = std::move(keys[at])},
		                                    {.key = "items", .value = Value::fromList(std::move(groups[at]))}}));
	return Value::fromList(std::move(result));
}

/// `distinct(list, key?)`: each different value once.
/// @param call [list, key?].
/// @return The keys' different values (the items' without a key), in the order they first come.
Value distinct(const Call& call) {
	const std::optional<Value> list = listOf(call);
	if(!list) return Value::fromList({});
	call.spend(list->size()); // each item's equality key
	FirstSeen seen;
	std::vector<Value> result;
	for(std::size_t i = 0; i < list->size(); ++i) {
		Value key = keyOf(call, list->item(i), i);
		if(seen.place(key).second) result.push_back(std::move(key));
	}
	return Value::fromList(std::move(result));
}

/// What these functions say when their arguments aren't [list, expression, ...].
constexpr std::string_view shape = "expected [list, expression]";

/// The table.
constexpr auto table = std::to_array<Function>({
    {.name = "filter",
	 .arguments = "list, condition",
	 .about = "The items for which the condition is true",
	 .group = Group::Items,
	 .fewest = 1,
	 .decide = filter,
	 .shape = shape},
    {.name = "map",
	 .arguments = "list, expression",
	 .about = "The expression's value for every item",
	 .group = Group::Items,
	 .fewest = 1,
	 .decide = map,
	 .shape = shape},
    {.name = "count",
	 .arguments = "list, condition?",
	 .about = "How many items the condition is true for",
	 .group = Group::Items,
	 .fewest = 1,
	 .decide = count,
	 .shape = shape},
    {.name = "sum",
	 .arguments = "list, expression?",
	 .about = "The sum of the expression's values",
	 .group = Group::Items,
	 .fewest = 1,
	 .decide = sum,
	 .shape = shape},
    {.name = "find",
	 .arguments = "list, condition",
	 .about = "The first item the condition is true for, or null",
	 .group = Group::Items,
	 .fewest = 1,
	 .decide = find,
	 .shape = shape},
    {.name = "some",
	 .arguments = "list, condition",
	 .about = "Whether the condition is true for some item",
	 .group = Group::Items,
	 .fewest = 1,
	 .decide = some,
	 .shape = shape},
    {.name = "every",
	 .arguments = "list, condition",
	 .about = "Whether the condition is true for every item",
	 .group = Group::Items,
	 .fewest = 1,
	 .decide = every,
	 .shape = shape},
    {.name = "sort",
	 .arguments = "list, key?, 'desc'?",
	 .about = "The items sorted by the key (stable)",
	 .group = Group::Items,
	 .fewest = 1,
	 .decide = sort,
	 .shape = shape},
    {.name = "groupBy",
	 .arguments = "list, key",
	 .about = "The items in groups of equal keys, as [{key, items}] in the order each key first comes; the key is a "
	          "field's name or an expression of `it`",
	 .group = Group::Items,
	 .fewest = 2,
	 .most = 2,
	 .decide = groupBy,
	 .shape = shape},
    {.name = "distinct",
	 .arguments = "list, key?",
	 .about = "Each different value of the key (a field's name or an expression of `it`; the items without one) "
	          "once, in the order it first comes",
	 .group = Group::Items,
	 .fewest = 1,
	 .most = 2,
	 .decide = distinct,
	 .shape = shape},
});

} // namespace

std::span<const Function> itemFunctions() { return table; }

} // namespace affresco::format::detail
