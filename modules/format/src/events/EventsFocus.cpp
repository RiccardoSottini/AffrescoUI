/// @file
/// format::Events, the focus and overlays: modal overlays, the tab order, and overlays closed by a click
/// outside.

#include "Events.hpp"
#include "Engine.hpp"

#include "affresco/render/Controls.hpp"
#include "affresco/render/TextEditor.hpp"

#include <algorithm>
#include <ranges>
#include <utility>
#include <vector>

namespace affresco::format {

namespace {

/// Tells whether a point is on a shown panel inside another, an overlay such as a submenu being one.
/// @param panel The outer panel.
/// @param position The point.
/// @return true if it is.
bool insideShown(const Panel& panel, Vec2 position) {
	if(!panel.isShown()) return false;
	if(panel.bounds().contains(position)) return true;
	return std::ranges::any_of(panel.children(), [&](const auto& child) { return insideShown(*child, position); });
}

/// Tells whether a node was written with "autofocus" true, as last applied.
/// @param reconciler The records.
/// @param panel The node's panel.
/// @return true if it was.
bool autofocused(Reconciler& reconciler, const Panel* panel) {
	const Record* record = reconciler.recordOf(panel);
	const CompiledProperty* property = record && record->node ? record->node->find("autofocus") : nullptr;
	if(!property) return false;
	const json& value =
	    property->evaluated < record->values.size() ? record->values[property->evaluated] : property->value.written();
	return value == true;
}

/// The tab order being collected inside a scope: the stops with a positive "tabIndex", sorted by it, then the
/// rest in document order.
struct TabOrder {
	Reconciler& reconciler;       ///< The records.
	const Panel* focused;         ///< The focused panel, or nullptr: Tab stops on a list's focused item.
	bool list;                    ///< An "arrows" scope: document order only.
	std::vector<Panel*> positive; ///< The stops with a positive "tabIndex", sorted by it.
	std::vector<Panel*> rest;     ///< The others, in document order.

	/// Adds a stop.
	/// @param panel The stop.
	/// @param tabIndex The "tabIndex" that places it.
	void add(Panel* panel, int tabIndex) {
		if(tabIndex <= 0 || list) {
			rest.push_back(panel);
			return;
		}
		const auto after = std::ranges::upper_bound(positive, tabIndex, {},
		                                            [this](Panel* p) { return reconciler.recordOf(p)->tabIndex; });
		positive.insert(after, panel);
	}
};

std::vector<Panel*> focusablesIn(Reconciler& reconciler, const Panel* focused, Panel& scope, bool list);

/// Tells whether a panel is a tab stop: focusable or a text input, with a "tabIndex" of 0 or more.
/// @param panel The panel.
/// @param record Its record.
/// @return true if it is.
bool tabStop(const Panel& panel, const Record& record) {
	const bool input = dynamic_cast<const TextArea*>(&panel) || dynamic_cast<const TextEditor*>(&panel);
	return record.tabIndex >= 0 && (record.focusable || input);
}

/// Adds the one stop Tab makes in an "arrows" node: its focused item, else its first, placed by the first
/// item's "tabIndex".
/// @param order The tab order.
/// @param list The "arrows" node.
void addListStop(TabOrder& order, Panel& list) {
	const std::vector<Panel*> items = focusablesIn(order.reconciler, order.focused, list, true);
	if(items.empty()) return;
	const auto it = std::ranges::find(items, order.focused);
	order.add(it != items.end() ? *it : items.front(), order.reconciler.recordOf(items.front())->tabIndex);
}

/// Collects the stops in a panel and its descendants: shown, not disabled, skipping nested modal overlays
/// (for Tab) or nested "arrows" nodes (for a list).
/// @param scope The scope, which is no stop itself.
/// @param panel The panel to look in.
/// @param order The tab order.
void collect(const Panel& scope, Panel& panel, TabOrder& order) {
	if(!panel.isShown()) return;
	const Record* record = order.reconciler.recordOf(&panel);
	if(record && record->disabled) return;
	if(record && &panel != &scope) {
		if(order.list ? !record->arrows.empty() : record->modal) return;
		if(!record->arrows.empty()) { // Tab stops once in a list
			addListStop(order, panel);
			return;
		}
		if(tabStop(panel, *record)) order.add(&panel, record->tabIndex);
	}
	for(const auto& child : panel.children()) collect(scope, *child, order);
}

/// The panels the focus can move to inside a scope, in tab order (Events::focusables).
/// @param reconciler The records.
/// @param focused The focused panel, or nullptr.
/// @param scope The scope.
/// @param list true for an "arrows" scope, false for Tab.
/// @return Them.
std::vector<Panel*> focusablesIn(Reconciler& reconciler, const Panel* focused, Panel& scope, bool list) {
	TabOrder order{reconciler, focused, list, {}, {}};
	collect(scope, scope, order);
	order.positive.insert(order.positive.end(), order.rest.begin(), order.rest.end());
	return std::move(order.positive);
}

/// Tells whether a panel is a scope or inside it.
/// @param panel The panel, or nullptr.
/// @param scope The scope.
/// @return true if it is.
bool within(const Panel* panel, const Panel& scope) {
	for(; panel; panel = panel->parent())
		if(panel == &scope) return true;
	return false;
}

/// Whether a scheduled focus gives way: the focus a closing menu or dialog gives back (a panel, no scope) yields
/// to a node that took the focus since it was scheduled, such as an editor the chosen item opened with autofocus.
/// @param panel The panel it would focus.
/// @param scope The dialog whose first focusable node it would focus, if that is what it does.
/// @param now The panel focused now.
/// @param then The panel focused when it was scheduled (compared, never used).
/// @return true to leave the focus where it is.
bool givesWay(const Panel* panel, const Panel* scope, const Panel* now, const Panel* then) noexcept {
	return panel && !scope && now && now != then;
}

} // namespace

void Events::modal(Panel& overlay, bool open) {
	if(!engine_.window) return;
	if(open) modalOpened(overlay);
	else modalClosed(overlay);
}

void Events::modalOpened(Panel& overlay) {
	Panel* focused = windowOf(&overlay)->focusedPanel();
	modals_.push_back({&overlay, engine_.reconciler.recordOf(focused) ? focused : nullptr});
	// A "focus" already scheduled inside it, by the steps that opened it, wins over its first focusable node
	if(!focusLater_.live() || !within(focusLater_.target(), overlay)) focusLater(nullptr, &overlay);
}

void Events::modalClosed(Panel& overlay) {
	const auto it = std::ranges::find(modals_, &overlay, &Modal::overlay);
	if(it == modals_.end()) return;
	Panel* previous = it->previous;
	modals_.erase(it);
	if(handOverFocus(overlay, previous)) return;
	const bool inside =
	    (focusLater_.pending && focusLater_.scope == &overlay) || within(windowOf(&overlay)->focusedPanel(), overlay);
	if(inside) focusLater(previous, nullptr);
}

bool Events::handOverFocus(const Panel& overlay, Panel* previous) {
	const Panel* coming = focusLater_.target();
	if(!focusLater_.live() || within(coming, overlay)) return false;
	const auto next =
	    std::ranges::find_if(modals_, [coming](const Modal& other) { return within(coming, *other.overlay); });
	if(next == modals_.end()) return false;
	if(within(next->previous, overlay)) next->previous = previous;
	return true;
}

void Events::focusLater(Panel* panel, Panel* scope, int frames) {
	++focusSchedules_;
	focusLater_.panel = panel;
	focusLater_.scope = scope;
	focusLater_.cancelled = false;
	if(std::exchange(focusLater_.pending, true)) return; // one is scheduled already, and does this instead
	const Window* window = windowOf(focusLater_.target());
	const Panel* focusedThen = window ? window->focusedPanel() : nullptr; // compared, never used
	engine_.scheduler.once(0.0, [this, frames, focusedThen] { focusScheduled(frames, focusedThen); });
}

void Events::focusScheduled(int frames, const Panel* focusedThen) {
	const auto target = std::exchange(focusLater_, {});
	Window* window = windowOf(target.target());
	if(target.cancelled || !window) return;
	if(givesWay(target.panel, target.scope, window->focusedPanel(), focusedThen)) return;
	// Deferred tasks run before the frame's layout, which is what shows an overlay just opened
	if(target.scope && !target.scope->isShown() && target.scope->isVisible() && frames > 0) {
		focusLater(target.panel, target.scope, frames - 1);
		return;
	}
	if(target.scope && within(window->focusedPanel(), *target.scope)) return; // already inside: kept
	window->setFocus(target.scope ? firstFocus(*target.scope) : target.panel);
}

Panel* Events::firstFocus(Panel& scope) {
	const std::vector<Panel*> inside = focusables(scope, false);
	const auto chosen = std::ranges::find_if(
	    inside, [this](const Panel* candidate) { return autofocused(engine_.reconciler, candidate); });
	return inside.empty() ? &scope : chosen != inside.end() ? *chosen : inside.front();
}

void Events::focus(Panel& panel) {
	const Record* record = engine_.reconciler.recordOf(&panel);
	Window* window = windowOf(&panel);
	if(window && record && !tabStop(panel, *record) && within(window->focusedPanel(), panel)) return;
	if(!window || !record || tabStop(panel, *record)) {
		if(window) window->setFocus(&panel);
		return;
	}
	if(const std::vector<Panel*> inside = focusables(panel, false); !inside.empty()) {
		window->setFocus(inside.front());
	} else if(!panel.isShown()) {
		focusLater(nullptr, &panel); // not laid out yet (an overlay just opened): its first focusable node then
	} else {
		window->setFocus(&panel);
	}
}

Panel* Events::findByPath(Panel& root, std::string_view path) {
	Panel* panel = &root;
	for(std::size_t at = 0; panel && at < path.size();) {
		const std::size_t start = path.find_first_not_of(' ', at);
		if(start == std::string_view::npos) break;
		const std::size_t end = std::min(path.find(' ', start), path.size());
		std::string_view id = path.substr(start, end - start);
		if(id.starts_with('#')) id.remove_prefix(1);
		panel = panel->findById(id);
		at = end;
	}
	return panel == &root ? nullptr : panel;
}

void Events::focusStep(std::string path) {
	if(!engine_.window) return;
	const std::uint64_t step = ++focusSteps_, scheduled = focusSchedules_;
	// Whom a menu or a dialog closed before the step gives the focus back to, just before the step's turn
	const Panel* returning = focusLater_.live() ? focusLater_.panel : nullptr;
	const FocusThen then{.focused = engine_.window->focusedPanel(), .returning = returning};
	focusPath_ = path;
	engine_.scheduler.once(
	    0.0, [this, path = std::move(path), step, scheduled, then] { focusStepNow(path, step, scheduled, then); });
}

void Events::focusStepNow(const std::string& path, std::uint64_t step, std::uint64_t scheduled, const FocusThen& then) {
	if(!engine_.window) return;
	// A later step wins, unless its node is gone (a delayed step for a field the update removed)
	if(step != focusSteps_ && findByPath(engine_.window->root(), focusPath_)) return;
	Panel* panel = findByPath(engine_.window->root(), path);
	const Panel* now = engine_.window->focusedPanel();
	if(!panel || (now && now != then.focused && now != then.returning)) return; // a node took it since: it keeps it
	if(focusLater_.live()) {
		// A focus scheduled after it, elsewhere (a dialog a later key opened), wins; one before it, or for the
		// dialog the step's node is in, gives way
		const Panel* scope = focusLater_.target();
		if(focusSchedules_ != scheduled && scope && !within(panel, *scope)) return;
		focusLater_.cancelled = true;
	}
	focus(*panel);
}

std::vector<Panel*> Events::focusables(Panel& scope, bool list) {
	const Window* window = windowOf(&scope);
	return focusablesIn(engine_.reconciler, window ? window->focusedPanel() : nullptr, scope, list);
}

Panel& Events::modalScope() {
	Window* window = keyWindow();
	for(const Modal& modal : std::views::reverse(modals_))
		if(modal.overlay->isShown() && windowOf(modal.overlay) == window) return *modal.overlay;
	return window->root();
}

// Without an "anchor", the parent is the anchor; the root holds every point, so it is no anchor
bool Events::clickKeepsOpen(const Panel& panel, const Record& record, Vec2 position) const {
	if(insideShown(panel, position)) return true; // a submenu open from it counts as inside
	Panel& root = windowOf(&panel)->root();
	const Panel* anchor = record.overlayAnchor.empty() ? panel.parent() : root.findById(record.overlayAnchor);
	return anchor && anchor != &root && anchor->bounds().contains(position);
}

void Events::dismissOverlays(const Vec2* position, const Window* window) {
	const DocumentContext::BudgetScope budget(engine_.document); // one for all the overlays' paths
	bool closed = false;
	std::vector<json::json_pointer> changed; // marked after the loop: no record is touched while it runs
	for(auto& [panel, record] : engine_.reconciler.records()) {
		if(!dismissedBy(*panel, record, position, window)) continue;
		if(std::optional<json::json_pointer> pointer = closeOverlay(record)) {
			changed.push_back(std::move(*pointer));
			closed = true;
		}
	}
	if(closed) {
		for(const json::json_pointer& pointer : changed) engine_.document.markStateChanged(pointer);
		engine_.reconciler.requestStateUpdate();
	}
}

bool Events::dismissedBy(const Panel& panel, const Record& record, const Vec2* position, const Window* window) const {
	if(!record.dismissOutside || !record.overlayOpen || !panel.isShown()) return false;
	if(window && !engine_.portalWindows.empty() && windowOf(&panel) != window) return false; // another window's
	return !position || !clickKeepsOpen(panel, record, *position);
}

std::optional<json::json_pointer> Events::closeOverlay(const Record& record) {
	if(!record.overlayOpen) return std::nullopt; // dismissedBy() saw to it
	try {
		const std::string where = record.path + ".overlay.open";
		json::json_pointer pointer = format::statePointer(
		    *record.overlayOpen, engine_.document.context(*record.locals, json::object()), where);
		statePlace(engine_.versions.state(), pointer, where) = false;
		return pointer;
	} catch(const DocumentError& error) {
		engine_.report(error.what());
		return std::nullopt;
	}
}

} // namespace affresco::format
