/// @file
/// format::ViewEngine: a document shown in a window, and what it answers the engine that runs it.

#include "ViewEngine.hpp"
#include "ImagePublishing.hpp"
#include "WindowContributions.hpp"
#include "draw/Sketches.hpp"

#include <algorithm>
#include <cstdint>

namespace affresco::format {

namespace {

/// The document's "window.menuBar", for expressions ("window.menuBar"): the drawn menu bar's default.
/// @param document The document.
/// @return Its list of {menu, title}, or [] if it has none.
json menuBarOf(const json& document) {
	const auto window = document.find("window");
	if(window == document.end() || !window->is_object()) return json::array();
	const auto menuBar = window->find("menuBar");
	return menuBar != window->end() && menuBar->is_array() ? *menuBar : json::array();
}

/// The kind of device a window is shown on, as documents name it.
/// @param device The kind.
/// @return "desktop", "tablet" or "phone".
std::string_view nameOf(DeviceKind device) noexcept {
	switch(device) {
	case DeviceKind::Desktop:
		return "desktop";
	case DeviceKind::Tablet:
		return "tablet";
	case DeviceKind::Phone:
		return "phone";
	}
	return "desktop";
}

/// The `window` global: the window's size, scale, colour scheme, ...
/// @param window The window, if there is one.
/// @param document The document.
/// @return The object; empty without a window.
json windowOf(const Window* window, const json& document) {
	if(!window) return json::object();
	const SafeArea& safe = window->safeArea();
	return {{"width", window->width()},
	        {"height", window->height()},
	        {"scale", window->contentScale()},
	        {"colorScheme", window->colorScheme() == ColorScheme::Dark ? "dark" : "light"},
	        {"nativeMenuBar", window->nativeMenuBar()},
	        {"reducedMotion", window->reducedMotion()},
	        {"reducedTransparency", window->reducedTransparency()},
	        {"menuBar", menuBarOf(document)},
	        {"capsLock", window->capsLock()},
	        {"pointer", window->pointerDevice() == InputDevice::Touch ? "touch" : "mouse"},
	        {"device", nameOf(window->device())},
	        {"browser", window->inBrowser()},
	        {"safeArea", {{"top", safe.top}, {"right", safe.right}, {"bottom", safe.bottom}, {"left", safe.left}}}};
}

} // namespace

ViewEngine::ViewEngine(Runtime& shown, VersionControl& vcs, std::filesystem::path baseDirectory)
    : Engine(shown, vcs, std::move(baseDirectory)), runtime(shown), builder(*this), properties(*this),
      reconciler(*this), events(*this) {
	registerBuiltInTypes(types);
	attachImageDocuments(*this);
	document.addVariable("listening", [this] { return listening.variable(); }); // {state, level, into, available, ...}
	document.addVariable("windows", [this] { return otherWindows.status(); }); // {main: {fullscreen}, name: {open, ..}}
}

ViewEngine::~ViewEngine() {
	detachImageDocuments(*this);
	terminals->forget();
}

/* Whose input it is */

bool ViewEngine::personStarted() const {
	return Engine::personStarted() || anyInputWindow(&Window::routingPress) || otherWindows.pressing();
}

// Only the app's own windows: another app's window, a peer's message or a timer never routes input here
bool ViewEngine::anyInputWindow(bool (Window::*query)() const noexcept) const {
	if(window && (window->*query)()) return true;
	return std::ranges::any_of(portalWindows, [&](const Window* portal) { return (portal->*query)(); });
}

Window* ViewEngine::pressedWindow() const {
	if(window && window->routingOwnPress()) return window;
	const auto found =
	    std::ranges::find_if(portalWindows, [](const Window* portal) { return portal->routingOwnPress(); });
	return found == portalWindows.end() ? nullptr : *found;
}

Sender& ViewEngine::rootSender() noexcept { return window ? window->root() : unattached; }

bool ViewEngine::standing(const Sender* sender) const noexcept { return reconciler.recordOf(sender) != nullptr; }

SharedScope ViewEngine::localsOf(const Sender& sender) const {
	const Record* record = reconciler.recordOf(&sender);
	return record ? record->locals : noVariables();
}

Panel& ViewEngine::panelOf(Sender& sender) noexcept {
	auto* const panel = dynamic_cast<Panel*>(&sender);
	return panel ? *panel : unattached;
}

std::uint64_t ViewEngine::confirm(const Question& question, std::function<void(bool yes)> answered) {
	if(!window) return 0;
	return window->confirm({.title = question.title,
	                        .message = question.message,
	                        .text = question.text,
	                        .accept = question.accept,
	                        .decline = question.decline},
	                       std::move(answered));
}

void ViewEngine::dismissQuestion(std::uint64_t id) {
	if(window) window->dismissConfirmation(id);
}

/* What is shown, as values read it */

json ViewEngine::nodeGeometry(std::string_view id) const {
	const Panel* panel = window ? window->root().findById(id) : nullptr;
	if(!panel) return nullptr;
	const Rect& f = panel->frame();
	return {{"x", f.left}, {"y", f.top}, {"width", f.width()}, {"height", f.height()}, {"visible", panel->isShown()}};
}

json ViewEngine::windowValue() const { return windowOf(window, versions.document()); }

json ViewEngine::contextValue() { return contextOf(*this); }

std::vector<std::pair<std::string, const json*>> ViewEngine::nodeKeys() {
	std::vector<std::pair<std::string, const json*>> keys;
	for(const auto& [panel, record] : reconciler.records())
		if(!panel->id().empty()) keys.emplace_back(panel->id(), &record.keys);
	frame.keysBuilt(keysFingerprint(*this)); // the panels it read: UpdateFrame marks it changed when they change
	return keys;
}

void ViewEngine::writtenRightToLeft(bool rightToLeft) {
	if(window) window->setLocaleRightToLeft(rightToLeft);
}

bool ViewEngine::fileAllowed(const std::filesystem::path& file) const { return looks.images().allows(file); }

void ViewEngine::forgetPicks(std::span<const std::string> ids) {
	for(const std::string& id : ids) picks.remove(id);
}

json ViewEngine::landedOn(const json& sketch, std::span<const std::string> touches) {
	return landed(sketch, touches, builtTree(*this));
}

/* What follows a version */

void ViewEngine::versionRead(const DocumentChange* change) {
	if(change) builder.compiler().carryOver(*change->before, versions.document(), *change);
	else builder.compiler().forgetVersion();
}

void ViewEngine::sectionsRead(bool sounds, bool windows) {
	if(sounds) audio.documentChanged();
	if(windows) otherWindows.documentChanged();
}

std::string_view ViewEngine::beyondLists() const {
	return builder.compiler().listsOnly() ? std::string_view() : "revision: a root, screen or overlay";
}

void ViewEngine::markLists() {
	for(const std::uint64_t serial : builder.compiler().changedLists())
		document.markPlaceChanged(childrenPlace(serial));
}

ViewEngine& viewOf(const Running& s) {
	auto* const view = dynamic_cast<ViewEngine*>(&s.steps.engine());
	if(!view) fail(s.where, "this step needs a screen shown in a window");
	return *view;
}

} // namespace affresco::format
