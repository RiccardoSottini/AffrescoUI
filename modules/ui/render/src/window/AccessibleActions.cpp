/// @file
/// Doing what an assistive technology asks of an element (affresco/render/Accessibility.hpp): as a person would, with a
/// click, a paste or a step, so that whatever the app does about those happens.

#include "affresco/render/Accessibility.hpp"
#include "affresco/render/Controls.hpp"
#include "affresco/render/TextArea.hpp"
#include "affresco/render/TextEditor.hpp"
#include "affresco/render/Window.hpp"
#include "window/AccessibleElement.hpp"

#include <cmath>
#include <cstdint>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

namespace affresco {

namespace {

/// Whether an element supports an action.
/// @param node The element.
/// @param action The action.
/// @return Whether its flags have it.
bool supports(const AccessibleNode& node, AccessibleAction action) noexcept {
	return (node.actions & static_cast<std::uint8_t>(action)) != 0;
}

/// Clicks a point, as the pointer would: a move, a press and a release.
/// @param window The window.
/// @param at The point, in window units.
void click(Window& window, Vec2 at) {
	window.routeMouseMove(at);
	window.routeMouseButton({.button = MouseButton::Left, .action = Action::Press, .mods = {}, .position = at});
	window.routeMouseButton({.button = MouseButton::Left, .action = Action::Release, .mods = {}, .position = at});
}

/// The centre of a rectangle.
/// @param area The rectangle.
/// @return Its centre.
Vec2 centre(const Rect& area) noexcept { return {(area.left + area.right) * 0.5F, (area.top + area.bottom) * 0.5F}; }

/// Moves a slider to a value, telling its listeners.
/// @param slider The slider.
/// @param value The value; its range and its step hold.
void slide(Slider& slider, double value) {
	const double before = slider.value();
	slider.setValue(value);
	if(slider.value() != before) slider.onValueChanged(slider.value());
}

/// Moves a slider by a step: a twentieth of its range when it has none.
/// @param slider The slider.
/// @param up true to raise it.
void step(Slider& slider, bool up) {
	const double size = slider.step() > 0.0 ? slider.step() : (slider.maximum() - slider.minimum()) / 20.0;
	slide(slider, slider.value() + (up ? size : -size));
}

/// Presses a panel, once scrolling shows it.
/// @param window Its window.
/// @param panel The panel.
/// @return Whether it could be pressed: it is on screen now.
bool press(Window& window, Panel& panel) {
	if(!panel.isShown()) panel.reveal();
	if(!panel.isShown()) return false;
	if(auto* toggle = dynamic_cast<Toggle*>(&panel)) {
		toggle->setChecked(!toggle->isChecked());
		toggle->onToggled(toggle->isChecked());
	} else {
		click(window, centre(panel.screenBounds()));
	}
	return true;
}

/// A number written in a text, with a point whatever the person's language.
/// @param text The text.
/// @return The number, or std::nullopt for anything else.
std::optional<double> number(std::string_view text) {
	std::istringstream in{std::string(text)};
	in.imbue(std::locale::classic());
	double value = 0.0;
	char rest = 0;
	if(!(in >> value) || (in >> rest) || !std::isfinite(value)) return std::nullopt;
	return value;
}

/// Presses and releases Backspace.
/// @param window The window.
void backspace(Window& window) {
	window.routeKey({Key::Backspace, 0, Action::Press, {}});
	window.routeKey({Key::Backspace, 0, Action::Release, {}});
}

/// The element of a part of a panel, as the panel describes it now.
/// @param node The panel's element.
/// @param part The part.
/// @return It, or nullptr when the panel has none, or none near the view.
const AccessibleNode* elementOf(const AccessibleNode& node, const AccessiblePart& part) {
	for(const AccessibleNode& child : node.children) {
		if(child.part == part) return &child;
		if(const AccessibleNode* inside = elementOf(child, part)) return inside;
	}
	return nullptr;
}

} // namespace

bool performAccessibleAction(Window& window, Panel& panel, AccessibleAction action) {
	if(action == AccessibleAction::Reveal) {
		panel.reveal();
		return panel.isShown();
	}
	if(!supports(detail::accessibleElement(panel, accessibleRole(panel), false), action)) return false;
	switch(action) {
	case AccessibleAction::Focus:
		if(!panel.isShown()) panel.reveal();
		window.setFocus(&panel);
		return true;
	case AccessibleAction::Increment:
	case AccessibleAction::Decrement:
		if(auto* slider = dynamic_cast<Slider*>(&panel)) step(*slider, action == AccessibleAction::Increment);
		return true;
	case AccessibleAction::SetValue: // setAccessibleValue() has the value
		return false;
	default: // pressing, expanding and collapsing are what a click does
		return press(window, panel);
	}
}

bool performAccessibleAction(Window& window, Panel& panel, const AccessiblePart& part, AccessibleAction action) {
	const AccessibleNode node = detail::accessibleElement(panel, accessibleRole(panel), false);
	const AccessibleNode* element = elementOf(node, part);
	if(!element || !supports(*element, action)) return false;
	const AccessibleAction own = action == AccessibleAction::Press ? AccessibleAction::Reveal : action;
	if(!part.item.empty() && !panel.actOnPart(part, own)) return false;
	if(action == AccessibleAction::Expand || action == AccessibleAction::Collapse) return true;
	const std::optional<Rect> area = panel.partRect(part);
	if(!area) return false;
	panel.reveal(area);
	if(action == AccessibleAction::Focus) window.setFocus(&panel);
	if(action != AccessibleAction::Press) return true;
	const std::optional<Rect> now = panel.partRect(part); // revealing it moved it
	if(!now) return false;
	click(window, centre(panel.worldTransform().boundingBox(*now)));
	return true;
}

// Selecting the text and pasting over it is what a person would do, so the field's rules decide what comes of it
bool setAccessibleValue(Window& window, Panel& panel, std::string_view utf8) {
	if(!supports(detail::accessibleElement(panel, accessibleRole(panel), false), AccessibleAction::SetValue))
		return false;
	if(auto* slider = dynamic_cast<Slider*>(&panel)) {
		const std::optional<double> value = number(utf8);
		if(value) slide(*slider, *value);
		return value.has_value();
	}
	auto* area = dynamic_cast<TextArea*>(&panel);
	auto* editor = dynamic_cast<TextEditor*>(&panel);
	if(!area && !editor) return false;
	if(!panel.isShown()) panel.reveal();
	window.setFocus(&panel);
	if(window.focusedPanel() != &panel) return false; // taking the focus sent it elsewhere
	if(area) area->selectAll();
	else static_cast<void>(editor->runCommand("selectAll"));
	if(utf8.empty()) backspace(window);
	else window.routePaste(std::string(utf8));
	return true;
}

} // namespace affresco
