#pragma once

/// @file
/// Window::LayerMarking: the marks of the person's view of an app's layers (Window::setLayerMarks()), the corner
/// mark's words, a hatched outline over each overlap and the strip's line, and what draws them. It knows nothing of
/// layers: the host says what to mark.

#include "affresco/render/Label.hpp"
#include "affresco/render/Window.hpp"

#include <cstddef>
#include <memory>
#include <vector>

namespace affresco {

/// The layer marks a window draws above its app, while there are any (Window::setLayerMarks()). Main thread only.
struct Window::LayerMarking {
	LayerMarks marks{};                ///< What to mark.
	std::unique_ptr<Label> corner{};   ///< The corner mark, while marks.corner has words.
	std::unique_ptr<Label> line{};     ///< The strip's line, while marks.toolbox has words; shown with the strip.
	std::unique_ptr<Panel> outlines{}; ///< The outlines' container, the window's size, while there are overlaps.
	std::vector<Panel*> pool{};        ///< The outlines made so far, in outlines; those past shown are hidden.
	std::size_t shown = 0;             ///< How many outlines show.
	Rect cornerArea{};                 ///< Where the corner mark was laid out; empty while it isn't.
	bool pressed = false;              ///< A left press began on the corner mark, not let go yet.
};

} // namespace affresco
