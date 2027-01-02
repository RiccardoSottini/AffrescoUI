/// @file
/// format::LensLayer, its reading part: a collection's items evaluated in place, without building them, for a lens
/// to show (`lensItems`), and the roles their fields play.

#include "LensLayer.hpp"
#include "LensWalk.hpp"

#include "ComposedVersions.hpp"
#include "ViewEngine.hpp"
#include "ShapeInference.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <exception>
#include <ranges>
#include <set>
#include <string>
#include <utility>

namespace affresco::format {

namespace {

/// The most nodes between a collection's node and the repeat inside it that LensLayer reads the items of.
constexpr int innerDepth = 8;
/// The most items any lens but the table draws.
constexpr std::size_t mostDrawn = 2000;

/// The names a field is often given for a role, which the layer reads as that role when nothing says otherwise.
struct RoleNames {
	std::string_view role;                   ///< The role.
	std::array<std::string_view, 4> names{}; ///< The fields' names, empty ones ignored.
};
/// The roles' usual names, each role once.
constexpr std::array<RoleNames, 14> roleNames{{
    {"title", {"title", "name", "label", ""}},
    {"description", {"description", "notes", "summary", ""}},
    {"date", {"date", "due", "day", ""}},
    {"start", {"start", "from", "begins", ""}},
    {"end", {"end", "until", "ends", ""}},
    {"status", {"status", "state", "stage", ""}},
    {"priority", {"priority", "", "", ""}},
    {"person", {"person", "who", "owner", "assignee"}},
    {"place", {"place", "location", "where", ""}},
    {"image", {"image", "picture", "photo", "cover"}},
    {"amount", {"amount", "price", "total", ""}},
    {"progress", {"progress", "", "", ""}},
    {"tags", {"tags", "labels", "", ""}},
    {"reference", {"reference", "link", "url", ""}},
}};

/// Whether a node a repeat builds for a row is shown: its "when", if any, holds.
/// @param engine The runtime.
/// @param node The node, with the row's variables.
/// @param scope The row's variables, with the node's "with" and "let".
/// @param where Its built place, for errors.
/// @return Whether it is.
bool isShown(const ViewEngine& engine, const CompiledNode& node, const Scope& scope, const std::string& where) {
	if(!node.when) return true;
	return truthy(node.when->evaluate(engine.document.context(scope, emptyObject()), where, "when"));
}

/// A row's key, as its repeat's "key" gives it.
/// @param engine The runtime.
/// @param repeat The repeat.
/// @param scope The row's variables, with its node's "with" and "let".
/// @param where Its built place, for errors.
/// @return The key, or null for a repeat with none.
json keyOf(const ViewEngine& engine, const CompiledRepeat& repeat, const Scope& scope, const std::string& where) {
	if(!repeat.key) return json();
	return repeat.key->evaluate(engine.document.context(scope, emptyObject()), where, "repeat.key");
}

/// Adds the fields of an item a lens is given that aren't in a list yet, leaving out its marks ("__identity"), until
/// the list holds LensLayer::mostFields. It reads a few times that many of the item's keys at most, so an item of a
/// million fields costs what one of a few hundred does.
/// @param fields The list, in first-seen order.
/// @param item The item.
void addFields(std::vector<std::string>& fields, const json& item) {
	constexpr std::size_t mostRead = LensLayer::mostFields * 4U;
	std::size_t read = 0;
	for(const auto& [name, value] : item.items()) {
		if(fields.size() >= LensLayer::mostFields || ++read > mostRead) return;
		if(!name.starts_with("__") && std::ranges::find(fields, name) == fields.end()) fields.push_back(name);
	}
}

/// Whether a field of grouped items can hold their group: its own, not a mark or a system field, and a number or a
/// text.
/// @param field The field.
/// @param value Its value in the first item.
/// @return Whether it can.
bool canHoldGroup(const std::string& field, const json& value) {
	return !field.starts_with("__") && !data::isSystemField(field) && (value.is_number() || value.is_string());
}

/// Whether a field's value names a group: its number, or its label.
/// @param value The value.
/// @param number The group's number.
/// @param labels The groups' labels.
/// @return Whether it does.
bool namesGroup(const json& value, std::size_t number, const std::vector<std::string>& labels) {
	if(value.is_number_integer()) return value.get<std::int64_t>() == static_cast<std::int64_t>(number);
	return value.is_string() && number < labels.size() && value.get_ref<const std::string&>() == labels[number];
}

/// Tells whether a role's value in `shape` is computed: an expression, or a text with one inside ("a{{x}}b", as the
/// Lisp notation's `(str ...)` writes).
/// @param field The value.
/// @return Whether it holds "{{".
bool isComputed(std::string_view field) { return field.contains("{{"); }

/// The field a lens's items hold a computed role's value in: the role after two underscores ("__image"). No data
/// field can have that name (data::isName), so a lens never writes it.
/// @param role The role.
/// @return The field.
std::string computedField(std::string_view role) { return "__" + std::string(role); }

/// The roles a node's `shape` override computes, each with its expression.
/// @param target The node.
/// @return Role to expression.
json computedRoles(const json& target) {
	json computed = json::object();
	const auto shape = target.find("shape");
	if(shape == target.end() || !shape->is_object()) return computed;
	for(const auto& [role, field] : shape->items())
		if(isShapeRole(role) && field.is_string() && isComputed(field.get_ref<const std::string&>()))
			computed[role] = field;
	return computed;
}

/// Adds the roles a node's `shape` override names: a field, or the field that holds a computed one (computedField()).
/// @param target The node.
/// @param roles Role to field: gets them.
void overriddenRoles(const json& target, json& roles) {
	const auto shape = target.find("shape");
	if(shape == target.end() || !shape->is_object()) return;
	for(const auto& [role, field] : shape->items())
		if(isShapeRole(role) && field.is_string())
			roles[role] = isComputed(field.get_ref<const std::string&>()) ? json(computedField(role)) : field;
}

/// Puts roles in the format's order (shapeRoles: the title first), then the ones an application registers, so a
/// lens that lists them (a table's columns) begins with the title.
/// @param roles Role to field.
/// @return The same, in that order.
json inRoleOrder(const json& roles) {
	json ordered = json::object();
	for(const std::string_view role : shapeRoles)
		if(const auto field = roles.find(role); field != roles.end()) ordered[std::string(role)] = *field;
	for(const auto& [role, field] : roles.items())
		if(!ordered.contains(role)) ordered[role] = field;
	return ordered;
}

/// Adds the roles the fields are named for (roleNames), for each role not given yet.
/// @param fields The fields.
/// @param roles Role to field: gets them.
void guessedRoles(const std::vector<std::string>& fields, json& roles) {
	for(const RoleNames& names : roleNames) {
		if(roles.contains(names.role)) continue;
		// NOLINTNEXTLINE(readability-qualified-auto): std::array's iterator is a pointer only in some libraries
		const auto named = std::ranges::find_if(names.names, [&](std::string_view name) {
			return !name.empty() && std::ranges::find(fields, name) != fields.end();
		});
		if(named != names.names.end()) roles[std::string(names.role)] = *named;
	}
}

/// An outer row's title, for a group's label: its name, title, label or id, or the row itself when it is a value.
/// @param row The row.
/// @return The label.
std::string labelOf(const json& row) {
	if(row.is_string()) return row.get<std::string>();
	if(!row.is_object()) return row.dump();
	for(const char* const key : {"name", "title", "label", "id"})
		if(const auto it = row.find(key); it != row.end()) return it->is_string() ? it->get<std::string>() : it->dump();
	return {};
}

/// Whether a lens maps its items' image to the rows the app draws (rowViewField).
/// @param use The lens's use, as chosen.
/// @return true if it does.
bool mapsRowView(const json& use) {
	return use.contains("with") &&
	       use["with"].value("map", json::object()).value("image", json()) == json(rowViewField);
}

/// Takes out of a written run's items the fields every one holds alike: the app's look, as the shape reads it.
/// @param items The items, changed.
void dropAlike(json& items) {
	if(items.size() < 2U) return;
	std::vector<std::string> alike;
	for(const auto& [field, value] : items.front().items())
		if(!field.starts_with("__") &&
		   std::ranges::all_of(items, [&](const json& item) { return item.value(field, json()) == value; }))
			alike.push_back(field);
	for(json& item : items)
		for(const std::string& field : alike) item.erase(field);
}

/// One item of a written run: what shapes::writtenItem() reads of its node, each value evaluated around it. A value
/// it can't compute now, or an empty one, is left out.
/// @param engine The runtime.
/// @param node The node.
/// @param document The document, for the components the node uses.
/// @param locals The variables around it.
/// @param at Where it is built.
/// @return The item.
json writtenFields(const ViewEngine& engine, const json& node, const json& document, const Scope& locals,
                   const std::string& at) {
	json item = json::object();
	// Named, as in addViewRoles(): items() keeps a pointer to the fields, which a temporary wouldn't keep for the loop
	const shapes::WrittenItem written = shapes::writtenItem(node, document);
	for(const auto& [field, value] : written.fields.items()) {
		json evaluated;
		try {
			evaluated = engine.document.evaluate(value, locals, emptyObject(), at);
		} catch(const std::exception&) {
			evaluated = nullptr; // a value it can't compute now: the item shows without it
		}
		if(!evaluated.is_null() && evaluated != json("")) item[field] = std::move(evaluated);
	}
	return item;
}

/// Gives a lens's shown items, without the lens's marks: each object a walk read.
/// @param read The items, emptied.
/// @param items Gets them.
void takeShown(json& read, json& items) {
	for(json& item : read) {
		if(!item.is_object()) continue;
		item.erase("__identity");
		item.erase("__group");
		items.push_back(std::move(item));
	}
}

} // namespace

json identityIn(const Scope& row, const CompiledRepeat& repeat, const json& key) {
	// The nearest scope that holds the item's name: what the row's bindings read as the item
	if(const json* item = row.find(repeat.item); item && item->is_object())
		for(const char* const name : {"id", "ref"})
			if(const auto it = item->find(name); it != item->end() && recordIdOf(*it)) return *it;
	return key;
}

std::optional<std::string> recordIdOf(const json& identity) {
	if(identity.is_string()) return identity.get<std::string>();
	if(identity.is_number_integer()) return identity.dump();
	return std::nullopt;
}

std::optional<InnerRepeat> innerRepeat(const CompiledCache& compiler, const CompiledNode& node) {
	struct Step {
		const json* children = nullptr;            ///< The node's children.
		std::vector<InnerRepeat::Between> chain{}; ///< The nodes from the collection's to it.
		std::string relative{};                    ///< Its place, after the outer row's.
	};
	std::vector<Step> steps{{node.children, {}, {}}};
	for(std::size_t next = 0; next < steps.size(); ++next) { // breadth first, in document order
		const Step step = steps[next];
		if(!step.children || !step.children->is_array() || std::cmp_greater(step.chain.size(), innerDepth)) continue;
		for(std::size_t i = 0; i < step.children->size(); ++i) {
			const json& child = (*step.children)[i];
			if(!child.is_object()) continue;
			const std::string relative = step.relative + ".children[" + std::to_string(i) + "]";
			CompiledRef compiled;
			try {
				compiled = compiler.resolve(child, relative);
			} catch(const DocumentError&) {
				continue; // the builder reports it
			}
			if(compiled->repeat) return InnerRepeat{step.chain, compiled, relative};
			Step deeper{compiled->children, step.chain, relative};
			deeper.chain.push_back({compiled, relative});
			steps.push_back(std::move(deeper));
		}
	}
	return std::nullopt;
}

void LensLayer::addViewRoles(const json& written, std::string_view address, Walk& read) const {
	const auto choice = choices_.find(address);
	if(choice == choices_.end()) return;
	const json& use = choice->second.use;
	if(!use.contains("with") || !use["with"].contains("map") || !use["with"]["map"].is_object()) return;
	const json& map = use["with"]["map"];
	// Named: items() keeps a pointer to the roles, and before C++23's range-for lifetime rule (GCC 13 doesn't have it)
	// a temporary would be gone before the loop reads it
	const json roles = shapes::viewRoles(written);
	for(const auto& [role, expression] : roles.items()) {
		if(read.computed.contains(role) || map.value(role, json()) != json(computedField(role))) continue;
		read.computed[role] = expression;
		read.fromView.push_back(role);
	}
}

LensLayer::Walk LensLayer::walk(std::string_view address, const SharedScope& locals, std::size_t most) const {
	const DocumentContext::BudgetScope budget(engine_.document); // the update's, when one reads the items
	Walk result;
	const json* written = lensTarget(composed().unlensed(), address);
	const std::string at = lensBuiltPath(engine_.forms.builtPointer(address)); // a form's node is built at /root
	if(!written) fail(at, "no collection is written here now");
	const CompiledCache& compiler = engine_.builder.compiler();
	const CompiledRef outer = compiler.resolve(*written, at);
	if(!outer->repeat && isListed(*written)) {
		walkListed(result, *written, locals, at, most);
		return result;
	}
	if(!outer->repeat) {
		if(writtenCount(composed().unlensed(), address) == 0) fail(at, "no collection is written here now");
		walkWritten(result, address, locals, most);
		return result;
	}
	result.computed = computedRoles(*written);
	addViewRoles(*written, address, result);
	walkRepeat(result, address, *written, locals, at, most);
	return result;
}

void LensLayer::walkRepeat(Walk& result, std::string_view address, const json& written, const SharedScope& locals,
                           const std::string& at, std::size_t most) const {
	const CompiledRef outer = engine_.builder.compiler().resolve(written, at); // compiled once, for walk()
	if(!outer->repeat) return;
	const CompiledRepeat& repeat = *outer->repeat;
	const std::optional<InnerRepeat> inner = innerRepeat(engine_.builder.compiler(), *outer);
	std::optional<ItemPlace> place;
	MarkedParts marked;
	const json rows = engine_.builder.itemsOf(repeat, *locals, at, place, marked);
	if(!rows.is_array()) return;
	if(inner) result.groups.emplace();
	const auto choice = choices_.find(address);
	const bool rowView = !inner && choice != choices_.end() && mapsRowView(choice->second.use);
	for(std::size_t k = 0; k < rows.size() && result.items.size() < most; ++k) {
		const std::string rowAt = at + "[" + std::to_string(k) + "]";
		if(result.groups) result.groups->push_back(labelOf(rows[k]));
		const SharedScope row = Builder::rowVariables(repeat, locals, place ? &*place : nullptr, rows[k], k, marked);
		SharedScope scope = row;
		const CompiledRef node = engine_.builder.scoped(outer, scope, rowAt);
		if(!isShown(engine_, *node, *scope, rowAt)) continue;
		if(inner) walkInner(result, *inner, scope, rowAt, k, most);
		else addItem(result, rows[k], *row, *scope, repeat, keyOf(engine_, repeat, *scope, rowAt), std::nullopt);
		if(rowView) // the image its row is drawn into, for the first ones (rowViews())
			result.items.back()[std::string(rowViewField)] =
			    k < mostRowViews ? json{{"source", rowViewImage(address, k)}} : json();
	}
	if(result.groups) endGroups(result, *result.groups);
}

void LensLayer::walkWritten(Walk& result, std::string_view address, const SharedScope& locals, std::size_t most) const {
	const json& document = composed().unlensed();
	const json::json_pointer first{std::string(address)};
	const json::json_pointer list = first.parent_pointer();
	const json& children = document.at(list);
	const std::size_t start = std::stoul(first.back());
	const std::size_t count = writtenCount(document, address);
	const CompiledCache& compiler = engine_.builder.compiler();
	for(std::size_t i = start; i < start + count && i < children.size() && result.items.size() < most; ++i) {
		const json& node = children[i];
		const std::string place = (list / i).to_string();
		const std::string at = lensBuiltPath(engine_.forms.builtPointer(place));
		const CompiledRef compiled = compiler.resolve(node, at);
		if(!isShown(engine_, *compiled, *locals, at)) continue;
		json item = writtenFields(engine_, node, document, *locals, at);
		const auto id = node.find("id");
		item["__identity"] = id != node.end() && id->is_string() ? *id : json(i - start);
		item["__writable"] = false; // written in the document: an edit of the document changes it, not a lens
		result.items.push_back(std::move(item));
	}
	dropAlike(result.items);
	for(std::size_t k = 0; k < result.items.size() && k < sampled; ++k) addFields(result.fields, result.items[k]);
}

void LensLayer::walkListed(Walk& result, const json& node, const SharedScope& locals, const std::string& at,
                           std::size_t most) const {
	json items;
	try {
		items = engine_.document.evaluate(node.at("items"), *locals, emptyObject(), at);
	} catch(const std::exception&) {
		return; // items it can't compute now: none
	}
	if(!items.is_array()) return;
	for(std::size_t i = 0; i < items.size() && result.items.size() < most; ++i) {
		json item = items[i].is_object() ? items[i] : json{{"value", items[i]}};
		const json id = item.value("id", json());
		item["__identity"] = id.is_string() || id.is_number() ? id : json(i);
		item["__writable"] = false; // what the node's value works out: the app's to change, not a lens's
		result.items.push_back(std::move(item));
	}
	for(std::size_t k = 0; k < result.items.size() && k < sampled; ++k) addFields(result.fields, result.items[k]);
}

void LensLayer::endGroups(Walk& result, const std::vector<std::string>& labels) const {
	if(!result.group) sampleGroup(result, labels); // fewer than sampled: all of them
	result.known.labels = labels;
	result.known.groupField = groupFieldOf(result);
}

void LensLayer::walkInner(Walk& result, const InnerRepeat& inner, SharedScope scope, const std::string& rowAt,
                          std::size_t group, std::size_t most) const {
	const std::optional<CompiledRepeat>& repeat = inner.node->repeat;
	if(!repeat) return; // innerRepeat() finds repeats only
	// NOLINTNEXTLINE(bugprone-unchecked-optional-access): an empty one has returned
	const CompiledRepeat& rows = *repeat;
	for(const InnerRepeat::Between& between : inner.chain) // their "with" and "let", which the inner list may read
		static_cast<void>(engine_.builder.scoped(between.node, scope, rowAt + between.relative));
	const std::string innerAt = rowAt + inner.relative;
	std::optional<ItemPlace> place;
	MarkedParts marked;
	const json items = engine_.builder.itemsOf(rows, *scope, innerAt, place, marked);
	if(!items.is_array()) return;
	for(std::size_t j = 0; j < items.size() && result.items.size() < most; ++j) {
		const std::string itemAt = innerAt + "[" + std::to_string(j) + "]";
		// NOLINTNEXTLINE(bugprone-unchecked-optional-access): checked in the same expression
		const ItemPlace* const placed = place ? &*place : nullptr;
		const SharedScope row = Builder::rowVariables(rows, scope, placed, items[j], j, marked);
		SharedScope itemScope = row;
		const CompiledRef node = engine_.builder.scoped(inner.node, itemScope, itemAt);
		if(!isShown(engine_, *node, *itemScope, itemAt)) continue;
		addItem(result, items[j], *row, *itemScope, *repeat, keyOf(engine_, *repeat, *itemScope, itemAt), group);
	}
}

void LensLayer::addItem(Walk& result, const json& item, const Scope& row, const Scope& scoped,
                        const CompiledRepeat& repeat, const json& key, std::optional<std::size_t> group) const {
	const json identity = identityIn(scoped, repeat, key);
	const json* record = nullptr;
	Target target = placeOf(result, item, identity, row.origin(), record);
	// The item as the app gives it, its fields first and in its order, then those only its record holds
	json merged = item.is_object() ? item : json{{"value", item}};
	if(record)
		for(const auto& [name, value] : record->items())
			if(!merged.contains(name)) merged[name] = value;
	const bool writable = !identity.is_null() && (!target.collection.empty() || !target.origin.empty());
	merged["__identity"] = identity;
	merged["__writable"] = writable;
	if(group) merged["__group"] = *group;
	for(const auto& [role, expression] : result.computed.items()) {
		const Scope over{&scoped, nullptr, json{{"it", merged}}, {}, {}}; // as the shape's inference binds it
		try {
			merged[computedField(role)] = engine_.document.evaluate(expression, over, emptyObject(), "shape." + role);
		} catch(const std::exception&) {
			merged[computedField(role)] = nullptr; // a role the item can't compute: the lens shows it without one
		}
	}
	if(result.items.size() < sampled) addFields(result.fields, merged);
	if(writable) result.known.targets.insert_or_assign(identity.dump(), std::move(target));
	result.items.push_back(std::move(merged));
	if(result.groups && result.items.size() == sampled)
		sampleGroup(result, *result.groups); // as a walk of the sampled ends
}

LensLayer::Target LensLayer::placeOf(Walk& read, const json& item, const json& identity, const std::string& origin,
                                     const json*& record) const {
	record = nullptr;
	// An item that lies in the state is set there, even with an id a stored record also has
	if(!origin.empty() && !origin.starts_with("/~")) return Target{{}, {}, origin};
	const std::optional<std::string> id = recordIdOf(identity);
	if(!id || !item.is_object()) return {};
	// A record's id is unique only in its collection (each counts from "1"): the item is the record of the one
	// collection that holds its id, and only if every field they share is equal, as shapes resolve records
	Target found;
	const json* agreed = nullptr;
	for(const auto& [name, model] : engine_.data.store().models()) {
		const json* held = heldRecord(read, name, *id);
		if(!held) continue;
		if(!found.collection.empty() || !shapes::agreesWithRecord(item, *held, "id"))
			return {}; // two collections hold that id, or it isn't that record: it can't tell which
		found = Target{name, *id, {}};
		agreed = held;
	}
	record = agreed;
	return found;
}

const json* LensLayer::heldRecord(Walk& read, const std::string& collection, const std::string& id) const {
	auto ids = read.stored.find(collection);
	if(ids == read.stored.end()) {
		std::optional<std::unordered_map<std::string, const json*>> held;
		const json* records = engine_.data.currentRecords(collection);
		if(records && records->size() < data::Limits::queryResults) { // all of them
			held.emplace();
			for(const json& stored : *records)
				if(const auto at = stored.find("id"); at != stored.end() && at->is_string())
					held->emplace(*at, &stored);
		}
		ids = read.stored.emplace(collection, std::move(held)).first;
	}
	if(ids->second) {
		// NOLINTNEXTLINE(bugprone-unchecked-optional-access): the if around it has checked it
		const std::unordered_map<std::string, const json*>& byId = *ids->second;
		const auto at = byId.find(id);
		return at == byId.end() ? nullptr : at->second;
	}
	const std::optional<data::Record> held = engine_.data.store().get(collection, id);
	if(!held) return nullptr;
	return &read.fetched.insert_or_assign(collection + '\n' + id, held->toJson()).first->second;
}

void LensLayer::sampleGroup(Walk& read, const std::vector<std::string>& labels) const {
	read.known.labels = labels;
	const std::string field = groupFieldOf(read);
	json group{{"field", field.empty() ? std::string("__group") : field}, {"labels", labels}};
	// The field holds each outer row's number or its label (groupFieldOf()): the columns' values are those
	const auto sample = read.items | std::views::take(sampled);
	const bool numbers = std::ranges::any_of(
	    sample, [&](const json& item) { return !field.empty() && item.contains(field) && item[field].is_number(); });
	json values = json::array();
	for(std::size_t k = 0; k < labels.size(); ++k)
		values.push_back(field.empty() || numbers ? json(k) : json(labels[k]));
	group["values"] = std::move(values);
	read.group = std::move(group);
}

std::string LensLayer::groupFieldOf(const Walk& read) const {
	const json* first = nullptr;
	std::set<std::size_t> groups;
	for(std::size_t i = 0; i < read.items.size() && i < sampled; ++i)
		if(const auto group = read.items[i].find("__group"); group != read.items[i].end()) {
			if(!first) first = &read.items[i];
			groups.insert(group->get<std::size_t>());
		}
	if(!first || groups.size() < 2) return {};
	for(const auto& [field, value] : first->items())
		if(canHoldGroup(field, value) && holdsGroups(read, field)) return field;
	return {};
}

bool LensLayer::holdsGroups(const Walk& read, const std::string& field) const {
	const data::Models& models = engine_.data.store().models();
	for(std::size_t i = 0; i < read.items.size() && i < sampled; ++i) {
		const json& item = read.items[i];
		const auto group = item.find("__group");
		if(group == item.end()) continue;
		const auto at = item.find(field);
		const auto target = read.known.targets.find(item["__identity"].dump());
		if(at == item.end() || target == read.known.targets.end()) return false;
		const std::string& collection = target->second.collection;
		const auto model = models.find(collection);
		const bool written = collection.empty() || (model != models.end() && model->second.fields.contains(field));
		if(!written || !namesGroup(*at, group->get<std::size_t>(), read.known.labels)) return false;
	}
	return true;
}

json LensLayer::items(std::string_view address, std::string_view part, const Scope& locals, const std::string& where) {
	const auto choice = choices_.find(address);
	if(choice == choices_.end()) fail(lensBuiltPath(address), "no lens shows this collection");
	// Only the call the layer wrote reads them: one a program built, past the check of the document, reads nothing
	if(!isLensCallAt(where, address, part)) fail(where, "lensItems() is the lens layer's own");
	// The lens's own "with" is being evaluated: its parent is where the collection's node would be
	const Scope& around = locals.parent ? *locals.parent : locals;
	const SharedScope scope(SharedScope{}, &around); // borrowed for the walk, which keeps none of it
	const std::uint64_t state = engine_.document.stateVersion();
	const std::uint64_t changes = engine_.data.store().changes();
	std::optional<Grouped> last = std::exchange(grouped_, std::nullopt);
	if(part == "group") {
		// The node reads its items, then their group: the walk of the items read it on its way, with the same values.
		// What the layer reads of its variables together covers this one (ScopeLayer::read()).
		if(last && last->address == address && last->around == &around && last->state == state &&
		   last->store == changes)
			return std::move(last->group);
		Walk read = walk(address, scope, sampled);
		return read.group ? std::move(*read.group) : json(nullptr);
	}
	if(!part.empty()) fail(lensBuiltPath(address), "lensItems() reads the items or their \"group\"");
	Walk read = walk(address, scope, choice->second.lens == "lens.table" ? mostItems : mostDrawn);
	known_.insert_or_assign(std::string(address), std::move(read.known));
	grouped_ = Grouped{std::string(address), &around, state, changes, read.group ? std::move(*read.group) : json()};
	return std::move(read.items);
}

std::optional<LensLayer::Shown> LensLayer::shown(const Panel& panel) const {
	if(!active()) return std::nullopt;
	const Record* record = engine_.reconciler.recordOf(&panel);
	if(!record || !record->node) return std::nullopt;
	const auto of = record->node->own.find(lensOfKey);
	if(of == record->node->own.end() || !of->is_string() || !choices_.contains(of->get_ref<const std::string&>()) ||
	   !isLensRootOf(*record, of->get_ref<const std::string&>()))
		return std::nullopt;
	Shown shown{.address = of->get<std::string>(), .locals = scopeAround(of->get_ref<const std::string&>())};
	Walk read;
	try {
		const DocumentContext::ReadScope quiet(engine_.document, nullptr);
		read = walk(shown.address, shown.locals, mostDrawn);
	} catch(const DocumentError&) {
		return std::nullopt;
	}
	takeShown(read.items, shown.items);
	if(read.groups && !read.known.groupField.empty()) shown.group = ShapeGroup{read.known.groupField, *read.groups};
	shown.fromView = std::move(read.fromView);
	if(const json* target = lensTarget(composed().unlensed(), shown.address)) {
		shown.written = !target->contains("repeat") && !isListed(*target);
		const auto shape = target->find("shape"); // a written run's first node's is its own, not the run's
		if(shape != target->end() && !shown.written) shown.shape = &*shape;
	}
	return shown;
}

json LensLayer::roles(std::string_view address, const std::vector<std::string>& fields, const json& mapping) const {
	json roles = json::object();
	if(const std::optional<Shape> shape = engine_.runtime.shapeOf(address)) {
		for(const auto& [role, field] : shape->roles) roles[role] = isComputed(field) ? computedField(role) : field;
	} else {
		if(const json* target = lensTarget(composed().unlensed(), address)) overriddenRoles(*target, roles);
		guessedRoles(fields, roles);
	}
	for(const auto& [role, field] : mapping.items()) roles[role] = field;
	return inRoleOrder(roles);
}

} // namespace affresco::format
