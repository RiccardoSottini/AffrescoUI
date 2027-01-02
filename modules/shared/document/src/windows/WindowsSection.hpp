#pragma once

/// @file
/// The "windows" section: the other windows a screen declares, checked. SecondWindows.hpp opens them.

#include "affresco/core/Json.hpp"

#include <cstddef>
#include <string>

namespace affresco::format {

/// The most windows a "windows" section declares.
inline constexpr std::size_t maxSecondWindows = 4;

/// Checks a "windows" section: at most four windows, each `name → {title, width, height, image, background,
/// fullscreen, keys, onClick, onClose}` (SectionType::validate).
/// @param section The section.
/// @param at Its place, for errors.
/// @throws DocumentError If something is wrong.
void checkWindowsSection(const json& section, const std::string& at);

} // namespace affresco::format
