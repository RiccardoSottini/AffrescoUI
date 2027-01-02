/// @file
/// The collections of a running screen (Collections.hpp). The walk goes over the built panels in document order and
/// reads their records: each repeated element of a children list is one instance of a collection, written once at its
/// address and built once per row of the repeats around it. The instances of one address make one collection, or,
/// when a field of their items names the row of the nearest repeat around them, one collection grouped by it and
/// addressed where that outer repeat is written. A lens the person put in a collection's place is told as that
/// collection, read as the lens reads it. Its items are typed, given roles and resolved to data records
/// (ShapeInference.hpp); the node's `shape` then corrects the roles, role by role.

#include "Collections.hpp"

#include "ChildList.hpp"
#include "CompiledNode.hpp"
#include "ViewEngine.hpp"
#include "LensNodes.hpp"
#include "NodeKeys.hpp"
#include "Record.hpp"
#include "StateTypes.hpp"
#include "ShapeInference.hpp"

#include <affresco/data/Store.hpp>

#include "affresco/render/Panel.hpp"
#include "affresco/render/Window.hpp"

#include <algorithm>
#include <exception>
#include <optional>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace affresco::format::shapes {

namespace {

/// A key as a token of a JSON Pointer (RFC 6901).
/// @param key The key.
/// @return The token.
std::string pointerToken(std::string_view key) {
	std::string token;
	for(const char c : key) {
		if(c == '~') token += "~0";
		else if(c == '/') token += "~1";
		else token += c;
	}
	return token;
}

/// Where a place is written, as a JSON Pointer: "root.children[2][3].children[0]" (the row number after an element's
/// number left out) → "/root/children/2/children/0".
/// @param at The place, as records and children lists keep it.
/// @return The pointer.
std::string writtenAt(std::string_view at) {
	std::string pointer;
	std::size_t i = 0;
	while(i < at.size()) {
		const std::size_t end = std::min(at.find_first_of(".[", i), at.size());
		pointer += '/';
		pointer += pointerToken(at.substr(i, end - i));
		i = end;
		for(bool element = true; i < at.size() && at[i] == '['; element = false) {
			const std::size_t close = std::min(at.find(']', i), at.size());
			if(element) pointer += "/" + std::string(at.substr(i + 1, close - i - 1));
			i = close + 1;
		}
		if(i < at.size() && at[i] == '.') ++i;
	}
	return pointer;
}

/// One built instance of a repeated element: a repeat inside one row of the repeats around it.
struct Instance {
	const ListEntry* entry = nullptr; ///< The element, with its rows.
	const Record* holder = nullptr;   ///< The record of the panel the rows are built in.
	const Panel* panel = nullptr;     ///< That panel.
	std::string address{};            ///< Where the element is written.
	const ListEntry* outer = nullptr; ///< The nearest repeated element around it, or nullptr.
	std::size_t outerRow = 0;         ///< The row of that element it is built in.
	std::string outerAddress{};       ///< Where that element is written.
	std::size_t order = 0;            ///< When the walk found it.
};

/// The row of a repeated element a panel is.
struct RowOf {
	const ListEntry* entry = nullptr; ///< The element.
	std::size_t row = 0;              ///< The row's number.
	std::string address{};            ///< Where the element is written.
};

/// A `list`, `table` or `tree` node the walk found.
struct NodeFound {
	const Record* record = nullptr; ///< Its record.
	const Panel* panel = nullptr;   ///< Its panel.
	std::size_t order = 0;          ///< When the walk found it.
};

/// A run of siblings of one kind the walk found: a collection written out item by item (writtenRuns()).
struct WrittenFound {
	const Panel* panel = nullptr; ///< The panel they are built in.
	std::string address{};        ///< Where its first node is written.
	/// Its nodes that are built, each with its index in the children as written.
	std::vector<std::pair<std::size_t, const ListEntry*>> members{};
	std::size_t order = 0; ///< When the walk found it.
};

/// What the walk finds: the instances of repeats, and the `list`, `table` and `tree` nodes, in document order.
struct Walk {
	std::vector<Instance> instances{};              ///< The repeats' instances.
	std::vector<NodeFound> nodes{};                 ///< The list, table and tree nodes.
	std::vector<WrittenFound> written{};            ///< The runs of siblings of one kind.
	std::vector<NodeFound> lensed{};                ///< The roots of the lenses the person put in collections' place.
	std::unordered_map<const Panel*, RowOf> rows{}; ///< The rows built, by panel.
	std::size_t found = 0;                          ///< How many it has found so far.
};

/// A row's item.
/// @param entry The repeated element.
/// @param row The row.
/// @return Its item, or null.
json itemOf(const ListEntry& entry, const ListRow& row) {
	if(!row.scope) return nullptr;
	const auto item = row.scope->vars.find(entry.compiledRepeat().item);
	return item == row.scope->vars.end() ? json() : *item;
}

/// The items of an instance's rows that are shown.
/// @param instance The instance.
/// @return Them.
json shownItems(const Instance& instance) {
	json items = json::array();
	for(const ListRow& row : instance.entry->rows)
		if(row.shown) items.push_back(itemOf(*instance.entry, row));
	return items;
}

/// Adds the panels of a repeated element's shown rows.
/// @param entry The element.
/// @param rows Gets them, in order.
void addRows(const ListEntry& entry, std::vector<const Panel*>& rows) {
	for(const ListRow& row : entry.rows)
		if(row.shown && row.panel) rows.push_back(row.panel);
}

/// Tells whether a panel's record is a lens's root, which a walk tells as the collection written in its place.
/// @param engine The runtime.
/// @param record The record.
/// @return true when a lens is chosen and the record's node is one's root.
bool isLensRoot(const ViewEngine& engine, const Record& record) {
	return engine.lenses.active() && record.node && record.node->own.contains(lensOfKey);
}

/// A built child's place as written: the list it lies in (a JSON Pointer) and its index there.
using WrittenPlace = std::pair<std::string, std::size_t>;

/// Where a child a panel builds is written, when it is a node of the document's own trees (addWritten()).
/// @param engine The runtime.
/// @param entry The child.
/// @return Its place, or std::nullopt for a repeat's, a text's or one with no place in a list.
std::optional<WrittenPlace> placeOf(const ViewEngine& engine, const ListEntry& entry) {
	if(entry.repeat || !entry.node) return std::nullopt;
	const std::string pointer = engine.forms.writtenPointer(writtenAt(entry.at));
	const std::size_t slash = pointer.rfind('/');
	if(slash == std::string::npos) return std::nullopt;
	const std::string_view index = std::string_view(pointer).substr(slash + 1);
	if(index.empty() || !std::ranges::all_of(index, [](char c) { return c >= '0' && c <= '9'; })) return std::nullopt;
	return WrittenPlace{pointer.substr(0, slash), std::stoul(std::string(index))};
}

/// The list the first child of a panel that is written in the document's own trees lies in (placeOf()).
/// @param engine The runtime.
/// @param entries The panel's children.
/// @return The list, a JSON Pointer, or empty for none.
std::string firstList(const ViewEngine& engine, const std::vector<ListEntry>& entries) {
	for(const ListEntry& entry : entries)
		if(std::optional<WrittenPlace> place = placeOf(engine, entry)) return std::move(place->first);
	return {};
}

/// The list of children a document writes at a place.
/// @param written The document, as written.
/// @param list The place, a JSON Pointer.
/// @return The list, or nullptr where none is written.
const json* childrenAt(const json& written, const std::string& list) {
	try {
		const json::json_pointer at{list};
		return written.contains(at) ? &written.at(at) : nullptr;
	} catch(const json::exception&) {
		return nullptr; // no place of the document's own
	}
}

/// Adds the runs of siblings of one kind a panel's children are built from, where they are written in the document's
/// own trees (writtenRuns()) and no repeat's rows hold them.
/// @param engine The runtime.
/// @param record The panel's record.
/// @param panel The panel.
/// @param walk Gets them.
void addWritten(const ViewEngine& engine, const Record& record, const Panel& panel, Walk& walk) {
	const std::vector<ListEntry>& entries = record.list.entries;
	if(entries.size() < fewestWritten) return;
	const std::string list = firstList(engine, entries); // they all lie in one written list, the first one's
	if(list.empty()) return;
	const json& written = engine.lenses.written();
	const json* children = childrenAt(written, list);
	if(!children) return;
	const std::vector<WrittenRun> runs = writtenRuns(*children); // most lists have none: their entries aren't read
	if(runs.empty()) return;
	std::vector<std::pair<std::size_t, const ListEntry*>> built;
	for(const ListEntry& entry : entries)
		if(const std::optional<WrittenPlace> place = placeOf(engine, entry); place && place->first == list)
			built.emplace_back(place->second, &entry);
	if(built.size() < fewestWritten) return;
	for(const WrittenRun& run : runs) {
		WrittenFound found{&panel, list + "/" + std::to_string(run.first)};
		// Inside a repeat's rows, or no node of the screen's trees. Not lensTarget(): it reads the list's runs again,
		// and once per run that would cost the square of the list's length
		if(!takesLens(written, found.address)) continue;
		for(const auto& [index, entry] : built)
			if(index >= run.first && index < run.first + run.count) found.members.emplace_back(index, entry);
		found.order = walk.found++;
		walk.written.push_back(std::move(found));
	}
}

/// Adds the repeats a panel's children are built from, each with the row of the repeat around it.
/// @param engine The runtime.
/// @param record The panel's record.
/// @param panel The panel.
/// @param around The row of the nearest repeat around it, or nullptr.
/// @param walk Gets them, and their rows' panels.
void addRepeats(const ViewEngine& engine, const Record& record, const Panel& panel, const RowOf* around, Walk& walk) {
	for(const ListEntry& entry : record.list.entries) {
		if(!entry.repeat || !entry.node || !entry.node->repeat) continue;
		Instance instance{&entry, &record, &panel, engine.forms.writtenPointer(writtenAt(entry.at))};
		instance.order = walk.found++;
		if(around) {
			instance.outer = around->entry;
			instance.outerRow = around->row;
			instance.outerAddress = around->address;
		}
		for(std::size_t k = 0; k < entry.rows.size(); ++k)
			if(entry.rows[k].panel) walk.rows[entry.rows[k].panel] = {&entry, k, instance.address};
		walk.instances.push_back(std::move(instance));
	}
}

/// Goes over a panel and what lies below it, in document order.
/// @param engine The runtime.
/// @param panel The panel.
/// @param around The row of the nearest repeat around it, or nullptr.
/// @param walk Gets what it finds.
void walkPanel(ViewEngine& engine, const Panel& panel, const RowOf* around, Walk& walk) {
	if(const Record* record = engine.reconciler.recordOf(&panel)) {
		// A lens is the person's view of the collection written here: told as that collection, and its own repeats
		// are no collections of the app
		if(isLensRoot(engine, *record)) {
			walk.lensed.push_back({record, &panel, walk.found++});
			return;
		}
		if(record->type == "list" || record->type == "table" || record->type == "tree")
			walk.nodes.push_back({record, &panel, walk.found++});
		addRepeats(engine, *record, panel, around, walk);
		if(!around) addWritten(engine, *record, panel, walk);
	}
	for(const std::unique_ptr<Panel>& child : panel.children()) {
		const auto row = walk.rows.find(child.get());
		walkPanel(engine, *child, row != walk.rows.end() ? &row->second : around, walk);
	}
}

/// The `stateTypes` type of the items of a list that lies in the state.
/// @param engine The runtime.
/// @param entry The repeated element.
/// @return The type, or nullptr if none is declared.
const json* stateItemType(const ViewEngine& engine, const ListEntry& entry) {
	if(!entry.placed) return nullptr;
	const json& document = engine.versions.document();
	const auto types = document.find("stateTypes");
	if(types == document.end() || !types->is_object()) return nullptr;
	std::string place = entry.place();
	if(place.starts_with("/state/")) place.erase(0, std::string_view("/state").size());
	const json* type = nullptr;
	std::size_t i = 0;
	while(i < place.size() && place[i] == '/') {
		const std::size_t end = std::min(place.find('/', i + 1), place.size());
		const std::string key = place.substr(i + 1, end - i - 1);
		const bool number = !key.empty() && std::ranges::all_of(key, [](char c) { return c >= '0' && c <= '9'; });
		if(!type) {
			const auto found = types->find(key);
			if(found == types->end()) return nullptr;
			type = &*found;
		} else type = typeInside(*type, number ? nullptr : &key);
		if(!type) return nullptr;
		i = end;
	}
	return type ? typeInside(*type, nullptr) : nullptr;
}

/// The items of the inner list in one outer row that isn't built: its `in`, evaluated in the row's variables.
/// @param engine The runtime.
/// @param inner The inner repeated element (of another row).
/// @param row The outer row.
/// @return The items, or an empty list if it can't be evaluated.
json evaluatedItems(const ViewEngine& engine, const ListEntry& inner, const ListRow& row) {
	if(!row.scope) return json::array();
	try {
		const DocumentContext::ReadScope quiet(engine.document, nullptr);
		json list = inner.compiledRepeat().list.evaluate(engine.document.context(*row.scope, emptyObject()), inner.at,
		                                                 "repeat.in");
		return list.is_array() ? std::move(list) : json::array();
	} catch(const std::exception&) {
		return json::array();
	}
}

/// The node's `shape`, from the first of some nodes that has one.
/// @param nodes The nodes, the first looked at first (nullptr is skipped).
/// @return It, or nullptr if none has one.
const json* shapeOverride(std::initializer_list<const CompiledNode*> nodes) {
	for(const CompiledNode* node : nodes) {
		if(!node || !node->own.is_object()) continue;
		if(const auto shape = node->own.find("shape"); shape != node->own.end()) return &*shape;
	}
	return nullptr;
}

/// Tells whether a role's value in `shape` is computed: an expression, or a text with one inside ("a{{x}}b", as the
/// Lisp notation's `(str ...)` writes).
/// @param value The value.
/// @return Whether it holds "{{".
bool isExpression(std::string_view value) { return value.contains("{{"); }

/// Tells whether the running work budget is spent: what is evaluated after it reads as null.
/// @param engine The runtime.
/// @return Whether a budget runs and has no operation or step left.
bool budgetSpent(const ViewEngine& engine) {
	const WorkBudget* left = engine.document.budget();
	return left != nullptr && (left->operations == 0 || left->steps == 0);
}

/// Evaluates a role's expression per item, with `it` bound, and keeps each value in the item under the expression as
/// written. Once the work budget is spent the rest read as null without being evaluated, so a collection of many
/// items costs one failed evaluation, not one per item.
/// @param engine The runtime.
/// @param field The expression.
/// @param where Its place, for errors.
/// @param locals The variables the collection's element is built in.
/// @param items The items; each object gets the value.
void evaluateRole(const ViewEngine& engine, const std::string& field, const std::string& where,
                  const SharedScope& locals, json& items) {
	const DocumentContext::ReadScope quiet(engine.document, nullptr);
	for(json& item : items) {
		if(!item.is_object()) continue;
		json result;
		try {
			if(!budgetSpent(engine)) {
				const Scope scope{locals.get(), locals, json{{"it", item}}, {}, {}};
				result = engine.document.evaluate(field, scope, emptyObject(), where);
			}
		} catch(const std::exception&) {
			result = nullptr;
		}
		item[field] = std::move(result);
	}
}

/// Corrects a shape with the node's `shape`, role by role. An expression role is evaluated per item with `it` bound,
/// and its value kept in the item under the expression as written, which the role then names.
/// @param engine The runtime.
/// @param shape The node's `shape` (an object; shapeProblem()).
/// @param locals The variables the collection's element is built in.
/// @param found The collection; its shape and items get the corrections.
void applyOverride(const ViewEngine& engine, const json& shape, const SharedScope& locals, Collection& found) {
	Shape& inferred = found.shape;
	for(const auto& [role, value] : shape.items()) {
		if(!isShapeRole(role) || !value.is_string()) continue;
		const std::string& field = value.get_ref<const std::string&>();
		for(ShapeField& other : inferred.fields)
			if(other.role == role) other.role.clear();
		if(const auto previous = inferred.roles.find(role); previous != inferred.roles.end())
			inferred.roles.erase(previous);
		if(isExpression(field)) {
			evaluateRole(engine, field, found.address + ".shape." + role, locals, found.items);
		} else {
			for(ShapeField& named : inferred.fields) {
				if(named.name != field) continue;
				if(!named.role.empty()) inferred.roles.erase(named.role);
				named.role = role;
			}
		}
		inferred.roles[role] = field;
	}
}

/// Keeps in an item what its row draws for each role read from the view (applyViewRoles()), under the expression.
/// @param engine The runtime.
/// @param row The item's row, whose variables the expressions are evaluated in.
/// @param roles Role to the expression its row draws it with.
/// @param address The collection's address, for the evaluation's place.
/// @param item The item, changed.
void addViewValues(const ViewEngine& engine, const ListRow& row, const json& roles, const std::string& address,
                   json& item) {
	for(const auto& [role, expression] : roles.items()) {
		json value;
		try {
			if(row.scope && !budgetSpent(engine)) {
				const Scope scope{row.scope.get(), row.scope, json{{"it", item}}, {}, {}};
				value = engine.document.evaluate(expression, scope, emptyObject(), address + ".view");
			}
		} catch(const std::exception&) {
			value = nullptr;
		}
		item[viewRoleText(expression)] = std::move(value);
	}
}

/// Gives a repeat's collection of records the roles its rows draw (viewRoles()), when its fields name no title and no
/// image and its node writes no shape: each evaluated in its row's variables and kept in the item under the expression,
/// which the role then names, as an override's is.
/// @param engine The runtime.
/// @param parts The repeat's instances, whose shown rows are the items in order.
/// @param found The collection; its shape and items get the roles.
void applyViewRoles(const ViewEngine& engine, std::span<const Instance* const> parts, Collection& found) {
	Shape& shape = found.shape;
	if(shape.kind != ShapeKind::Records || shape.roles.contains("title") || shape.roles.contains("image")) return;
	const json* written = lensTarget(engine.lenses.written(), found.address);
	if(!written) return;
	const json roles = viewRoles(*written);
	if(roles.empty()) return;
	const DocumentContext::ReadScope quiet(engine.document, nullptr);
	std::size_t k = 0;
	for(const Instance* part : parts)
		for(const ListRow& row : part->entry->rows) {
			if(!row.shown) continue;
			if(k >= found.items.size()) return;
			json& item = found.items[k++];
			if(item.is_object()) addViewValues(engine, row, roles, found.address, item);
		}
	for(const auto& [role, expression] : roles.items()) {
		shape.roles[role] = viewRoleText(expression);
		shape.fromView.push_back(role);
	}
}

/// Types a collection's items, gives their fields roles and resolves their records.
/// @param engine The runtime.
/// @param records The records the inference read.
/// @param items The items; merged with their records.
/// @param key The repeat's `key` as written; empty for none.
/// @param itemType The `stateTypes` type of the items, or nullptr.
/// @return The shape, but for its address and group.
Shape shapeOf(const ViewEngine& engine, Records& records, json& items, std::string_view key, const json* itemType) {
	Shape shape;
	shape.count = items.size();
	const data::Store& store = records.store();
	shape.identity = identityOf(items, key);
	shape.record = recordCollection(records, items, shape.identity);
	Evidence evidence{.itemType = itemType};
	if(!shape.record.empty()) {
		mergeRecords(records, items, shape.record, shape.identity);
		if(const auto model = store.models().find(shape.record); model != store.models().end())
			evidence.model = &model->second;
	}
	std::vector<TypedField> fields = fieldsOf(items, evidence);
	shape.kind = kindOf(items, fields);
	if(shape.kind != ShapeKind::Series) shape.roles = assignRoles(engine.shapes, fields);
	for(TypedField& typed : fields) shape.fields.push_back(std::move(typed.field));
	return shape;
}

/// Tells whether a text is a plain field name: letters, digits and underscores.
/// @param text The text.
/// @return Whether it is, and not empty.
bool isFieldName(std::string_view text) {
	return !text.empty() && std::ranges::all_of(text, [](char c) {
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
	});
}

/// The field of the items the repeat's `key` names: `"key": "id"`, or `{{card.id}}` with `card` the item.
/// @param entry The repeated element.
/// @return It, or empty for none, or for a key that is any other expression.
std::string keyOf(const ListEntry& entry) {
	const json& own = entry.node->own;
	const auto repeat = own.find("repeat");
	if(repeat == own.end() || !repeat->is_object()) return {};
	const auto written = repeat->find("key");
	if(written == repeat->end() || !written->is_string()) return {};
	std::string_view key = written->get_ref<const std::string&>();
	if(key.starts_with("{{") && key.ends_with("}}")) {
		key = key.substr(2, key.size() - 4);
		const std::string item = entry.compiledRepeat().item + ".";
		if(!key.starts_with(item)) return {};
		key.remove_prefix(item.size());
	}
	return isFieldName(key) ? std::string(key) : std::string();
}

/// The instances of one address, in document order, and where they lie.
struct Group {
	std::string address{};                ///< Where the element is written.
	std::vector<const Instance*> parts{}; ///< Its instances.
	bool inner = false;                   ///< Whether it is grouped into the collection of the repeat around it.
	bool outer = false;                   ///< Whether the collection of a repeat inside it is grouped by it.
};

/// The outer rows of a grouping, each with its inner items: the built rows' items, else the inner list evaluated in
/// the outer row's variables.
/// @param engine The runtime.
/// @param outer The outer repeat's one instance.
/// @param inner The inner repeat's instances.
/// @return The rows.
std::vector<OuterRow> outerRows(const ViewEngine& engine, const Instance& outer,
                                std::span<const Instance* const> inner) {
	std::vector<OuterRow> rows;
	const ListEntry& entry = *outer.entry;
	for(std::size_t k = 0; k < entry.rows.size(); ++k) {
		OuterRow row{.item = itemOf(entry, entry.rows[k]), .index = k};
		const auto built = std::ranges::find_if(
		    inner, [&](const Instance* part) { return part->outer == &entry && part->outerRow == k; });
		row.inner =
		    built != inner.end() ? shownItems(**built) : evaluatedItems(engine, *inner.front()->entry, entry.rows[k]);
		rows.push_back(std::move(row));
	}
	return rows;
}

/// Makes a grouped collection: the inner repeat's items, grouped by the outer repeat's rows.
/// @param engine The runtime.
/// @param records The records the inference read.
/// @param outer The outer repeat's instance.
/// @param inner The inner repeat's instances.
/// @param rows The outer rows (outerRows()).
/// @param field The field that names them (groupField()).
/// @return The collection, or std::nullopt if its node says `"shape": false`, or if its items are the app's commands
/// (isCommandList()) and its node writes no shape.
std::optional<Found> grouped(const ViewEngine& engine, Records& records, const Instance& outer,
                             std::span<const Instance* const> inner, std::span<const OuterRow> rows,
                             const std::string& field) {
	Found found;
	Collection& collection = found.collection;
	collection.address = outer.address;
	collection.panel = outer.panel;
	for(const OuterRow& row : rows)
		for(const json& item : row.inner) collection.items.push_back(item);
	const ListEntry& entry = *inner.front()->entry;
	const json* shape = shapeOverride(
	    {outer.entry->node.get(), outer.holder->node.get(), entry.node.get(), inner.front()->holder->node.get()});
	if(shape && shape->is_boolean()) return std::nullopt;
	if(!shape && isCommandList(collection.items)) return std::nullopt;
	collection.shape = shapeOf(engine, records, collection.items, keyOf(entry), stateItemType(engine, entry));
	json outerItems = json::array();
	for(const OuterRow& row : rows) outerItems.push_back(row.item);
	std::vector<TypedField> outerFields = fieldsOf(outerItems, {});
	const auto titles = assignRoles(engine.shapes, outerFields);
	const auto title = titles.find("title");
	collection.shape.group = ShapeGroup{field, groupLabels(rows, title != titles.end() ? title->second : "")};
	collection.shape.address = collection.address;
	found.holders.push_back(outer.panel);
	for(const Instance* part : inner) found.holders.push_back(part->panel);
	addRows(*outer.entry, found.rows);
	for(const Instance* part : inner) addRows(*part->entry, found.rows);
	if(shape && shape->is_object()) applyOverride(engine, *shape, entry.locals, collection);
	return found;
}

/// Makes the collection of one address's instances.
/// @param engine The runtime.
/// @param records The records the inference read.
/// @param parts The instances.
/// @param commands The addresses of the app's commands found so far: gets this one's if its items are (no shape).
/// @return The collection, or std::nullopt if its items are no collection, if its node says `"shape": false`, or if
/// its items are the app's commands (isCommandList()) and its node writes no shape.
std::optional<Found> ungrouped(const ViewEngine& engine, Records& records, std::span<const Instance* const> parts,
                               std::unordered_set<std::string>& commands) {
	Found found;
	Collection& collection = found.collection;
	collection.address = parts.front()->address;
	collection.panel = parts.front()->panel;
	for(const Instance* part : parts) {
		for(json& item : shownItems(*part)) collection.items.push_back(std::move(item));
		found.holders.push_back(part->panel);
		addRows(*part->entry, found.rows);
	}
	if(!isCollection(collection.items)) return std::nullopt;
	const ListEntry& entry = *parts.front()->entry;
	const json* shape = shapeOverride({entry.node.get(), parts.front()->holder->node.get()});
	if(shape && shape->is_boolean()) return std::nullopt;
	if(!shape && isCommandList(collection.items)) {
		commands.insert(collection.address);
		return std::nullopt;
	}
	collection.shape = shapeOf(engine, records, collection.items, keyOf(entry), stateItemType(engine, entry));
	collection.shape.address = collection.address;
	if(shape && shape->is_object()) applyOverride(engine, *shape, entry.locals, collection);
	else if(!shape) applyViewRoles(engine, parts, collection);
	return found;
}

/// Makes the collection of a `list`, `table` or `tree` node's items.
/// @param engine The runtime.
/// @param records The records the inference read.
/// @param record The node's record.
/// @param panel Its panel.
/// @return The collection, or std::nullopt if its items are no collection, if it says `"shape": false`, or if its
/// items are the app's commands (isCommandList()) and it writes no shape.
std::optional<Found> ofNode(const ViewEngine& engine, Records& records, const Record& record, const Panel& panel) {
	if(!record.node) return std::nullopt;
	const CompiledProperty* property = record.node->find("items");
	if(!property) return std::nullopt;
	Found found;
	Collection& collection = found.collection;
	collection.items = CompiledNode::valueOf(*property, record.values);
	if(!isCollection(collection.items)) return std::nullopt;
	const json* shape = shapeOverride({record.node.get()});
	if(shape && shape->is_boolean()) return std::nullopt;
	if(!shape && isCommandList(collection.items)) return std::nullopt;
	collection.address = engine.forms.writtenPointer(writtenAt(record.path)); // a form shown: its node's place
	collection.panel = &panel;
	collection.shape = shapeOf(engine, records, collection.items, {}, nullptr);
	if(record.type == "tree") collection.shape.kind = ShapeKind::Tree;
	collection.shape.address = collection.address;
	found.holders.push_back(&panel);
	found.rows.push_back(&panel);
	if(shape && shape->is_object()) applyOverride(engine, *shape, record.locals, collection);
	return found;
}

/// Tells whether a panel is visible, and every panel around it: what a layout shows, whatever its size.
/// @param panel The panel.
/// @return Whether it is.
bool isVisibleUp(const Panel& panel) {
	for(const Panel* at = &panel; at; at = at->parent())
		if(!at->isVisible()) return false;
	return true;
}

/// One item of a written run: what writtenItem() reads of its node, each value evaluated in its parent's variables. A
/// value it can't compute now, or an empty one, is left out.
/// @param engine The runtime.
/// @param entry The node as built.
/// @param read What writtenItem() reads of it.
/// @param address The run's address, for the evaluation's place.
/// @return The item.
json writtenValues(const ViewEngine& engine, const ListEntry& entry, const WrittenItem& read,
                   const std::string& address) {
	json item = json::object();
	for(const auto& [field, value] : read.fields.items()) {
		json evaluated;
		try {
			if(!budgetSpent(engine)) {
				const Scope scope{entry.locals.get(), entry.locals, json::object(), {}, {}};
				evaluated = engine.document.evaluate(value, scope, emptyObject(), address);
			}
		} catch(const std::exception&) {
			evaluated = nullptr;
		}
		if(!evaluated.is_null() && evaluated != json("")) item[field] = std::move(evaluated);
	}
	return item;
}

/// Takes out of a written run's items the values every one has alike: the app's look (a colour, a size), not what
/// tells the items apart.
/// @param items The items, changed.
/// @return Whether they still tell themselves apart: each holds something, and they hold two fields in all.
bool dropAlike(json& items) {
	std::vector<std::string> alike;
	for(const auto& [field, value] : items.front().items())
		if(std::ranges::all_of(items, [&](const json& item) { return item.value(field, json()) == value; }))
			alike.push_back(field);
	std::set<std::string> fields;
	for(json& item : items) {
		for(const std::string& field : alike) item.erase(field);
		if(item.empty()) return false;
		for(const auto& [field, value] : item.items()) fields.insert(field);
	}
	return fields.size() >= 2U; // lines of one text each: the parts of one thing, not a list
}

/// Makes the collection of a run of siblings of one kind: each built one an item (writtenItem()), its values evaluated
/// in its parent's variables and identified by its place, read only.
/// @param engine The runtime.
/// @param records The records the inference read.
/// @param run The run.
/// @return The collection, or std::nullopt if fewer than fewestWritten of its nodes are shown, if one of them shows
/// nothing but what every one shows alike, if they hold one field in all, or if they are the app's commands
/// (isCommandItem()).
std::optional<Found> ofWritten(const ViewEngine& engine, Records& records, const WrittenFound& run) {
	const json& written = engine.lenses.written();
	const json& children = written.at(json::json_pointer(run.address).parent_pointer());
	Found found;
	Collection& collection = found.collection;
	collection.address = run.address;
	collection.panel = run.panel;
	collection.items = json::array();
	found.holders.push_back(run.panel);
	const DocumentContext::ReadScope quiet(engine.document, nullptr);
	bool commands = true;
	for(const auto& [index, entry] : run.members) {
		const ListRow* row = entry->rows.empty() ? nullptr : &entry->rows.front();
		if(!row || !row->shown || !row->panel || !isVisibleUp(*row->panel)) continue; // a hidden one is no item
		const WrittenItem read = writtenItem(children.at(index), written);
		json item = writtenValues(engine, *entry, read, collection.address);
		if(item.empty()) return std::nullopt; // a node that shows nothing of its own: no item, no list
		commands = commands && isCommandItem(item, read.acts);
		collection.items.push_back(std::move(item));
		found.rows.push_back(row->panel);
	}
	if(collection.items.size() < fewestWritten || commands || !dropAlike(collection.items)) return std::nullopt;
	collection.shape = shapeOf(engine, records, collection.items, {}, nullptr);
	collection.shape.written = true;
	collection.shape.address = collection.address;
	nameWrittenRoles(collection.shape);
	return found;
}

/// Makes the collection a lens is put in place of: its items as the lens reads them, shaped as if built.
/// @param engine The runtime.
/// @param records The records the inference read.
/// @param panel The lens's root.
/// @return The collection, or std::nullopt if its items are no collection or it can't be read.
std::optional<Found> ofLens(const ViewEngine& engine, Records& records, const Panel& panel) {
	std::optional<LensLayer::Shown> shown = engine.lenses.shown(panel);
	if(!shown || !isCollection(shown->items)) return std::nullopt;
	Found found;
	Collection& collection = found.collection;
	collection.address = std::move(shown->address);
	collection.panel = &panel;
	collection.items = std::move(shown->items);
	collection.shape = shapeOf(engine, records, collection.items, {}, nullptr);
	collection.shape.group = std::move(shown->group);
	collection.shape.address = collection.address;
	found.holders.push_back(&panel);
	found.rows.push_back(&panel);
	found.lens = true;
	collection.shape.written = shown->written;
	if(shown->written) nameWrittenRoles(collection.shape);
	if(shown->shape && shown->shape->is_object()) applyOverride(engine, *shown->shape, shown->locals, collection);
	for(std::string& role : shown->fromView) { // the lens's items hold them, computed: as the rows drew them
		collection.shape.roles[role] = "__" + role;
		collection.shape.fromView.push_back(std::move(role));
	}
	return found;
}

/// The instances walked, by address, in document order.
/// @param walk The walk.
/// @return Each address's instances.
std::vector<Group> groupsOf(const Walk& walk) {
	std::vector<Group> groups;
	for(const Instance& instance : walk.instances) {
		auto group = std::ranges::find(groups, instance.address, &Group::address);
		if(group == groups.end()) group = groups.insert(groups.end(), Group{instance.address});
		group->parts.push_back(&instance);
	}
	return groups;
}

/// Groups each inner repeat by the one outer instance around it, where a field of its items says which outer row
/// each is in; marks the groups taken.
/// @param engine The engine.
/// @param records The records the inference read.
/// @param groups The instances by address (groupsOf()); gets `inner` and `outer`.
/// @return Each grouped collection, by the outer repeat's address.
std::unordered_map<std::string, std::optional<Found>> groupingsOf(const ViewEngine& engine, Records& records,
                                                                  std::vector<Group>& groups) {
	std::unordered_map<std::string, std::optional<Found>> groupings;
	for(Group& group : groups) {
		const Instance& first = *group.parts.front();
		if(!first.outer) continue;
		const auto outer = std::ranges::find(groups, first.outerAddress, &Group::address);
		if(outer == groups.end() || outer->parts.size() != 1 || outer->outer || groupings.contains(outer->address))
			continue;
		const std::vector<OuterRow> rows = outerRows(engine, *outer->parts.front(), group.parts);
		const std::optional<std::string> field = groupField(rows);
		if(!field) continue;
		groupings[outer->address] = grouped(engine, records, *outer->parts.front(), group.parts, rows, *field);
		group.inner = true;
		outer->outer = true;
	}
	return groupings;
}

} // namespace

std::vector<Found> findCollections(ViewEngine& engine) {
	if(!engine.window) return {};
	// The `shape` expressions and unbuilt lists are the document's own, run as any update's are: within a budget
	const DocumentContext::BudgetScope budget(engine.document);
	Walk walk;
	walkPanel(engine, engine.window->root(), nullptr, walk);
	std::vector<Group> groups = groupsOf(walk);
	Records records(engine.data, engine.data.store());
	std::unordered_map<std::string, std::optional<Found>> groupings = groupingsOf(engine, records, groups);

	// In document order: each collection where its first instance (or node) was walked
	std::vector<std::pair<std::size_t, Found>> ordered;
	std::unordered_set<std::string> commands; // the app's commands, and the lists in their rows, are no collections
	for(const Group& group : groups) {
		if(group.inner) continue;
		const Instance& first = *group.parts.front();
		if(first.outer && commands.contains(first.outerAddress)) {
			commands.insert(group.address);
			continue;
		}
		std::optional<Found> one =
		    group.outer ? std::move(groupings[group.address]) : ungrouped(engine, records, group.parts, commands);
		if(one) ordered.emplace_back(group.parts.front()->order, std::move(*one));
	}
	for(const auto& [record, panel, order] : walk.nodes)
		if(std::optional<Found> one = ofNode(engine, records, *record, *panel))
			ordered.emplace_back(order, std::move(*one));
	for(const WrittenFound& run : walk.written)
		if(std::optional<Found> one = ofWritten(engine, records, run)) ordered.emplace_back(run.order, std::move(*one));
	for(const auto& [record, panel, order] : walk.lensed)
		if(std::optional<Found> one = ofLens(engine, records, *panel)) ordered.emplace_back(order, std::move(*one));
	std::ranges::stable_sort(ordered, {}, &std::pair<std::size_t, Found>::first);
	std::vector<Found> found;
	found.reserve(ordered.size());
	for(auto& [order, one] : ordered) found.push_back(std::move(one));
	return found;
}

} // namespace affresco::format::shapes
