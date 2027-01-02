#pragma once

/// @file
/// Key names and shortcuts, as documents write them ("cmd+shift+k") and as key events give them.

#include "Chords.hpp"

#include "affresco/render/Events.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace affresco::format {

/// A key's name for shortcuts: "a", "7", "enter", "escape", "up", "f5", ...
/// @param key The key.
/// @return Its name, or "" for keys without one.
[[nodiscard]] std::string keyName(Key key);

/// A key press as a shortcut, modifiers in a fixed order: "cmd+shift+k".
/// @param event The key event.
/// @return The shortcut, or "" for keys without a name (and lone modifiers).
[[nodiscard]] std::string shortcut(const KeyEvent& event);

/// The key press a shortcut names, the opposite of shortcut(): "ctrl+shift+k" is K with Control and Shift.
/// @param text The shortcut as written, one press ("Mod+K" or "Return"); a name that is a modifier alone or no key is
/// none.
/// @return The press, or std::nullopt if it names no key.
[[nodiscard]] std::optional<KeyEvent> keyPress(std::string_view text);

/// The character a press types on a US keyboard: a letter (capital with Shift), a digit, a space or a
/// punctuation mark (its shifted one with Shift). A press with Control, Alt or Cmd types nothing.
/// @param event The press.
/// @return The character, or 0 for none.
[[nodiscard]] char32_t typedBy(const KeyEvent& event) noexcept;

} // namespace affresco::format
