#pragma once

/// @file
/// The launcher in a phone's browser as the mirror of an app that runs on the person's computer (web/device.html):
/// it draws the app itself, from what the computer sends, and sends back what the person does.

namespace host {

/// Runs the mirror for as long as the page is open: connects with the page's code or ticket (MirrorLink), opens the app
/// in the page's canvas once it arrives (affresco::DeviceMirror), and connects again when the connection is lost. Only
/// in the browser build, from a page that gives `Module.mirrorPage` (web/device.js).
/// @return Never while the page is open: the browser keeps it running.
int runMirror();

} // namespace host
