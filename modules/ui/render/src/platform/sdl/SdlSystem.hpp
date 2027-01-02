#pragma once

/// @file
/// platform::sdl::system: what SDL doesn't tell of a phone's system, or not as the event loop needs it, asked of the
/// system itself. One file per system: SdlSystemIos.mm, SdlSystemAndroid.cpp, and SdlSystemNone.cpp for a desktop.
/// Main thread only, except wake().

#include "affresco/render/Touch.hpp"

#include <SDL3/SDL_video.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace affresco::platform::sdl::system {

/// What the system announces. Called on the main thread, while the event loop waits.
struct WatchEvents {
	std::function<void()> appearance;           ///< reducedMotion() or reducedTransparency() may have changed.
	std::function<void()> keyboard;             ///< What the on-screen keyboard covers is about to change.
	std::function<void(std::string)> composing; ///< An input method's composition changed; empty when it ended.
};

/// The system's announcements, while it lives.
class Watch {
public:
	virtual ~Watch() = default;

	Watch() = default;
	Watch(const Watch&) = delete;
	Watch& operator=(const Watch&) = delete;
	Watch(Watch&&) = delete;
	Watch& operator=(Watch&&) = delete;
};

/// Listens to the system.
/// @param events What to call.
/// @return The announcements, or nullptr where SDL's events tell everything there is.
[[nodiscard]] std::unique_ptr<Watch> watch(WatchEvents events);

/// Whether the system asks for less motion now.
[[nodiscard]] bool reducedMotion();
/// Whether the system asks for less transparency now.
[[nodiscard]] bool reducedTransparency();

/// What the system covers of a window now: its bars, a cutout, and the on-screen keyboard.
/// @param window The window.
/// @return How far from each edge, in SDL's window coordinates, or std::nullopt to take SDL_GetWindowSafeArea(), which
/// has no keyboard in it.
[[nodiscard]] std::optional<SafeArea> covered(SDL_Window* window);

/// Tells the system's side of a window that SDL is about to destroy it, before SDL_DestroyWindow().
/// @param window The window.
void leave(SDL_Window* window);

/// Tells the input method that the text it helped to type is no longer the one being typed: another field has the
/// focus.
bool forgetText();

/// Sleeps until the system has something for the program, or wake() is called.
/// @param timeoutSeconds The longest sleep, or std::nullopt for as long as it takes.
/// @return Whether it did: false where SDL_WaitEventTimeout() sleeps well enough.
[[nodiscard]] bool wait(std::optional<double> timeoutSeconds);
/// Ends a wait(), or the next one if none is under way. Any thread.
void wake();

} // namespace affresco::platform::sdl::system
