#pragma once

/// @file
/// platform::WebTouch: touch in a browser: the fingers on the canvas, the on-screen keyboard, what covers the canvas's
/// edges and the kind of device, from the page's side (Touch.js) to a Window. Only the browser build compiles it.

#include "affresco/render/Touch.hpp"

namespace affresco {

class Window;

namespace platform {

/// Listens to the page for one window, from its construction to its destruction. Main thread only.
class WebTouch {
public:
	/// Starts listening, and tells the window its device and what covers it now.
	/// @param window The window, whose canvas is the program's; it outlives this object.
	explicit WebTouch(Window& window);
	/// Stops listening, and takes the field that shows the keyboard off the page.
	~WebTouch();
	WebTouch(const WebTouch&) = delete;
	WebTouch& operator=(const WebTouch&) = delete;
	WebTouch(WebTouch&&) = delete;
	WebTouch& operator=(WebTouch&&) = delete;

	/// Shows the on-screen keyboard: called while a touch is delivered, as browsers want.
	/// @param entry What it types; not TextEntry::None.
	void showKeyboard(TextEntry entry);
	/// Hides it.
	void hideKeyboard();

private:
	Window& window_; ///< See WebTouch().
};

} // namespace platform
} // namespace affresco
