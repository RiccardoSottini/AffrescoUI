#pragma once

/// @file
/// Contributions a window shows: its title, its native menu bar, and the `context` the keys are judged by.

#include "affresco/core/Json.hpp"

#include <cstddef>

namespace affresco::format {

struct ViewEngine;

/// The `context` variable: where the focus is, a chord in progress, and the nodes' own "context" keys.
/// @param engine The runtime.
/// @return The variable.
[[nodiscard]] json contextOf(ViewEngine& engine);

/// Shows a bound "window.title" on the window, when it differs.
/// @param engine The runtime.
void showWindowTitle(ViewEngine& engine);

/// Shows the window's native menu bar ("window.menuBar": menus of "menus", resolved like the `menus` variable),
/// if it changed since the last call. Errors are reported, and leave the bar as it was.
/// @param engine The runtime.
void showMenuBar(ViewEngine& engine);

/// Removes the window's native menu bar, whose items call into the runtime.
/// @param engine The runtime.
void hideMenuBar(ViewEngine& engine);

/// What the `keybindings` variable reads of the panels: which ones have an id and "keys", and what keys. The
/// same panels with the same keys give the same number, whatever order the records are in.
/// @param engine The runtime.
/// @return The number.
[[nodiscard]] std::size_t keysFingerprint(ViewEngine& engine);

/// Whether an overlay is shown, as the `context` variable says ("overlay").
/// @param engine The runtime.
/// @return true if one is.
[[nodiscard]] bool overlayShown(ViewEngine& engine);

} // namespace affresco::format
