/// @file
/// format::CompiledNode: compiling a resolved node into slots and bindings.

#include "CompiledNode.hpp"

#include "NodeKeys.hpp"
#include "Reads.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <unordered_map>
#include <utility>

namespace affresco::format {

namespace {

/// A key with the slot it sets.
struct NamedSlot {
	std::string_view key; ///< The key.
	Slot slot;            ///< Its slot.
};

/// The keys the runtime applies itself, with their slots (the handlers are found by their shape).
constexpr auto namedSlots = std::to_array<NamedSlot>({
    {"id", Slot::Id},
    {"color", Slot::Color},
    {"visible", Slot::Visible},
    {"cursor", Slot::Cursor},
    {"tooltip", Slot::Tooltip},
    {"disabled", Slot::Disabled},
    {"transition", Slot::Transition},
    {"scroll", Slot::Scroll},
    {"overlay", Slot::Overlay},
    {"focusable", Slot::Focusable},
    {"tabIndex", Slot::TabIndex},
    {"arrows", Slot::Arrows},
    {"mnemonic", Slot::Mnemonic},
    {"snapshot", Slot::Snapshot},
    {"morph", Slot::Morph},
    {"role", Slot::Role},
    {"label", Slot::Label},
    {"description", Slot::Description},
    {"isOpen", Slot::Open},
    {"selected", Slot::Selected},
    {"live", Slot::Live},
    {"radius", Slot::Radius},
    {"borderWidth", Slot::BorderWidth},
    {"borderColor", Slot::BorderColor},
    {"shadow", Slot::Shadow},
    {"gradient", Slot::Gradient},
    {"backdrop", Slot::Backdrop},
    {"elevation", Slot::Elevation},
    {"cache", Slot::Cache},
    {"overflow", Slot::Overflow},
    {"x", Slot::Layout},
    {"y", Slot::Layout},
    {"width", Slot::Layout},
    {"height", Slot::Layout},
    {"minWidth", Slot::Layout},
    {"minHeight", Slot::Layout},
    {"grow", Slot::Layout},
    {"fill", Slot::Layout},
    {"anchors", Slot::Layout},
    {"maxWidth", Slot::Layout},
    {"maxHeight", Slot::Layout},
    {"aspectRatio", Slot::Layout},
    {"shrink", Slot::Layout},
    {"basis", Slot::Layout},
    {"alignSelf", Slot::Layout},
    {"justifySelf", Slot::Layout},
    {"cell", Slot::Layout},
    {"dir", Slot::Layout},
    {"textColor", Slot::TextColor},
    {"padding", Slot::Padding},
    {"wrap", Slot::Wrap},
    {"font", Slot::Font},
    {"align", Slot::Align},
    {"fitText", Slot::FitText},
    {"placeholder", Slot::Placeholder},
    {"placeholderColor", Slot::PlaceholderColor},
    {"gap", Slot::Gap},
    {"direction", Slot::Direction},
    {"columns", Slot::Columns},
    {"type", Slot::Value},
    {"autofocus", Slot::Value},
    {"locked", Slot::Value},
    {"checked", Slot::Value},
    {"value", Slot::Value},
    {"text", Slot::Value},
    {"hover", Slot::StateBlock},
    {"focused", Slot::StateBlock},
    {"dragging", Slot::StateBlock},
    {"dragOver", Slot::StateBlock},
    {"pressed", Slot::StateBlock},
    {"bind", Slot::Bind},
    {"caret", Slot::Caret},
    {"viewport", Slot::View},
    {"keys", Slot::Keys},
    {"drag", Slot::Drag},
    {"context", Slot::Context},
    {"every", Slot::Every},
    {"shape", Slot::Shape},
    {"lensOf", Slot::Lens},
    {"lensItem", Slot::Lens},
    {"tucked", Slot::Tucked},
    {"filter", Slot::Filter},
});

/// The structural keys the builder reads, never a property of the panel. "point" is composition's: a document
/// with no feature isn't composed, so its points reach the builder.
constexpr auto scopingKeys = std::to_array<std::string_view>(
    {"children", "repeat", "when", "let", "check", "use", "with", "note", "slot", "point"});

/// Tells whether a slot's value is read as written, never evaluated.
/// @param slot The slot.
/// @return true for the handlers and the other structural keys, "shape", whose expressions see a collection's
/// item (`it`), never the node's scope, the lens layer's marks, which it reads itself, and "filter", which is read
/// where the collection's items are.
bool structuralSlot(Slot slot) noexcept {
	return slot == Slot::Handler || slot == Slot::Bind || slot == Slot::Caret || slot == Slot::View ||
	       slot == Slot::Keys || slot == Slot::Drag || slot == Slot::Every || slot == Slot::Context ||
	       slot == Slot::Shape || slot == Slot::Lens || slot == Slot::Filter;
}

/// Tells whether applying a property reads more than its value: the state, or the node's variables.
/// @param slot Its slot.
/// @param value Its value as written.
/// @return true for an overlay's "open" written as a state path, a computed "bind", "caret" or "viewport", and an
/// "every" whose period is computed.
bool readsMore(Slot slot, const json& value) {
	if(slot == Slot::Overlay) return value.is_object() && value.contains("open") && value["open"].is_string();
	if(slot == Slot::Bind || slot == Slot::Caret || slot == Slot::View) return isDynamic(value);
	if(slot == Slot::Every) return value.is_object() && value.contains("ms") && isDynamic(value["ms"]);
	return false;
}

/// Compiles "with" or "let": its variables in order.
/// @param value The object.
/// @param into Gets the variables.
/// @return false if it isn't an object (the builder reports it where the node is built).
bool compileVariables(const json& value, std::vector<CompiledVariable>& into) {
	if(!value.is_object()) return false;
	for(const auto& [name, item] : value.items()) into.push_back({name, Binding(item)});
	return true;
}

/// Compiles "repeat".
/// @param repeat The "repeat" value.
/// @return It, or std::nullopt if it is malformed (the builder reports it where the node is built).
std::optional<CompiledRepeat> compileRepeat(const json& repeat) {
	if(!repeat.is_object() || !repeat.contains("in")) return std::nullopt;
	const json item = repeat.value("for", json("item"));
	const json index = repeat.value("index", json("index"));
	if(!item.is_string() || !index.is_string()) return std::nullopt;
	// "in" is a path ("state.messages") or any value/expression
	const json& source = repeat["in"];
	std::unique_ptr<json> path;
	if(source.is_string() && !source.get_ref<const std::string&>().contains("{{"))
		path = std::make_unique<json>("{{" + source.get<std::string>() + "}}");
	const json& list = path ? *path : source; // a json the unique_ptr owns stays where it is when the pointer moves
	CompiledRepeat result{item.get<std::string>(), index.get<std::string>(), std::move(path), Binding(list), {}};
	if(repeat.contains("key")) result.key.emplace(repeat["key"]);
	return result;
}

/// Reads the scoping keys of a node: with, let, a dynamic style, when, filter, repeat.
/// @param node The compiled node; its own copy is read.
void compileScope(CompiledNode& node) {
	const json& own = node.own;
	if(own.contains("with")) node.malformedWith = !compileVariables(own["with"], node.with);
	if(own.contains("let")) node.malformedLet = !compileVariables(own["let"], node.let);
	if(own.contains("style") && isDynamic(own["style"])) node.style.emplace(own["style"]);
	if(own.contains("when")) node.when.emplace(own["when"]);
	if(own.contains("filter")) node.filter.emplace(own["filter"]);
	if(own.contains("repeat")) node.repeat = compileRepeat(own["repeat"]);
}

} // namespace

Slot slotOf(std::string_view key) {
	static const std::unordered_map<std::string_view, Slot> slots = [] { // built once, never changed
		std::unordered_map<std::string_view, Slot> result;
		for(const auto& [name, slot] : namedSlots) result.emplace(name, slot);
		return result;
	}();
	if(const auto it = slots.find(key); it != slots.end()) return it->second;
	const bool handler = key.size() > 2 && key.starts_with("on") && std::isupper(static_cast<unsigned char>(key[2]));
	return handler ? Slot::Handler : Slot::Other;
}

const CompiledProperty* CompiledNode::find(std::string_view key) const noexcept {
	const auto it = std::ranges::find(properties, key, &CompiledProperty::key);
	return it == properties.end() ? nullptr : &*it;
}

json withoutChildren(const json& node) {
	json result = json::object();
	for(const auto& [key, value] : node.items())
		if(key != "children") result[key] = value;
	return result;
}

/// Gives a tree's "expanded" or a table's "sort" written as a state path ("state.files.open") its state: the
/// value is read from there, and a first step of "onExpand" or "onSort" keeps it, before the node's own steps.
/// @param keys The node's keys, changed in place; left alone unless the path is plain (names of letters, digits and _
/// between dots).
void keepOwnState(json& keys) {
	const auto type = keys.find("type");
	if(type == keys.end() || !type->is_string() || (*type != "tree" && *type != "table")) return;
	const bool tree = *type == "tree";
	const auto value = keys.find(tree ? "expanded" : "sort");
	if(value == keys.end() || !value->is_string()) return;
	const std::string path = value->get<std::string>();
	const auto plain = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.'; };
	if(!path.starts_with("state.") || path.size() > 256 || path.ends_with('.') || path.contains("..") ||
	   !std::ranges::all_of(path, plain))
		return;

	json steps = json::array();
	if(tree) {
		*value = "{{" + path + " ?? []}}";
		steps.push_back({{"set", path},
		                 {"to", "{{event.expanded ? concat(" + path + " ?? [], [event.id]) : filter(" + path +
		                            " ?? [], it != event.id)}}"}});
	} else {
		*value = "{{" + path + "}}";
		steps.push_back(
		    {{"set", path}, {"to", {{"column", "{{event.column}}"}, {"descending", "{{event.descending}}"}}}});
	}
	const char* handler = tree ? "onExpand" : "onSort";
	if(const auto given = keys.find(handler); given != keys.end() && given->is_array())
		steps.insert(steps.end(), given->begin(), given->end());
	else if(given != keys.end()) steps.push_back(given->is_string() ? json{{"run", *given}} : *given);
	keys[handler] = std::move(steps);
}

CompiledRef compileNode(const NodeRef& node) {
	const auto children = node->find("children");
	return compileNode(withoutChildren(*node), children == node->end() ? nullptr : &*children, node);
}

std::string childrenPlace(std::uint64_t serial) {
	if(serial == 0U) return {};
	return std::string(places::document) + "/~n" + std::to_string(serial);
}

RevisionCounters& revisionCounters() noexcept {
	thread_local RevisionCounters counters;
	return counters;
}

CompiledRef compileNode(json keys, const json* children, NodeRef keep) {
	++revisionCounters().nodesCompiled;
	auto node = std::make_shared<CompiledNode>();
	if(const auto styled = keys.find("children"); styled != keys.end()) { // a style's children
		if(!children) {
			keep = std::make_shared<const json>(std::move(*styled));
			children = keep.get();
		}
		keys.erase(styled);
	}
	keepOwnState(keys);
	node->own = std::move(keys);
	node->children = children;
	node->keep = std::move(keep);

	const json& own = node->own; // its values stay where they are from here on: the bindings refer to them
	if(own.contains("type")) {
		node->typeIsText = own["type"].is_string();
		if(node->typeIsText) node->type = own["type"].get<std::string>();
	}
	node->hasId = own.contains("id");
	node->tucked = own.contains("tucked");
	for(const auto& [key, value] : own.items()) {
		if(key == "style" || std::ranges::find(scopingKeys, key) != scopingKeys.end()) continue;
		const Slot slot = slotOf(key);
		const bool asWritten = structuralSlot(slot) || key == "type"; // never evaluated
		CompiledProperty property{key, slot, asWritten ? Binding::constant(value) : Binding(value)};
		if(property.value.dynamic()) property.evaluated = node->evaluatedCount++;
		node->hasStateBlocks = node->hasStateBlocks || slot == Slot::StateBlock;
		node->alwaysApply = node->alwaysApply || readsMore(slot, value);
		node->properties.push_back(std::move(property));
	}
	compileScope(*node);
	return node;
}

} // namespace affresco::format
