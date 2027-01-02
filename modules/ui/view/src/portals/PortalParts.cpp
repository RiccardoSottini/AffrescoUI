/// @file
/// format::Runtime::portalPartAt(): the part a cut at a panel takes, a row of a repeat with its item's identity or
/// the nearest part with an "#id" outside every repeat, and whether the person's press there is the app's.

#include "ViewEngine.hpp"
#include "Picks.hpp"

#include "affresco/render/Accessibility.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::format {

namespace {

/// The handlers a press or a drag reaches.
constexpr std::array<std::string_view, 5> pressHandlers{"onClick", "onDoubleClick", "onPress", "onRelease", "onDrag"};

/// The roles of the controls a press works (ARIA's widget roles).
constexpr std::array<std::string_view, 17> controlRoles{
    "button",        "checkbox", "combobox", "link",      "menuitem",  "menuitemcheckbox",
    "menuitemradio", "option",   "radio",    "scrollbar", "searchbox", "slider",
    "spinbutton",    "switch",   "tab",      "textbox",   "treeitem"};

/// Whether a press on a panel is the app's: its record has a press or drag handler or is a drag source, or the panel
/// is a control.
/// @param panel The panel.
/// @param record Its record, or nullptr.
/// @return true if it is.
bool takesPress(const Panel& panel, const Record* record) {
	if(record != nullptr && !record->disabled) {
		if(!record->drag.is_null()) return true;
		if(std::ranges::any_of(pressHandlers, [&](std::string_view key) { return record->handlers.contains(key); }))
			return true;
	}
	return std::ranges::find(controlRoles, accessibleRole(panel)) != controlRoles.end();
}

/// A row's item identity: the item's "id", else its "ref", a text or a number, as Morph matches items.
/// @param record The row's record.
/// @return The identity, or null when the item has none.
json identityOf(const Record& record) {
	if(!record.node->repeat || !record.locals) return nullptr;
	// NOLINTNEXTLINE(bugprone-unchecked-optional-access): an empty one has returned above
	const json* item = record.locals->find(record.node->repeat->item);
	if(item == nullptr || !item->is_object()) return nullptr;
	for(const char* name : {"id", "ref"}) {
		const auto field = item->find(name);
		if(field != item->end() && (field->is_string() || field->is_number())) return *field;
	}
	return nullptr;
}

/// A panel's "#id" when the document names a node with it. In a form shown, the form's node is the root, so the
/// address names the part in the form the person sees.
/// @param engine The runtime.
/// @param panel The panel.
/// @return "#<id>", or std::nullopt.
std::optional<std::string> stableAddress(const ViewEngine& engine, const Panel& panel) {
	if(panel.id().empty()) return std::nullopt;
	if(!nodePointer(engine.versions.document(), panel.id())) return std::nullopt;
	return "#" + panel.id();
}

/// Whether a record is a row of a repeat.
/// @param record The record, or nullptr.
/// @return true if it is.
bool isRow(const Record* record) { return record != nullptr && record->node && record->node->repeat; }

/// The part a chain of panels offers: the first row with an identity, else the first addressed panel above every row.
/// @param engine The runtime.
/// @param chain The panels from the one hit up to the root, with their records.
/// @return The index in @p chain and the spec, or std::nullopt.
std::optional<std::pair<std::size_t, PortalSpec>> partOfChain(const ViewEngine& engine,
                                                              const std::vector<std::pair<Panel*, Record*>>& chain) {
	std::size_t aboveRows = 0; // the first index above every row
	for(std::size_t index = 0; index < chain.size(); ++index)
		if(isRow(chain[index].second)) aboveRows = index + 1U;
	for(std::size_t index = 0; index < chain.size(); ++index) {
		const auto& [panel, record] = chain[index];
		if(isRow(record)) {
			json identity = identityOf(*record);
			std::optional<std::string> address = stableAddress(engine, *panel);
			if(!identity.is_null() && address)
				return std::pair{index, PortalSpec{.address = std::move(*address), .item = std::move(identity)}};
		} else if(index >= aboveRows && record != nullptr) {
			if(std::optional<std::string> address = stableAddress(engine, *panel))
				return std::pair{index, PortalSpec{.address = std::move(*address)}};
		}
	}
	return std::nullopt;
}

} // namespace

std::optional<PortalPart> Runtime::portalPartAt(Panel* panel) const {
	ViewEngine& engine = this->engine();
	std::vector<std::pair<Panel*, Record*>> chain;
	for(Panel* at = panel; at != nullptr; at = at->parent()) chain.emplace_back(at, engine.reconciler.recordOf(at));
	std::optional<std::pair<std::size_t, PortalSpec>> found = partOfChain(engine, chain);
	if(!found) return std::nullopt;
	const std::size_t top = found->first;
	PortalPart part;
	part.panel = chain[top].first;
	part.spec = std::move(found->second);
	const Rect& frame = part.panel->frame();
	part.spec.frame = {frame.right - frame.left, frame.bottom - frame.top};
	for(std::size_t index = 0; index <= top && !part.takesPress; ++index)
		part.takesPress = takesPress(*chain[index].first, chain[index].second);
	return part;
}

} // namespace affresco::format
