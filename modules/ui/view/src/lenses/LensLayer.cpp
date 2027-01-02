/// @file
/// format::LensLayer: choosing lenses, what they write, and the item keys Morph flies items by.

#include "LensLayer.hpp"
#include "LensWalk.hpp"

#include "ComposedVersions.hpp"
#include "ViewEngine.hpp"
#include "MorphKeys.hpp"
#include "ScopeLayers.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <ranges>
#include <string>
#include <utility>

namespace affresco::format {

namespace {

/// Milliseconds in a day.
constexpr std::int64_t day = 86'400'000;
/// What separates a node's address from its parent's.
constexpr std::string_view childrenStep = "/children/";

/// A calendar date written "YYYY-MM-DD", as days since 1970-01-01.
/// @param text The text.
/// @return The days, or std::nullopt if it isn't such a date.
std::optional<std::int64_t> daysOf(std::string_view text) {
	if(text.size() != 10 || text[4] != '-' || text[7] != '-') return std::nullopt;
	int year = 0;
	unsigned month = 0;
	unsigned date = 0;
	const auto number = [&](std::size_t from, std::size_t length, auto& out) {
		const char* end = text.data() + from + length;
		const auto [at, error] = std::from_chars(text.data() + from, end, out);
		return error == std::errc() && at == end;
	};
	if(!number(0, 4, year) || !number(5, 2, month) || !number(8, 2, date)) return std::nullopt;
	const std::chrono::year_month_day ymd{std::chrono::year(year), std::chrono::month(month), std::chrono::day(date)};
	if(!ymd.ok()) return std::nullopt;
	return std::chrono::sys_days(ymd).time_since_epoch().count();
}

constexpr std::size_t maximumNumberText = 64; ///< The longest text readTyped() reads as a number.

/// What a field of a type takes, and how to tell a value is one (an enum's is told by its values).
struct Takes {
	data::FieldType type;             ///< The type.
	bool (*holds)(const json& value); ///< Whether a value is one.
	std::string_view says;            ///< Why another can't be written.
};
/// What each type but the enum takes.
constexpr std::array<Takes, 10> takes{{
    {data::FieldType::String, [](const json& value) { return value.is_string(); }, "it takes a text"},
    {data::FieldType::Reference, [](const json& value) { return value.is_string(); }, "it takes a text"},
    {data::FieldType::Number, [](const json& value) { return value.is_number(); }, "it takes a number"},
    {data::FieldType::Integer,
	 [](const json& value) {
	     return value.is_number_integer() ||
		        (value.is_number_float() && value.get<double>() == std::floor(value.get<double>()));
     },
	 "it takes a whole number"},
    {data::FieldType::Boolean, [](const json& value) { return value.is_boolean(); }, "it takes true or false"},
    {data::FieldType::Date,
	 [](const json& value) { return value.is_string() && daysOf(value.get_ref<const std::string&>()).has_value(); },
	 "it takes a date, YYYY-MM-DD"},
    {data::FieldType::DateTime, [](const json& value) { return value.is_number(); },
	 "it takes a moment, or a date YYYY-MM-DD"},
    {data::FieldType::List, [](const json& value) { return value.is_array(); }, "it takes a list"},
    {data::FieldType::Object, [](const json& value) { return value.is_object(); }, "it takes an object"},
    {data::FieldType::Map, [](const json& value) { return value.is_object(); }, "it takes an object"},
}};

/// Makes a date given for a moment ("YYYY-MM-DD") the moment of that day at the time of day the field has now.
/// @param value The value; changed when it is such a date.
/// @param current The field's value now, a moment or not.
void keepTimeOfDay(json& value, const json& current) {
	if(!value.is_string()) return;
	if(const std::optional<std::int64_t> days = daysOf(value.get_ref<const std::string&>()))
		value = *days * day + timeOfDay(current); // only the date changes
}

/// Reads a text typed for a field that takes a number or true or false as one: a lens tells what to send by the
/// value the item has, and an item without the field has none, so the person's "5" comes as a text.
/// @param field The field.
/// @param value The value; changed when it is a text that reads as the field's number or truth value.
void readTyped(const data::Field& field, json& value) {
	if(!value.is_string()) return;
	const std::string& text = value.get_ref<const std::string&>();
	if(field.type == data::FieldType::Boolean) {
		const bool truth = text == "true";
		if(truth || text == "false") value = truth;
		return;
	}
	if(field.type != data::FieldType::Number && field.type != data::FieldType::Integer) return;
	if(text.empty() || text.size() > maximumNumberText) return;
	json number = json::parse(text, nullptr, false);
	if(number.is_number() && std::isfinite(number.get<double>())) value = std::move(number);
}

/// Why a value can't be written to a field of a record's model, after reading a text typed for a number or a truth
/// value as one (readTyped()) and making a date given for a moment keep the moment's time of day.
/// @param field The field.
/// @param value The value; changed for a typed number or truth value, and for a date given for a moment.
/// @param current The field's value now.
/// @return Why not, or empty when it can.
std::string_view modelProblem(const data::Field& field, json& value, const json& current) {
	if(value.is_null()) return field.required ? "it is required" : "";
	readTyped(field, value);
	if(field.type == data::FieldType::DateTime) keepTimeOfDay(value, current);
	if(field.type == data::FieldType::Enum)
		return value.is_string() &&
		               std::ranges::find(field.values, value.get_ref<const std::string&>()) != field.values.end()
		           ? ""
				   : "it takes one of its values";
	// NOLINTNEXTLINE(readability-qualified-auto): std::array's iterator is a pointer only in some standard libraries
	const auto kind = std::ranges::find(takes, field.type, &Takes::type);
	return kind == takes.end() || kind->holds(value) ? "" : kind->says;
}

/// Why a value can't replace one of the state, after making a date given for a moment ("YYYY-MM-DDTHH:MM...") keep
/// the moment's time of day.
/// @param value The value; changed for a date given for a moment.
/// @param current The value now (null: anything goes).
/// @return Why not, or empty when it can.
std::string stateProblem(json& value, const json& current) {
	if(current.is_null() || value.is_null()) return "";
	if(current.is_string() && value.is_string()) {
		const std::string& now = current.get_ref<const std::string&>();
		const std::string& text = value.get_ref<const std::string&>();
		if(now.size() > 10 && now[10] == 'T' && daysOf(std::string_view(now).substr(0, 10)) && daysOf(text))
			value = text + now.substr(10); // only the date changes
		return "";
	}
	if(current.is_number() && value.is_number()) return "";
	return current.type() == value.type() ? "" : std::string("it holds ") + current.type_name();
}

/// A place of the state as a `set` step writes it: "/cards/3" and "title" give "state.cards[3].title".
/// @param origin The item's place, a JSON Pointer.
/// @param field The field.
/// @return The path, or empty if a key along it isn't a plain name.
std::string statePath(std::string_view origin, std::string_view field) {
	std::string path = "state";
	while(!origin.empty()) {
		origin.remove_prefix(1);
		const std::size_t end = std::min(origin.find('/'), origin.size());
		const std::string_view key = origin.substr(0, end);
		origin.remove_prefix(end);
		if(!key.empty() && std::ranges::all_of(key, [](char c) { return c >= '0' && c <= '9'; }))
			path.append("[").append(key).append("]");
		else if(data::isName(key)) path.append(".").append(key);
		else return {};
	}
	return path.append(".").append(field);
}

/// Whether a record's place is a row of a collection: its built place, a row's number, and, for grouped items, the
/// inner repeat's place and a row's number.
/// @param path The record's place ("root.children[2][0].children[1][3]").
/// @param built The collection's built place.
/// @param inner The inner repeat's place after an outer row's, or empty for none.
/// @return Whether it is.
bool isRow(std::string_view path, std::string_view built, std::string_view inner) {
	const auto number = [](std::string_view& rest) {
		if(rest.size() < 3 || rest.front() != '[') return false;
		const std::size_t close = rest.find(']');
		if(close == std::string_view::npos || close < 2) return false;
		for(std::size_t i = 1; i < close; ++i)
			if(rest[i] < '0' || rest[i] > '9') return false;
		rest.remove_prefix(close + 1);
		return true;
	};
	if(!path.starts_with(built)) return false;
	path.remove_prefix(built.size());
	if(!number(path)) return false;
	if(inner.empty()) return path.empty();
	if(!path.starts_with(inner)) return false;
	path.remove_prefix(inner.size());
	return number(path) && path.empty();
}

/// Calls a function on a panel and every panel inside it, parents first.
/// @param panel The panel.
/// @param visit The function: false to skip what is inside the panel.
template <typename Visit> void eachPanel(Panel& panel, const Visit& visit) {
	std::vector<Panel*> pending{&panel};
	while(!pending.empty()) {
		Panel* const next = pending.back();
		pending.pop_back();
		if(!visit(*next)) continue;
		for(const std::unique_ptr<Panel>& child : std::views::reverse(next->children())) pending.push_back(child.get());
	}
}

/// A group given for the field that holds it, as the field holds it: a group's number for a field of numbers, its
/// label for a field of texts.
/// @param value The group: its number or its label.
/// @param now The field's value now.
/// @param labels The groups' labels.
void asGroup(json& value, const json& now, const std::vector<std::string>& labels) {
	if(now.is_number() && value.is_string())
		if(const auto label = std::ranges::find(labels, value.get_ref<const std::string&>()); label != labels.end())
			value = static_cast<std::size_t>(label - labels.begin());
	if(now.is_string() && value.is_number_unsigned() && value.get<std::size_t>() < labels.size())
		value = labels[value.get<std::size_t>()];
}

/// Whether a person's mapping is well formed: an object of at most one field per role, each a field's name or the
/// app's own row (rowViewField).
/// @param mapping The mapping.
/// @return Whether it is.
bool isMapping(const json& mapping) {
	if(!mapping.is_object() || mapping.size() > shapeRoles.size()) return false;
	return std::ranges::all_of(mapping.items(), [](const auto& entry) {
		const json& field = entry.value();
		if(!isShapeRole(entry.key()) || !field.is_string()) return false;
		const std::string& name = field.get_ref<const std::string&>();
		return name == rowViewField || data::isName(name);
	});
}

/// Whether a mapping names only fields the collection's items were read to hold (any, when none were read), or the
/// app's own row (rowViewField).
/// @param mapping The mapping, well formed (isMapping()).
/// @param fields The fields read.
/// @return Whether it does.
bool namesRead(const json& mapping, const std::vector<std::string>& fields) {
	return fields.empty() || std::ranges::all_of(mapping.items(), [&](const auto& entry) {
		       const auto& field = entry.value().template get_ref<const std::string&>();
		       return field == rowViewField || std::ranges::find(fields, field) != fields.end();
	       });
}

/// Whether a lens fits a collection: a board needs a role to put items in columns by, or groups; a calendar a date;
/// a gallery an image. The others fit any.
/// @param lens The lens.
/// @param roles The roles the collection's fields play.
/// @param grouped Whether an outer repeat groups its items.
/// @return Whether it fits.
bool fits(std::string_view lens, const json& roles, bool grouped) {
	const auto plays = [&](std::initializer_list<const char*> names) {
		return std::ranges::any_of(names, [&](const char* name) { return roles.contains(name); });
	};
	return lens == "lens.board"      ? plays({"status", "priority", "tags"}) || grouped
	       : lens == "lens.calendar" ? plays({"date", "start"})
	       : lens == "lens.gallery"  ? plays({"image"})
	                                 : true;
}

} // namespace

std::int64_t timeOfDay(const json& moment) {
	if(moment.is_number_unsigned())
		return static_cast<std::int64_t>(moment.get<std::uint64_t>() % static_cast<std::uint64_t>(day));
	if(moment.is_number_integer()) return ((moment.get<std::int64_t>() % day) + day) % day;
	if(!moment.is_number_float()) return 0;
	const double at = std::floor(moment.get<double>());
	constexpr double farthest = 0x1p62; // well inside what a 64-bit integer holds
	if(!std::isfinite(at) || std::abs(at) >= farthest) return 0;
	const auto whole = static_cast<std::int64_t>(at);
	return ((whole % day) + day) % day;
}

bool isLensRootOf(const Record& record, std::string_view address) {
	if(!record.node) return false;
	const json& own = record.node->own;
	const auto of = own.find(lensOfKey);
	// Built at the collection's own place, where the layer put it (lensTarget() refuses one inside another's rows):
	// a node written anywhere else is built at another place
	return of != own.end() && of->is_string() && of->get_ref<const std::string&>() == address &&
	       record.path == lensBuiltPath(address);
}

bool isLensCallAt(std::string_view where, std::string_view address, std::string_view part) {
	// A call's place is its expression's, then "$" and the function's name
	const std::string_view key = part.empty() ? ".with.items.$lensItems" : ".with.group.$lensItems";
	if(!where.ends_with(key)) return false;
	where.remove_suffix(key.size());
	return where == lensBuiltPath(address);
}

std::uint64_t itemKeyOf(std::string_view address, const json& identity) {
	const std::uint64_t key = morphHash(morphHash(morphPlaceKey(address), std::string_view("lens")), identity.dump());
	return key == 0 ? 1 : key;
}

ComposedVersions& LensLayer::composed() const { return dynamic_cast<ComposedVersions&>(engine_.versions); }

const json& LensLayer::written() const {
	const auto* const versions = dynamic_cast<const ComposedVersions*>(&engine_.versions);
	return versions ? versions->unlensed() : engine_.versions.document();
}

bool LensLayer::set(std::string_view address, std::string_view lens, const json& mapping) {
	if(lens.empty()) return clear(address);
	if(!lens.starts_with("lens.") || !isMapping(mapping)) return false;
	const json* target = lensTarget(composed().unlensed(), address);
	if(!target || (target->contains("shape") && (*target)["shape"] == false)) return false;
	Walk read;
	bool dated = false;
	try {
		const json& component = engine_.builder.compiler().componentNamed(std::string(lens), "lens");
		dated =
		    component.contains("params") && component["params"].is_object() && component["params"].contains("today");
		read = walk(address, scopeAround(address), sampled);
	} catch(const DocumentError&) {
		return false;
	}
	const json roles = this->roles(address, read.fields, mapping);
	if(!namesRead(mapping, read.fields) || !fits(lens, roles, read.groups.has_value())) return false;
	json use = lensUse(address, lens, roles, dated);
	if(use.is_null()) return false;
	const std::string key(address);
	if(const auto chosen = choices_.find(address); chosen == choices_.end()) stampWritten(key);
	else if(Panel* root = lensRoot(address)) stampLens(*root, key);
	cleared_.erase(key);
	return choose(key, Choice{std::string(lens), mapping, std::move(use)});
}

bool LensLayer::choose(const std::string& address, Choice choice) {
	const auto chosen = choices_.find(address);
	std::optional<Choice> before = chosen == choices_.end() ? std::nullopt : std::optional<Choice>(chosen->second);
	choices_.insert_or_assign(address, std::move(choice));
	try {
		apply();
	} catch(const DocumentError&) { // a lens the screen can't build: the collection stays as it was shown
		if(before) choices_.insert_or_assign(address, std::move(*before));
		else choices_.erase(address);
		apply();
		return false;
	}
	return true;
}

bool LensLayer::clear(std::string_view address) {
	const auto it = choices_.find(address);
	if(it == choices_.end()) return false;
	const std::string key(address);
	if(Panel* root = lensRoot(address)) stampLens(*root, key);
	choices_.erase(it);
	known_.erase(key);
	cleared_.insert(key);
	apply();
	return true;
}

std::vector<LensChoice> LensLayer::choices() const {
	std::vector<LensChoice> out;
	out.reserve(choices_.size());
	for(const auto& [address, choice] : choices_) out.push_back({address, choice.lens, choice.mapping});
	return out;
}

std::string LensLayer::toJson() const {
	json lenses = json::array();
	for(const auto& [address, choice] : choices_)
		lenses.push_back({{"address", address}, {"lens", choice.lens}, {"mapping", choice.mapping}});
	return json{{"lenses", std::move(lenses)}}.dump();
}

std::size_t LensLayer::restore(std::string_view text) {
	if(text.size() > mostSaved) return 0;
	const json saved = json::parse(text, nullptr, false);
	if(!saved.is_object() || !saved.contains("lenses") || !saved["lenses"].is_array()) return 0;
	std::size_t chosen = 0;
	const json& lenses = saved["lenses"];
	for(std::size_t i = 0; i < lenses.size() && i < mostChoices; ++i) {
		const json& entry = lenses[i];
		if(!entry.is_object()) continue;
		const auto address = entry.find("address");
		const auto lens = entry.find("lens");
		const auto mapping = entry.find("mapping");
		if(address == entry.end() || lens == entry.end() || !address->is_string() || !lens->is_string() ||
		   lens->get_ref<const std::string&>().empty())
			continue;
		const json roles = mapping == entry.end() ? json::object() : *mapping;
		if(set(address->get_ref<const std::string&>(), lens->get_ref<const std::string&>(), roles)) ++chosen;
	}
	return chosen;
}

void LensLayer::apply() {
	if(!observing_) {
		composed().onLensMoved([this](const std::string& from, const std::string& to) { moved(from, to); });
		observing_ = true;
	}
	engine_.frame.requestMorph(MorphCause::Lens);
	build();
	if(changed_) changed_();
}

void LensLayer::build() {
	std::map<std::string, json, std::less<>> uses;
	if(!hidden_)
		for(const auto& [address, choice] : choices_) uses.emplace(address, choice.use);
	const json lensed = composed().setLenses(std::move(uses));
	stamping_ = !hidden_; // a lens's items, and those of a collection it left, get their keys after the update
	rebuild(lensed.is_null() ? composed().unlensed() : lensed);
}

void LensLayer::setDrawn(bool drawn) {
	if(hidden_ != drawn) return;
	hidden_ = !drawn;
	if(!choices_.empty()) build(); // with none, nothing to leave out or to draw again
}

void LensLayer::rebuild(const json& before) {
	// As a revision of the nodes: what was compiled for the nodes the lenses left as they were is kept, and only
	// the lists of children that changed are built again (the replaced node's and the restored one's)
	const CompiledCache& compiler = engine_.builder.compiler();
	DocumentChange change;
	change.everything = false;
	compiler.carryOver(before, engine_.versions.document(), change);
	if(!compiler.listsOnly()) { // a root, a screen or an overlay itself replaced
		engine_.document.requestUpdate("lens");
		engine_.reconciler.reconcile("lens");
		return;
	}
	for(const std::uint64_t serial : compiler.changedLists()) engine_.document.markPlaceChanged(childrenPlace(serial));
	engine_.reconciler.updateNow();
}

void LensLayer::moved(const std::string& from, const std::string& to) {
	auto choice = choices_.extract(from);
	known_.erase(from);
	lost_ = true;
	if(choice.empty() || to.empty()) return;
	const auto use = composed().lenses().find(to);
	if(use == composed().lenses().end()) return;
	choice.key() = to;
	choice.mapped().use = use->second;
	choices_.insert(std::move(choice));
}

void LensLayer::afterUpdate() {
	if(!stamping_ && !lost_) return;
	if(std::exchange(stamping_, false)) {
		for(const std::string& address : std::exchange(cleared_, {})) stampWritten(address);
		for(const auto& [address, choice] : choices_)
			if(Panel* root = lensRoot(address)) stampLens(*root, address);
	}
	if(std::exchange(lost_, false) && changed_) changed_();
}

SharedScope LensLayer::scopeAround(std::string_view address) const {
	const std::size_t step = address.rfind(childrenStep);
	if(!engine_.window || step == std::string_view::npos) return noVariables();
	const std::string parent = lensBuiltPath(engine_.forms.builtPointer(address.substr(0, step))); // a form's: /root
	for(const auto& [panel, record] : engine_.reconciler.records())
		if(record.path == parent || isRow(record.path, parent, "")) return record.locals;
	return noVariables();
}

void LensLayer::stampWritten(const std::string& address) {
	const json* target = lensTarget(composed().unlensed(), address);
	if(!engine_.window || !target) return;
	const std::string built = lensBuiltPath(engine_.forms.builtPointer(address));
	const CompiledCache& compiler = engine_.builder.compiler();
	CompiledRef outer;
	try {
		outer = compiler.resolve(*target, built);
	} catch(const DocumentError&) {
		return;
	}
	if(!outer->repeat) return;
	const std::optional<InnerRepeat> inner = innerRepeat(compiler, *outer);
	const std::optional<CompiledRepeat>& repeat = inner ? inner->node->repeat : outer->repeat;
	if(!repeat) return; // innerRepeat() finds repeats only
	const std::string relative = inner ? inner->relative : std::string();
	eachPanel(engine_.window->root(), [&](Panel& panel) {
		const Record* record = engine_.reconciler.recordOf(&panel);
		if(!record || !isRow(record->path, built, relative)) return true;
		if(const json identity = identityIn(*record->locals, *repeat, record->key); !identity.is_null())
			panel.setItemKey(itemKeyOf(address, identity));
		return false;
	});
}

void LensLayer::stampLens(Panel& root, const std::string& address) {
	std::set<std::string> seen;
	eachPanel(root, [&](Panel& panel) {
		const Record* record = engine_.reconciler.recordOf(&panel);
		if(!record || !record->node) return true;
		const json identity = lensIdentityOf(*record);
		if(!identity.is_null() && seen.insert(identity.dump()).second) panel.setItemKey(itemKeyOf(address, identity));
		return true;
	});
}

json LensLayer::lensIdentityOf(const Record& record) const {
	const json& own = record.node->own;
	if(const auto marker = own.find(lensItemKey); marker != own.end()) return identityOf(*marker, record);
	if(!record.node->repeat) return nullptr;
	// NOLINTNEXTLINE(bugprone-unchecked-optional-access): an empty one has returned above
	const std::string& name = record.node->repeat->item;
	const Scope* row = record.locals.get(); // the row's item: the nearest scope that holds it
	while(row && !row->vars.contains(name)) row = row->parent;
	if(!row) return nullptr;
	const json& item = row->vars[name];
	const auto identity = item.is_object() ? item.find("__identity") : item.end();
	return identity != item.end() ? *identity : json(nullptr);
}

json LensLayer::identityOf(const json& marker, const Record& record) const {
	const DocumentContext::ReadScope reading(engine_.document, nullptr); // a view's own reading: no dependency
	try {
		return engine_.document.evaluate(marker, *record.locals, emptyObject(), record.path + ".lensItem");
	} catch(const DocumentError&) {
		return nullptr;
	}
}

Panel* LensLayer::lensRoot(std::string_view address) const {
	if(!engine_.window) return nullptr;
	Panel* found = nullptr;
	eachPanel(engine_.window->root(), [&](Panel& panel) {
		if(found) return false;
		const Record* record = engine_.reconciler.recordOf(&panel);
		if(record && isLensRootOf(*record, address)) found = &panel;
		return !found;
	});
	return found;
}

std::optional<LensLayer::Hit> LensLayer::hitAt(const Panel& panel) const {
	if(!active()) return std::nullopt;
	Hit hit;
	for(const Panel* at = &panel; at; at = at->parent()) {
		const Record* record = engine_.reconciler.recordOf(at);
		if(!record || !record->node) continue;
		const json& own = record->node->own;
		if(hit.identity.is_null()) hit.identity = lensIdentityOf(*record); // the nearest item's
		const auto of = own.find(lensOfKey);
		if(of == own.end() || !of->is_string()) continue;
		const auto choice = choices_.find(of->get_ref<const std::string&>());
		if(choice == choices_.end() || !isLensRootOf(*record, choice->first)) continue; // only a root it built
		hit.root = at;
		hit.address = choice->first;
		hit.lens = choice->second.lens;
		return hit;
	}
	return std::nullopt;
}

void LensLayer::write(Panel& sender, const Scope& locals, const std::string& where) {
	const auto refuse = [&](const std::string& why) { engine_.report(where + ": the lens can't change this: " + why); };
	const std::optional<Hit> hit = hitAt(sender);
	if(!hit) return refuse("lensSet runs inside a lens only");
	const json* item = locals.find("item");
	const json* field = locals.find("field");
	const json* value = locals.find("value");
	if(!item || !field || !value || !field->is_string()) return refuse("it takes the item, the field and the value");
	const auto known = known_.find(hit->address);
	Change change{.target = known == known_.end() ? nullptr : targetIn(known->second, *item),
	              .field = {},
	              .value = *value,
	              .labels = nullptr};
	if(!change.target) return refuse("the item has nothing that identifies it, or it is a value the app computes");
	std::string problem = fieldAsked(known->second, field->get_ref<const std::string&>(), change);
	if(problem.empty())
		problem = change.target->collection.empty() ? writeState(sender, locals, change, where)
		                                            : writeRecord(sender, locals, change, where);
	if(!problem.empty()) refuse(problem);
}

const LensLayer::Target* LensLayer::targetIn(const Known& known, const json& item) {
	const json& identity = item.is_object() && item.contains("__identity") ? item["__identity"] : item;
	if(identity.is_null()) return nullptr;
	const auto target = known.targets.find(identity.dump());
	return target == known.targets.end() ? nullptr : &target->second;
}

std::string LensLayer::fieldAsked(const Known& known, const std::string& asked, Change& change) {
	const bool group = asked == "__group" || (!known.groupField.empty() && asked == known.groupField);
	if(group && known.groupField.empty()) return "no field of the items holds their group";
	change.field = group ? known.groupField : asked;
	if(group) change.labels = &known.labels;
	if(!data::isName(change.field) || data::isSystemField(change.field))
		return "'" + change.field + "' isn't a field it can change";
	return {};
}

std::string LensLayer::writeRecord(Panel& sender, const Scope& locals, Change& change, const std::string& where) {
	const Target& target = *change.target;
	const data::Store& store = engine_.data.store();
	const auto model = store.models().find(target.collection);
	const std::optional<data::Record> record = store.get(target.collection, target.id);
	if(model == store.models().end() || !record) return "the record is gone";
	const auto declared = model->second.fields.find(change.field);
	if(declared == model->second.fields.end()) return "the records have no field '" + change.field + "'";
	const json now = record->fields.value(change.field, json());
	if(change.labels) asGroup(change.value, now, *change.labels);
	if(const std::string_view problem = modelProblem(declared->second, change.value, now); !problem.empty())
		return "'" + change.field + "': " + std::string(problem);
	const json step{{"update", target.collection}, {"id", target.id}, {"fields", {{change.field, "{{lensValue}}"}}}};
	runChange(sender, locals, json::array({step}), std::move(change.value), where);
	return {};
}

std::string LensLayer::writeState(Panel& sender, const Scope& locals, Change& change, const std::string& where) {
	const std::string& origin = change.target->origin;
	const std::string path = statePath(origin, change.field);
	if(path.empty()) return "its place in the state isn't a plain path";
	const json& state = engine_.versions.state();
	const json::json_pointer pointer(origin + "/" + change.field);
	const json now = state.contains(pointer) ? state.at(pointer) : json();
	if(change.labels) asGroup(change.value, now, *change.labels);
	if(const std::string problem = stateProblem(change.value, now); !problem.empty())
		return "'" + change.field + "': " + problem;
	runChange(sender, locals, json::array({{{"set", path}, {"to", "{{lensValue}}"}}}), std::move(change.value), where);
	return {};
}

void LensLayer::runChange(Panel& sender, const Scope& locals, const json& step, json value, const std::string& where) {
	const SharedScope scope = extend(SharedScope(SharedScope{}, &locals), json{{"lensValue", nullptr}});
	scope->vars["lensValue"] = std::move(value);
	const DeviceMarks& marks = engine_.deviceWrites.marks();
	if(marks.active() && !marks.inScope(locals, "value").empty()) markVariable(*scope, "lensValue", {std::string()});
	static_cast<void>(engine_.runner.runSteps(step, sender, emptyObject(), *scope, where));
}

} // namespace affresco::format
