#pragma once

/// @file
/// What the keys of a node mean (structure, handlers, state blocks), and the scope and easing helpers the
/// runtime's subsystems share.

#include "DeviceMarks.hpp"
#include "affresco/core/Json.hpp"

#include "Expression.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <memory>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::format {

using expect::boolean;
using expect::fail;
using expect::integer;
using expect::number;
using expect::object;
using expect::string;

/// Reads a text property; numbers and booleans from bindings are shown as text.
/// @param value The value.
/// @return The text.
inline std::string text(const json& value) { return toText(value); }

/// Tells whether a node key is an event handler: "on" and a capital letter ("onClick", "onDrop").
/// @param key The key.
/// @return true for handlers.
inline bool handlerKey(const std::string& key) {
	return key.size() > 2 && key.starts_with("on") && std::isupper(static_cast<unsigned char>(key[2]));
}

/// Event handlers a node may have.
inline constexpr std::array<std::string_view, 38> handlerNames = {
    "onClick",  "onDoubleClick", "onContextMenu",  "onPress",        "onRelease",    "onDrag",        "onDrop",
    "onHover",  "onLeave",       "onFocus",        "onBlur",         "onScroll",     "onKey",         "onChange",
    "onSubmit", "onLink",        "onShow",         "onHide",         "onClose",      "onMove",        "onExpand",
    "onOpen",   "onSort",        "onColumnResize", "onTransform",    "onConnect",    "onDisconnect",  "onLinkDrop",
    "onSelect", "onDelete",      "onScrub",        "onKeyframeMove", "onClipChange", "onGutterClick", "onWordHover",
    "onType",   "onTextHover",   "onPopupKey"};

/// Handlers that bubble: when a node has none, its nearest ancestor with one handles the event.
inline constexpr std::array<std::string_view, 8> bubbling = {"onClick",   "onDoubleClick", "onContextMenu", "onPress",
                                                             "onRelease", "onDrag",        "onScroll",      "onKey"};

/// Visual states, in order: later ones win when several apply.
inline constexpr std::array<std::string_view, 5> stateBlocks = {"hover", "focused", "dragging", "dragOver", "pressed"};

/// The node keys that describe structure or behaviour, besides the handlers.
inline constexpr std::array<std::string_view, 17> structureKeys = {
    "children", "repeat", "when",  "let",  "check",   "use",  "with", "bind", "caret",
    "viewport", "keys",   "every", "drag", "context", "note", "slot", "point"};

/// Tells whether a node key describes structure or behaviour, so it is never evaluated or applied as a property.
/// @param key The key.
/// @return true for children, repeat, when, let, handlers, ...
inline bool structural(const std::string& key) {
	return std::ranges::find(structureKeys, key) != structureKeys.end() || handlerKey(key);
}

/// Joins three pieces of text, allocating once: places for errors ("root", ".", "color") are built on every
/// update, so this is cheaper than chained + or std::format.
/// @param first The first piece.
/// @param second The second piece.
/// @param third The third piece.
/// @return The text.
inline std::string concatenate(std::string_view first, std::string_view second, std::string_view third) {
	std::string result;
	result.reserve(first.size() + second.size() + third.size());
	result += first;
	result += second;
	result += third;
	return result;
}

/// Eases an animation's progress.
/// @param easing "linear", "in", "out" or "inOut".
/// @param t Progress, 0 to 1.
/// @return The eased progress.
inline double ease(const std::string& easing, double t) {
	if(easing == "in") return t * t * t;
	if(easing == "out") return 1.0 - std::pow(1.0 - t, 3.0);
	if(easing == "inOut") return t < 0.5 ? 4.0 * t * t * t : 1.0 - std::pow(-2.0 * t + 2.0, 3.0) / 2.0;
	return t;
}

/// The scope with no variables.
/// @return It (shared, never changed).
inline const SharedScope& noVariables() {
	static const SharedScope none = std::make_shared<Scope>();
	return none;
}

/// A copy of a scope chain as one shared scope, for work that runs later (timers).
/// @param scope The scope.
/// @param marks What another device wrote: the copy keeps what of it the variables hold.
/// @return The copy.
inline SharedScope snapshot(const Scope& scope, const DeviceMarks& marks) {
	std::vector<const Scope*> chain;
	for(const Scope* s = &scope; s; s = s->parent) chain.push_back(s);
	json vars = json::object();
	for(const Scope* s : std::views::reverse(chain)) vars.update(s->vars); // inner scopes win
	SharedScope copy = extend(nullptr, std::move(vars));
	copy->marks = marks.of(scope);
	return copy;
}

/// An empty JSON object, shared, for values that are often absent.
/// @return It (never changed).
inline const json& emptyObject() {
	static const json none = json::object();
	return none;
}

} // namespace affresco::format
