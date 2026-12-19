#pragma once

/// @file
/// Window::Wiring: what the window keeps for the Toolbox's Wire (Window::setWiring()): the app's handlers, the line
/// the person is drawing, and the layer that draws it and the wires there are. Main thread only.

#include "affresco/render/Window.hpp"

#include <memory>
#include <vector>

namespace affresco {

/// The wires and the line being drawn (Window::setWiring()).
struct Window::Wiring {
	WireHandlers handlers{};        ///< The app's side.
	const Panel* from = nullptr;    ///< The part the line being drawn starts at, or nullptr while none is drawn.
	Vec2 end{};                     ///< Where the line being drawn ends now: the pointer, in window coordinates.
	std::unique_ptr<Panel> layer{}; ///< Holds the lines' segments; created when the first is drawn.
	std::vector<Panel*> segments{}; ///< The layer's children, reused from layout to layout; extra ones hidden.
	bool shown = false;             ///< The layer was drawn in the last layout.
};

} // namespace affresco
