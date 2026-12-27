#pragma once

/// @file
/// SDL's keys, buttons and modifiers as the typed events have them (affresco/render/Input.hpp). Pure lookups, tested
/// without a window (tests/unit/sdl_platform.cpp).

#include "affresco/render/Input.hpp"

#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_scancode.h>

#include <cstdint>
#include <optional>

namespace affresco::platform::sdl {

/// The key at a place on the keyboard.
/// @param scancode SDL's code of the place.
/// @return The key, named after a US layout; Key::Unknown for one with no name here.
[[nodiscard]] Key keyOf(SDL_Scancode scancode) noexcept;

/// The modifiers held.
/// @param mods SDL's.
/// @return Them.
[[nodiscard]] Mods modsOf(SDL_Keymod mods) noexcept;

/// A mouse button.
/// @param button SDL's number.
/// @return The button, or std::nullopt for one past the eighth.
[[nodiscard]] std::optional<MouseButton> buttonOf(std::uint8_t button) noexcept;

} // namespace affresco::platform::sdl
