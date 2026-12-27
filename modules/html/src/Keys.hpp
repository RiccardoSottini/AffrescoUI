#pragma once

/// @file
/// html: the browser's names of keys.

#include "affresco/render/Input.hpp"

#include <string_view>

namespace affresco::html {

/// The key a KeyboardEvent's `code` names: a place on the keyboard, whatever the layout.
/// @param code The code ("KeyA", "ArrowLeft").
/// @return The key; Key::Unknown for another.
[[nodiscard]] Key keyOf(std::string_view code) noexcept;

} // namespace affresco::html
