/// @file
/// format::Events: input on the panels and the window, turned into a document's handlers: the connections,
/// the values widgets report, and the handlers and their bubbling.

#include "Events.hpp"
#include "ViewEngine.hpp"
#include "Contributions.hpp"
#include "WindowContributions.hpp"
#include "Settings.hpp"

#include "affresco/render/Controls.hpp"
#include "affresco/render/Drawer.hpp"
#include "affresco/render/TextEditor.hpp"

#include <algorithm>
#include <utility>
#include <vector>

namespace affresco::format {

namespace {

/// Runs a handler and counts it for the usage summaries (VERSION_CONTROL.md, "Usage"): the node's id as
/// written, the handler and the action it names, whether it reported an error, and the screen it led to. Never what
/// the event or the state hold.
/// @param engine The runtime; its usage summaries are on.
/// @param record The panel's record (the handler may rebuild the panel, so it is read first).
/// @param panel The panel.
/// @param handler E.g. "onClick".
/// @param event The event.
/// @param steps The handler.
/// @param locals Its variables.
void runCounted(ViewEngine& engine, const Record& record, Panel& panel, std::string_view handler, const json& event,
                const json& steps, const Scope& locals) {
	const json id = record.node ? record.node->own.value("id", json()) : json();
	const std::string action = std::string(handler) + (steps.is_string() ? ":" + steps.get<std::string>() : "");
	const std::string screen = engine.document.screen();
	bool failed = false;
	const Connection watch = engine.owner.onError.connect([&failed](const std::string&) { failed = true; });
	engine.runner.handle(steps, panel, event, locals, record.path + "." + std::string(handler));
	engine.owner.onError.disconnect(watch);
	const std::int64_t now = Usage::now();
	if(id.is_string()) engine.owner.usage.ran(id.get<std::string>(), action, failed, now);
	if(engine.document.screen() != screen) engine.owner.usage.visited(engine.document.screen(), now);
}

} // namespace

/* Connections */

void Events::connect(Window& window) {
	// What reads `window` is evaluated again: its size, scale, colour scheme, caps lock or device changed
	const auto windowChanged = [this] {
		engine_.document.markGlobalChanged("window");
		engine_.reconciler.requestStateUpdate();
	};
	windowHooks_.resized = window.onResize.connect([windowChanged](const ResizeEvent&) { windowChanged(); });
	// Screen-wide shortcuts ("keys"); a focused text area keeps plain keys for typing
	windowHooks_.key = window.onKey.connect([this, windowChanged](const KeyEvent& event) {
		keepModifiers(event);
		if(!keyResolved_ && engine_.window) windowKey(*engine_.window, event);
		keyResolved_ = false;
		// Bindings can use window.capsLock
		if(event.mods.capsLock() != capsLock_) {
			capsLock_ = event.mods.capsLock();
			windowChanged();
		}
	});
	// The display's scale or the system's colour scheme changed: bindings can use them
	windowHooks_.display = window.onDisplay.connect([windowChanged](const DisplayEvent&) { windowChanged(); });
	// So did the pointer used, the kind of device or what it covers of the window's edges
	windowHooks_.device = window.onDevice.connect(windowChanged);
	// Files dropped from the OS: the node under the pointer with "onDrop" (or an ancestor) gets their paths
	// The window's tool: a carried drag ends, and Sculpt opens every drawer, so the parts tucked away show, ghosted
	windowHooks_.tool = window.onToolChanged.connect([this](Tool tool) {
		if(tool != Tool::Use) static_cast<void>(cancelCarriedDrag()); // the tool hears the pointer from now on
		if(engine_.window) openDrawers(engine_.window->root(), tool == Tool::Sculpt);
	});
	windowHooks_.drop = window.onDrop.connect([this](const DropEvent& event) {
		if(!engine_.window) return;
		engine_.droppedFiles = event.paths; // the person's own: what an "attach" step's "from" may name
		Panel* over = engine_.window->panelAt(event.position);
		if(over) bubble(*over, "onDrop", {{"type", "drop"}, {"files", event.paths}}, &event.position);
	});
	// A press outside an open overlay that closes on it
	windowHooks_.button = window.onMouseButton.connect([this](const MouseButtonEvent& event) {
		altAlone_ = false; // Alt held for a click isn't Alt pressed alone
		modifiers_ = event.mods;
		if(event.action == affresco::Action::Press) dismissOverlays(&event.position, engine_.window);
	});
}

Events::PortalHooks Events::connectPortal(Window& window) {
	PortalHooks hooks;
	hooks.key = window.onKey.connect([this, &window](const KeyEvent& event) {
		keepModifiers(event);
		if(!keyResolved_) windowKey(window, event);
		keyResolved_ = false;
	});
	hooks.button = window.onMouseButton.connect([this, &window](const MouseButtonEvent& event) {
		altAlone_ = false;
		modifiers_ = event.mods;
		if(event.action == affresco::Action::Press) dismissOverlays(&event.position, &window);
	});
	return hooks;
}

void Events::disconnectPortal(Window& window, const PortalHooks& hooks) {
	window.onKey.disconnect(hooks.key);
	window.onMouseButton.disconnect(hooks.button);
	if(keyWindow_ == &window) keyWindow_ = nullptr;
}

// A key no panel took: the window's focus, if any, its ancestors' and the document's "keys", then the focus moves
void Events::windowKey(Window& window, const KeyEvent& event) {
	const KeyWindowScope scope(keyWindow_, &window == engine_.window ? nullptr : &window);
	Panel* focused = window.focusedPanel();
	const bool used = resolve(focused, event) || navigate(focused, event);
	keyUsed_ = used || typesCharacters(focused);
}

Window* Events::windowOf(const Panel* panel) const noexcept {
	if(engine_.portalWindows.empty()) return engine_.window;
	if(!panel) return keyWindow();
	Window* own = panel->window();
	const bool portal = own && std::ranges::find(engine_.portalWindows, own) != engine_.portalWindows.end();
	return portal ? own : engine_.window;
}

Window* Events::keyWindow() const noexcept { return keyWindow_ ? keyWindow_ : engine_.window; }

// Signals are connected once; handlers read the panel's current record, so later updates need no reconnecting
void Events::hookUp(Panel& panel, Record& adopted) {
	Record::Hooks& hooks = adopted.hooks;
	hooks.hover = panel.onHover.connect([this, &panel](bool hovered) { hoverChanged(panel, hovered); });
	hooks.focus = panel.onFocusChanged.connect([this, &panel](bool focused) { focusChanged(panel, focused); });
	hooks.button =
	    panel.onMouseButton.connect([this, &panel](const MouseButtonEvent& event) { mouseButton(panel, event); });
	hooks.move = panel.onMouseMove.connect([this, &panel](const MouseMoveEvent& event) { mouseMove(panel, event); });
	hooks.scroll = panel.onScroll.connect([this, &panel](const ScrollEvent& event) {
		bubble(panel, "onScroll", {{"type", "scroll"}, {"dx", event.offset.x}, {"dy", event.offset.y}});
	});
	hooks.key = panel.onKey.connect([this, &panel](const KeyEvent& event) { key(panel, event); });
	hooks.value = hookValue(panel, adopted.sets);
	for(const auto& set : adopted.sets) {
		if(!set || !set->events.listen) continue;
		hooks.events = set->events.listen(
		    panel, [this, &panel](std::string_view handler, const json& event) { fire(panel, handler, event); });
		break;
	}
	hooks.caret = hookCaret(panel);
	hooks.view = hookView(panel);
	hooks.link = hookLink(panel);
}

void Events::hoverChanged(Panel& panel, bool hovered) {
	Record* record = engine_.reconciler.recordOf(&panel);
	if(!record) return;
	record->hovered = hovered;
	engine_.properties.refresh(panel, *record);
	fire(panel, hovered ? "onHover" : "onLeave", {{"type", hovered ? "hover" : "leave"}});
}

void Events::focusChanged(Panel& panel, bool focused) {
	Record* record = engine_.reconciler.recordOf(&panel);
	if(!record) return;
	record->focused = focused;
	engine_.document.contextChanged();
	engine_.properties.refresh(panel, *record);
	fire(panel, focused ? "onFocus" : "onBlur", {{"type", focused ? "focus" : "blur"}});
}

// The value the user changes: a text area's text, or a widget's (its type's ValueHooks)
Connection Events::hookValue(Panel& panel, const PropertySets& sets) {
	const auto changed = [this, &panel](const json& value) { valueChanged(panel, value); };
	if(auto* textArea = dynamic_cast<TextArea*>(&panel))
		return textArea->onTextChanged.connect([changed](const std::string& value) { changed(value); });
	for(const auto& set : sets)
		if(set && set->value.listen) return set->value.listen(panel, changed);
	return 0;
}

Connection Events::hookLink(Panel& panel) {
	auto* label = dynamic_cast<Label*>(&panel);
	if(!label) return 0;
	return label->onLink.connect(
	    [this, &panel](const std::string& link) { fire(panel, "onLink", {{"type", "link"}, {"link", link}}); });
}

Connection Events::hookCaret(Panel& panel) {
	auto* editor = dynamic_cast<TextEditor*>(&panel);
	if(!editor) return 0;
	return editor->onCaretMoved.connect([this, &panel, editor](TextEditor::Position caret) {
		Record* record = engine_.reconciler.recordOf(&panel);
		if(!record || !record->caret) return;
		try {
			const DocumentContext::BudgetScope budget(engine_.document); // the path may hold expressions
			const std::string where = record->path + ".caret";
			const json::json_pointer pointer = engine_.document.writtenPlace(*record->caret, *record->locals, where);
			json written = {
			    {"line", caret.line + 1}, {"column", caret.column + 1}, {"selected", editor->selectedLength()}};
			if(editor->finding()) written["matches"] = editor->matchCount();
			statePlace(engine_.versions.state(), pointer, where) = std::move(written);
			engine_.document.markStateChanged(pointer);
			engine_.reconciler.requestStateUpdate();
		} catch(const DocumentError& error) {
			engine_.report(error.what());
		}
	});
}

Connection Events::hookView(Panel& panel) {
	auto* editor = dynamic_cast<TextEditor*>(&panel);
	if(!editor) return 0;
	return editor->onViewChanged.connect([this, &panel](TextEditor::View view) {
		Record* record = engine_.reconciler.recordOf(&panel);
		if(!record || !record->view) return;
		try {
			const DocumentContext::BudgetScope budget(engine_.document); // the path may hold expressions
			const std::string where = record->path + ".viewport";
			const json::json_pointer pointer = engine_.document.writtenPlace(*record->view, *record->locals, where);
			statePlace(engine_.versions.state(), pointer, where) = json{{"first", view.first},
			                                                            {"last", view.last},
			                                                            {"rows", view.rows},
			                                                            {"lines", view.lines},
			                                                            {"rowHeight", view.rowHeight}};
			engine_.document.markStateChanged(pointer);
			engine_.reconciler.requestStateUpdate();
		} catch(const DocumentError& error) {
			engine_.report(error.what());
		}
	});
}

void Events::unhook(Panel& panel, const Record& record) {
	const Record::Hooks& hooks = record.hooks;
	panel.onHover.disconnect(hooks.hover);
	panel.onFocusChanged.disconnect(hooks.focus);
	panel.onMouseButton.disconnect(hooks.button);
	panel.onMouseMove.disconnect(hooks.move);
	panel.onScroll.disconnect(hooks.scroll);
	panel.onKey.disconnect(hooks.key);
	if(auto* textArea = dynamic_cast<TextArea*>(&panel)) {
		textArea->onTextChanged.disconnect(hooks.value);
	} else {
		for(const auto& set : record.sets) {
			if(!set || !set->value.stopListening) continue;
			set->value.stopListening(panel, hooks.value);
			break;
		}
	}
	for(const auto& set : record.sets) {
		if(!set || !set->events.stopListening) continue;
		set->events.stopListening(panel, hooks.events);
		break;
	}
	if(auto* editor = dynamic_cast<TextEditor*>(&panel)) {
		editor->onCaretMoved.disconnect(hooks.caret);
		editor->onViewChanged.disconnect(hooks.view);
	}
	if(auto* label = dynamic_cast<Label*>(&panel)) label->onLink.disconnect(hooks.link);
}

// Only the panels still in the window are reached: a panel the application removed itself is gone, and its record
// is never read again
void Events::disconnectAll() {
	Window* window = engine_.window;
	if(!window) return;
	window->onResize.disconnect(windowHooks_.resized);
	window->onKey.disconnect(windowHooks_.key);
	window->onMouseButton.disconnect(windowHooks_.button);
	window->onDisplay.disconnect(windowHooks_.display);
	window->onDevice.disconnect(windowHooks_.device);
	window->onDrop.disconnect(windowHooks_.drop);
	window->onToolChanged.disconnect(windowHooks_.tool);
	hideMenuBar(engine_);
	window->setFocusRing(std::nullopt);
	std::vector<Panel*> pending{&window->root()};
	while(!pending.empty()) {
		Panel* panel = pending.back();
		pending.pop_back();
		if(const Record* record = engine_.reconciler.recordOf(panel)) unhook(*panel, *record);
		for(const auto& child : panel->children()) pending.push_back(child.get());
	}
}

void Events::forget(const Panel& panel) noexcept {
	if(press_.panel == &panel) {
		// The press lost its panel, so no release comes: a part still carried springs home
		if(press_.carried && press_.source != &panel)
			if(Window* window = windowOf(press_.source)) window->carry().cancel();
		press_ = {};
	}
	if(press_.source == &panel) press_.source = nullptr;
	if(press_.over == &panel) press_.over = nullptr;
	if(lastClick_.owner == &panel) lastClick_.owner = nullptr;
	std::erase_if(modals_, [&panel](const Modal& open) { return open.overlay == &panel; });
	for(Modal& open : modals_)
		if(open.previous == &panel) open.previous = nullptr;
	if(focusLater_.panel == &panel || focusLater_.scope == &panel) focusLater_.cancelled = true;
}

void Events::valueChanged(Panel& panel, const json& value) {
	const bool typed = panel.takeTyped(); // first: a handler below may edit the same panel
	Record* record = engine_.reconciler.recordOf(&panel);
	if(!record) return;
	const json event = {{"type", "change"}, {"value", value}};
	const MarkedParts parts = partsOf(panel, *record, event); // as the panel shows it, before the value is written
	if(value == json("")) record->handed = false;             // nothing left of what another device sent
	const auto* const input = dynamic_cast<const TextArea*>(&panel);
	const bool secret = input && input->secret();
	if(secret) engine_.handover.typedSecret(*record, value, {});
	if(record->bind) {
		try {
			const DocumentContext::BudgetScope budget(engine_.document);
			const std::string where = record->path + ".bind";
			const json& document = engine_.versions.document();
			const std::optional<json::json_pointer> setting = settingPointer(document, *record->bind, where);
			if(setting) checkSettingValue(document, setting->back(), &value, where); // "bind": "settings.x"
			const json::json_pointer pointer =
			    setting ? *setting : engine_.document.writtenPlace(*record->bind, *record->locals, where);
			if(secret) engine_.handover.typedSecret(*record, value, pointer.to_string());
			json& place = statePlace(engine_.versions.state(), pointer, where);
			if(typed && !setting) engine_.programs.noteTyped(pointer.to_string(), place, value);
			place = value;
			{
				const DocumentContext::OwnMarks own(engine_.document);
				engine_.document.markStateChanged(pointer);
			}
			if(DeviceMarks& marks = engine_.deviceWrites.marks(); marks.active())
				static_cast<void>(marks.wrote(pointer.to_string(), partsWithin(parts, "/value")));
			engine_.reconciler.requestStateUpdate();
		} catch(const DocumentError& error) {
			engine_.report(error.what());
		}
	}
	fire(panel, "onChange", event, parts);
}

/* Handlers */

Panel* Events::handlerOwner(Panel* from, std::string_view handler) {
	const bool bubbles = std::ranges::find(bubbling, handler) != std::end(bubbling);
	for(Panel* panel = from; panel; panel = bubbles ? panel->parent() : nullptr) {
		const Record* record = engine_.reconciler.recordOf(panel);
		if(record && record->handlers.contains(std::string(handler))) return record->disabled ? nullptr : panel;
	}
	return nullptr;
}

void Events::fire(Panel& panel, std::string_view handler, const json& event) {
	const Record* record = engine_.reconciler.recordOf(&panel);
	if(!record || record->disabled || !record->handlers.contains(std::string(handler))) return;
	fire(panel, handler, event, partsOf(panel, *record, event));
}

void Events::fire(Panel& panel, std::string_view handler, const json& event, const MarkedParts& parts) {
	Record* record = engine_.reconciler.recordOf(&panel);
	if(!record || record->disabled || !record->handlers.contains(std::string(handler))) return;
	const json steps = record->handlers[std::string(handler)];
	SharedScope locals = record->locals; // the handler may rebuild the panel
	if(!parts.empty()) {
		locals = extend(std::move(locals), json::object());
		locals->marks = std::make_shared<const ScopeMarks>(ScopeMarks{{}, parts});
	}
	if(engine_.owner.usage.enabled()) return runCounted(engine_, *record, panel, handler, event, steps, *locals);
	engine_.runner.handle(steps, panel, event, *locals, record->path + "." + std::string(handler));
}

json Events::pointerEvent(std::string_view type, const Panel& panel, Vec2 position) {
	const Rect& f = panel.frame();
	return {{"type", std::string(type)}, {"x", position.x},    {"y", position.y},     {"left", position.x - f.left},
	        {"top", position.y - f.top}, {"width", f.width()}, {"height", f.height()}};
}

void Events::addModifiers(json& event) const {
	event["shift"] = modifiers_.shift();
	event["ctrl"] = modifiers_.control();
	event["alt"] = modifiers_.alt();
	event["cmd"] = modifiers_.super();
#ifdef __APPLE__
	event["mod"] = modifiers_.super();
#else
	event["mod"] = modifiers_.control();
#endif
}

void Events::keepModifiers(const KeyEvent& event) noexcept {
	int bit = 0;
	if(event.key == Key::LeftShift || event.key == Key::RightShift) bit = 0x1;
	else if(event.key == Key::LeftControl || event.key == Key::RightControl) bit = 0x2;
	else if(event.key == Key::LeftAlt || event.key == Key::RightAlt) bit = 0x4;
	else if(event.key == Key::LeftSuper || event.key == Key::RightSuper) bit = 0x8;
	modifiers_ = event.mods;
	if(event.action == affresco::Action::Release) modifiers_.bits &= ~bit;
	else modifiers_.bits |= bit;
}

bool Events::bubble(Panel& from, std::string_view handler, json event, const Vec2* position, const MarkedParts& parts) {
	Panel* target = handlerOwner(&from, handler);
	if(!target) return false;
	if(position) {
		json fields = pointerEvent(event.value("type", ""), *target, *position);
		fields.update(event);
		event = std::move(fields);
	}
	if(position || event.value("type", "") == "scroll") addModifiers(event);
	if(parts.empty()) fire(*target, handler, event);
	else fire(*target, handler, event, parts);
	return true;
}

void Events::setFlag(Panel* panel, bool Record::* flag, bool on) {
	if(Record* record = engine_.reconciler.recordOf(panel)) {
		record->*flag = on;
		engine_.properties.refresh(*panel, *record);
	}
}

void Events::setFlagUpwards(Panel* from, bool Record::* flag, bool on) {
	for(Panel* panel = from; panel; panel = panel->parent()) {
		Record* record = engine_.reconciler.recordOf(panel);
		if(!record || record->*flag == on) continue;
		record->*flag = on;
		engine_.properties.refresh(*panel, *record);
	}
}

} // namespace affresco::format
