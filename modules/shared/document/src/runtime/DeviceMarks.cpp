/// @file
/// format::DeviceMarks: which places hold what another device wrote, kept, moved and taken off as they are written.

#include "DeviceMarks.hpp"

#include "Engine.hpp"

#include "affresco/data/Store.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <functional>
#include <ranges>
#include <system_error>
#include <utility>
#include <vector>

namespace affresco::format {

namespace {

constexpr int maxDepth = 16; ///< How many values worked out from each other reached() follows.

/// What a version, a proposal or a run says in words, or by names its author gave: another device may be that author.
/// Its ids, numbers and times are the version control's.
constexpr auto authored = std::to_array<std::string_view>(
    {"author", "committer", "branch", "message", "commits", "touches", "remember", "changes", "reason", "conflicts",
	 "approvals", "policy", "behaviour", "assets", "run", "person", "impact", "leftOut", "undo"});

/// The variables that tell of other devices, and of what they asked for.
constexpr auto ofDevices = std::to_array<std::string_view>({"peers", "requests", "runs", "runGrants"});

/// The marked parts of the versions' variables: `revision`, or a list of versions.
/// @param one Whether it is one.
/// @return They.
MarkedParts authoredParts(bool one) {
	MarkedParts parts;
	for(const std::string_view member : authored) {
		std::string part = one ? std::string("/") : "/" + std::string(anyKey) + "/";
		parts.push_back(part.append(member));
	}
	return parts;
}

/// The keys of a place that count whole past the bound: a key of the state, a collection.
/// @param place The place.
/// @return Its start.
std::string topOf(const std::string& place) {
	const std::size_t from = place.starts_with(std::string(places::data) + "/") ? places::data.size() + 1 : 1;
	return place.substr(0, place.find('/', std::min(from, place.size())));
}

/// A position a key names.
/// @param key The key.
/// @return It, or std::nullopt.
std::optional<std::size_t> positionOf(std::string_view key) {
	std::size_t position = 0;
	const auto [end, error] = std::from_chars(key.data(), key.data() + key.size(), position);
	if(key.empty() || error != std::errc() || end != key.data() + key.size()) return std::nullopt;
	return position;
}

/// The first key of a place inside another.
/// @param place The place.
/// @param around The other.
/// @return It.
std::string_view keyAfter(std::string_view place, std::string_view around) {
	const std::string_view below = place.substr(around.size() + 1);
	return below.substr(0, below.find('/'));
}

/// How many items two lists start with alike, and how many they end with.
/// @param before One.
/// @param after The other.
/// @return They; no item counts twice.
std::pair<std::size_t, std::size_t> alike(const json& before, const json& after) {
	const std::size_t most = std::min(before.size(), after.size());
	std::size_t start = 0;
	while(start < most && before[start] == after[start]) ++start;
	std::size_t end = 0;
	while(end < most - start && before[before.size() - 1 - end] == after[after.size() - 1 - end]) ++end;
	return {start, end};
}

} // namespace

std::string recordPlace(std::string_view collection, std::string_view id) {
	std::string place(places::data);
	appendKey(place, collection);
	appendKey(place, id);
	return place;
}

/* Reading */

void DeviceMarks::collect(const Places& places, std::string_view place, MarkedParts& parts) {
	for(std::size_t end = place.size(); end != 0 && end != std::string_view::npos; end = place.rfind('/', end - 1))
		if(places.contains(place.substr(0, end))) {
			parts.assign(1, std::string());
			return;
		}
	std::string inside(place);
	inside += '/';
	MarkedParts below;
	for(auto it = places.lower_bound(inside); it != places.end() && it->starts_with(inside); ++it) {
		below.push_back(it->substr(place.size()));
		if(below.size() > maxMarkedParts) break;
	}
	addParts(parts, below);
}

MarkedParts DeviceMarks::parts(std::string_view place) const {
	MarkedParts result;
	if(!marks_.empty()) collect(marks_, place, result);
	return result;
}

MarkedParts DeviceMarks::partsShown(std::string_view place) const {
	MarkedParts result = parts(place);
	if(!recent_.empty()) collect(recent_, place, result);
	return result;
}

bool DeviceMarks::marksComputed(std::string_view name) const {
	return reachedPlace(std::string(places::computed) + "/" + std::string(name), 0);
}

bool DeviceMarks::reachedPlace(std::string_view place, int depth) const {
	if(depth >= maxDepth) return true;
	if(contains(places::computed, place) && place.size() > places::computed.size() + 1) {
		const ReadSet* reads = engine_.computed.readsAt(place);
		return !reads || reached(*reads, depth + 1);
	}
	if(contains(places::globals, place) || contains(places::variables, place)) {
		const std::string_view name = place.substr(std::min(place.find('/', 1), place.size() - 1) + 1);
		return !variable(name.substr(0, name.find('/')), {}).empty();
	}
	if(contains(places::data, place)) {
		if(marks_.empty()) return false;
		const std::string_view name = place.size() > places::data.size() ? keyAfter(place, places::data) : place;
		if(name == place || !engine_.data.store().models().contains(std::string(name)))
			return !parts(places::data).empty(); // all of them, or a query: of records it doesn't say
	} else if(place.starts_with("/~") && !place.starts_with("/~0") && !place.starts_with("/~1")) {
		return contains(places::scopes, place); // what a scope holds isn't said; the document and the models are clean
	}
	return std::ranges::any_of(marks_, [place](const std::string& mark) { return overlaps(place, mark); });
}

bool DeviceMarks::reached(const ReadSet& reads, int depth) const {
	if(reads.always && reads.why == AlwaysReason::TooMany) return true;
	return std::ranges::any_of(reads.paths, [&](const std::string& read) { return reachedPlace(read, depth); });
}

MarkedParts DeviceMarks::list(std::string_view collection, const json& records) const {
	std::string around(places::data);
	appendKey(around, collection);
	std::set<std::string, std::less<>> ids; // of those with a mark: most have none
	for(const std::string& part : parts(around)) {
		if(part.empty()) return {part};
		ids.insert(part.substr(0, part.find('/', 1)));
	}
	MarkedParts found;
	for(std::size_t i = 0; i < records.size() && !ids.empty(); ++i) {
		const json& record = records[i];
		const auto id = record.is_object() ? record.find("id") : record.end();
		if(!record.is_object() || id == record.end() || !id->is_string()) return {std::string()};
		std::string key;
		appendKey(key, id->get_ref<const std::string&>());
		if(ids.contains(key)) addParts(found, parts(around + key), "/" + std::to_string(i));
	}
	return found;
}

MarkedParts DeviceMarks::data(std::string_view place) const {
	const MarkedParts all = parts(places::data);
	if(all.empty()) return {};
	const json* value = engine_.data.variable();
	if(place.empty() || !value) return {std::string()}; // the whole of it: no app reads that for a name
	const std::string name = json::json_pointer(std::string(place.substr(0, place.find('/', 1)))).back();
	const std::string_view inside = place.substr(std::min(place.find('/', 1), place.size()));
	const auto records = value->find(name);
	if(records == value->end()) return {};

	std::string collection = name;
	if(!engine_.data.store().models().contains(name)) { // a query: its records are its collection's
		const json& document = engine_.versions.document();
		const auto queries = document.find("queries");
		if(queries == document.end() || !queries->contains(name)) return {std::string()};
		const json from = (*queries)[name].value("from", json());
		if(!from.is_string() || !engine_.data.store().models().contains(from.get<std::string>()))
			return {std::string()};
		collection = from.get<std::string>();
	}
	std::string around(places::data);
	appendKey(around, collection);
	if(parts(around).empty()) return {};
	if(!records->is_array()) return {std::string()}; // how many there are
	// One item is told alone: a page that reads each of a long list's rows by its number stays linear
	if(const auto position = inside.empty() ? std::nullopt : positionOf(keyAfter(inside, {})); position) {
		if(*position >= records->size()) return {};
		const std::size_t key = 1 + keyAfter(inside, {}).size();
		return partsWithin(list(collection, json::array({(*records)[*position]})),
		                   "/0" + std::string(inside.substr(key)));
	}
	return partsWithin(list(collection, *records), inside);
}

MarkedParts DeviceMarks::settings() const {
	MarkedParts result;
	for(std::string part : parts("/settings")) {
		std::ranges::replace(part, '.', '/'); // "editor.fontSize" is settings.editor.fontSize
		addParts(result, {std::move(part)});
	}
	return result;
}

MarkedParts DeviceMarks::variable(std::string_view name, std::string_view place) const {
	if(name == "data") return data(place);
	if(name == "settings") return partsWithin(settings(), place);
	if(name == "revision") return partsWithin(authoredParts(true), place);
	if(name == "proposals" || name == "history") return partsWithin(authoredParts(false), place);
	if(std::ranges::find(ofDevices, name) != ofDevices.end()) return {std::string()};
	const ReadSet* reads = engine_.document.hostValues().readsOf(name);
	const bool marked =
	    name == "theme" || name == "locale" ? engine_.document.markedChoice(name) : reads && reached(*reads, 1);
	return marked ? MarkedParts{std::string()} : MarkedParts{};
}

MarkedParts DeviceMarks::records(std::string_view collection, const json& records) const {
	if(marks_.empty()) return {};
	if(records.is_array()) return list(collection, records);
	return partsWithin(list(collection, json::array({records})), "/0");
}

MarkedParts DeviceMarks::inScope(const Scope& scope, std::string_view name) const {
	MarkedParts parts;
	for(const Scope* s = &scope; s; s = s->parent) {
		if(const MarkedParts* event = name.empty() && s->marks ? s->marks->ofEvent() : nullptr) return *event;
		if(name.empty() || !s->vars.contains(name)) continue;
		if(s->fromState == name) parts = partsShown(s->origin());
		if(s->marks) addParts(parts, partsWithin(s->marks->vars, keyPlace(name)));
		return parts;
	}
	return parts;
}

std::shared_ptr<const ScopeMarks> DeviceMarks::of(const Scope& scope) const {
	if(!active_) return nullptr;
	ScopeMarks marks;
	std::set<std::string, std::less<>> seen; // the innermost variable of a name is the one seen
	for(const Scope* s = &scope; s; s = s->parent) {
		if(s->marks && s->marks->event && !marks.event) marks.event = s->marks->event;
		for(const auto& [name, unused] : s->vars.items()) {
			if(!seen.insert(name).second) continue;
			std::string own;
			appendKey(own, name);
			if(s->fromState == name) addParts(marks.vars, partsShown(s->origin()), own);
			if(s->marks) addParts(marks.vars, partsWithin(s->marks->vars, own), own);
		}
	}
	if(marks.vars.empty() && !marks.event) return nullptr;
	return std::make_shared<const ScopeMarks>(std::move(marks));
}

/* Writing */

namespace {

/// The places beside another inside a value around it, at every level between them.
/// @param value The value.
/// @param around Its place.
/// @param place The other.
/// @return They; std::nullopt when they are too many, or the other doesn't lie in the value.
std::optional<std::vector<std::string>> placesBeside(const json* value, const std::string& around,
                                                     std::string_view place) {
	constexpr std::size_t mostBeside = 64;
	std::vector<std::string> beside;
	std::string at = around;
	while(value && at.size() < place.size()) {
		if(value->size() > mostBeside || !value->is_structured()) return std::nullopt;
		std::string on = at;
		on.append("/").append(keyAfter(place, at));
		const json* next = nullptr;
		std::size_t index = 0;
		for(const auto& [name, member] : value->items()) {
			std::string own = at;
			appendKey(own, value->is_array() ? std::to_string(index++) : name);
			if(own == on) next = &member;
			else beside.push_back(std::move(own));
		}
		at = std::move(on);
		value = next;
	}
	return beside;
}

} // namespace

const json* DeviceMarks::lyingAt(const std::string& place, json& record) const {
	if(!contains(places::data, place)) return findInState(engine_.versions.state(), json::json_pointer(place));
	std::vector<std::string> keys; // the field's, outwards to the collection's
	for(json::json_pointer rest(place.substr(places::data.size())); !rest.empty(); rest.pop_back())
		keys.push_back(rest.back());
	if(keys.size() < 2) return nullptr; // a whole collection
	const std::string& collection = keys[keys.size() - 1];
	const std::string& id = keys[keys.size() - 2];
	const std::optional<data::Record> found = engine_.data.store().get(collection, id);
	if(!found) return nullptr;
	record = found->toJson();
	return findInState(record, json::json_pointer(place.substr(recordPlace(collection, id).size())));
}

void DeviceMarks::split(const std::string& place) {
	std::string around; // the outermost
	for(std::size_t end = place.rfind('/'); end != 0 && end != std::string::npos; end = place.rfind('/', end - 1))
		if(marks_.contains(place.substr(0, end))) around = place.substr(0, end);
	if(around.empty()) return;
	json record;
	const json* const value = lyingAt(around, record);
	if(!value && contains(places::data, place)) return;
	const std::optional<std::vector<std::string>> beside = placesBeside(value, around, place);
	if(!beside) return;
	marks_.erase(around);
	add(past_, around);
	for(const std::string& other : *beside) add(marks_, other);
	add(marks_, place); // taken off by who asked
}

void DeviceMarks::note(std::string_view place) noexcept {
	recordsChanged_ = recordsChanged_ || contains(places::data, place);
}

void DeviceMarks::add(Places& places, const std::string& place) {
	if(place.empty() || places.contains(place)) return;
	if(places.size() < maxPlaces) {
		places.insert(place);
		return;
	}
	const std::string top = topOf(place);
	take(places, top);
	places.insert(top); // at most one more place per key of the state and per collection
}

DeviceMarks::Places DeviceMarks::take(Places& places, std::string_view place) {
	Places taken;
	if(const auto same = places.find(place); same != places.end()) taken.insert(places.extract(same));
	const std::string inside = std::string(place) + "/";
	for(auto it = places.lower_bound(inside); it != places.end() && it->starts_with(inside);)
		taken.insert(places.extract(it++));
	return taken;
}

void DeviceMarks::mark(const std::string& place) {
	if(place.empty() || !place.starts_with('/')) return;
	active_ = true;
	add(marks_, place);
	note(place);
}

json::json_pointer DeviceMarks::placed(const std::function<json::json_pointer()>& find) {
	json::json_pointer place = find();
	if(!active_) return place;
	MarkedReads reads{.marks = this, .choices = true};
	{
		const DocumentContext::MarkedScope apart(engine_.document, nullptr); // a choice says nothing of what is written
		const DocumentContext::MarkedScope scope(engine_.document, &reads);
		static_cast<void>(find());
	}
	if(!reads.any) return place;
	const json& state = engine_.versions.state();
	if(findInState(state, place)) {
		if(!parts(place.to_string()).empty()) add(named_, place.to_string());
		return place;
	}
	json::json_pointer made = place; // the first member on the way that isn't there
	while(made.parent_pointer() != json::json_pointer() && !findInState(state, made.parent_pointer()))
		made = made.parent_pointer();
	add(named_, made.to_string());
	return place;
}

bool DeviceMarks::named(std::string_view place) const {
	if(named_.empty()) return false;
	for(std::size_t end = place.size(); end != 0 && end != std::string_view::npos; end = place.rfind('/', end - 1))
		if(named_.contains(place.substr(0, end))) return true;
	return false;
}

void DeviceMarks::keepNamed(const std::string& place) {
	if(named(place)) mark(place);
}

bool DeviceMarks::wrote(const std::string& place, const MarkedParts& parts) {
	const MarkedParts kept = named(place) ? MarkedParts{std::string()} : parts;
	if(kept.empty()) split(place);
	const Places gone = take(marks_, place);
	for(const std::string& old : gone) {
		add(recent_, old);
		add(past_, old);
	}
	for(const std::string& part : kept) mark(place + part);
	if(!gone.empty()) note(place);
	return !gone.empty() || !kept.empty();
}

void DeviceMarks::moved(const std::string& list, std::size_t index, std::size_t count, bool removed) {
	Places changed;
	const Places inside = take(marks_, list);
	if(!inside.empty()) note(list);
	for(const std::string& place : inside) {
		const auto position = place.size() > list.size() ? positionOf(keyAfter(place, list)) : std::nullopt;
		if(!position || *position < index) {
			marks_.insert(place);
			continue;
		}
		add(recent_, place);
		add(past_, place);
		if(removed && *position < index + count) continue; // it went with its item
		const std::size_t to = removed ? *position - count : *position + count;
		const std::size_t key = list.size() + 1 + keyAfter(place, list).size();
		changed.insert(list + "/" + std::to_string(to) + place.substr(key));
	}
	for(const std::string& place : changed) add(marks_, place);
}

void DeviceMarks::changed(const std::string& place, const json* before, const json* after) {
	if(!after) {
		wrote(place, {});
		return;
	}
	if(before && *before == *after) return;
	if(before && before->is_object() && after->is_object()) changedMembers(place, *before, *after);
	else if(before && before->is_array() && after->is_array()) changedItems(place, *before, *after);
	else wrote(place, {std::string()});
}

void DeviceMarks::changedMembers(const std::string& place, const json& before, const json& after) {
	const auto inside = [&place](std::string_view key) {
		std::string pointer = place;
		appendKey(pointer, key);
		return pointer;
	};
	for(const auto& [key, value] : before.items())
		if(!after.contains(key)) wrote(inside(key), {});
	for(const auto& [key, value] : after.items()) {
		const auto old = before.find(key);
		changed(inside(key), old == before.end() ? nullptr : &*old, &value);
	}
}

void DeviceMarks::changedItems(const std::string& place, const json& before, const json& after) {
	const auto [start, end] = alike(before, after);
	const std::size_t gone = before.size() - start - end;
	const std::size_t come = after.size() - start - end;
	if(gone == come) {
		for(std::size_t i = start; i < start + come; ++i)
			changed(place + "/" + std::to_string(i), &before[i], &after[i]);
		return;
	}
	if(gone > 0) moved(place, start, gone, true);
	if(come > 0) moved(place, start, come, false);
	for(std::size_t i = start; i < start + come; ++i) mark(place + "/" + std::to_string(i));
}

void DeviceMarks::restored(std::string_view place) {
	Places back;
	for(const std::string& old : past_)
		if(overlaps(place, old)) back.insert(old);
	for(const std::string& old : back) mark(old);
}

void DeviceMarks::restoredRecords(std::uint64_t before) {
	if(!active()) return;
	const auto written = engine_.data.store().writtenSince(before);
	if(!written) return restored(places::data);
	for(const data::WrittenRecord& record : *written) restored(recordPlace(record.collection, record.id));
}

void DeviceMarks::followVersion() {
	const bool shown = engine_.versions.previewing() || engine_.versions.previewedCommit();
	if(shown == main_.has_value()) return;
	if(main_) { // main again
		marks_ = *std::move(main_);
		main_.reset();
		return;
	}
	main_ = marks_;
	for(const std::string& old : past_) add(marks_, old);
}

/* Keeping */

namespace {

/// Marks as JSON.
/// @param places The places.
/// @param records Whether those of the records, or those of the state.
/// @return A list.
json listOf(const std::set<std::string, std::less<>>& places, bool records) {
	json list = json::array();
	for(const std::string& place : places)
		if(contains(places::data, place) == records) list.push_back(place);
	return list;
}

} // namespace

json DeviceMarks::stateMarks() const {
	const Places& marks = main_ ? *main_ : marks_;
	json kept = {{"marks", listOf(marks, false)}, {"past", listOf(past_, false)}};
	return kept["marks"].empty() && kept["past"].empty() ? json() : kept;
}

void DeviceMarks::addMarks(const json& marks) {
	if(!marks.is_object()) return;
	const auto each = [&marks](const char* key, const std::function<void(const std::string&)>& use) {
		if(const auto list = marks.find(key); list != marks.end() && list->is_array())
			for(const json& place : *list)
				if(place.is_string() && place.get_ref<const std::string&>().starts_with('/'))
					use(place.get_ref<const std::string&>());
	};
	each("marks", [this](const std::string& place) { mark(place); });
	each("past", [this](const std::string& place) {
		active_ = true;
		add(past_, place);
	});
}

void DeviceMarks::keepRecords() {
	if(!std::exchange(recordsChanged_, false)) return;
	const Places& marks = main_ ? *main_ : marks_;
	engine_.data.mainStore().keep("deviceMarks", {{"marks", listOf(marks, true)}, {"past", listOf(past_, true)}});
}

void DeviceMarks::migrated(const data::FollowReport& report) {
	if(!active_) return;
	for(const data::CollectionReport& one : report.collections) {
		if(one.from == one.to) continue;
		const std::string collection = recordPlace(one.collection, {}); // with the '/' the ids follow
		for(Places* places : {&marks_, &recent_, &past_}) {
			Places whole;
			for(auto it = places->lower_bound(collection); it != places->end() && it->starts_with(collection); ++it)
				whole.insert(it->substr(0, it->find('/', collection.size())));
			for(const std::string& record : whole) {
				take(*places, record);
				places->insert(record);
			}
		}
		note(collection);
	}
}

void DeviceMarks::readRecords() {
	addMarks(engine_.data.mainStore().kept("deviceMarks"));
	recordsChanged_ = false;
}

} // namespace affresco::format
