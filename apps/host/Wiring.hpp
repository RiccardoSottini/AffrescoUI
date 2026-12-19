#pragma once

/// @file
/// The host's side of the Toolbox's Wire (Window::setWiring()): what a wire the person draws between two parts can
/// do, from the screen's catalogue (Screen::wireAt()), the choice landing as their gesture (Screen::sculpt()) or
/// telling them why it didn't (refused, or a request they may hand to the app's assistant), and the wires there are,
/// drawn while Sculpt or Wire is on (Screen::wireLinks()).

#include "affresco/Screen.hpp"
#include "affresco/render/Window.hpp"

/// Gives a window's Wire tool its screen while it lives; takes it back when destroyed, so it must go before the
/// screen.
class Wiring {
public:
	/// Gives the window its screen's wires.
	/// @param screen The app's screen.
	/// @param window Its window; must outlive this.
	Wiring(affresco::Screen& screen, affresco::Window& window);
	/// Takes the screen's wires back from the window.
	~Wiring();
	Wiring(const Wiring&) = delete;            ///< One per window.
	Wiring& operator=(const Wiring&) = delete; ///< One per window.

private:
	affresco::Window& window_; ///< The window.
};
