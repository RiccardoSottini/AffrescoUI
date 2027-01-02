/// @file
/// The accessibility tree as a page's elements can hold it (platform/web/PageTree.hpp).

#include "platform/web/PageTree.hpp"

#include "affresco/render/CodeInput.hpp"
#include "affresco/render/Label.hpp"
#include "affresco/render/TextArea.hpp"
#include "affresco/render/TextEditor.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::platform {

namespace {

using nlohmann::json;

/// ARIA's roles a page may be given; any other is a "group", but for "text", which has no role there.
constexpr auto knownRoles = std::to_array<std::string_view>({"alert",         "alertdialog",  "article",
                                                             "banner",        "button",       "cell",
                                                             "checkbox",      "columnheader", "combobox",
                                                             "complementary", "contentinfo",  "dialog",
                                                             "document",      "feed",         "figure",
                                                             "form",          "grid",         "gridcell",
                                                             "group",         "heading",      "img",
                                                             "link",          "list",         "listbox",
                                                             "listitem",      "log",          "main",
                                                             "marquee",       "math",         "menu",
                                                             "menubar",       "menuitem",     "menuitemcheckbox",
                                                             "menuitemradio", "meter",        "navigation",
                                                             "note",          "option",       "progressbar",
                                                             "radio",         "radiogroup",   "region",
                                                             "row",           "rowgroup",     "rowheader",
                                                             "search",        "searchbox",    "separator",
                                                             "slider",        "spinbutton",   "status",
                                                             "switch",        "tab",          "table",
                                                             "tablist",       "tabpanel",     "term",
                                                             "text",          "textbox",      "timer",
                                                             "toolbar",       "tooltip",      "tree",
                                                             "treegrid",      "treeitem"});

/// The roles ARIA hides the inside of.
constexpr auto closedRoles = std::to_array<std::string_view>(
    {"button", "checkbox", "switch", "tab", "option", "radio", "img", "slider", "separator", "meter", "progressbar",
	 "menuitemcheckbox", "menuitemradio", "math", "spinbutton", "textbox", "searchbox", "combobox"});

/// A role that holds items, and the roles its items have.
struct Holder {
	std::string_view role;                 ///< The holder's.
	std::array<std::string_view, 5> items; ///< Those it may hold; empty ones for none.
	std::size_t needed;                    ///< How many of them, from the first, are the items it needs one of.
};

/// Every role that holds only some others.
constexpr std::array<Holder, 11> holders{{
    {"list", {"listitem"}, 1},
    {"listbox", {"option", "group"}, 1},
    {"menu", {"menuitem", "menuitemradio", "menuitemcheckbox", "group", "separator"}, 3},
    {"menubar", {"menuitem", "menuitemradio", "menuitemcheckbox", "group", "separator"}, 3},
    {"tablist", {"tab"}, 1},
    {"tree", {"treeitem", "group"}, 1},
    {"grid", {"row", "rowgroup"}, 2},
    {"treegrid", {"row", "rowgroup"}, 2},
    {"table", {"row", "rowgroup"}, 2},
    {"row", {"cell", "gridcell", "columnheader", "rowheader"}, 4},
    {"feed", {"article"}, 1},
}};

/// Whether a list of roles has one.
/// @param roles The list.
/// @param role The role.
/// @return Whether it has.
template <std::size_t Size> bool has(const std::array<std::string_view, Size>& roles, std::string_view role) noexcept {
	return !role.empty() && std::ranges::find(roles, role) != roles.end();
}

/// What a role holds.
/// @param role The role.
/// @return Its line of holders, or nullptr when it may hold anything.
const Holder* holderOf(std::string_view role) noexcept {
	for(const Holder& holder : holders)
		if(holder.role == role) return &holder;
	return nullptr;
}

/// A role as ARIA names it.
/// @param node The element, with the role it was given.
/// @return The role: "group" for one ARIA doesn't have.
std::string_view pageRole(const AccessibleNode& node) noexcept {
	if(node.role == "image") return "img";
	const bool valued = node.role == "slider" || node.role == "meter" || node.role == "spinbutton";
	if(valued && !node.range) return "group"; // ARIA has them say their value
	return has(knownRoles, node.role) ? std::string_view(node.role) : std::string_view("group");
}

/// Whether a holder's items are of a role: the holder itself, or for a group the one it is in.
/// @param holder The holder's role.
/// @param role The item's.
/// @return Whether one of these may be in it.
bool isItemOf(std::string_view holder, std::string_view role) noexcept {
	const Holder* rule = holderOf(holder);
	return rule && has(rule->items, role);
}

/// The role of an item that isn't in what holds its kind: what it is by itself.
/// @param role Its role.
/// @return A role that is right anywhere; the same one when it needs no holder.
std::string_view aloneRole(std::string_view role) noexcept {
	if(role == "option" || role == "tab" || role == "menuitem" || role == "treeitem") return "button";
	if(role == "menuitemcheckbox") return "checkbox";
	if(role == "menuitemradio") return "radio";
	const bool held = role == "listitem" || role == "row" || role == "rowgroup" || role == "cell" ||
	                  role == "gridcell" || role == "columnheader" || role == "rowheader";
	return held ? "group" : role;
}

/// Gives an element, and those in it, roles that are right where they are.
/// @param node The element.
/// @param holder The role of what it is in; for one in a group, of what the group is in.
void settleRole(AccessibleNode& node, std::string_view holder) {
	node.role = pageRole(node);
	if(!isItemOf(holder, node.role)) node.role = aloneRole(node.role);
	if(const Holder* rule = holderOf(node.role)) { // empty, or of other things: no list
		const auto items = std::span(rule->items).first(rule->needed);
		const bool any = std::ranges::any_of(node.children, [&](const AccessibleNode& child) {
			return std::ranges::find(items, pageRole(child)) != items.end();
		});
		if(!any) node.role = "group";
	}
	const std::string inside =
	    node.role == "group" && holder != "list" && holder != "row" ? std::string(holder) : node.role;
	for(AccessibleNode& child : node.children) settleRole(child, inside);
}

/// Whether an element is only seen: a text, or a picture without a name.
/// @param node The element.
/// @return Whether a control whose name it is part of can do without it.
bool isOnlySeen(const AccessibleNode& node) noexcept {
	return (node.role == "text" || node.role == "img") && node.state.live == LiveRegion::Off;
}

/// Whether an element's name is a text of its own, so that the texts in it, such as a count, are others.
/// @param node The element.
/// @return Whether it is.
bool saysOwnText(const AccessibleNode& node) noexcept {
	const auto* label = node.namedByContent && !node.part ? dynamic_cast<const Label*>(node.panel) : nullptr;
	return label && !label->text().empty();
}

/// Takes the elements out of a control that ARIA would hide in it, but for those its name says already.
/// @param node The control; it is left empty.
/// @return Those to put after it.
std::vector<AccessibleNode> openUp(AccessibleNode& node) {
	std::vector<AccessibleNode> out = std::exchange(node.children, {});
	const bool others = saysOwnText(node);
	std::erase_if(out, [&](const AccessibleNode& child) {
		return isOnlySeen(child) && (!others || child.role != "text" || child.name.empty());
	});
	return out;
}

/// Settles what is in an element, from the inside out.
/// @param node The element.
void settleInside(AccessibleNode& node);

/// Settles an element among its siblings.
/// @param node The element.
/// @param out Where it goes, with those that can't stay in it before and after it.
void settle(AccessibleNode&& node, std::vector<AccessibleNode>& out) {
	settleInside(node);
	std::vector<AccessibleNode> after;
	if(has(closedRoles, node.role)) {
		after = openUp(node);
		if(node.role == "img" && node.name.empty()) { // nothing to say of it
			std::ranges::move(after, std::back_inserter(out));
			return;
		}
	} else if(const Holder* rule = holderOf(node.role)) { // the others go before it or after it, as they come
		std::vector<AccessibleNode> kept;
		for(AccessibleNode& child : node.children) {
			if(has(rule->items, child.role)) kept.push_back(std::move(child));
			else (kept.empty() ? out : after).push_back(std::move(child));
		}
		node.children = std::move(kept);
	} else if(node.namedByContent && !saysOwnText(node) &&
	          std::ranges::any_of(node.children, [](const AccessibleNode& child) {
		          return child.role == "text" && !child.name.empty();
	          })) {
		node.name.clear(); // the texts in it say it
	}
	out.push_back(std::move(node));
	std::ranges::move(after, std::back_inserter(out));
}

void settleInside(AccessibleNode& node) { // NOLINT(misc-no-recursion): as deep as the tree
	std::vector<AccessibleNode> settled;
	settled.reserve(node.children.size());
	for(AccessibleNode& child : node.children) settle(std::move(child), settled);
	node.children = std::move(settled);
}

/// Whether an element, or one in it, is one of the parts a page is divided in.
/// @param node The element.
/// @return Whether there is one.
bool hasLandmark(const AccessibleNode& node) { // NOLINT(misc-no-recursion): as deep as the tree
	constexpr auto landmarks = std::to_array<std::string_view>({"main", "banner", "contentinfo", "complementary"});
	return has(landmarks, node.role) || std::ranges::any_of(node.children, hasLandmark);
}

/// Places the elements in one within it.
/// @param node The element, placed in the window.
void placeWithin(AccessibleNode& node) { // NOLINT(misc-no-recursion): as deep as the tree
	for(AccessibleNode& child : node.children) {
		placeWithin(child);
		const Vec2 from{node.bounds.left, node.bounds.top};
		child.bounds = {child.bounds.left - from.x, child.bounds.top - from.y, child.bounds.right - from.x,
		                child.bounds.bottom - from.y};
	}
}

/// "true" or "false", as ARIA writes them.
/// @param value The value.
/// @return It.
std::string_view truth(bool value) { return value ? "true" : "false"; }

/// A number as a page's attributes have it.
/// @param value The number.
/// @return Without a point when it is whole.
std::string number(double value) {
	return json(value == std::floor(value) && std::abs(value) < 1e15 ? json(static_cast<std::int64_t>(value))
	                                                                 : json(value))
	    .dump();
}

/// Adds the states an element has, by the names its role lets them have.
/// @param node The element.
/// @param out Its attributes.
void addStates(const AccessibleNode& node, json& out) {
	constexpr auto selectable =
	    std::to_array<std::string_view>({"option", "row", "tab", "treeitem", "gridcell", "columnheader"});
	constexpr auto checkable =
	    std::to_array<std::string_view>({"checkbox", "switch", "radio", "menuitemcheckbox", "menuitemradio"});
	constexpr auto opening =
	    std::to_array<std::string_view>({"button", "combobox", "link", "menuitem", "row", "tab", "treeitem", "checkbox",
		                                 "switch", "gridcell", "menuitemcheckbox", "menuitemradio"});
	const std::optional<bool>& selected = node.state.selected;
	if(has(checkable, node.role)) out["aria-checked"] = truth(node.checked.value_or(selected.value_or(false)));
	else if(selected && has(selectable, node.role)) out["aria-selected"] = truth(*selected);
	else if(selected && node.role == "button") out["aria-pressed"] = truth(*selected);
	else if(selected == true) out["aria-current"] = "true";
	if(node.role == "combobox") out["aria-expanded"] = truth(node.state.expanded.value_or(false));
	else if(node.state.expanded && has(opening, node.role)) out["aria-expanded"] = truth(*node.state.expanded);
	if(node.state.disabled) out["aria-disabled"] = "true";
	if(node.state.live != LiveRegion::Off)
		out["aria-live"] = node.state.live == LiveRegion::Assertive ? "assertive" : "polite";
}

/// Adds where an element is among others.
/// @param node The element.
/// @param out Its attributes.
void addPlace(const AccessibleNode& node, json& out) {
	constexpr auto placed = std::to_array<std::string_view>(
	    {"option", "listitem", "tab", "treeitem", "menuitem", "menuitemradio", "menuitemcheckbox", "radio"});
	if(node.setSize > 0 && has(placed, node.role)) {
		out["aria-posinset"] = std::to_string(node.position);
		out["aria-setsize"] = std::to_string(node.setSize);
	}
	if(node.role == "row") out["aria-rowindex"] = std::to_string(node.position + 1); // the header is the first
	if(node.column > 0) out["aria-colindex"] = std::to_string(node.column);
	if(node.role == "heading") out["aria-level"] = std::to_string(node.level > 0 ? node.level : 2);
	else if(node.level > 0 && node.role == "treeitem") out["aria-level"] = std::to_string(node.level);
	if(node.descending) out["aria-sort"] = *node.descending ? "descending" : "ascending";
	if(node.multiselectable && (node.role == "listbox" || node.role == "tree" || node.role == "grid"))
		out["aria-multiselectable"] = "true";
}

/// What a text field or a slider takes and holds.
/// @param node The element.
/// @return `k`, its TextEntry, 0 for one that is only read, or -1 for a slider; `v` its value; for a field `p`, its
/// placeholder, and `o`, what a browser may fill it with; for a slider `m`, its least, most and step. Null for others.
json fieldOf(const AccessibleNode& node) {
	const bool disabled = node.state.disabled;
	if(node.range && node.role == "slider") {
		const std::string step = node.range->step > 0.0 ? number(node.range->step) : "any";
		return {{"k", -1},
		        {"v", number(node.range->value)},
		        {"m", json::array({number(node.range->minimum), number(node.range->maximum), step})},
		        {"x", disabled}};
	}
	if(!node.panel || node.part || !isPageField(*node.panel)) return nullptr;
	std::string_view fill = "off";
	if(node.entry == TextEntry::Password) fill = "current-password";
	else if(dynamic_cast<const CodeInput*>(node.panel)) fill = "one-time-code";
	return {
	    {"k", static_cast<int>(node.entry)}, {"v", node.value}, {"p", node.placeholder}, {"o", fill}, {"x", disabled}};
}

/// Adds what an element is and what it is called.
/// @param node The element.
/// @param field Whether it is a field of the page's own, which says itself what it is.
/// @param out Its attributes.
void addName(const AccessibleNode& node, bool field, json& out) {
	const bool own = field && (node.role == "textbox" || node.role == "slider" || node.entry == TextEntry::Password);
	const bool text = node.role == "text"; // which is only its text
	if(!text && node.role != "window" && !own) out["role"] = node.role;
	if(!text && !node.name.empty() && (field || !node.namedByContent)) out["aria-label"] = node.name;
	if(!node.description.empty()) out["aria-description"] = node.description;
}

/// An element's attributes.
/// @param node The element.
/// @param field Whether it is a field of the page's own, which says itself what it is and holds.
/// @return Their names and values.
json attributesOf(const AccessibleNode& node, bool field) {
	json out = json::object();
	addName(node, field, out);
	if(!field && node.range && (node.role == "progressbar" || node.role == "meter" || node.role == "spinbutton")) {
		out["aria-valuenow"] = number(node.range->value);
		out["aria-valuemin"] = number(node.range->minimum);
		out["aria-valuemax"] = number(node.range->maximum);
	}
	if(!field && (node.actions & static_cast<std::uint8_t>(AccessibleAction::Focus)) != 0) out["tabindex"] = "-1";
	addStates(node, out);
	if(field) out.erase("aria-disabled"); // the field's own `disabled` says it
	addPlace(node, out);
	return out;
}

/// The number of rows of a table and its columns, as its rows say them.
/// @param reader The reader.
/// @param element The table.
/// @param out Its attributes.
void addSize(const AccessibilityReader& reader, const AccessibleElement& element, json& out) {
	std::size_t rows = 0, columns = 0;
	for(const std::uint64_t id : element.children) {
		const AccessibleElement* row = reader.find(id);
		if(!row) continue;
		rows = std::max(rows, row->node.setSize);
		columns = std::max(columns, row->children.size());
	}
	if(rows == 0) return;
	out["aria-rowcount"] = std::to_string(rows + 1);
	out["aria-colcount"] = std::to_string(columns);
}

} // namespace

bool isPageField(const Panel& panel) noexcept {
	return dynamic_cast<const TextArea*>(&panel) != nullptr || dynamic_cast<const TextEditor*>(&panel) != nullptr;
}

void shapeForPage(AccessibleNode& window) {
	for(AccessibleNode& child : window.children) settleRole(child, {});
	settleInside(window);
	if(!std::ranges::any_of(window.children, hasLandmark)) window.role = "main";
	placeWithin(window);
}

std::string pageChanges(const AccessibilityReader& reader, const AccessibleChanges& changes) {
	json changed = json::array();
	for(const auto& [id, added] : changes.changed) {
		const AccessibleElement* element = reader.find(id);
		if(!element) continue;
		const AccessibleNode& node = element->node;
		json field = fieldOf(node);
		json entry{{"i", id}, {"c", element->children}, {"a", attributesOf(node, !field.is_null())}};
		if(node.role == "grid" || node.role == "table" || node.role == "treegrid")
			addSize(reader, *element, entry["a"]);
		if(field.is_null() && (node.role == "text" || node.namedByContent) && !node.name.empty())
			entry["t"] = node.name;
		const Rect& box = node.bounds;
		entry["b"] = json::array({std::round(box.left), std::round(box.top), std::round(box.right - box.left),
		                          std::round(box.bottom - box.top)});
		if(!field.is_null()) entry["f"] = std::move(field);
		changed.push_back(std::move(entry));
	}
	const json out{{"gone", changes.removed}, {"changed", std::move(changed)}, {"focus", reader.focus()}};
	return out.dump(-1, ' ', false, json::error_handler_t::replace);
}

} // namespace affresco::platform
