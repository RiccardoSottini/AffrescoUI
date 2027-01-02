#pragma once

/// @file
/// The host's own chords, which an app's bindings win over.

#include <affresco/affresco.hpp>

namespace host {

/// Whether the person's command key is held: Cmd on macOS, Ctrl elsewhere.
/// @param mods The modifiers.
/// @return true if it is.
[[nodiscard]] inline bool commandHeld(const affresco::Mods& mods) {
#ifdef __APPLE__
	return mods.super();
#else
	return mods.control();
#endif
}

/// Whether a key is Mod+Shift+Y pressed, which leads to an app's other devices: "Open on another device" where it runs
/// (Devices), and the way back to that computer where it is joined (Joined).
/// @param event The key.
/// @return true if it is.
[[nodiscard]] inline bool devicesChord(const affresco::KeyEvent& event) {
	return event.key == affresco::Key::Y && event.action == affresco::Action::Press && commandHeld(event.mods) &&
	       event.mods.shift();
}

} // namespace host
