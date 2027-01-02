/// @file
/// format::SecondWindows: the windows of the "windows" section, each showing a named image, checked by
/// WindowsSection.cpp.

#include "SecondWindows.hpp"
#include "ViewEngine.hpp"

#include "affresco/render/Application.hpp"
#include "affresco/render/ImageView.hpp"
#include "affresco/render/Window.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <string_view>

namespace affresco::format {

namespace {

constexpr double watchMs = 500.0; ///< How often a closed window is noticed.

} // namespace

SecondWindows::~SecondWindows() {
	if(watchTimer_ != 0 && engine_.window) engine_.window->cancelTimer(watchTimer_);
	for(auto& [name, shown] : shown_) {
		if(!shown.window) continue;
		shown.window->onKey.disconnect(shown.keyHook);
		shown.window->onMouseButton.disconnect(shown.buttonHook);
		stopWatchingScreen(shown);
		shown.window->setShouldClose(true); // hidden until the Application destroys it, with the screen's window
	}
}

const json* SecondWindows::entry(const std::string& name) const {
	const json& document = engine_.versions.document();
	const auto section = document.find("windows");
	if(section == document.end() || !section->is_object()) return nullptr;
	const auto found = section->find(name);
	return found == section->end() ? nullptr : &*found;
}

void SecondWindows::open(const std::string& name, std::optional<bool> fullscreen, const std::string& at) {
	const json* declared = entry(name);
	if(!declared) fail(at, "no window \"" + name + "\" in the \"windows\" section");
	if(!engine_.otherWindowsAllowed) {
		engine_.reportRefused("AffrescoUI screen: " + at + ": the host doesn't let this screen open other windows " +
		                      "(its app's \"windows\" capability)");
		return;
	}
	Shown& shown = shown_[name];
	const bool fill = fullscreen.value_or(declared->value("fullscreen", false)) && mayFill(at); // else it opens as is
	if(application_ && engine_.window) {
		if(!shown.window) make(name, shown, *declared);
		apply(shown, *declared);
		shown.window->setShouldClose(false); // a window closed before is shown again
		shown.window->setVisible(true);
		shown.window->setFullscreen(fill);
		if(shown.watchTimer == 0) watchScreen(shown); // stopped while it was closed
		watch();
	}
	shown.open = true;
	shown.fullscreen = fill;
	changed();
}

void SecondWindows::close(const std::string& name) {
	const auto found = shown_.find(name);
	if(found == shown_.end() || !found->second.open) return;
	Shown& shown = found->second;
	if(shown.window) {
		shown.window->setFullscreen(false); // a display left filled by a hidden window would stay black
		shown.window->setShouldClose(true); // Application hides it, and no longer waits for it
		stopWatchingScreen(shown);
	}
	shown.open = false;
	changed();
}

void SecondWindows::setFullscreen(const std::string& name, std::optional<bool> fullscreen, const std::string& at) {
	if(name == "main") {
		if(!engine_.window) return;
		const bool fill = fullscreen.value_or(!engine_.window->isFullscreen());
		if(fill && !engine_.window->isFullscreen() && !mayFill(at)) return;
		engine_.window->setFullscreen(fill);
		changed();
		return;
	}
	if(!entry(name)) fail(at, "no window \"" + name + "\" in the \"windows\" section");
	const auto found = shown_.find(name);
	if(found == shown_.end() || !found->second.open) fail(at, "the window \"" + name + "\" isn't open");
	Shown& shown = found->second;
	if(shown.window) shown.fullscreen = shown.window->isFullscreen(); // Esc may have left it
	const bool fill = fullscreen.value_or(!shown.fullscreen);
	if(fill && !shown.fullscreen && !mayFill(at)) return;
	shown.fullscreen = fill;
	if(shown.window) shown.window->setFullscreen(shown.fullscreen);
	changed();
}

bool SecondWindows::pressing() const {
	return std::ranges::any_of(
	    shown_, [](const auto& item) { return item.second.window && item.second.window->routingPress(); });
}

// Ending the app is the person's: a document's load, a timer or a peer's message can't close it under them
void SecondWindows::closeMain(const std::string& at) {
	if(!engine_.window) return;
	if(!engine_.personStarted()) {
		engine_.reportRefused("AffrescoUI screen: " + at + ": the window closes only from the person's own click or " +
		                      "key, not from a load, a timer or a message");
		return;
	}
	engine_.window->setFullscreen(false); // a display left filled by a hidden window would stay black
	engine_.window->setShouldClose(true); // Application hides it; the declared windows follow it
	changed();
}

bool SecondWindows::mayFill(const std::string& at) const {
	// A screen that fills the display can draw what looks like the system's own dialogs: only the person starts that
	if(engine_.personStarted()) return true;
	engine_.reportRefused("AffrescoUI screen: " + at + ": a window fills the display only from the person's own " +
	                      "click or key, not from a load, a timer or a message");
	return false;
}

json SecondWindows::status() const {
	json result = json::object();
	result["main"] = {{"fullscreen", engine_.window && engine_.window->isFullscreen()}};
	const json& document = engine_.versions.document();
	const auto section = document.find("windows");
	if(section == document.end() || !section->is_object()) return result;
	for(const auto& [name, declared] : section->items()) {
		const auto found = shown_.find(name);
		const bool open = found != shown_.end() && found->second.open;
		// What the window does, which Esc may have changed; headless, what it was asked
		const bool fills =
		    open && (found->second.window ? found->second.window->isFullscreen() : found->second.fullscreen);
		result[name] = {{"open", open}, {"fullscreen", fills}};
	}
	return result;
}

void SecondWindows::documentChanged() {
	for(auto& [name, shown] : shown_) {
		const json* declared = entry(name);
		if(!declared) close(name);
		else if(shown.window && shown.open) apply(shown, *declared);
	}
}

void SecondWindows::make(const std::string& name, Shown& shown, const json& declared) {
	Window& window =
	    application_->createWindow(declared.value("title", std::string("AffrescoUI")), declared.value("width", 800),
		                           declared.value("height", 600), *engine_.window);
	auto view = std::make_unique<ImageView>();
	for(const Edge edge : {Edge::Top, Edge::Bottom, Edge::Left, Edge::Right}) view->setAnchor(edge, Length{});
	shown.view = &static_cast<ImageView&>(window.root().addChild(std::move(view)));
	shown.window = &window;
	// Its keys run the screen's, as if nothing had the focus; a press of the mouse runs its "onClick"
	shown.keyHook = window.onKey.connect([this, name](const KeyEvent& event) {
		const json* current = entry(name);
		if(current && current->value("keys", true)) engine_.events.keyFromAnotherWindow(event);
	});
	shown.buttonHook = window.onMouseButton.connect([this, name](const MouseButtonEvent& event) {
		if(event.action == affresco::Action::Press) runHandler(name, "onClick");
	});
	watchScreen(shown);
}

void SecondWindows::apply(Shown& shown, const json& declared) const {
	shown.window->setTitle(declared.value("title", std::string("AffrescoUI")));
	// A window whose screen names no background is black, like an unlit display: the engine assumes no theme colour
	const auto background = declared.find("background");
	shown.window->root().setColor(
	    background == declared.end() ? colors::black : engine_.document.color(*background, "windows.background"));
	shown.view->showNamed(engine_.looks.images(), declared.value("image", std::string()));
}

void SecondWindows::runHandler(const std::string& name, const char* key) {
	const json* declared = entry(name);
	if(!declared || !declared->contains(key) || !engine_.window) return;
	engine_.runner.handle((*declared)[key], engine_.window->root(), {{"type", key}, {"window", name}}, *noVariables(),
	                      "windows." + name + "." + key);
}

void SecondWindows::watch() {
	if(watchTimer_ != 0 || !engine_.window) return;
	watchTimer_ = engine_.window->setTimer(watchMs, [this] {
		watchTimer_ = 0;
		bool open = false;
		for(auto& [name, shown] : shown_) {
			if(shown.open && shown.window && shown.window->shouldClose()) { // its own button closed it
				shown.window->setFullscreen(false);
				stopWatchingScreen(shown);
				shown.open = false;
				changed();
				runHandler(name, "onClose");
			}
			open = open || shown.open;
		}
		if(open) watch();
	});
}

void SecondWindows::watchScreen(Shown& shown) {
	shown.watchTimer = shown.window->setTimer(watchMs, [this, &shown] {
		if(engine_.window && engine_.window->shouldClose()) shown.window->setShouldClose(true);
		watchScreen(shown);
	});
}

void SecondWindows::stopWatchingScreen(Shown& shown) {
	if(shown.watchTimer == 0) return;
	shown.window->cancelTimer(shown.watchTimer);
	shown.watchTimer = 0;
}

void SecondWindows::changed() {
	engine_.document.markVariableChanged("windows");
	engine_.reconciler.requestStateUpdate();
}

} // namespace affresco::format
