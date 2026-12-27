/// @file
/// The window's tree as AccessKit sees it (platform/AccessKitTree.hpp): the flat table, the updates built from
/// it, the roles mapped to AccessKit's, and the queued actions.

#include "platform/AccessKitTree.hpp"
#include "platform/AccessKitText.hpp"

#include "affresco/render/Window.hpp"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace affresco::platform {

namespace {

/// The flattened elements by id, as AccessKitTree::flatten() fills them.
using Table = std::unordered_map<std::uint64_t, FlatNode>;

/// The AccessKit role of each role name (ARIA's names, and the window's).
constexpr std::array<std::pair<std::string_view, accesskit_role>, 67> roles{{
    {"window", ACCESSKIT_ROLE_WINDOW},
    {"button", ACCESSKIT_ROLE_BUTTON},
    {"checkbox", ACCESSKIT_ROLE_CHECK_BOX},
    {"switch", ACCESSKIT_ROLE_SWITCH},
    {"slider", ACCESSKIT_ROLE_SLIDER},
    {"textbox", ACCESSKIT_ROLE_TEXT_INPUT},
    {"searchbox", ACCESSKIT_ROLE_SEARCH_INPUT},
    {"text", ACCESSKIT_ROLE_LABEL},
    {"img", ACCESSKIT_ROLE_IMAGE},
    {"image", ACCESSKIT_ROLE_IMAGE},
    {"tab", ACCESSKIT_ROLE_TAB},
    {"tablist", ACCESSKIT_ROLE_TAB_LIST},
    {"tabpanel", ACCESSKIT_ROLE_TAB_PANEL},
    {"tree", ACCESSKIT_ROLE_TREE},
    {"treeitem", ACCESSKIT_ROLE_TREE_ITEM},
    {"list", ACCESSKIT_ROLE_LIST},
    {"listitem", ACCESSKIT_ROLE_LIST_ITEM},
    {"listbox", ACCESSKIT_ROLE_LIST_BOX},
    {"option", ACCESSKIT_ROLE_LIST_BOX_OPTION},
    {"menu", ACCESSKIT_ROLE_MENU},
    {"menuitem", ACCESSKIT_ROLE_MENU_ITEM},
    {"menubar", ACCESSKIT_ROLE_MENU_BAR},
    {"toolbar", ACCESSKIT_ROLE_TOOLBAR},
    {"status", ACCESSKIT_ROLE_STATUS},
    {"dialog", ACCESSKIT_ROLE_DIALOG},
    {"alert", ACCESSKIT_ROLE_ALERT},
    {"alertdialog", ACCESSKIT_ROLE_ALERT_DIALOG},
    {"navigation", ACCESSKIT_ROLE_NAVIGATION},
    {"main", ACCESSKIT_ROLE_MAIN},
    {"region", ACCESSKIT_ROLE_REGION},
    {"group", ACCESSKIT_ROLE_GROUP},
    {"link", ACCESSKIT_ROLE_LINK},
    {"radio", ACCESSKIT_ROLE_RADIO_BUTTON},
    {"combobox", ACCESSKIT_ROLE_COMBO_BOX},
    {"heading", ACCESSKIT_ROLE_HEADING},
    {"separator", ACCESSKIT_ROLE_SPLITTER},
    {"tooltip", ACCESSKIT_ROLE_TOOLTIP},
    {"log", ACCESSKIT_ROLE_LOG},
    {"progressbar", ACCESSKIT_ROLE_PROGRESS_INDICATOR},
    {"terminal", ACCESSKIT_ROLE_TERMINAL},
    {"document", ACCESSKIT_ROLE_DOCUMENT},
    {"grid", ACCESSKIT_ROLE_GRID},
    {"row", ACCESSKIT_ROLE_ROW},
    {"cell", ACCESSKIT_ROLE_CELL},
    {"gridcell", ACCESSKIT_ROLE_CELL},
    {"table", ACCESSKIT_ROLE_TABLE},
    {"complementary", ACCESSKIT_ROLE_COMPLEMENTARY},
    {"banner", ACCESSKIT_ROLE_BANNER},
    {"search", ACCESSKIT_ROLE_SEARCH},
    {"form", ACCESSKIT_ROLE_FORM},
    {"columnheader", ACCESSKIT_ROLE_COLUMN_HEADER},
    {"rowheader", ACCESSKIT_ROLE_ROW_HEADER},
    {"rowgroup", ACCESSKIT_ROLE_ROW_GROUP},
    {"treegrid", ACCESSKIT_ROLE_TREE_GRID},
    {"radiogroup", ACCESSKIT_ROLE_RADIO_GROUP},
    {"menuitemradio", ACCESSKIT_ROLE_MENU_ITEM_RADIO},
    {"menuitemcheckbox", ACCESSKIT_ROLE_MENU_ITEM_CHECK_BOX},
    {"meter", ACCESSKIT_ROLE_METER},
    {"spinbutton", ACCESSKIT_ROLE_SPIN_BUTTON},
    {"article", ACCESSKIT_ROLE_ARTICLE},
    {"feed", ACCESSKIT_ROLE_FEED},
    {"figure", ACCESSKIT_ROLE_FIGURE},
    {"note", ACCESSKIT_ROLE_NOTE},
    {"paragraph", ACCESSKIT_ROLE_PARAGRAPH},
    {"timer", ACCESSKIT_ROLE_TIMER},
    {"marquee", ACCESSKIT_ROLE_MARQUEE},
    {"contentinfo", ACCESSKIT_ROLE_CONTENT_INFO},
}};

/// Our actions and AccessKit's.
constexpr std::array<std::pair<AccessibleAction, accesskit_action>, 8> actions{{
    {AccessibleAction::Press, ACCESSKIT_ACTION_CLICK},
    {AccessibleAction::Focus, ACCESSKIT_ACTION_FOCUS},
    {AccessibleAction::Increment, ACCESSKIT_ACTION_INCREMENT},
    {AccessibleAction::Decrement, ACCESSKIT_ACTION_DECREMENT},
    {AccessibleAction::Expand, ACCESSKIT_ACTION_EXPAND},
    {AccessibleAction::Collapse, ACCESSKIT_ACTION_COLLAPSE},
    {AccessibleAction::Reveal, ACCESSKIT_ACTION_SCROLL_INTO_VIEW},
    {AccessibleAction::SetValue, ACCESSKIT_ACTION_SET_VALUE},
}};

/// The AccessKit role of a role name.
/// @param role The name.
/// @return The role; a generic container for an unknown name.
accesskit_role roleOf(std::string_view role) {
	const auto found = // NOLINT(readability-qualified-auto): an iterator, which only libc++ makes a pointer
	    std::ranges::find(roles, role, &std::pair<std::string_view, accesskit_role>::first);
	return found != roles.end() ? found->second : ACCESSKIT_ROLE_GENERIC_CONTAINER;
}

/// Whether two elements of the table read the same.
/// @param a One.
/// @param b The other.
/// @return Whether they do.
bool same(const FlatNode& a, const FlatNode& b) {
	return a.children == b.children && a.textRun == b.textRun && a.node.reads(b.node);
}

/// Whether an element holds rows of cells.
/// @param role Its role.
/// @return Whether it is a table of some kind.
bool holdsRows(std::string_view role) noexcept { return role == "grid" || role == "table" || role == "treegrid"; }

/// Says where a node is among others: its place in its set, its level, its row and its column.
/// @param node The AccessKit node.
/// @param element The element.
void setPlace(accesskit_node* node, const AccessibleNode& element) {
	if(element.position > 0) accesskit_node_set_position_in_set(node, element.position - 1); // the size is the holder's
	if(element.level > 0) accesskit_node_set_level(node, element.level);
	if(element.column > 0) accesskit_node_set_column_index(node, element.column - 1);
	if(element.role == "row") accesskit_node_set_row_index(node, element.position); // the header is the first
	if(element.descending)
		accesskit_node_set_sort_direction(node, *element.descending ? ACCESSKIT_SORT_DIRECTION_DESCENDING
		                                                            : ACCESSKIT_SORT_DIRECTION_ASCENDING);
	if(element.multiselectable) accesskit_node_set_multiselectable(node);
}

/// How many items an element's children are of, which AccessKit has the element itself say.
/// @param children The children.
/// @return The number; 0 when they tell none, or not the same one (a tree's folders).
std::size_t commonSetSize(const std::vector<AccessibleNode>& children) noexcept {
	std::size_t size = 0;
	for(const AccessibleNode& child : children) {
		if(child.setSize == 0) continue;
		if(size != 0 && size != child.setSize) return 0;
		size = child.setSize;
	}
	return size;
}

/// The value an assistive technology asks an element to take.
/// @param data What came with the request.
/// @return The text, or the number written out; empty when none came.
std::string valueOf(const accesskit_opt_action_data& data) {
	if(!data.has_value) return {};
	if(data.value.tag == ACCESSKIT_ACTION_DATA_VALUE && data.value.value) return data.value.value;
	if(data.value.tag == ACCESSKIT_ACTION_DATA_NUMERIC_VALUE) return std::to_string(data.value.numeric_value);
	return {};
}

/// Sets a node's states: checked, range, expanded, selected, disabled, live.
/// @param node The AccessKit node.
/// @param element The element.
void setStates(accesskit_node* node, const AccessibleNode& element) {
	if(element.range) {
		accesskit_node_set_numeric_value(node, element.range->value);
		accesskit_node_set_min_numeric_value(node, element.range->minimum);
		accesskit_node_set_max_numeric_value(node, element.range->maximum);
		if(element.range->step > 0.0) accesskit_node_set_numeric_value_step(node, element.range->step);
	}
	if(element.checked)
		accesskit_node_set_toggled(node, *element.checked ? ACCESSKIT_TOGGLED_TRUE : ACCESSKIT_TOGGLED_FALSE);
	if(element.state.expanded) accesskit_node_set_expanded(node, *element.state.expanded);
	if(element.state.selected) accesskit_node_set_selected(node, *element.state.selected);
	if(element.state.disabled) accesskit_node_set_disabled(node);
	if(element.state.live == LiveRegion::Polite) accesskit_node_set_live(node, ACCESSKIT_LIVE_POLITE);
	if(element.state.live == LiveRegion::Assertive) accesskit_node_set_live(node, ACCESSKIT_LIVE_ASSERTIVE);
	for(const auto& [ours, theirs] : actions)
		if((element.actions & static_cast<std::uint8_t>(ours)) != 0) accesskit_node_add_action(node, theirs);
}

} // namespace

AccessKitTree::AccessKitTree(Window& window, double scale)
    : window_(&window), scale_(scale), mainThread_(std::this_thread::get_id()) {
	FlatNode root;
	root.node.role = "window";
	nodes_.emplace(windowId, std::move(root)); // until the tree is first read
}

void AccessKitTree::flatten(AccessibleNode& node, FlatNode& parent, Reading& reading) {
	Table& table = reading.table;
	if(table.size() >= maxAccessibleNodes || table.contains(node.id)) return;
	table.try_emplace(node.id); // its place, so that none inside it takes the id
	parent.children.push_back(node.id);
	if(node.focused) reading.focus = node.id; // those inside come later: the innermost one has it
	FlatNode flat;
	flat.panel = node.panel ? accessibleId(*node.panel) : 0;
	if(node.role == "textbox" || node.role == "searchbox") { // its text is a run inside it, where the caret is
		FlatNode run;
		run.textRun = true;
		run.node.value = node.value;
		run.node.bounds = node.bounds;
		flat.children.push_back(node.id + 1); // ids are addresses: id + 1 is no other panel's
		table.insert_or_assign(node.id + 1, std::move(run));
	}
	flat.items = commonSetSize(node.children);
	for(auto& child : node.children) {
		if(flat.items == 0) child.position = 0; // a place among a number of items that can't be told
		flat.columns = std::max(flat.columns, child.children.size());
		flatten(child, flat, reading);
	}
	node.children.clear();
	const std::uint64_t id = node.id;
	flat.node = std::move(node);
	table.insert_or_assign(id, std::move(flat));
}

void AccessKitTree::refresh() {
	AccessibleNode tree = accessibilityTree(window_->root());
	Reading reading{.table = {}, .focus = windowId};
	reading.table.try_emplace(windowId);
	FlatNode root;
	root.node.role = "window";
	root.node.name = window_->title();
	root.node.bounds = Rect{0.0f, 0.0f, static_cast<float>(window_->width()), static_cast<float>(window_->height())};
	if(tree.panel) flatten(tree, root, reading);
	else
		for(auto& child : tree.children) flatten(child, root, reading);
	reading.table.insert_or_assign(windowId, std::move(root));
	const std::scoped_lock lock(mutex_);
	nodes_ = std::move(reading.table);
	focus_ = reading.focus;
}

bool AccessKitTree::changed() {
	const std::scoped_lock lock(mutex_);
	if(focus_ != sentFocus_ || nodes_.size() != sent_.size()) return true;
	return std::ranges::any_of(nodes_, [this](const auto& entry) {
		const auto found = sent_.find(entry.first);
		return found == sent_.end() || !same(found->second, entry.second);
	});
}

bool AccessKitTree::readChanges() {
	if(!active()) return false;
	refresh();
	return changed();
}

accesskit_node* AccessKitTree::build(const FlatNode& flat) const {
	const AccessibleNode& element = flat.node;
	accesskit_role role = flat.textRun ? ACCESSKIT_ROLE_TEXT_RUN : roleOf(element.role);
	if(element.entry == TextEntry::Password) role = ACCESSKIT_ROLE_PASSWORD_INPUT;
	accesskit_node* node = accesskit_node_new(role);
	// What a panel gives may not be valid UTF-8, or may hold a NUL that would cut AccessKit's C string short
	const std::string name = accessKitText(element.name), value = accessKitText(element.value);
	if(element.role == "text") accesskit_node_set_value(node, name.c_str()); // a label's text is its value
	else if(!name.empty()) accesskit_node_set_label(node, name.c_str());
	if(!element.description.empty()) accesskit_node_set_description(node, accessKitText(element.description).c_str());
	if(!element.placeholder.empty()) accesskit_node_set_placeholder(node, accessKitText(element.placeholder).c_str());
	if(!value.empty() || flat.textRun) accesskit_node_set_value(node, value.c_str());
	if(flat.textRun) {
		const std::vector<std::uint8_t> lengths = characterLengths(value);
		accesskit_node_set_character_lengths(node, lengths.size(), lengths.data());
	}
	if(element.selection) {
		// In the characters of the run inside it, which holds the same value: none past its end
		const std::size_t characters = characterLengths(value).size();
		const accesskit_text_position anchor{element.id + 1, std::min(element.selection->first, characters)};
		const accesskit_text_position focus{element.id + 1, std::min(element.selection->second, characters)};
		accesskit_node_set_text_selection(node, accesskit_text_selection{anchor, focus});
	}
	setStates(node, element);
	setPlace(node, element);
	if(flat.items > 0) accesskit_node_set_size_of_set(node, flat.items);
	if(holdsRows(element.role) && flat.items > 0) {
		accesskit_node_set_row_count(node, flat.items + 1); // and the header
		accesskit_node_set_column_count(node, flat.columns);
	}
	const double scale = scale_.load();
	const Rect& box = element.bounds;
	accesskit_node_set_bounds(node,
	                          accesskit_rect{box.left * scale, box.top * scale, box.right * scale, box.bottom * scale});
	if(!flat.children.empty()) accesskit_node_set_children(node, flat.children.size(), flat.children.data());
	return node;
}

accesskit_tree_update* AccessKitTree::fullUpdate() {
	const std::scoped_lock lock(mutex_);
	accesskit_tree_update* update = accesskit_tree_update_with_capacity_and_focus(nodes_.size(), focus_);
	accesskit_tree_update_set_tree_info(update, accesskit_tree_info_new(windowId));
	for(const auto& [id, flat] : nodes_) accesskit_tree_update_push_node(update, id, build(flat));
	sent_ = nodes_;
	sentFocus_ = focus_;
	return update;
}

accesskit_tree_update* AccessKitTree::changes() {
	const std::scoped_lock lock(mutex_);
	accesskit_tree_update* update = accesskit_tree_update_with_focus(focus_);
	for(const auto& [id, flat] : nodes_) {
		const auto found = sent_.find(id);
		if(found == sent_.end() || !same(found->second, flat)) accesskit_tree_update_push_node(update, id, build(flat));
	}
	sent_ = nodes_;
	sentFocus_ = focus_;
	return update;
}

void AccessKitTree::queue(accesskit_action_request* request) {
	const auto found = // NOLINT(readability-qualified-auto): an iterator, which only libc++ makes a pointer
	    std::ranges::find(actions, request->action, &std::pair<AccessibleAction, accesskit_action>::second);
	if(found != actions.end()) {
		const std::scoped_lock lock(mutex_);
		if(requests_.size() < maxAccessibleNodes)
			requests_.push_back({found->first, request->target_node, valueOf(request->data)});
	}
	accesskit_action_request_free(request);
	glfwPostEmptyEvent(); // wakes the main thread, which runs it (runActions())
}

void AccessKitTree::runActions() {
	std::vector<Request> requests;
	{
		const std::scoped_lock lock(mutex_);
		requests.swap(requests_);
	}
	for(const Request& request : requests) run(request);
}

void AccessKitTree::run(const Request& request) {
	std::uint64_t id = request.target;
	std::uint64_t panelId = 0;
	std::optional<AccessiblePart> part;
	{
		const std::scoped_lock lock(mutex_);
		auto found = nodes_.find(id);
		if(found != nodes_.end() && found->second.textRun) found = nodes_.find(--id); // a text field's run
		if(found == nodes_.end()) return;
		panelId = found->second.panel;
		part = found->second.node.part;
	}
	Panel* panel = panelId != 0 ? findByAccessibleId(window_->root(), panelId) : nullptr;
	if(!panel) return; // gone since the tree was read
	if(part) static_cast<void>(performAccessibleAction(*window_, *panel, *part, request.action));
	else if(request.action == AccessibleAction::SetValue)
		static_cast<void>(setAccessibleValue(*window_, *panel, request.value));
	else static_cast<void>(performAccessibleAction(*window_, *panel, request.action));
}

accesskit_tree_update* AccessKitTree::activate(void* tree) {
	auto* self = static_cast<AccessKitTree*>(tree);
	if(std::this_thread::get_id() == self->mainThread_) self->refresh();
	else {
		self->stale_.store(true); // the main thread reads the tree at its next poll, and sends what changed
		glfwPostEmptyEvent();
	}
	self->active_.store(true);
	return self->fullUpdate();
}

accesskit_tree_update* AccessKitTree::changesOf(void* tree) { return static_cast<AccessKitTree*>(tree)->changes(); }

void AccessKitTree::act(accesskit_action_request* request, void* tree) {
	static_cast<AccessKitTree*>(tree)->queue(request);
}

void AccessKitTree::release(void* tree) { static_cast<AccessKitTree*>(tree)->deactivate(); }

} // namespace affresco::platform
