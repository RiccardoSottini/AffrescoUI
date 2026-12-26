/// @file
/// The marks of values a host watches: what each native's result carries, the parts of a value marked, and a view of
/// JSON some parts of which are.

#include "Marks.hpp"

#include "Machine.hpp"
#include "Objects.hpp"

#include "affresco/lisp/Interpreter.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace affresco::lisp {

namespace {

/// How a native treats what it is given.
enum class Keeps : std::uint8_t {
	Items,  ///< Its result holds items of its arguments' lists and maps, as they are.
	Values, ///< Its result holds its arguments themselves.
	Joined, ///< The same, before the items of the last.
	Added,  ///< The first, with the others added: to a map, as its members.
	Member, ///< A member of the first, named by the second.
	Fields  ///< The first, with values under the keys given before each.
};

/// A native that keeps its arguments' items as they are.
struct Keeper {
	std::string_view name; ///< It.
	Keeps keeps;           ///< How.
};

/// The natives that do, sorted by name; the others give what they work out.
constexpr auto keepers = std::to_array<Keeper>({
    {"%drop", Keeps::Items},         {"%get", Keeps::Member},      {"%nth", Keeps::Member},
    {"%seq", Keeps::Items},          {"%sort", Keeps::Items},      {"%sort-by-keys", Keeps::Items},
    {"assoc", Keeps::Fields},        {"butlast", Keeps::Items},    {"concat", Keeps::Items},
    {"conj", Keeps::Added},          {"cons", Keeps::Joined},      {"dedupe", Keeps::Items},
    {"dissoc", Keeps::Items},        {"distinct", Keeps::Items},   {"doall", Keeps::Items},
    {"drop-last", Keeps::Items},     {"ffirst", Keeps::Items},     {"first", Keeps::Items},
    {"flatten", Keeps::Items},       {"fnext", Keeps::Items},      {"get", Keeps::Member},
    {"interleave", Keeps::Items},    {"interpose", Keeps::Joined}, {"into", Keeps::Added},
    {"keys", Keeps::Items},          {"list", Keeps::Values},      {"list*", Keeps::Joined},
    {"merge", Keeps::Items},         {"next", Keeps::Items},       {"nfirst", Keeps::Items},
    {"nnext", Keeps::Items},         {"not-empty", Keeps::Items},  {"nth", Keeps::Member},
    {"nthnext", Keeps::Items},       {"nthrest", Keeps::Items},    {"partition", Keeps::Items},
    {"partition-all", Keeps::Items}, {"peek", Keeps::Items},       {"pop", Keeps::Items},
    {"rest", Keeps::Items},          {"reverse", Keeps::Items},    {"rseq", Keeps::Items},
    {"seq", Keeps::Items},           {"split-at", Keeps::Items},   {"subvec", Keeps::Items},
    {"take-last", Keeps::Items},     {"take-nth", Keeps::Items},   {"val", Keeps::Items},
    {"vals", Keeps::Items},          {"vec", Keeps::Items},        {"vector", Keeps::Values},
});
static_assert(std::ranges::is_sorted(keepers, {}, &Keeper::name));

/// Whether none of some values is marked whole.
/// @param values The values.
/// @return It.
bool noneMarked(std::span<const Value> values) noexcept {
	return std::ranges::none_of(values, [](const Value& value) { return value.marked(); });
}

/// Whether nothing of some values is marked.
/// @param values The values.
/// @return It.
bool clean(std::span<const Value> values) noexcept {
	return std::ranges::none_of(values, [](const Value& value) { return value.holdsMarks(); });
}

/// tellsItself() for what puts items or members in its first argument.
/// @param arguments What it was given.
/// @return Whether its result says by itself what of it is marked.
bool tellsAdded(std::span<const Value> arguments) noexcept {
	if(arguments.empty()) return true;
	const Value& to = arguments.front();
	if(to.marked()) return false;
	if(to.kind() == Kind::Map) return clean(arguments.subspan(1));
	return to.isSequence() || noneMarked(arguments);
}

/// tellsItself() for what gives its first argument new members, a key and its value each.
/// @param arguments What it was given.
/// @return Whether its result says by itself what of it is marked.
bool tellsFields(std::span<const Value> arguments) noexcept {
	if(!arguments.empty() && arguments.front().marked()) return false;
	for(std::size_t key = 1; key < arguments.size(); key += 2)
		if(arguments[key].marked()) return false;
	return true;
}

/// Whether a native's result says by itself what of it is marked, given these.
/// @param keeps How it treats them.
/// @param arguments They.
/// @return It.
bool tellsItself(Keeps keeps, std::span<const Value> arguments) noexcept {
	switch(keeps) {
	case Keeps::Items:
		return noneMarked(arguments);
	case Keeps::Values:
		return true;
	case Keeps::Joined:
		return arguments.empty() || !arguments.back().marked();
	case Keeps::Added:
		return tellsAdded(arguments);
	case Keeps::Member:
		return arguments.size() < 2 || !arguments[1].marked();
	case Keeps::Fields:
		return tellsFields(arguments);
	}
	return false;
}

/// A JSON Pointer's key, escaped (RFC 6901).
/// @param key The key.
/// @return "/<key>".
std::string pointerTo(std::string_view key) {
	std::string place = "/";
	for(const char c : key)
		if(c == '~') place += "~0";
		else if(c == '/') place += "~1";
		else place += c;
	return place;
}

/// Adds the marked parts of a value.
/// @param value The value.
/// @param place Where it lies.
/// @param parts Gets them.
void collect(const Value& value, const std::string& place, std::vector<std::string>& parts) {
	if(!value.holdsMarks()) return;
	// A list stands for a node, whose members aren't its items (toTree())
	if(value.marked() || (value.kind() != Kind::Map && value.kind() != Kind::Vector && value.kind() != Kind::Set)) {
		parts.push_back(place);
		return;
	}
	for(std::size_t at = 0; at < value.count(); ++at)
		if(value.kind() == Kind::Map) collect(value.valueAt(at), place + pointerTo(value.keyAt(at)), parts);
		else collect(value.at(at), place + "/" + std::to_string(at), parts);
}

/// A view of JSON with its marked parts marked: only what lies around one is copied.
/// @param heap The heap.
/// @param value The JSON, which outlives the value.
/// @param parts The parts.
/// @return The value.
Value markedView(Heap& heap, const json& value, const std::vector<std::string_view>& parts) {
	if(parts.empty()) return Value::view(value);
	if(!value.is_structured() || std::ranges::find(parts, std::string_view()) != parts.end())
		return Value::view(value).withMark(true);
	std::map<std::string_view, std::vector<std::string_view>, std::less<>> inside; // by the first key, with its '/'
	for(const std::string_view part : parts) {
		const std::size_t end = std::min(part.find('/', 1), part.size());
		inside[part.substr(0, end)].push_back(part.substr(end));
	}
	static const std::vector<std::string_view> none;
	const auto under = [&inside](const std::string& key) -> const std::vector<std::string_view>& {
		const auto found = inside.find(key);
		return found == inside.end() ? none : found->second;
	};
	if(value.is_array()) {
		std::vector<Value> items;
		items.reserve(value.size());
		for(std::size_t at = 0; at < value.size(); ++at)
			items.push_back(markedView(heap, value[at], under("/" + std::to_string(at))));
		return heap.sequence(Kind::Vector, std::move(items));
	}
	std::vector<MapEntry> entries;
	entries.reserve(value.size());
	for(const auto& member : value.items())
		entries.push_back({member.key(), markedView(heap, member.value(), under(pointerTo(member.key())))});
	return heap.map(std::move(entries));
}

} // namespace

Value carried(std::string_view name, std::span<const Value> arguments, const Value& result) {
	if(clean(arguments)) return result;
	const auto index =
	    static_cast<std::size_t>(std::ranges::lower_bound(keepers, name, {}, &Keeper::name) - keepers.begin());
	if(index < keepers.size() && keepers[index].name == name && tellsItself(keepers[index].keeps, arguments))
		return result;
	return result.withMark(true);
}

std::vector<std::string> Interpreter::marksOf(const Value& value) {
	std::vector<std::string> parts;
	collect(value, {}, parts);
	return parts;
}

Value Interpreter::viewMarked(std::shared_ptr<const json> value, const std::vector<std::string>& parts) {
	Heap& heap = machine_->heap;
	if(!parts.empty()) heap.traceMarks();
	const std::vector<std::string_view> places(parts.begin(), parts.end());
	const Value view = markedView(heap, *value, places);
	heap.adopt(std::move(value));
	return view;
}

} // namespace affresco::lisp
