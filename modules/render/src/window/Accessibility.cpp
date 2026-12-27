/// @file
/// The accessibility tree (affresco/render/Accessibility.hpp): roles, names, values, states and actions read
/// from the panels, and from what they say of the parts they draw themselves (Panel::describeElement()).

#include "affresco/render/Accessibility.hpp"
#include "affresco/render/Label.hpp"
#include "affresco/render/TextArea.hpp"
#include "affresco/render/Window.hpp"
#include "window/AccessibleElement.hpp"
#include "window/AccessibleText.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco {

namespace {

/// The roles a person presses, which also take the focus.
constexpr std::array<std::string_view, 13> pressableRoles{
    "button", "checkbox", "switch",   "tab",      "treeitem",      "menuitem",        "link",
    "option", "radio",    "combobox", "listitem", "menuitemradio", "menuitemcheckbox"};

/// The roles that hold other elements: they are named by a label only, as reading out all they hold would be no name.
constexpr std::array<std::string_view, 27> holderRoles{
    "list",     "listbox",    "tree",        "treegrid", "table",      "grid",     "tablist",
    "tabpanel", "toolbar",    "menu",        "menubar",  "region",     "group",    "main",
    "form",     "navigation", "banner",      "search",   "radiogroup", "document", "complementary",
    "log",      "row",        "contentinfo", "feed",     "article",    "rowgroup"};

/// The roles that have a place among their siblings of the same role, which screen readers tell ("2 of 5").
constexpr std::array<std::string_view, 8> placedRoles{"tab",      "option", "listitem",      "treeitem",
                                                      "menuitem", "radio",  "menuitemradio", "menuitemcheckbox"};

constexpr float reachPastEdges = 300.0F; ///< How far past the edges of what scrolls elements are kept, in units.

/// Whether a role is one of a list.
/// @param roles The list.
/// @param role The role.
/// @return Whether it is.
template <std::size_t Size>
bool isOneOf(const std::array<std::string_view, Size>& roles, std::string_view role) noexcept {
	return std::ranges::find(roles, role) != roles.end();
}

/// An action as a flag.
/// @param action The action.
/// @return AccessibleNode::actions with it alone.
constexpr unsigned flag(AccessibleAction action) noexcept { return static_cast<unsigned>(action); }

/// Whether a panel's role is one whose text is its value, not its name.
/// @param role The role.
/// @return Whether it is.
bool holdsValue(std::string_view role) { return role == "textbox" || role == "slider"; }

/// The text a panel shows itself. Never a text field's: it is its value, and may be a secret, whatever role the field
/// was given.
/// @param panel The panel.
/// @return A label's text; empty for anything else.
std::string labelText(const Panel& panel) {
	const auto* label = dynamic_cast<const Label*>(&panel);
	return label && !dynamic_cast<const TextArea*>(&panel) ? label->text() : std::string();
}

/// Appends the texts of the shown labels under a panel, separated by spaces.
/// @param panel The panel.
/// @param out Where to append.
void appendTexts(const Panel& panel, std::string& out) {
	for(const auto& child : panel.children()) {
		if(!child->isShown()) continue;
		if(const std::string text = labelText(*child); !text.empty()) {
			if(!out.empty()) out += ' ';
			out += text;
		}
		appendTexts(*child, out);
	}
}

/// The text a panel's name comes from when it was given none.
/// @param panel The panel.
/// @return Its own, else those of the labels inside it.
std::string ownText(const Panel& panel) {
	std::string text = labelText(panel);
	if(text.empty()) appendTexts(panel, text);
	return text;
}

/// The first text of the shown labels under a panel: a dialog's title.
/// @param panel The panel.
/// @return It, or empty.
std::string firstText(const Panel& panel) {
	for(const auto& child : panel.children()) {
		if(!child->isShown()) continue;
		std::string text = detail::spokenText(labelText(*child));
		if(text.empty()) text = firstText(*child);
		if(!text.empty()) return text;
	}
	return {};
}

/// Names an element as the tree does: a name it was given, else its text unless it holds other elements, else its
/// tooltip.
/// @param panel Its panel.
/// @param node The element, with its role.
void nameElement(const Panel& panel, AccessibleNode& node) {
	node.name = detail::spokenText(panel.accessibleLabel());
	if(!node.name.empty()) return;
	if(node.role == "dialog" || node.role == "alertdialog") {
		node.name = firstText(panel);
	} else if(!holdsValue(node.role) && !isOneOf(holderRoles, node.role)) {
		node.name = detail::spokenText(ownText(panel));
		node.namedByContent = !node.name.empty();
	}
	if(node.name.empty()) node.name = detail::spokenText(panel.tooltip());
}

/// The AccessibleAction flags an element allows.
/// @param node The element, with its role, range, entry and state filled.
/// @return The flags.
std::uint8_t actionsOf(const AccessibleNode& node) {
	if(node.state.disabled) return 0;
	unsigned flags = 0;
	if(isOneOf(pressableRoles, node.role)) flags |= flag(AccessibleAction::Press) | flag(AccessibleAction::Focus);
	if(holdsValue(node.role) || node.entry != TextEntry::None) flags |= flag(AccessibleAction::Focus);
	if(node.entry != TextEntry::None || node.range) flags |= flag(AccessibleAction::SetValue);
	if(node.range) flags |= flag(AccessibleAction::Increment) | flag(AccessibleAction::Decrement);
	if(node.state.expanded) flags |= flag(*node.state.expanded ? AccessibleAction::Collapse : AccessibleAction::Expand);
	return static_cast<std::uint8_t>(flags);
}

/// Takes the elements of a panel's parts from the panel's space into the window's.
/// @param nodes The elements.
/// @param world The panel's worldTransform().
void placeInWindow(std::vector<AccessibleNode>& nodes, const Affine2& world) {
	for(AccessibleNode& node : nodes) {
		node.bounds = world.boundingBox(node.bounds);
		placeInWindow(node.children, world);
	}
}

/// What the walk knows of where it is.
struct Place {
	/// Inside something that scrolls: the area whose panels are kept though scrolling hides them.
	std::optional<Rect> reach;
	bool transformed = false; ///< Inside a panel drawn through a transform.
	bool laidOut = true;      ///< The panels hidden here have a place: no other panel is shown alone.
};

/// The rectangle common to two.
/// @param a One.
/// @param b The other.
/// @return It; right before left, or bottom above top, when they don't meet.
Rect common(const Rect& a, const Rect& b) noexcept {
	return {std::max(a.left, b.left), std::max(a.top, b.top), std::min(a.right, b.right), std::min(a.bottom, b.bottom)};
}

/// Whether a rectangle has an area.
/// @param area The rectangle.
/// @return Whether it has.
bool hasArea(const Rect& area) noexcept { return area.right > area.left && area.bottom > area.top; }

/// Whether a hidden panel is one that only scrolling hides, near the edge.
/// @param panel The panel.
/// @param place Where its parent is.
/// @return Whether it is.
bool isNear(const Panel& panel, const Place& place) noexcept {
	return place.reach && panel.isVisible() && !panel.isTucked() && !panel.isOverlay() && !panel.isTransformed() &&
	       hasArea(panel.frame()) && hasArea(common(panel.frame(), *place.reach));
}

/// Whether an element says nothing: a text without one, or with only an icon.
/// @param panel Its panel.
/// @param node The element.
/// @return Whether it can go. A live region stays, as what is written in it later is read out.
bool saysNothing(const Panel& panel, const AccessibleNode& node) noexcept {
	return node.role == "text" && node.name.empty() && node.description.empty() && node.children.empty() &&
	       node.state.live == LiveRegion::Off && panel.accessibleRole().empty();
}

/// Where the children of a panel are.
/// @param panel The panel.
/// @param place Where it is.
/// @param alone The panel shown alone, or nullptr.
/// @return Their place.
Place within(const Panel& panel, const Place& place, const Panel* alone) {
	Place inside = place;
	inside.transformed = (place.transformed && !panel.isOverlay()) || panel.isTransformed();
	inside.laidOut = place.laidOut || &panel == alone || panel.isOverlay();
	if(panel.isOverlay() || inside.transformed) inside.reach.reset();
	if(inside.transformed || !inside.laidOut) return inside;
	if(panel.isScrollable()) { // what would come into view next, along the directions it scrolls
		const Rect shown = inside.reach ? common(panel.frame(), *inside.reach) : panel.bounds();
		const float across = panel.scrollsX() ? reachPastEdges : 0.0F, down = panel.scrollsY() ? reachPastEdges : 0.0F;
		inside.reach = Rect{shown.left - across, shown.top - down, shown.right + across, shown.bottom + down};
	} else if(inside.reach && !panel.overflows()) {
		inside.reach = common(panel.frame(), *inside.reach);
	}
	return inside;
}

/// Says the place of the elements of a panel's children among them, those left out counted too.
/// @param panel The panel.
/// @param node Where the elements are, in the children's order.
/// @param first The first of them.
void number(const Panel& panel, AccessibleNode& node, std::size_t first) {
	std::array<std::size_t, placedRoles.size()> counts{};
	std::vector<std::pair<std::size_t, std::size_t>> found; // each element's index, and its role's in placedRoles
	std::size_t next = first;
	for(const auto& child : panel.children()) {
		if(!child->isVisible() || child->isTucked() || child->isOverlay()) continue;
		const std::string role = accessibleRole(*child);
		std::size_t kind = 0;
		while(kind < placedRoles.size() && placedRoles.at(kind) != role) ++kind;
		if(kind == placedRoles.size()) continue;
		++counts.at(kind);
		std::size_t at = next;
		while(at < node.children.size() && node.children[at].panel != child.get()) ++at;
		if(at == node.children.size()) continue; // left out
		next = at + 1;
		node.children[at].position = counts.at(kind);
		found.emplace_back(at, kind);
	}
	for(const auto& [at, kind] : found) {
		AccessibleNode& element = node.children[at];
		element.setSize = counts.at(kind);
		if(element.setSize < 2) element.position = element.setSize = 0; // alone in a wrapper, say: it isn't known
	}
}

/// Adds the elements under a panel to a node, skipping panels without a role.
/// @param panel The panel.
/// @param node Where to add them.
/// @param place Where the panel's children are.
/// @param alone The panel shown alone, or nullptr.
/// @param count The elements made so far, about maxAccessibleNodes at most.
void addChildren(const Panel& panel, AccessibleNode& node, const Place& place, const Panel* alone, std::size_t& count) {
	const std::size_t first = node.children.size();
	bool placed = false;
	for(const auto& child : panel.children()) {
		if(!child->isShown() && !isNear(*child, place)) continue;
		std::string role = accessibleRole(*child);
		const Place inside = within(*child, place, alone);
		if(role.empty()) {
			addChildren(*child, node, inside, alone, count);
			continue;
		}
		if(count >= maxAccessibleNodes) break;
		AccessibleNode added = detail::accessibleElement(*child, std::move(role), inside.transformed);
		count += 1 + added.children.size();
		if(!child->isShown()) {
			added.bounds = child->frame();
			added.inView = false;
		}
		if(place.reach && !added.state.disabled) added.actions |= static_cast<std::uint8_t>(AccessibleAction::Reveal);
		addChildren(*child, added, inside, alone, count);
		if(saysNothing(*child, added)) continue;
		placed = placed || isOneOf(placedRoles, added.role);
		node.children.push_back(std::move(added));
	}
	if(placed) number(panel, node, first);
}

/// Appends the shown panels under a panel, itself included, that have a role and a name.
/// @param panel The panel.
/// @param role The role.
/// @param name The name, or empty for any.
/// @param out Where to append.
void find(Panel& panel, std::string_view role, std::string_view name, std::vector<Panel*>& out) {
	if(!panel.isShown()) return;
	if(accessibleRole(panel) == role && (name.empty() || accessibleName(panel) == name)) out.push_back(&panel);
	for(const auto& child : panel.children()) find(*child, role, name, out);
}

} // namespace

bool AccessibleNode::reads(const AccessibleNode& other) const {
	const bool sameText = role == other.role && name == other.name && namedByContent == other.namedByContent &&
	                      description == other.description && value == other.value &&
	                      placeholder == other.placeholder && entry == other.entry && selection == other.selection;
	const bool sameState = range == other.range && checked == other.checked && state == other.state &&
	                       descending == other.descending && multiselectable == other.multiselectable &&
	                       actions == other.actions && focused == other.focused;
	return sameText && sameState && position == other.position && setSize == other.setSize && level == other.level &&
	       column == other.column && inView == other.inView && bounds == other.bounds;
}

AccessibleNode detail::accessibleElement(const Panel& panel, std::string role, bool transformed) {
	AccessibleNode node;
	// NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): the tree hands out panels to act on, as findByRole() does
	node.panel = const_cast<Panel*>(&panel);
	node.id = accessibleId(panel);
	node.role = std::move(role);
	nameElement(panel, node);
	node.description = panel.accessibleDescription();
	node.state = panel.accessibleState();
	node.bounds = panel.bounds();
	node.focused = panel.window() && panel.window()->focusedPanel() == &panel;
	panel.describeElement(node);
	node.actions = actionsOf(node);
	if(transformed) {
		const Affine2 world = panel.worldTransform();
		node.bounds = world.boundingBox(node.bounds);
		placeInWindow(node.children, world);
	}
	return node;
}

std::string accessibleRole(const Panel& panel) {
	return panel.accessibleRole().empty() ? std::string(panel.impliedRole()) : panel.accessibleRole();
}

std::string accessibleName(const Panel& panel) {
	if(!panel.accessibleLabel().empty()) return panel.accessibleLabel();
	if(!holdsValue(accessibleRole(panel)))
		if(std::string name = ownText(panel); !name.empty()) return name;
	return panel.tooltip();
}

AccessibleNode accessibilityTree(Panel& root) { // NOLINT(misc-const-correctness): the public signature
	AccessibleNode node;
	if(!root.isShown()) return node;
	const Panel* alone = root.window() ? root.window()->alone() : nullptr;
	const Place place = within(root, {.reach = std::nullopt, .transformed = false, .laidOut = !alone}, alone);
	if(std::string role = accessibleRole(root); !role.empty())
		node = detail::accessibleElement(root, std::move(role), place.transformed);
	std::size_t count = 0;
	addChildren(root, node, place, alone, count);
	return node;
}

std::uint64_t accessibleId(const Panel& panel) noexcept {
	// A panel's address: unique while it lives, and aligned, so never 1 (the window) nor odd (text runs use id + 1)
	return std::bit_cast<std::uintptr_t>(&panel);
}

// A hash that ends as no panel's address does, those being aligned. Two parts of one tree share an id by a chance of
// one in 2^50 a pair; who reads the tree then leaves the later one out
std::uint64_t accessibleId(const Panel& panel, const AccessiblePart& part) noexcept {
	static_assert(alignof(Panel) >= 4, "a panel's address ends in two zero bits");
	constexpr std::uint64_t mostExact = (std::uint64_t{1} << 53U) - 1; // the largest whole numbers a double holds
	std::uint64_t hash = 0xCBF29CE484222325U;                          // FNV-1a
	const auto mix = [&hash](std::uint64_t value, unsigned bytes) {
		for(unsigned i = 0; i < bytes; ++i) hash = (hash ^ ((value >> (8U * i)) & 0xFFU)) * 0x100000001B3U;
	};
	mix(accessibleId(panel), 8);
	mix(part.cell, 8);
	for(const char byte : part.item) mix(static_cast<unsigned char>(byte), 1);
	return (hash & mostExact & ~std::uint64_t{3}) | 2U;
}

Panel* findByAccessibleId(Panel& root, std::uint64_t id) noexcept {
	if(accessibleId(root) == id) return root.isShown() ? &root : nullptr;
	for(const auto& child : root.children())
		if(Panel* found = findByAccessibleId(*child, id)) return found;
	return nullptr;
}

std::vector<Panel*> findByRole(Panel& root, std::string_view role, std::string_view name) {
	std::vector<Panel*> out;
	find(root, role, name, out);
	return out;
}

} // namespace affresco
