/// @file
/// format::Events, the pointer: presses, releases, clicks and double clicks, drag and drop, and the carry and flick of
/// a part with momentum.

#include "Events.hpp"
#include "ViewEngine.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace affresco::format {

namespace {

/// Window units between the points of a flick's path where flickTarget() looks for a drop target.
constexpr float flickSampleSpacing = 8.0f;
/// The most points of a flick's path flickTarget() looks at, besides where it lands.
constexpr int maxFlickSamples = 64;

/// The drag hooks of a panel's widget, if it has them.
/// @param record The panel's record, or nullptr.
/// @return Its hooks, or nullptr.
const DragHooks* dragHooks(const Record* record) {
	if(!record) return nullptr;
	for(const auto& set : record->sets)
		if(set && (set->drag.data || set->drag.dropAt)) return &set->drag;
	return nullptr;
}

} // namespace

void Events::mouseButton(Panel& panel, const MouseButtonEvent& event) {
	const Vec2 at = event.position;
	modifiers_ = event.mods;
	if(event.button == MouseButton::Right) {
		if(event.action != affresco::Action::Release || !panel.bounds().contains(at)) return;
		// The item under the pointer (a tab, a row), as a drag from there would carry it
		json fields = {{"type", "contextMenu"}};
		MarkedParts parts; // of the panel that shows it, whichever handles the event
		const Record* const record = engine_.reconciler.recordOf(&panel);
		if(const DragHooks* hooks = dragHooks(record); hooks && hooks->data)
			if(json data = hooks->data(panel, at); !data.is_null()) {
				fields["data"] = std::move(data);
				parts = partsOf(panel, *record, fields);
			}
		bubble(panel, "onContextMenu", std::move(fields), &at, parts);
		return;
	}
	if(event.button != MouseButton::Left) return;
	if(event.action == affresco::Action::Press) pressed(panel, at);
	else released(panel, at);
}

void Events::pressed(Panel& panel, Vec2 at) {
	press_ = {};
	press_.panel = &panel;
	press_.position = at;
	if(const Window* window = windowOf(&panel)) press_.pointer = window->pointer();
	for(Panel* p = &panel; p; p = p->parent())
		if(const Record* r = engine_.reconciler.recordOf(p); r && !r->drag.is_null()) {
			if(!r->disabled) press_.source = p;
			break;
		}
	setFlagUpwards(&panel, &Record::down, true);
	bubble(panel, "onPress", {{"type", "press"}}, &at);
}

void Events::dropped(const Press& ended, Vec2 at) {
	setFlag(ended.source, &Record::dragging, false);
	if(ended.cancelled) return;
	Window* window = windowOf(ended.panel); // the window pressed in: the drop is always in it
	const DropLanding landing = window ? land(ended, *window) : DropLanding{ended.over, at, false, false};
	Panel* over = landing.over;
	const Record* target = engine_.reconciler.recordOf(over);
	if(!target) return; // nothing runs; a carried part springs home
	setFlag(over, &Record::dragOver, false);
	if(window) at = over->toLocal(landing.point).value_or(at); // in the target's space
	// The drop's changes fly the part from where it is drawn (the carry's picture) to its new place
	if(landing.carried) window->morph().capture(MorphCause::Drop);
	json drop = pointerEvent("drop", *over, at);
	if(const DragHooks* hooks = dragHooks(target); hooks && hooks->dropAt) {
		const bool own = hooks->ownDrops && over == ended.source; // e.g. a tab strip reorders itself
		if(!own) drop.update(hooks->dropAt(*over, &at));
		hooks->dropAt(*over, nullptr);
		if(own) return;
	}
	MarkedParts parts = partsOf(*over, *target, drop); // what the target gave; the data is the source's
	drop["data"] = ended.data;
	if(landing.flick) { // where the pointer let go; x and y are where it landed
		const Vec2 released = over->toLocal(window->pointer()).value_or(at);
		drop["flick"] = true;
		drop["at"] = {{"x", released.x}, {"y", released.y}};
	}
	addModifiers(drop);
	addParts(parts, ended.parts, "/data");
	fire(*over, "onDrop", drop, parts);
}

Events::DropLanding Events::land(const Press& ended, Window& window) {
	if(!ended.carried) return {ended.over, window.pointer(), false, false};
	const std::optional<CarryLanding> landing = window.carry().release(window.pointer());
	if(!landing) return {ended.over, window.pointer(), false, false}; // the carry let go already: a plain drop
	if(!landing->flick) return {ended.over, landing->point, true, false};
	// Thrown: it drops where it lands, not where the pointer let go
	Panel* over = flickTarget(window, window.pointer(), landing->point);
	if(over != ended.over) leftTarget(ended.over);
	return {over, landing->point, true, true};
}

Panel* Events::flickTarget(Window& window, Vec2 released, Vec2 landing) const {
	// From where it lands back to the release: the first target met is the one under it, else the last one crossed
	const Vec2 path{landing.x - released.x, landing.y - released.y};
	const float length = std::hypot(path.x, path.y);
	const int samples = std::clamp(static_cast<int>(std::ceil(length / flickSampleSpacing)), 1, maxFlickSamples);
	for(int i = 0; i <= samples; ++i) {
		const float along = 1.0f - static_cast<float>(i) / static_cast<float>(samples);
		if(Panel* over = dropTargetFrom(window.panelAt({released.x + path.x * along, released.y + path.y * along})))
			return over;
	}
	return nullptr;
}

Panel* Events::dropTargetFrom(Panel* panel) const {
	for(Panel* p = panel; p; p = p->parent())
		if(const Record* r = engine_.reconciler.recordOf(p); r && r->handlers.contains("onDrop") && !r->disabled)
			return p;
	return nullptr;
}

void Events::leftTarget(Panel* target) {
	if(const DragHooks* left = dragHooks(engine_.reconciler.recordOf(target)); left && left->dropAt)
		static_cast<void>(left->dropAt(*target, nullptr));
	setFlag(target, &Record::dragOver, false);
}

void Events::released(Panel& panel, Vec2 at) {
	setFlagUpwards(&panel, &Record::down, false);
	// A press taken back is let go far from everything: no click, and what was dragged drops nowhere
	if(const Window* window = panel.window(); window && window->cancellingPress()) giveUpDrag();
	const Press ended = std::exchange(press_, {});
	if(ended.dragging) {
		dropped(ended, at);
		return; // a drag is not a click
	}
	// The press's release reaches the panel pressed wherever it is let go, as a capture would; a click only over it
	const bool inside = panel.bounds().contains(at);
	bubble(panel, "onRelease", {{"type", "release"}, {"inside", inside}}, &at);
	if(!inside) return;

	if(keepsClick(panel)) return;
	Panel* clicked = handlerOwner(&panel, "onClick");
	if(clicked) bubble(panel, "onClick", {{"type", "click"}}, &at);
	clickedAgain(panel, clicked, at);
}

bool Events::keepsClick(Panel& panel) const {
	// A toggle or slider keeps its click (like a native control): it changed its value
	const Record* own = engine_.reconciler.recordOf(&panel);
	const PropertySets sets = own ? own->sets : engine_.types.setsFor(nullptr, panel);
	return std::ranges::any_of(sets, [](const auto& set) { return set && set->keepsClicks; }) &&
	       (!own || !own->handlers.contains("onClick"));
}

void Events::clickedAgain(Panel& panel, Panel* clicked, Vec2 at) {
	// The second click on the same panel soon after the first
	const double time = engine_.now();
	Panel* handler = clicked ? clicked : handlerOwner(&panel, "onDoubleClick");
	if(handler && lastClick_.owner == handler && time - lastClick_.time < doubleClickSeconds) {
		bubble(panel, "onDoubleClick", {{"type", "doubleClick"}}, &at);
		lastClick_ = {};
	} else {
		lastClick_ = {handler, time};
	}
}

void Events::mouseMove(Panel& panel, const MouseMoveEvent& event) {
	if(press_.panel != &panel) return;
	const Vec2 at = event.position;

	if(press_.source && !press_.dragging &&
	   std::hypot(at.x - press_.position.x, at.y - press_.position.y) > dragThreshold)
		startDrag();
	if(press_.dragging && !press_.cancelled && engine_.window) dragOver(at);

	bubble(panel, "onDrag", {{"type", "drag"}, {"dx", at.x - press_.position.x}, {"dy", at.y - press_.position.y}},
	       &at);
}

void Events::startDrag() {
	try {
		const DocumentContext::BudgetScope budget(engine_.document); // the data is evaluated only now
		Record& source = *engine_.reconciler.recordOf(press_.source);
		const DragHooks* hooks = dragHooks(&source);
		if(source.drag.contains("data") || !hooks || !hooks->data)
			press_.data = engine_.document.evaluate(source.drag.value("data", json()), *source.locals, json::object(),
			                                        source.path + ".drag", press_.parts);
		else { // the widget says what is under the press, e.g. a tab
			press_.data = hooks->data(*press_.source, press_.position);
			press_.parts = partsWithin(partsOf(*press_.source, source, {{"dragged", press_.data}}), "/dragged");
		}
		if(press_.data.is_null() && hooks && hooks->data) {
			press_.source = nullptr; // nothing to drag there
		} else {
			press_.dragging = true;
			source.dragging = true;
			engine_.properties.refresh(*press_.source, source);
			startCarry();
		}
	} catch(const DocumentError& error) {
		engine_.report(error.what());
		press_.source = nullptr;
	}
}

void Events::startCarry() {
	Window* window = windowOf(press_.panel);
	if(!window || !press_.source->momentum()) return; // a part without momentum drags as it always has
	Carry& carry = window->carry();
	carry.start(*press_.source, press_.pointer);
	press_.carried = carry.part() == press_.source;
}

bool Events::cancelCarriedDrag() {
	if(!press_.carried) return false;
	press_.carried = false;
	press_.cancelled = true;
	if(Window* window = windowOf(press_.panel)) window->carry().cancel();
	setFlag(press_.source, &Record::dragging, false);
	leftTarget(std::exchange(press_.over, nullptr));
	return true;
}

void Events::giveUpDrag() {
	if(!press_.dragging || cancelCarriedDrag()) return;
	press_.cancelled = true;
	leftTarget(std::exchange(press_.over, nullptr));
}

void Events::dragOver(Vec2 at) {
	Window& window = *windowOf(press_.panel); // the window pressed in, which holds the mouse
	if(press_.carried) window.carry().move(window.pointer());
	Panel* over = dropTargetFrom(window.hoveredPanel());
	// A widget target shows where the drop would go (one that handles drops on itself already does)
	const DragHooks* hooks = dragHooks(engine_.reconciler.recordOf(over));
	if(hooks && hooks->dropAt && (!hooks->ownDrops || over != press_.source)) {
		const Vec2 there = over->toLocal(window.pointer()).value_or(at); // in the target's space
		static_cast<void>(hooks->dropAt(*over, &there));
	}
	if(over == press_.over) return;
	leftTarget(press_.over);
	press_.over = over;
	setFlag(over, &Record::dragOver, true);
}

} // namespace affresco::format
