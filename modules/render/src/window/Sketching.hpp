#pragma once

/// @file
/// Window::Sketching: the drawing Window::sketch() runs. Only what the window's seams need for now; the strokes, the
/// marks and what it draws come with the drawing itself.

#include "affresco/render/Window.hpp"

#include <cstdint>
#include <functional>
#include <optional>

namespace affresco {

/// The drawing under way: what it shows, and who gets it. Main thread only.
struct Window::Sketching {
	std::uint64_t id = 0;                              ///< See Window::sketch(); counted with the picks' ids.
	SketchOptions options{};                           ///< What it shows and where a place lands.
	std::function<void(std::optional<Sketch>)> done{}; ///< Gets what was drawn.
};

} // namespace affresco
