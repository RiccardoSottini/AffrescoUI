/// @file
/// format::Runtime::wireLinks() (Runtime.hpp, "Shapes"): the wires the screen shows, read from the built nodes: each
/// list whose `filter` is the state a text input writes. Run only while the Toolbox shows wires, never on an update.
/// And format::Runtime::wireAt(): what a wire the person draws names and can do.

#include "Engine.hpp"
#include "Record.hpp"
#include "StatePaths.hpp"

#include "affresco/render/Panel.hpp"
#include "affresco/render/Window.hpp"

#include <algorithm>
#include <optional>
#include <ranges>
#include <unordered_map>

namespace affresco::format {

namespace {

/// The panels of a tree in document order: each before its children.
/// @param root The tree's root.
/// @return Them, the root first.
std::vector<const Panel*> inOrder(const Panel& root) {
	std::vector<const Panel*> order;
	std::vector<const Panel*> pending{&root};
	while(!pending.empty()) {
		const Panel* panel = pending.back();
		pending.pop_back();
		order.push_back(panel);
		for(const auto& child : std::views::reverse(panel->children())) pending.push_back(child.get());
	}
	return order;
}

/// A list a filter narrows: the state it reads and the panel that shows it.
struct Filtered {
	std::string_view path{};     ///< The state it reads ("state.search").
	const Panel* list = nullptr; ///< The repeat's parent, or the list, table or tree.
};

/// The list a built node's filter narrows, if it has one that reads a plain state.
/// @param record The node's record.
/// @param panel The node's panel.
/// @return The state it reads and the list's panel, or std::nullopt.
std::optional<Filtered> filteredBy(const Record& record, const Panel& panel) {
	const json& own = record.node->own;
	const auto filter = own.find("filter");
	if(filter == own.end() || !filter->is_string()) return std::nullopt;
	const std::string_view path = wires::filteredPath(filter->get_ref<const std::string&>());
	const Panel* list = own.contains("repeat") ? panel.parent() : &panel; // a repeat's items fill its parent
	if(path.empty() || !list) return std::nullopt;
	return Filtered{.path = path, .list = list};
}

/// The nearest record at or above a panel, and the panel it is of.
/// @param engine The runtime's engine.
/// @param panel The panel.
/// @return The record, or nullptr if the panel is no built node's and none above it is.
const Record* recordAtOrAbove(Engine& engine, const Panel& panel) {
	for(const Panel* at = &panel; at; at = at->parent())
		if(const Record* record = engine.reconciler.recordOf(at); record && record->node) return record;
	return nullptr;
}

/// Where a record's node is written, as a gesture names it: "#id" when it has an id a revision can find, otherwise
/// a JSON Pointer to it (its place "root.children[2][3].children[0]" as "/root/children/2/children/0", the row
/// number after an element's number left out, as Collections.cpp writes a collection's).
/// @param record The record.
/// @return The address.
std::string addressOf(const Record& record) {
	const json& own = record.node->own;
	if(const auto id = own.find("id"); id != own.end() && id->is_string() && !id->get_ref<const std::string&>().empty())
		return "#" + id->get<std::string>();
	const std::string_view at = record.path;
	std::string pointer;
	std::size_t i = 0;
	while(i < at.size()) {
		const std::size_t end = std::min(at.find_first_of(".[", i), at.size());
		pointer += '/';
		for(const char c : at.substr(i, end - i)) pointer += c == '~' ? "~0" : c == '/' ? "~1" : std::string(1, c);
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

} // namespace

std::optional<WireAt> Runtime::wireAt(const Panel& from, const Panel& to) const {
	Engine& engine = this->engine();
	const Record* start = recordAtOrAbove(engine, from);
	const Record* end = recordAtOrAbove(engine, to);
	if(!start || !end) return std::nullopt;
	const std::optional<Collection> started = collectionAt(from);
	const std::optional<Collection> ended = collectionAt(to);
	WireAt wire{.from = addressOf(*start), .to = ended ? ended->address : addressOf(*end)};
	if(wire.from == wire.to) return std::nullopt;
	if(ended && ended->panel) // the kind is the collection's own node, not the item under the pointer
		if(const Record* shown = recordAtOrAbove(engine, *ended->panel)) end = shown;
	wire.offers = engine.wires.offers(started ? &started->shape : nullptr, ended ? &ended->shape : nullptr, start->type,
	                                  end->type);
	return wire;
}

std::vector<WireLink> Runtime::wireLinks() const {
	Engine& engine = this->engine();
	if(!engine.window) return {};
	std::unordered_map<std::string_view, const Panel*> inputs; // state path to the first input writing it
	std::vector<Filtered> filtered;
	for(const Panel* panel : inOrder(engine.window->root())) {
		const Record* record = engine.reconciler.recordOf(panel);
		if(!record || !record->node) continue;
		if(record->bind && wires::plainStatePath(*record->bind)) inputs.try_emplace(*record->bind, panel);
		const std::optional<Filtered> found = filteredBy(*record, *panel);
		if(!found) continue;
		const Filtered list = *found;
		if(std::ranges::none_of(filtered,
		                        [&](const Filtered& one) { return one.path == list.path && one.list == list.list; }))
			filtered.push_back(list);
	}
	std::vector<WireLink> links;
	for(const Filtered& one : filtered)
		if(const auto input = inputs.find(one.path); input != inputs.end())
			links.push_back({.from = input->second, .to = one.list, .behaviour = "filter"});
	return links;
}

} // namespace affresco::format
