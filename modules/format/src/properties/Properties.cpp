/// @file
/// format::Properties: a node's evaluated values on its panel.

#include "Properties.hpp"
#include "LayoutProperties.hpp"
#include "Engine.hpp"
#include "PropertyValues.hpp"
#include "Shortcuts.hpp"
#include "affresco/format/Migrate.hpp"

#include "affresco/render/TextEditor.hpp"

#include <algorithm>
#include <array>
#include <format>

namespace affresco::format {

namespace {

/// The properties a widget's value hook reads (ValueHooks::show).
constexpr std::array<std::string_view, 3> valueKeys = {"text", "checked", "value"};

/// Tells whether a slot is a behaviour key that readBehaviour() reads.
/// @param slot The slot.
/// @param key Its key ("autofocus" and "locked" share Slot::Value with keys it doesn't read).
/// @return true if it reads it.
bool behaviourSlot(Slot slot, std::string_view key) noexcept {
	return slot == Slot::Handler || slot == Slot::Bind || slot == Slot::Caret || slot == Slot::View ||
	       slot == Slot::Keys || slot == Slot::Drag || slot == Slot::Every || slot == Slot::Context ||
	       key == "autofocus" || key == "locked";
}

/// The events of a press: a finger that just misses a node with one of them reaches it.
constexpr std::array<std::string_view, 4> pressHandlers = {"onClick", "onDoubleClick", "onPress", "onRelease"};

/// What a finger that moves on a node does to it, from what the node hears.
/// @param record The node's record, its handlers and its drag read.
/// @return Held for a node that hears its release but no drag (a button held down); AfterHold for one that is dragged
/// and dropped, so that a finger can still scroll the list it is in.
TouchDrag touchDragOf(const Record& record) {
	if(!record.drag.is_null()) return TouchDrag::AfterHold;
	if(record.handlers.contains("onDrag")) return TouchDrag::Any;
	return record.handlers.contains("onRelease") ? TouchDrag::Held : TouchDrag::None;
}

/// Tells whether a panel's type takes a key as its own property, which then isn't an event even if it is named like one
/// (for example the code editor's "onType").
/// @param sets The panel's property sets.
/// @param key The key.
/// @return true if a set with an apply function has it.
bool ownProperty(const PropertySets& sets, std::string_view key) noexcept {
	return std::ranges::any_of(sets, [key](const auto& set) { return set && set->apply && set->find(key); });
}

/// Tells whether a panel and all its ancestors are visible: a field in a closed overlay takes no focus.
/// @param panel The panel.
/// @return true if none of them is hidden.
bool visibleUpwards(const Panel& panel) noexcept {
	for(const Panel* p = &panel; p; p = p->parent())
		if(!p->isVisible()) return false;
	return true;
}

/// A property's value with the number tokens it names resolved ("@space.m"): its own, or its members' for
/// the objects that hold numbers ("anchors", "radius", "shadow").
/// @param document The document, which knows the tokens.
/// @param slot The property's slot.
/// @param value The value.
/// @param scratch Holds the resolved value when it differs.
/// @return The value in scratch, or value itself.
const json& withTokens(const DocumentContext& document, Slot slot, const json& value, json& scratch) {
	if(value.is_object() && (slot == Slot::Layout || slot == Slot::Radius || slot == Slot::Shadow))
		return document.resolveMemberTokens(value, scratch);
	return document.resolveToken(value, scratch);
}

/// Tells whether a handler-like key ("onType") is an event of the record's type rather than of every node:
/// one the type lists as its own property, which its apply function reads like its other properties.
/// @param record The record.
/// @param key The key.
/// @return true if it isn't one of every node's events and one of the record's types has it.
bool typeEvent(const Record& record, std::string_view key) {
	if(std::ranges::find(handlerNames, key) != std::end(handlerNames)) return false;
	return std::ranges::any_of(record.sets, [key](const auto& set) { return set && set->apply && set->find(key); });
}

/// Counts a panel among those that say `morph: "all"` (UpdateFrame::countMorphAll()) as its values end up, when its
/// values are applied, even if one of them is wrong.
class CountMorphAll {
public:
	/// Counts the panel when the scope ends.
	/// @param frame Where the panels are counted; outlives the scope.
	/// @param panel The panel; outlives the scope.
	CountMorphAll(UpdateFrame& frame, const Panel& panel) noexcept : frame_(frame), panel_(panel) {}
	/// Counts the panel if it says `morph: "all"` now.
	~CountMorphAll() { frame_.countMorphAll(false, panel_.morphPolicy() == MorphPolicy::All); }
	CountMorphAll(const CountMorphAll&) = delete;
	CountMorphAll& operator=(const CountMorphAll&) = delete;
	CountMorphAll(CountMorphAll&&) = delete;
	CountMorphAll& operator=(CountMorphAll&&) = delete;

private:
	UpdateFrame& frame_; ///< Where the panels are counted.
	const Panel& panel_; ///< The panel.
};

} // namespace

/* PropertyReader */

Color Properties::color(const json& value, const std::string& at) const { return engine_.document.color(value, at); }

std::shared_ptr<const Font> Properties::font(const json& value, const std::string& at) const {
	const std::string name = string(value, at);
	auto found = engine_.document.findFont(name);
	if(!found) fail(at, "unknown font '" + name + "'");
	return found;
}

std::shared_ptr<const Font> Properties::fontVariant(const Font* base, float pixelHeight, FontStyle style,
                                                    const std::string& at) const {
	return engine_.document.fontVariant(base, pixelHeight, style, at);
}

ImageCache& Properties::images() const { return engine_.document.images(); }

std::filesystem::path Properties::imageFile(const json& value, const std::string& at) const {
	return engine_.document.imageFile(value, at);
}

std::string Properties::assetImage(const json& value, const std::string& at) const {
	return engine_.document.assetImage(value, at);
}

const LanguageCatalog* Properties::languages() const { return engine_.document.languages(); }

std::shared_ptr<TerminalSessions> Properties::terminals() const { return engine_.terminals; }

/* Applying a node */

// Cost follows the change: a node whose compiled form, values and colours are those applied last is left as it is
void Properties::apply(Panel& panel, Record& record, CompiledRef node, std::vector<json> values,
                       const std::string& path, bool isRoot, bool created) {
	const std::uint64_t appearance = engine_.document.appearance();
	const bool unchanged = !created && record.appearance == appearance && record.node == node && !node->alwaysApply &&
	                       record.values == values;
	if(record.path != path) record.path = path;
	std::optional<Behaviour> behaviour;
	if(!unchanged) {
		record.node = std::move(node);
		record.values = std::move(values);
		record.appearance = 0; // until it is applied without an error
		behaviour = readBehaviour(panel, record);
		if(engine_.window) engine_.scheduler.every(panel, record, behaviour->everyMs); // repeats while it exists
		applyVisual(panel, record, visual(record), isRoot);
	}
	showValue(panel, record);
	record.appearance = appearance;

	if(created && behaviour && behaviour->autofocus && engine_.window && !engine_.handlersSuspended &&
	   visibleUpwards(panel))
		engine_.window->setFocus(&panel);
	record.shown = true;
}

bool Properties::bindable(const Panel& panel, const Record& record) {
	return dynamic_cast<const TextArea*>(&panel) ||
	       std::ranges::any_of(record.sets, [](const auto& set) { return set && set->value.show; });
}

// Behaviour: handlers, bindings, shortcuts, drag, timers
Properties::Behaviour Properties::readBehaviour(Panel& panel, Record& record) const {
	record.handlers = json::object();
	record.keys = nullptr;
	record.keysHash = 0;
	record.drag = nullptr;
	record.context = nullptr;
	record.bind.reset();
	record.caret.reset();
	record.view.reset();
	Behaviour behaviour;
	const CompiledNode& node = *record.node;
	std::string at;
	for(const CompiledProperty& property : node.properties) {
		if(!behaviourSlot(property.slot, property.key)) continue;
		if(property.slot == Slot::Handler && ownProperty(record.sets, property.key)) continue;
		at.assign(record.path).append(".").append(property.key);
		const json& value = CompiledNode::valueOf(property, record.values);
		if(property.slot != Slot::Handler)
			readBehaviourKey(panel, record, property.key, {property.slot, value, at}, behaviour);
		else if(!typeEvent(record, property.key)) readHandler(panel, record, property.key, value, at);
	}
	panel.setMomentum(momentumOf(record.drag, record.path + ".drag")); // carried on its spring when dragged
	panel.setTouchDrag(touchDragOf(record));
	panel.setTakesPress(std::ranges::any_of(
	    pressHandlers, [&record](std::string_view handler) { return record.handlers.contains(handler); }));
	return behaviour;
}

void Properties::readHandler(const Panel& panel, Record& record, const std::string& key, const json& value,
                             const std::string& at) {
	if(std::ranges::find(handlerNames, key) == std::end(handlerNames)) {
		std::string expected = "unknown event (expected ";
		for(std::size_t i = 0; i < handlerNames.size(); ++i)
			expected.append(handlerNames[i])
			    .append(i + 2 < handlerNames.size()   ? ", "
				        : i + 1 < handlerNames.size() ? " or "
				                                      : ")");
		fail(at, expected);
	}
	if(!value.is_string() && !value.is_array() && !value.is_object()) fail(at, "expected an action name or steps");
	if(key == "onSubmit" && !dynamic_cast<const TextArea*>(&panel)) fail(at, "only text areas have \"onSubmit\"");
	if(key == "onLink" && (!dynamic_cast<const Label*>(&panel) || dynamic_cast<const TextArea*>(&panel)))
		fail(at, "only labels have \"onLink\"");
	record.handlers[key] = value;
}

void Properties::readBehaviourKey(const Panel& panel, Record& record, std::string_view key, const KeyValue& property,
                                  Behaviour& behaviour) const {
	const auto& [slot, value, at] = property;
	if(slot == Slot::Bind || slot == Slot::Caret || slot == Slot::View) {
		readPathKey(panel, record, property);
	} else if(slot == Slot::Keys) {
		record.keys = json::object();
		for(const auto& [name, handler] : object(value, at).items()) record.keys[normalizeChord(name)] = handler;
		record.keysHash = std::hash<json>{}(record.keys);
	} else if(slot == Slot::Drag) {
		record.drag = object(value, at);
	} else if(slot == Slot::Context) {
		record.context = object(value, at);
	} else if(slot == Slot::Every) {
		behaviour.everyMs = everyPeriod(record, value, at);
	} else if(key == "autofocus") {
		behaviour.autofocus = boolean(value, at);
	} else if(key == "locked" && boolean(value, at) && !record.node->hasId) {
		fail(at, "a locked node needs an \"id\"");
	}
}

void Properties::readPathKey(const Panel& panel, Record& record, const KeyValue& property) const {
	const auto& [slot, value, at] = property;
	if(slot == Slot::Bind) {
		if(!bindable(panel, record))
			fail(at, "only text areas, text editors and widgets with a value (toggles, checkboxes, sliders, splits, "
			         "tabs, trees, lists, tables) can \"bind\"");
		record.bind = statePath(record, value, at);
	} else if(slot == Slot::Caret) {
		if(!dynamic_cast<const TextEditor*>(&panel)) fail(at, "only text editors have \"caret\"");
		record.caret = statePath(record, value, at);
	} else {
		if(!dynamic_cast<const TextEditor*>(&panel)) fail(at, "only text editors have \"viewport\"");
		record.view = statePath(record, value, at);
	}
}

// A path, or "{{...}}" giving one (e.g. a component's parameter)
std::string Properties::statePath(const Record& record, const json& value, const std::string& at) const {
	return string(isDynamic(value) ? engine_.document.evaluate(value, *record.locals, json::object(), at) : value, at);
}

double Properties::everyPeriod(const Record& record, const json& value, const std::string& at) const {
	const json& every = object(value, at);
	if(!every.contains("ms") || !every.contains("do")) fail(at, R"(expected {"ms": milliseconds, "do": steps})");
	return std::max(
	    number(engine_.document.evaluate(every["ms"], *record.locals, json::object(), at + ".ms"), at + ".ms"), 16.0f);
}

// A bound widget mirrors its state value; otherwise "text" is applied when it changes, so a text area's typing isn't
// overwritten by every update
void Properties::showValue(Panel& panel, Record& record) const {
	const CompiledNode& node = *record.node;
	const json bound = record.bind
	                       ? format::lookup(*record.bind, engine_.document.context(*record.locals, emptyObject()),
	                                        record.path + ".bind")
	                       : json();
	if(auto* label = dynamic_cast<Label*>(&panel); label && record.bind) {
		const std::string value = text(bound);
		if(label->text() != value) label->setText(value);
	} else if(label) {
		const CompiledProperty* written = node.find("text");
		const std::optional<std::string> newText =
		    written ? std::optional<std::string>(text(CompiledNode::valueOf(*written, record.values))) : std::nullopt;
		if(newText != record.lastText) {
			label->setText(newText.value_or(""));
			record.handed = false;
		}
		record.lastText = newText;
	}
	showWidgetValue(panel, record, record.bind ? &bound : nullptr);
}

void Properties::showWidgetValue(Panel& panel, Record& record, const json* bound) {
	if(std::ranges::none_of(record.sets, [](const auto& set) { return set && set->value.show; })) return;
	json shown = json::object(); // what the value hooks read
	const auto read = [&](std::string_view key) {
		if(const CompiledProperty* property = record.node->find(key))
			shown[std::string(key)] = CompiledNode::valueOf(*property, record.values);
	};
	for(const std::string_view key : valueKeys) read(key);
	for(const auto& set : record.sets) // a type's own value key, e.g. a canvas's "view"
		if(set && set->value.show && set->value.property) read(set->value.property);
	for(const auto& set : record.sets)
		if(set && set->value.show) set->value.show(panel, bound, shown, record.lastText);
}

// The node at rest, then each active state block on top (with its own styles)
Properties::Visual Properties::visual(const Record& record) const {
	Visual result;
	const CompiledNode& node = *record.node;
	result.entries.reserve(node.properties.size());
	for(const CompiledProperty& property : node.properties) {
		const bool own = property.slot == Slot::Handler && ownProperty(record.sets, property.key);
		if(property.slot == Slot::StateBlock ||
		   (behaviourSlot(property.slot, {}) && !own && !typeEvent(record, property.key)))
			continue;
		result.entries.push_back({property.key, property.slot, &CompiledNode::valueOf(property, record.values)});
	}
	if(!node.hasStateBlocks) return result;

	const std::array<bool, 5> active = {record.hovered, record.focused, record.dragging, record.dragOver, record.down};
	for(std::size_t i = 0; i < std::size(stateBlocks); ++i)
		if(active[i]) addStateBlock(record, stateBlocks[i], result.blocks[i], result);
	return result;
}

void Properties::addStateBlock(const Record& record, std::string_view name, json& block, Visual& result) const {
	const CompiledProperty* property = record.node->find(name);
	if(!property) return;
	const std::string at = concatenate(record.path, ".", name);
	block = engine_.builder.compiler().withStyles(object(CompiledNode::valueOf(*property, record.values), at), at);
	for(const auto& [key, value] : block.items()) {
		if(structural(key) || key == "type") continue;
		for(const auto& set : record.sets)
			if(const PropertySpec* spec = set ? set->find(key) : nullptr; spec && !spec->states)
				fail(std::format("{}.{}", at, key), "can't be set in a state");
		// A key already shown keeps its place, as a later value of an object's key does
		const auto shown = std::ranges::find(result.entries, std::string_view(key), &Visual::Entry::key);
		if(shown != result.entries.end()) shown->value = &value;
		else result.entries.push_back({key, slotOf(key), &value});
	}
}

void Properties::refresh(Panel& panel, Record& record) {
	if(!record.node || !record.node->hasStateBlocks) return;
	try {
		applyVisual(panel, record, visual(record), &panel == &engine_.window->root());
	} catch(const DocumentError& error) {
		engine_.report(error.what());
	}
}

// Back to the defaults, so properties removed from the document (or no longer bound) disappear. The properties node
// types registered are reset by their own apply functions.
void Properties::reset(Panel& panel, Record& record) {
	panel.setId({});
	panel.setPosition(px(0.0f), px(0.0f));
	panel.setSize(px(0.0f), px(0.0f));
	panel.setMinSize(px(0.0f), px(0.0f));
	for(const Edge e : {Edge::Top, Edge::Bottom, Edge::Left, Edge::Right}) panel.clearAnchor(e);
	panel.setVisible(true);
	panel.setTucked(false);
	panel.setColor(record.defaultColor);
	panel.setCornerRadii({});
	panel.setBorder(0.0f, colors::black);
	panel.setShadow({});
	panel.setGradient(nullptr);
	panel.setCached(false);
	panel.setOverflowVisible(false);
	panel.setCursor(record.defaultCursor);
	panel.setGrow(0.0f);
	resetLayoutItem(panel);
	panel.setTooltip({});
	panel.setAccessibleRole({});
	panel.setAccessibleLabel({});
	panel.setAccessibleDescription({});
	panel.clearOverlay();
	panel.setMorphPolicy(MorphPolicy::Inherit);
	panel.setMorphTiming({});
	resetWidget(panel, record);
	panel.setAccessibleState({});
	resetRecord(record);
}

void Properties::resetWidget(Panel& panel, const Record& record) {
	if(auto* label = dynamic_cast<Label*>(&panel)) {
		label->setFont(nullptr);
		label->setTextColor(colors::black);
		label->setPadding(0.0f);
		label->setAlignment(Align::Start, Align::Start);
		label->setJustify(false);
		label->setLetterSpacing(0.0f);
		label->setWrap(false);
		label->setFitToText(false);
	}
	if(auto* textArea = dynamic_cast<TextArea*>(&panel)) {
		textArea->setPlaceholder({});
		textArea->setPlaceholderColor(colors::muted);
	}
	if(auto* stack = dynamic_cast<Stack*>(&panel)) {
		stack->setGap(0.0f);
		stack->setAlignment(Align::Start);
		stack->setDirection(record.type == "row" ? Direction::Row : Direction::Column);
		stack->setWrap(false);
	}
	if(auto* grid = dynamic_cast<Grid*>(&panel)) {
		grid->setColumns(2);
		grid->setGap(0.0f);
	}
}

void Properties::resetRecord(Record& record) {
	record.disabled = false;
	record.transition = json::object();
	record.overlayOpen.reset();
	record.dismissOutside = false;
	record.overlayAnchor.clear();
	record.modal = false;
	record.focusable = false;
	record.tabIndex = 0;
	record.arrows.clear();
	record.mnemonic = 0;
}

void Properties::applyVisual(Panel& panel, Record& record, const Visual& properties, bool isRoot) {
	Look look{.label = dynamic_cast<Label*>(&panel),
	          .textArea = dynamic_cast<TextArea*>(&panel),
	          .stack = dynamic_cast<Stack*>(&panel),
	          .grid = dynamic_cast<Grid*>(&panel)};
	const std::array<Color, 3> shown = {panel.color(), look.label ? look.label->textColor() : Color{},
	                                    panel.borderColor()};
	engine_.frame.countMorphAll(panel.morphPolicy() == MorphPolicy::All, false); // reset() forgets it
	const CountMorphAll counted{engine_.frame, panel}; // counted again as it ends up, even if a value is wrong
	reset(panel, record);

	std::string at; // reused: one allocation for the node's places
	json token;     // a number token's value ("@space.m"), or an object with its members' tokens resolved
	for(const auto& [key, slot, pointer] : properties.entries) {
		if(slot == Slot::Value) continue; // applied with the values (showValue()) or the behaviour
		const json& value = withTokens(engine_.document, slot, *pointer, token);
		at.assign(record.path).append(".").append(key);
		const KeyValue property{slot, value, at};
		if(panelProperty(panel, record, property, look)) continue;
		if(isRoot) fail(at, "not allowed on the root, which always fills the window");
		if(typeProperty(panel, record, key, property, look)) continue;
		const std::string removed = removedKeyHint(look.stack ? "stack" : "", key);
		fail(at, "unknown property '" + std::string(key) + "' for this type" +
		             (removed.empty() ? "" : " (" + removed + ")"));
	}

	applyStyling(panel, look);
	applySets(panel, record, look);
	transitionLook(panel, record, look, shown);
	finish(panel, look);
	showSnapshot(panel, record, look, isRoot);
	if(panel.accessibleRole().empty() && record.focusable && record.handlers.contains("onClick"))
		panel.setAccessibleRole("button"); // what it is to a person, and to scenarios looking for it by role
}

bool Properties::panelProperty(Panel& panel, Record& record, const KeyValue& property, Look& look) const {
	const auto& [slot, value, at] = property;
	return commonProperty(panel, record, property, look) || shapeProperty(panel, slot, value, at, look) ||
	       accessibleStateProperty(panel, slot, value, at);
}

bool Properties::typeProperty(Panel& panel, const Record& record, std::string_view key, const KeyValue& property,
                              Look& look) const {
	const auto& [slot, value, at] = property;
	return (slot == Slot::Layout && layoutProperty(panel, key, value, at)) || widgetProperty(look, slot, value, at) ||
	       registeredProperty(record, key, value, look);
}

void Properties::finish(Panel& panel, const Look& look) {
	if(look.scroll && (panel.isScrollable() || look.scroll->first || look.scroll->second))
		panel.setScrollable(look.scroll->first, look.scroll->second);
	else if(!look.scroll && panel.isScrollable()) panel.setScrollable(false, false);
	if(look.overlayOpen && !*look.overlayOpen) panel.setVisible(false);
}

bool Properties::registeredProperty(const Record& record, std::string_view key, const json& value, Look& look) {
	// Every set that has it gets it: a type that declares a key a built-in widget also has keeps getting it
	bool kept = false;
	for(std::size_t i = record.sets.size(); i-- > 0;) {
		const auto& set = record.sets[i];
		if(!set || !set->apply || !set->find(key)) continue;
		look.values[i][std::string(key)] = value;
		kept = true;
	}
	return kept;
}

void Properties::applySets(Panel& panel, Record& record, const Look& look) const {
	for(std::size_t i = record.sets.size(); i-- > 0;) {
		const auto& set = record.sets[i];
		if(!set || !set->apply) continue;
		const json& values = look.values[i].is_null() ? emptyObject() : look.values[i];
		if(set->everyUpdate) {
			set->apply(panel, values, *this, record.path);
		} else if(values != record.ownProperties || record.ownLooks != engine_.document.looks()) {
			// An application's type: only when its values change, or what they look like does (the theme)
			set->apply(panel, values, *this, record.path);
			record.ownProperties = values;
			record.ownLooks = engine_.document.looks();
		}
	}
}

// A morph never blends these colours too: each starts at what was shown (the panel's colour as a morph's capture
// read it), so after the layout the morph sees no change of colour to blend, and the node's own transition runs alone
void Properties::transitionLook(Panel& panel, Record& record, const Look& look, const std::array<Color, 3>& shown) {
	Scheduler& scheduler = engine_.scheduler;
	// Without a colour of its own, a running transition still ends where it is (the colour it has now): a panel that
	// shows another node now, or that a state left, mustn't go on to an earlier node's or state's colour
	scheduler.transitionColor(panel, record, "color", look.background ? shown[0] : panel.color(),
	                          look.background.value_or(panel.color()));
	if(look.label)
		scheduler.transitionColor(panel, record, "textColor", look.foreground ? shown[1] : look.label->textColor(),
		                          look.foreground.value_or(look.label->textColor()));
	// Always, so a border colour that goes away (a state ends, a revision removes it) also ends a running transition
	scheduler.transitionColor(panel, record, "borderColor", shown[2], look.border.value_or(colors::black));
}

} // namespace affresco::format
