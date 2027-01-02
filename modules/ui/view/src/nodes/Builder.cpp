/// @file
/// format::Builder: components, styles, repeats, scoped variables and "when", on nodes compiled once per
/// version of the document.

#include "Builder.hpp"
#include "ViewEngine.hpp"

#include <algorithm>
#include <functional>
#include <optional>
#include <string_view>
#include <utility>

namespace affresco::format {

namespace {

/// Tells whether a character can be in a name of a path: a letter or '_', or a digit after the first.
/// @param c The character.
/// @param first Whether it is the name's first.
/// @return true if it can.
bool isNameChar(char c, bool first) {
	const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
	return c == '_' || letter || (!first && c >= '0' && c <= '9');
}

/// Reads a name in a path, moving past it.
/// @param path The path.
/// @param i Where the name starts; then where it ends.
/// @return The name, or "" if none starts there.
std::string_view nameAt(std::string_view path, std::size_t& i) {
	const std::size_t start = i;
	while(i < path.size() && isNameChar(path[i], i == start)) ++i;
	return path.substr(start, i - start);
}

/// Reads an index in a path, "[2]" after its '[', moving past its ']'.
/// @param path The path.
/// @param i Where the digits start; then after the ']'.
/// @return The digits, or "" if there are none or no ']' follows.
std::string_view indexAt(std::string_view path, std::size_t& i) {
	const std::size_t start = i;
	while(i < path.size() && path[i] >= '0' && path[i] <= '9') ++i;
	const std::string_view digits = path.substr(start, i - start);
	if(i >= path.size() || path[i] != ']') return {};
	++i;
	return digits;
}

/// Where a repeat's list lies in the state, when its "in" is a plain path there: "state.columns[2].cards", or
/// a path from an item that lies in the state ("column.cards"), which moves with that item.
/// @param path "in" as a path, "{{...}}".
/// @param locals The variables in scope.
/// @return The place (ItemPlace::base and list), or std::nullopt for any other "in".
std::optional<ItemPlace> placeOf(std::string_view path, const Scope& locals) {
	path.remove_prefix(2);
	path.remove_suffix(2);
	std::size_t i = 0;
	const std::string_view root = nameAt(path, i);
	ItemPlace place;
	if(root != "state") {
		place.base = root.empty() ? nullptr : locals.itemScope(root);
		if(!place.base) return std::nullopt;
	}
	while(i < path.size()) {
		const char c = path[i++];
		std::string_view key;
		if(c == '.') key = nameAt(path, i);
		else if(c == '[') key = indexAt(path, i);
		if(key.empty()) return std::nullopt;
		appendKey(place.list, key);
	}
	return place;
}

/// The variables of a repeat's row: its item and its number, and where the item lies, if it is known.
/// @param repeat The repeat.
/// @param locals The parent's variables.
/// @param place Where the list lies, or nullptr.
/// @param item The item.
/// @param number Its number.
/// @param marked The parts of the list another device wrote; an item that lies in the state is marked there instead.
/// @return The scope.
SharedScope rowScope(const CompiledRepeat& repeat, const SharedScope& locals, const ItemPlace* place, const json& item,
                     std::size_t number, const MarkedParts& marked = {}) {
	json vars = json::object();
	json::object_t& fields = vars.get_ref<json::object_t&>();
	fields.reserve(2U); // grown once, the item copied once: an object's growth copies the values it holds
	fields.emplace(repeat.item, json(item));
	fields.emplace(repeat.index, json(number));
	if(!place) {
		SharedScope scope = extend(locals, std::move(vars));
		if(!marked.empty()) markVariable(*scope, repeat.item, partsWithin(marked, "/" + std::to_string(number)));
		return scope;
	}
	ItemPlace at{.base = place->base, .list = place->list, .index = repeat.index, .row = number};
	return extend(locals, std::move(vars), repeat.item, std::move(at));
}

/// Sorts what a row's own reads reach: its item only, other rows of its list (or its number), or more.
/// @param entry The row's entry; gets ListEntry::otherRows (what lies outside the list stays in ListEntry::reads).
/// @param row The row.
void classify(ListEntry& entry, const ListRow& row) {
	if(!entry.placed || entry.otherRows) return;
	if(row.reads.always) {
		entry.otherRows = true;
		return;
	}
	const std::string& origin = row.scope->origin();
	const std::string list = entry.place();
	for(const std::string& read : row.reads.paths)
		if(!contains(origin, read) && overlaps(list, read)) entry.otherRows = true;
}

/// Records that a filtered row read its whole item, after what building it read: a change anywhere inside the item
/// (a field the filter looks in) builds the row again and filters it again (ChildList, prepareRows()).
/// @param row The row, its scope set.
void readItem(ListRow& row) {
	if(const std::string& origin = row.scope->origin(); !origin.empty()) row.reads.addPath(origin);
}

/// Starts a repeat's element: where its list lies.
/// @param entry The element.
/// @param place Where the list lies, or nullptr if it doesn't lie anywhere (a computed list).
/// @param count Its number of items.
void describe(ListEntry& entry, const ItemPlace* place, std::size_t count) {
	entry.repeat = true;
	entry.placed = place && !place->list.starts_with(places::models);
	if(place) {
		entry.base = place->base;
		entry.list = place->list;
	}
	entry.rows.reserve(count);
}

/// Reports what is wrong with a "repeat" that didn't compile, as building it reads it.
/// @param repeat The "repeat" value.
/// @param at The node's place.
/// @throws DocumentError Always.
[[noreturn]] void reportRepeat(const json& repeat, const std::string& at) {
	object(repeat, at + ".repeat");
	if(repeat.contains("for")) static_cast<void>(string(repeat["for"], at + ".repeat.for"));
	if(repeat.contains("index")) static_cast<void>(string(repeat["index"], at + ".repeat.index"));
	fail(at + ".repeat", "needs \"in\": the list to repeat over");
}

/// What the morph keys of one element of "children" are made from, before its rows' (MorphKeys.hpp).
/// @param child The element, as written.
/// @param address What the parent's children's addresses are made from (MorphSource::inner).
/// @param element Its place in "children".
/// @return The source.
MorphSource elementSource(const json& child, std::uint64_t address, std::size_t element) {
	MorphSource source{.address = morphChildAddress(address, element), .element = element};
	const auto use = child.find("use");
	source.instance = use != child.end() && use->is_string();
	// Inside a component's instance, addresses are where its node writes them, the same for every use
	source.inner = source.instance ? morphComponentAddress(use->get_ref<const std::string&>()) : source.address;
	source.written = !source.instance || child.contains("id"); // a component's own ids repeat in every instance
	return source;
}

/// What the morph key of one row of a repeat is made from: its element's, with its number and its item identity
/// (rule 3; a keyed row's key replaces it in Builder::instance()). A row's id is never the author's alone.
/// @param element The repeat's element (elementSource()).
/// @param number The row's number.
/// @param item Its item.
/// @param keyed Whether the repeat has a key: then its item identity isn't needed.
/// @return The source.
MorphSource rowSource(const MorphSource& element, std::size_t number, const json& item, bool keyed) {
	MorphSource source = element;
	source.repeated = true;
	source.written = false;
	source.row = number;
	source.own = keyed ? 0U : morphItemIdentity(element.address, item);
	return source;
}

/// What a row's morph key is made from once its key is known: a keyed row's key replaces its item identity (rule 2).
/// @param source The row's source (rowSource()), or a node's that isn't a row.
/// @param key The row's key; null if none.
/// @return The source.
MorphSource keyed(MorphSource source, const json& key) {
	if(!key.is_null()) source.own = morphRowKey(source.address, key);
	return source;
}

/// Reads what an unkeyed row's morph key is made from, its item's id, so that a change of it builds the row again.
/// @param source The row's source (rowSource()), or a node's that isn't a row.
/// @param key The row's key; null if none.
/// @param scope The row's variables.
/// @param reads Gets the read.
void keyReads(const MorphSource& source, const json& key, const Scope& scope, ReadSet& reads) {
	if(!source.repeated || !key.is_null()) return;
	if(const std::string& origin = scope.origin(); !origin.empty()) reads.addPath(origin + "/id");
}

} // namespace

std::vector<json> Builder::values(const CompiledNode& node, const Scope& locals, const std::string& path) const {
	std::vector<json> result(node.evaluatedCount);
	if(result.empty()) return result;
	const Context context = engine_.document.context(locals, emptyObject());
	for(const CompiledProperty& property : node.properties)
		if(property.evaluated != CompiledProperty::noValue)
			result[property.evaluated] = property.value.evaluate(context, path, property.key);
	if(node.filter) narrowItems(node, context, path, result);
	return result;
}

// The items as the type gets them, so the list and a lens over it (Collections.cpp, ofNode()) see the same ones
void Builder::narrowItems(const CompiledNode& node, const Context& context, const std::string& path,
                          std::vector<json>& values) const {
	const bool tree = node.type == "tree";
	if(!node.filter || (!tree && node.type != "list" && node.type != "table")) return;
	const CompiledProperty* const items = node.find("items");
	if(!items || items->evaluated == CompiledProperty::noValue) return;
	json& list = values[items->evaluated];
	const auto shape = node.own.find("shape");
	const std::optional<ItemFilter> filter =
	    ItemFilter::of(node.filter->evaluate(context, path, "filter"), list, engine_.shapes,
		               shape != node.own.end() ? &*shape : nullptr);
	if(filter) list = filter->filtered(list, tree);
}

void Builder::check(const json& node, Scope& layer, const std::string& at) const {
	const DocumentContext& document = engine_.document;
	const json none = json::object();
	const json& rules = object(node["check"], at + ".check");
	// The value checked: "value", else the node's bound value
	MarkedParts marked;
	const json value = rules.contains("value")
	                       ? document.evaluate(rules["value"], layer, none, at + ".check.value", marked)
	                   : node.contains("bind") && node["bind"].is_string()
	                       ? format::lookup(text(document.evaluate(node["bind"], layer, none, at + ".bind")),
	                                        document.context(layer, none), at + ".bind")
	                       : json();
	if(!rules.contains("value") && engine_.deviceWrites.marks().active() && node.contains("bind")) {
		const json bound = document.evaluate(node["bind"], layer, none, at + ".bind");
		if(bound.is_string())
			static_cast<void>(
			    document.evaluate("{{" + bound.get<std::string>() + "}}", layer, none, at + ".bind", marked));
	}
	layer.vars["value"] = value;
	markVariable(layer, "value", marked);
	const bool valid =
	    !rules.contains("rule") || truthy(document.evaluate(rules["rule"], layer, none, at + ".check.rule"));
	layer.vars["valid"] = valid;
	marked.clear();
	layer.vars["error"] =
	    valid ? json("")
		      : document.evaluate(rules.value("message", json("Invalid")), layer, none, at + ".check", marked);
	markVariable(layer, "error", marked);
}

// The new variables form one layer over the parent's scope; with and let see the ones before them
CompiledRef Builder::scoped(const CompiledRef& node, SharedScope& scope, const std::string& at) const {
	return scoped(node, scope, at, nullptr);
}

// A tracked layer is shared from the start: the layer keeps where its scope is
CompiledRef Builder::scoped(const CompiledRef& node, SharedScope& scope, const std::string& at,
                            LayerReads* reads) const {
	if(reads && ScopeLayers::tracked(*node)) {
		auto layer = std::make_shared<Scope>();
		layer->parent = scope.get();
		layer->keep = scope;
		layers_.make(*layer, node, at, *reads);
		CompiledRef result = node;
		if(node->style)
			result = compiler_.styled(
			    node, node->style->evaluate(engine_.document.context(*layer, emptyObject()), at, "style"), at);
		scope = std::move(layer);
		return result;
	}
	const json& own = node->own;
	Scope layer{scope.get(), nullptr, json::object(), {}, {}};
	// Grown once: an object's growth copies the values it holds (they can't be moved)
	layer.vars.get_ref<json::object_t&>().reserve(node->with.size() + node->let.size());
	variables(*node, layer, at);
	if(own.contains("check")) check(own, layer, at);
	CompiledRef result = node;
	if(const std::optional<Binding>& style = node->style)
		result =
		    compiler_.styled(node, style->evaluate(engine_.document.context(layer, emptyObject()), at, "style"), at);
	if(!layer.vars.empty()) {
		scope = extend(std::move(scope), std::move(layer.vars));
		scope->marks = std::move(layer.marks);
	}
	return result;
}

void Builder::variables(const CompiledNode& node, Scope& layer, const std::string& at) const {
	const Context context = engine_.document.context(layer, emptyObject()); // reads the layer as it grows
	const bool traced = engine_.deviceWrites.marks().active();
	const auto add = [&](const CompiledVariable& variable, std::string_view key) {
		if(traced) markedVariable(engine_.document, variable, layer, std::format("{}.{}.{}", at, key, variable.name));
		else layer.vars[variable.name] = variable.value.evaluate(context, at, key, variable.name);
	};
	if(node.malformedWith) object(node.own["with"], at + ".with");
	for(const CompiledVariable& variable : node.with) add(variable, "with");
	if(node.malformedLet) object(node.own["let"], at + ".let");
	for(const CompiledVariable& variable : node.let) add(variable, "let"); // in order: each sees the ones before it
}

json Builder::itemsOf(const CompiledRepeat& repeat, const Scope& locals, const std::string& at,
                      std::optional<ItemPlace>& place, MarkedParts& marked) const {
	const std::string* path = repeat.path ? &repeat.path->get_ref<const std::string&>() : nullptr;
	if(const std::optional<std::string_view> name = path ? modelName(*path) : std::nullopt) {
		json rows = modelRows(*name, at, place);
		if(ReadSet* const outer = engine_.document.reads(); outer && place) outer->addPath(place->list);
		return rows;
	}
	json list = repeated(repeat, locals, at, marked);
	if(path && list.is_array() && repeat.item != repeat.index) place = placeOf(*path, locals);
	return list;
}

SharedScope Builder::rowVariables(const CompiledRepeat& repeat, const SharedScope& locals, const ItemPlace* place,
                                  const json& item, std::size_t number, const MarkedParts& marked) {
	return rowScope(repeat, locals, place, item, number, marked);
}

json Builder::repeated(const CompiledRepeat& repeat, const Scope& locals, const std::string& at,
                       MarkedParts& marked) const {
	const DocumentContext& document = engine_.document;
	json list = engine_.deviceWrites.marks().active()
	                ? document.evaluate(repeat.list.written(), locals, emptyObject(), at + ".repeat.in", marked)
	                : repeat.list.evaluate(document.context(locals, emptyObject()), at, "repeat.in");
	if(!list.is_null() && !list.is_array()) fail(at + ".repeat.in", "expected a list, got " + list.dump());
	return list;
}

json Builder::modelRows(std::string_view name, const std::string& at, std::optional<ItemPlace>& place) const {
	const DataModel* model = engine_.models.find(name);
	if(!model)
		fail(at + ".repeat.in", "no data model '" + std::string(name) + "' (the application registers them; it has " +
		                            engine_.models.names() + ")");
	place.emplace().list = Models::placeOf(name);
	if(ReadSet* const outer = engine_.document.reads()) outer->addPath(place->list + "/" + std::string(shapeKey));
	json rows = json::array();
	for(std::size_t k = 0, count = model->size(); k < count; ++k) rows.push_back(model->row(k));
	return rows;
}

// A list that lies in the state, or a data model's rows, is read for its shape only: its items read what they read
// inside it, so a change inside one item updates what reads it and leaves the list alone (Reads.hpp, shapeKey)
json Builder::listOf(const CompiledRepeat& repeat, const Scope& locals, const std::string& at,
                     std::optional<ItemPlace>& place, MarkedParts& marked) const {
	ReadSet* const outer = engine_.document.reads();
	const std::string* path = repeat.path ? &repeat.path->get_ref<const std::string&>() : nullptr;
	if(const std::optional<std::string_view> name = path ? modelName(*path) : std::nullopt)
		return modelRows(*name, at, place);
	ReadSet listReads;
	json list;
	{
		const DocumentContext::ReadScope scope(engine_.document, outer ? &listReads : nullptr);
		list = repeated(repeat, locals, at, marked);
	}
	if(path && list.is_array() && repeat.item != repeat.index) place = placeOf(*path, locals);
	if(outer) {
		if(place)
			outer->addPath((place->base ? place->base->origin() : std::string()) + place->list + "/" +
			               std::string(shapeKey));
		else outer->add(listReads);
	}
	return list;
}

// What the key, the variables and "when" read goes to the row as well (ListRow::reads), so a change of them builds
// that row alone again; what tracked variables read goes to their layer instead, but for what a repeat's row numbers
// (LayerReads::rows), and what "when" or a style reads of them, the reads of those variables
void Builder::instance(const CompiledRef& node, SharedScope scope, std::string where, const Binding* key,
                       std::vector<Item>& items, ListRow* row, MorphSource source) const {
	ReadSet* const outer = engine_.document.reads();
	ReadSet own;
	LayerReads layer;
	json itemKey;
	CompiledRef chosen;
	bool shown = false;
	{
		const DocumentContext::ReadScope reading(engine_.document, outer ? &own : nullptr);
		if(row) row->scope = scope;
		if(key) itemKey = key->evaluate(engine_.document.context(*scope, emptyObject()), where, "repeat.key");
		chosen = scoped(node, scope, where, outer ? &layer : nullptr);
		shown = !chosen->when ||
		        format::truthy(chosen->when->evaluate(engine_.document.context(*scope, emptyObject()), where, "when"));
	}
	if(outer) keyReads(source, itemKey, *scope, own);
	layer.expand(own);
	own.add(layer.rows);
	if(outer) outer->add(own);
	if(row) {
		row->reads = std::move(own);
		row->key = itemKey;
		row->shown = shown;
	}
	if(!shown) return;
	const MorphSource made = keyed(source, itemKey);
	items.push_back({std::move(chosen), std::move(scope), std::move(where), std::move(itemKey), made});
}

void Builder::instances(const CompiledRef& node, const SharedScope& locals, const std::string& at,
                        std::vector<Item>& items, ListEntry* entry, const MorphSource& source,
                        const CompiledNode* parent) const {
	ReadSet* const outer = engine_.document.reads();
	const DocumentContext::ReadScope reading(engine_.document, entry && outer ? &entry->reads : outer);
	if(node->own.contains("repeat")) repeated(node, locals, at, items, entry, source, parent);
	else instance(node, locals, at, nullptr, items, entry ? &entry->rows.emplace_back() : nullptr, source);
	if(entry && outer) outer->add(entry->reads);
}

// A filtered-out row keeps its number, so the rows shown keep their numbers, their morph keys and their panels
void Builder::repeated(const CompiledRef& node, const SharedScope& locals, const std::string& at,
                       std::vector<Item>& items, ListEntry* entry, const MorphSource& source,
                       const CompiledNode* parent) const {
	const std::optional<CompiledRepeat>& compiled = node->repeat;
	if(!compiled) reportRepeat(node->own["repeat"], at);
	const CompiledRepeat& repeat = *compiled;
	std::optional<ItemPlace> found;
	MarkedParts marked;
	const json list = listOf(repeat, *locals, at, found, marked);
	engine_.reconciler.counters().rowsExpanded += list.size(); // a null list has none
	const ItemPlace* place = found ? &*found : nullptr;
	if(entry) describe(*entry, place, list.size());
	const Binding* key = repeat.key ? &*repeat.key : nullptr;
	std::optional<ItemFilter> filter = rowFilter(*node, parent, *locals, at, list);
	for(std::size_t k = 0; k < list.size(); ++k) { // a null list has none
		ListRow* row = entry ? &entry->rows.emplace_back() : nullptr;
		SharedScope scope = rowScope(repeat, locals, place, list[k], k, marked);
		if(shows(filter ? &*filter : nullptr, list[k], scope, row)) {
			instance(node, std::move(scope), at + "[" + std::to_string(k) + "]", key, items, row,
			         rowSource(source, k, list[k], key != nullptr));
			if(filter && row) readItem(*row);
		}
		if(row) {
			row->recorded = k;
			classify(*entry, *row);
		}
	}
	if(entry) entry->filter = std::move(filter);
}

std::optional<ItemFilter> Builder::rowFilter(const CompiledNode& node, const CompiledNode* parent, const Scope& locals,
                                             const std::string& at, const json& list) const {
	const bool own = node.filter.has_value();
	const CompiledNode* holder = own ? &node : parent;
	if(!holder || !holder->filter) return std::nullopt; // no cost without a filter
	const std::string where = own ? at : at.substr(0, at.rfind(".children["));
	const json text = holder->filter->evaluate(engine_.document.context(locals, emptyObject()), where, "filter");
	const auto shape = holder->own.find("shape");
	return ItemFilter::of(text, list, engine_.shapes, shape != holder->own.end() ? &*shape : nullptr);
}

bool Builder::shows(const ItemFilter* filter, const json& item, const SharedScope& scope, ListRow* row) const {
	if(!filter) return true;
	if(const std::string& origin = scope->origin(); !origin.empty())
		if(ReadSet* const outer = engine_.document.reads()) outer->addPath(origin);
	if(filter->matches(item)) return true;
	if(row) {
		row->scope = scope;
		row->reads.clear();
		row->key = json();
		row->shown = false;
		readItem(*row);
	}
	return false;
}

std::optional<Item> Builder::row(const ListEntry& entry, std::size_t number, const json& item, ListRow& row) const {
	const CompiledRepeat& repeat = entry.compiledRepeat();
	const ItemPlace place{.base = entry.base, .list = entry.list};
	std::vector<Item> items;
	++engine_.reconciler.counters().rowsExpanded;
	SharedScope scope = rowScope(repeat, entry.locals, &place, item, number);
	const ItemFilter* const filter = entry.filter ? &*entry.filter : nullptr;
	if(shows(filter, item, scope, &row)) {
		instance(entry.node, std::move(scope), entry.at + "[" + std::to_string(number) + "]",
		         repeat.key ? &*repeat.key : nullptr, items, &row,
		         rowSource(entry.morph, number, item, repeat.key.has_value()));
		if(filter) readItem(row);
	}
	row.recorded = number;
	if(items.empty()) return std::nullopt;
	return std::move(items.front());
}

// The children to build, after "use", "repeat", "with", "let", "check" and "when"
std::vector<Item> Builder::expand(const json& children, const SharedScope& locals, const std::string& path,
                                  ListState* state, std::uint64_t address, const CompiledNode* parent) const {
	std::vector<Item> items;
	if(!children.is_array()) fail(path + ".children", "expected an array");
	++engine_.reconciler.counters().listsExpanded;
	items.reserve(children.size());
	for(std::size_t i = 0; i < children.size(); ++i) {
		const std::string at = path + ".children[" + std::to_string(i) + "]";
		const CompiledRef node = compiler_.resolve(object(children[i], at), at);
		const MorphSource source = elementSource(children[i], address, i);
		ListEntry* entry = nullptr;
		if(state) {
			entry = &state->entries.emplace_back();
			entry->node = node;
			entry->at = at;
			entry->locals = locals;
			entry->morph = source;
		}
		instances(node, locals, at, items, entry, source, parent);
	}
	return items;
}

} // namespace affresco::format
