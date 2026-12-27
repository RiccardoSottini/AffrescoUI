/// @file
/// platform::WebAccessibility: what the program tells the page's layer (Access.js), and what the layer tells it.

#include "platform/web/WebAccessibility.hpp"

#include "affresco/render/Window.hpp"
#include "platform/web/PageTree.hpp"

#include <emscripten.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The page's side, in Access.js; a window is the address the page hands back
extern "C" {
/// Puts a layer over the window's canvas.
/// @param window The window.
/// @return 0 when there is none: the page asked for none.
int affresco_access_open(void* window);
/// Takes it off.
/// @param window The window.
void affresco_access_close(void* window);
/// Changes the layer's elements.
/// @param window The window.
/// @param changes pageChanges(), UTF-8.
/// @param follow Whether the page's focus goes to the element with the window's, if that isn't a field: the person
/// moves it with the keyboard.
void affresco_access_update(void* window, const char* changes, int follow);
/// Fills the field with the page's focus.
/// @param window The window.
/// @param id Its element.
/// @param text What it holds, UTF-8.
/// @param from Where its selection starts, in UTF-16 units.
/// @param to Where it ends.
void affresco_access_field(void* window, double id, const char* text, int from, int to);
/// Gives a field the page's focus, for the on-screen keyboard.
/// @param window The window.
/// @param id Its element.
void affresco_access_show(void* window, double id);
/// Takes it back.
/// @param window The window.
void affresco_access_hide(void* window);
}

namespace affresco::platform {

namespace {

constexpr double leastShare = 9.0;    ///< The browser gets this many times what a sync took before the next one.
constexpr double longestWait = 250.0; ///< The most milliseconds between a frame and its sync.

/// The layers there are: a page has one window, or two for a moment.
/// @return Each with its window.
std::vector<std::pair<const Window*, WebAccessibility*>>& layers() {
	static std::vector<std::pair<const Window*, WebAccessibility*>> all;
	return all;
}

/// The layer of the window the page tells something.
/// @param window What the page was given.
/// @return It, or nullptr once the window is gone.
WebAccessibility* layerAt(const void* window) { return WebAccessibility::of(*static_cast<const Window*>(window)); }

} // namespace

std::unique_ptr<AccessibilityAdapter> createAccessibilityAdapter(Window& window) {
	if(!window.nativeHandle() || affresco_access_open(&window) == 0) return nullptr;
	return std::make_unique<WebAccessibility>(window);
}

WebAccessibility::WebAccessibility(Window& window) : window_(&window), reader_(window, shapeForPage), field_(window) {
	layers().emplace_back(&window, this);
}

WebAccessibility::~WebAccessibility() {
	affresco_access_close(window_);
	std::erase_if(layers(), [this](const auto& layer) { return layer.second == this; });
}

WebAccessibility* WebAccessibility::of(const Window& window) noexcept {
	for(const auto& [of, layer] : layers())
		if(of == &window) return layer;
	return nullptr;
}

void WebAccessibility::poll() { syncWhenDue(); }

void WebAccessibility::frameDrawn() {
	pending_ = true;
	syncWhenDue();
	syncField();
}

// At the next poll, not now: the tree may be in the middle of a change
void WebAccessibility::focusChanged() {
	pending_ = true;
	next_ = 0.0;
}

void WebAccessibility::syncWhenDue() {
	if(pending_ && emscripten_get_now() >= next_) sync();
}

void WebAccessibility::sync() {
	const double start = emscripten_get_now();
	pending_ = false;
	const AccessibleChanges& changes = reader_.read();
	if(!changes.empty())
		affresco_access_update(window_, pageChanges(reader_, changes).c_str(), window_->focusVisible() ? 1 : 0);
	syncField();
	const double end = emscripten_get_now();
	next_ = end + std::min((end - start) * leastShare, longestWait);
}

void WebAccessibility::syncField() {
	const std::uint64_t id = field_.follow() ? accessibleId(*window_->focusedPanel()) : 0;
	const bool here = id != 0 && reader_.find(id) != nullptr;
	if(id != shown_) composing_ = false;
	const PageField::View view = here ? field_.view() : PageField::View{};
	if(here && !composing_ && (id != shown_ || !(view == known_))) {
		affresco_access_field(window_, static_cast<double>(id), view.text.c_str(), static_cast<int>(view.from),
		                      static_cast<int>(view.to));
		known_ = view;
	}
	shown_ = here ? id : 0;
}

bool WebAccessibility::showField() {
	if(!field_.follow()) return false;
	sync();
	if(shown_ == 0) return false;
	affresco_access_show(window_, static_cast<double>(shown_));
	return true;
}

void WebAccessibility::hideField() { affresco_access_hide(window_); }

void WebAccessibility::tap(Panel& panel) {
	if(!panel.isShown()) panel.reveal();
	const Rect box = panel.screenBounds();
	const Vec2 at{(box.left + box.right) * 0.5F, (box.top + box.bottom) * 0.5F};
	constexpr std::int64_t finger = -1; // no finger of a browser's is
	const double seconds = emscripten_get_now() / 1000.0;
	window_->routeTouch({finger, TouchPhase::Began, at, seconds});
	window_->routeTouch({finger, TouchPhase::Ended, at, seconds});
}

bool WebAccessibility::act(std::uint64_t id, AccessibleAction action) {
	const AccessibleElement* element = reader_.find(id);
	if(!element) return false;
	next_ = 0.0;
	pending_ = true;
	const auto can = [&](AccessibleAction one) {
		return (element->node.actions & static_cast<std::uint8_t>(one)) != 0;
	};
	if(action != AccessibleAction::Press || can(action)) return reader_.act(id, action);
	Panel* panel = reader_.panelOf(id);
	if(panel && !element->node.part && isPageField(*panel) && window_->pointerDevice() == InputDevice::Touch) {
		tap(*panel); // the keyboard shows, as for a finger's
		return true;
	}
	for(const AccessibleAction other : {AccessibleAction::Expand, AccessibleAction::Collapse, AccessibleAction::Focus})
		if(can(other)) return reader_.act(id, other);
	return element->parent > AccessibilityReader::windowId && act(element->parent, action);
}

void WebAccessibility::setValue(std::uint64_t id, std::string_view utf8) {
	next_ = 0.0;
	pending_ = true;
	static_cast<void>(reader_.setValue(id, utf8));
}

void WebAccessibility::edited(std::string_view utf8, std::size_t caret, bool composing) {
	if(!field_.follow()) return;
	composing_ = composing;
	field_.edited(utf8, caret);
	known_ = {.text = std::string(utf8), .from = caret, .to = caret};
	syncField(); // what the field's rules made of it
}

void WebAccessibility::selected(std::size_t from, std::size_t to) {
	if(composing_ || (from == known_.from && to == known_.to)) return;
	field_.selected(from, to);
	known_.from = from;
	known_.to = to;
	syncField();
}

} // namespace affresco::platform

extern "C" {

/// Something is asked of an element.
/// @param window The window.
/// @param id The element.
/// @param action An AccessibleAction.
/// @return 1 if it was done.
EMSCRIPTEN_KEEPALIVE int affresco_access_act(void* window, double id, int action) {
	auto* layer = affresco::platform::layerAt(window);
	return layer && layer->act(static_cast<std::uint64_t>(id), static_cast<affresco::AccessibleAction>(action)) ? 1 : 0;
}

/// An element is given a value.
/// @param window The window.
/// @param id The element.
/// @param text The value, UTF-8; the page's.
EMSCRIPTEN_KEEPALIVE void affresco_access_value(void* window, double id, const char* text) {
	if(auto* layer = affresco::platform::layerAt(window)) layer->setValue(static_cast<std::uint64_t>(id), text);
}

/// The field with the page's focus was edited.
/// @param window The window.
/// @param text What it holds, UTF-8; the page's.
/// @param caret Where its selection ends, in UTF-16 units.
/// @param composing Whether an input method is still at it.
EMSCRIPTEN_KEEPALIVE void affresco_access_edited(void* window, const char* text, int caret, int composing) {
	if(auto* layer = affresco::platform::layerAt(window))
		layer->edited(text, static_cast<std::size_t>(std::max(caret, 0)), composing != 0);
}

/// The field with the page's focus selects something else.
/// @param window The window.
/// @param from Where the selection starts, in UTF-16 units.
/// @param to Where it ends.
EMSCRIPTEN_KEEPALIVE void affresco_access_selected(void* window, int from, int to) {
	if(auto* layer = affresco::platform::layerAt(window))
		layer->selected(static_cast<std::size_t>(std::max(from, 0)), static_cast<std::size_t>(std::max(to, 0)));
}

/// The page asks to undo or redo (a phone's gesture, a menu).
/// @param window The window.
/// @param redo Whether to redo.
EMSCRIPTEN_KEEPALIVE void affresco_access_undo(void* window, int redo) {
	if(auto* layer = affresco::platform::layerAt(window)) layer->undo(redo != 0);
}

} // extern "C"
