#pragma once

/// @file
/// What an app that runs on another computer may do on this device (DeviceMirror): everything the app does, and
/// nothing of this device's own. The same for a phone's page, the player and a window of the launcher.

#include <affresco/affresco.hpp>

namespace host {

/// Gives a screen that arrived what a mirror may have, which is nothing of this device's own: no dialog on its files,
/// no window beside its own, no channel to its programs. What only the home's program draws shows as a plain panel.
/// @param screen The screen, before its window (DeviceMirror::Opened).
inline void limitMirrored(affresco::Screen& screen) {
	screen.setPlaceholderTypes(true);
	screen.allowFileDialogs(false);
	screen.allowOtherWindows(false);
	screen.allowChannels(false);
}

/// Offers none of the Toolbox's tools in a mirror's window: they change or keep what is the home's.
/// @param window The window.
inline void limitMirrored(affresco::Window& window) {
	for(const affresco::Tool tool : {affresco::Tool::Ask, affresco::Tool::Sculpt, affresco::Tool::Lens,
	                                 affresco::Tool::Forms, affresco::Tool::Draw, affresco::Tool::Style})
		window.setToolOffered(tool, false);
}

} // namespace host
