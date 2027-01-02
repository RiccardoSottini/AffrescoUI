/// @file
/// The SDL 3 platform, the windowing system of iOS and Android: it starts SDL's video, gives its events to the windows
/// (platform/sdl/SdlWindow.cpp), and waits for them without a busy loop, through a stay in the background too. What SDL
/// doesn't tell of a phone's system comes from platform/sdl/SdlSystem.hpp. These files are the only ones of the
/// render module that call SDL.

#include "platform/sdl/SdlPlatform.hpp"

#include "affresco/core/Log.hpp"
#include "affresco/render/Window.hpp"
#include "platform/sdl/SdlSystem.hpp"
#include "platform/sdl/SdlWindow.hpp"

#define SDL_MAIN_HANDLED // only its SDL_SetMainReady(): the program's main() is its own
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_main.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <deque>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::platform {

namespace {

using sdl::LoopState;
using sdl::SdlWindow;

constexpr double keyboardStarts = 3.0;  ///< Seconds an on-screen keyboard takes to begin to come or go, at most.
constexpr double keyboardSettles = 0.6; ///< Seconds it moves for from then on, at most.
constexpr double keyboardLook = 0.05;   ///< Seconds between two looks at what it covers meanwhile.

/// The hints the platform works by; SDL reads some of them as it starts.
/// @param options How it starts.
void setHints(const SdlOptions& options) {
	// Fingers are fingers, and a mouse is a mouse: the Window makes of a touch what it means
	SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
	SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
	SDL_SetHint(SDL_HINT_PEN_MOUSE_EVENTS, "0");
	SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0"); // the Application counts its windows itself
	SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");        // Ctrl+C stays the program's
	SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");  // PlatformEvents::back says it
	if(options.hiddenWindows) SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1"); // no Dock icon
}

/// Whether a text is a link of a scheme.
/// @param text The text.
/// @param scheme The scheme, in lower case; empty for none.
/// @return Whether it begins with it and ":", in any case.
bool hasScheme(std::string_view text, std::string_view scheme) {
	if(scheme.empty() || text.size() <= scheme.size() || text[scheme.size()] != ':') return false;
	return std::ranges::equal(text.substr(0, scheme.size()), scheme, [](char given, char wanted) {
		return (given >= 'A' && given <= 'Z' ? static_cast<char>(given - 'A' + 'a') : given) == wanted;
	});
}

/// SDL's video, started for as long as it lives.
class SdlPlatform final : public Platform {
public:
	/// Starts SDL's video.
	/// @param options How.
	/// @throws std::runtime_error If it can't start.
	explicit SdlPlatform(SdlOptions options) {
		setHints(options);
		loop_.options = std::move(options);
		loop_.wake = [this] { wake(); };
		SDL_SetMainReady(); // the program has its own main(), or the one SDL's header gives it
		if(!SDL_InitSubSystem(SDL_INIT_VIDEO))
			throw std::runtime_error(std::string("AffrescoUI: could not start SDL: ") + SDL_GetError());
		SDL_EnableScreenSaver(); // SDL keeps the display on, as games want
		ownEvents_ = SDL_RegisterEvents(2);
		SDL_AddEventWatch(watched, this);
		watch_ = sdl::system::watch({[this] { ++appearanceChanges_; }, [this] { keyboardMoves(); },
		                             [this](std::string text) { composing(std::move(text)); }});
	}
	/// Stops SDL's video; every window must be gone.
	~SdlPlatform() override {
		watch_.reset(); // nothing announced after SDL stops
		SDL_RemoveEventWatch(watched, this);
		SDL_QuitSubSystem(SDL_INIT_VIDEO);
	}

	SdlPlatform(const SdlPlatform&) = delete;
	SdlPlatform& operator=(const SdlPlatform&) = delete;
	SdlPlatform(SdlPlatform&&) = delete;
	SdlPlatform& operator=(SdlPlatform&&) = delete;

	[[nodiscard]] std::unique_ptr<NativeWindow> createWindow(const std::string& title, int width, int height) override {
		return std::make_unique<SdlWindow>(title, width, height, nullptr, WindowOptions{}, loop_);
	}
	[[nodiscard]] std::unique_ptr<NativeWindow> createSharedWindow(const std::string& title, int width, int height,
	                                                               void* sharing,
	                                                               const WindowOptions& options) override {
		const auto other = std::ranges::find(loop_.windows, sharing, &SdlWindow::handle);
		if(other != loop_.windows.end()) (*other)->makeCurrent(); // SDL shares with the current context
		return std::make_unique<SdlWindow>(title, width, height, static_cast<SDL_Window*>(sharing), options, loop_);
	}

	void waitEvents(std::optional<double> timeoutSeconds) override;
	void wake() override;

	[[nodiscard]] ColorScheme colorScheme() const override {
		return SDL_GetSystemTheme() == SDL_SYSTEM_THEME_DARK ? ColorScheme::Dark : ColorScheme::Light;
	}
	[[nodiscard]] bool reducedMotion() const override { return sdl::system::reducedMotion(); }
	[[nodiscard]] bool reducedTransparency() const override { return sdl::system::reducedTransparency(); }
	[[nodiscard]] std::uint64_t eventsDelivered() const noexcept override { return loop_.events; }
	[[nodiscard]] std::optional<std::uint64_t> appearanceChanges() const noexcept override {
		return appearanceChanges_;
	}
	[[nodiscard]] std::uint64_t contextsLost() const noexcept override { return contextsLost_; }
	void listen(PlatformEvents events) override { events_ = std::move(events); }
	void setLinkScheme(std::string scheme) override { scheme_ = std::move(scheme); }

private:
	/// Sees every event as it is queued, on the thread that queues it: what can't wait for the event loop is done here.
	/// @param platform The platform.
	/// @param event The event.
	/// @return true; SDL ignores it.
	static bool SDLCALL watched(void* platform, SDL_Event* event);
	/// Delivers the events that are queued.
	/// @return Whether there was one.
	bool drain();
	/// Sleeps until an event is queued, or a time has passed.
	/// @param seconds The time, or std::nullopt for as long as it takes.
	void sleep(std::optional<double> seconds);
	/// Does what an event asks for.
	/// @param event The event.
	void dispatch(const SDL_Event& event);
	/// Does what an event about the program, not a window, asks for.
	/// @param event The event.
	/// @return Whether it was that kind of event.
	bool dispatchProgram(const SDL_Event& event);
	/// Does what an event of a drop, or of a link opened, asks for.
	/// @param event The event.
	/// @return Whether it was that kind of event.
	bool dispatchDrop(const SDL_Event& event);
	/// The system put the program in the background.
	void enterBackground();
	/// The program is back from the background.
	void enterForeground();
	/// The program ends: its windows close, whatever their listeners say if the system won't wait.
	void quit();
	/// What the on-screen keyboard covers changes from now on, for a moment.
	/// @param seconds For how long.
	void keyboardMoves(double seconds = keyboardStarts) {
		settlesAt_ = SDL_GetTicksNS() + static_cast<std::uint64_t>(seconds * 1e9);
	}
	/// Queues what an input method composes, so that it is shown in its turn among SDL's events.
	/// @param text All of it.
	void composing(std::string text);
	/// The window an event is about: the latest for one that names none.
	/// @param event The event.
	/// @return It, or nullptr if it is gone.
	[[nodiscard]] SdlWindow* windowOf(const SDL_Event& event) const;

	LoopState loop_;                            ///< Shared with the windows, which it outlives.
	PlatformEvents events_;                     ///< See listen().
	std::string scheme_;                        ///< See setLinkScheme().
	std::unique_ptr<sdl::system::Watch> watch_; ///< The system's announcements, or nullptr if SDL's are all.
	std::uint32_t ownEvents_ = 0;               ///< Its event that wakes the loop; the next is composing()'s.
	std::atomic<bool> wakeQueued_ = false;      ///< An event that wakes the loop is queued.
	std::atomic<bool> sleeping_ = false;        ///< Inside sleep(), or about to be.
	std::atomic<bool> returning_ = false;       ///< The system brought it back, and the wait hasn't seen it yet.
	bool background_ = false;                   ///< In the background: nothing runs until it is back.
	std::vector<std::string> dropping_;         ///< The files of the drop under way.
	std::deque<std::string> compositions_;      ///< The texts of the composing() events queued.
	std::uint64_t settlesAt_ = 0;               ///< When the on-screen keyboard has settled, by SDL_GetTicksNS().
	std::uint64_t appearanceChanges_ = 0;       ///< See appearanceChanges().
	std::uint64_t contextsLost_ = 0;            ///< See contextsLost().
};

/* Waiting */

// In the background the wait goes on, whatever comes: no timer runs and nothing is drawn, which iOS would end the
// program for. While an on-screen keyboard comes or goes it wakes now and then to look, as not every system says
// what it covers.
void SdlPlatform::waitEvents(std::optional<double> timeoutSeconds) {
	const std::uint64_t start = SDL_GetTicksNS();
	loop_.waiting = true;
	for(bool came = false;;) {
		came = drain() || came;
		if(returning_.exchange(false)) enterForeground();
		if(came && !background_) break;
		const std::uint64_t now = SDL_GetTicksNS();
		std::optional<double> left;
		if(timeoutSeconds && !background_) left = *timeoutSeconds - static_cast<double>(now - start) / 1e9;
		if(left && *left <= 0.0) break;
		if(now < settlesAt_ && !background_) {
			left = std::min(left.value_or(keyboardLook), keyboardLook);
			for(SdlWindow* window : loop_.windows) came = window->updateSafeArea() || came;
			if(came) {
				keyboardMoves(keyboardSettles);
				break;
			}
		}
		sleep(left);
	}
	loop_.waiting = false;
}

void SdlPlatform::sleep(std::optional<double> seconds) {
	sleeping_ = true; // from here on, watched() ends the system's own wait
	if(!SDL_HasEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST) && !sdl::system::wait(seconds)) {
		constexpr double longest = 3600.0 * 24.0;
		// Whole milliseconds, rounded up: waking early would turn the loop for nothing
		const auto milliseconds = [&] { return static_cast<Sint32>(std::ceil(std::min(*seconds, longest) * 1000.0)); };
		SDL_WaitEventTimeout(nullptr, seconds ? milliseconds() : -1);
	}
	sleeping_ = false;
}

bool SdlPlatform::drain() {
	bool came = false;
	for(SDL_Event event; SDL_PollEvent(&event); came = true) dispatch(event);
	for(SdlWindow* window : loop_.windows) window->settle();
	return came;
}

void SdlPlatform::wake() {
	if(wakeQueued_.exchange(true)) return;
	SDL_Event event{};
	event.type = ownEvents_;
	SDL_PushEvent(&event);
}

bool SDLCALL SdlPlatform::watched(void* platform, SDL_Event* event) {
	auto& self = *static_cast<SdlPlatform*>(platform);
	if(self.sleeping_) sdl::system::wake();
	switch(event->type) {
	case SDL_EVENT_DID_ENTER_BACKGROUND: // suspended as soon as the system has heard back
	case SDL_EVENT_TERMINATING:
		self.enterBackground();
		break;
	case SDL_EVENT_DID_ENTER_FOREGROUND: // said here only, never queued: the wait sees to it once it has its turn
		self.returning_ = true;
		self.wake();
		break;
	case SDL_EVENT_WINDOW_EXPOSED: // data1: the event loop is blocked while the person resizes the window
		if(event->window.data1 != 0 && !self.background_ && SDL_IsMainThread())
			if(SdlWindow* window = self.windowOf(*event)) window->redrawNow();
		break;
	default:
		break;
	}
	return true;
}

/* What the events mean */

void SdlPlatform::dispatch(const SDL_Event& event) {
	if(event.type == ownEvents_) {
		wakeQueued_ = false;
		return;
	}
	if(event.type == ownEvents_ + 1) {
		const std::string text = std::exchange(compositions_.front(), {});
		compositions_.pop_front();
		if(!loop_.windows.empty()) loop_.windows.back()->compose(text);
		return;
	}
	if(dispatchProgram(event) || dispatchDrop(event)) return;
	if(SdlWindow* window = windowOf(event)) window->deliver(event);
}

bool SdlPlatform::dispatchProgram(const SDL_Event& event) {
	switch(event.type) {
	case SDL_EVENT_QUIT:
		quit();
		return true;
	case SDL_EVENT_SYSTEM_THEME_CHANGED:
		++appearanceChanges_;
		return true;
	case SDL_EVENT_RENDER_DEVICE_RESET: // Android threw the context away, and SDL made another
		if(SdlWindow* window = windowOf(event)) window->adoptContext();
		++contextsLost_;
		return true;
	case SDL_EVENT_SCREEN_KEYBOARD_SHOWN:
	case SDL_EVENT_SCREEN_KEYBOARD_HIDDEN:
		keyboardMoves();
		return false; // and the window's
	case SDL_EVENT_KEY_DOWN:
	case SDL_EVENT_KEY_UP:
		if(event.key.scancode != SDL_SCANCODE_AC_BACK) return false;
		if(event.key.down && !event.key.repeat && events_.back) events_.back();
		return true;
	default:
		return false;
	}
}

bool SdlPlatform::dispatchDrop(const SDL_Event& event) {
	switch(event.type) {
	case SDL_EVENT_DROP_FILE:
	case SDL_EVENT_DROP_TEXT: {
		std::string dropped = event.drop.data ? event.drop.data : "";
		if(hasScheme(dropped, scheme_)) {
			if(events_.link) events_.link(std::move(dropped));
		} else if(event.type == SDL_EVENT_DROP_FILE) dropping_.push_back(std::move(dropped));
		return true;
	}
	case SDL_EVENT_DROP_COMPLETE: {
		std::vector<std::string> paths = std::exchange(dropping_, {});
		if(SdlWindow* window = windowOf(event)) window->dropFiles(std::move(paths));
		return true;
	}
	default:
		return false;
	}
}

SdlWindow* SdlPlatform::windowOf(const SDL_Event& event) const {
	SDL_Window* native = SDL_GetWindowFromEvent(&event);
	const auto found = std::ranges::find(loop_.windows, static_cast<void*>(native), &SdlWindow::handle);
	if(found != loop_.windows.end()) return *found;
	const bool names = event.type >= SDL_EVENT_WINDOW_FIRST && event.type <= SDL_EVENT_WINDOW_LAST;
	return names || loop_.windows.empty() ? nullptr : loop_.windows.back();
}

void SdlPlatform::composing(std::string text) {
	compositions_.push_back(std::move(text));
	SDL_Event event{};
	event.type = ownEvents_ + 1;
	if(!SDL_PushEvent(&event)) compositions_.pop_back();
}

void SdlPlatform::enterBackground() {
	returning_ = false;
	if(std::exchange(background_, true)) return;
	if(events_.background) events_.background();
}

void SdlPlatform::enterForeground() {
	if(!std::exchange(background_, false)) return; // it opens
	++appearanceChanges_;                          // the person may have been in the system's settings
	for(SdlWindow* window : loop_.windows) window->returned();
	if(events_.foreground) events_.foreground();
}

void SdlPlatform::quit() {
	const bool ending = std::exchange(background_, false);
	for(SdlWindow* window : std::vector(loop_.windows)) window->requestClose(ending);
}

} // namespace

std::unique_ptr<Platform> createSdlPlatform(SdlOptions options) {
	return std::make_unique<SdlPlatform>(std::move(options));
}

std::unique_ptr<Platform> createPlatform(bool hiddenWindows) {
	SdlOptions options;
	options.hiddenWindows = hiddenWindows;
	return createSdlPlatform(std::move(options));
}

} // namespace affresco::platform
