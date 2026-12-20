#pragma once

/// @file
/// Window::Framing: the frame a host draws around a part cut out of an app (Window::setFrame()), and
/// detail::FrameBar, the bar it shows across the window's top. It knows nothing of parts or apps: what its controls
/// do is what FrameOptions says.

#include "affresco/render/Label.hpp"
#include "affresco/render/Window.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <utility>

namespace affresco {

namespace detail {

/// A control on the frame's bar.
enum class FrameControl : std::uint8_t {
	Grip,  ///< The icon and the title: dragging it moves the window.
	Pin,   ///< The pin toggle: keeps the window on top or not.
	Open,  ///< "Open the app".
	Close, ///< Close.
};

/// The frame's bar: the grip (the app's icon and the part's name), then the pin toggle, "Open the app" and Close at
/// the right, each only with a callback. The window lays it out after the Toolbox and draws it; only the window's own
/// input handling hits it. Main thread only.
class FrameBar final : public Panel {
public:
	/// Makes the bar and its controls.
	/// @param options What it shows: a control whose callback is empty isn't made.
	explicit FrameBar(const FrameOptions& options);
	/// Sizes the bar and places its controls, across the top of a window; the window lays it out next.
	/// @param window The window's size.
	/// @return Where the bar goes, in window coordinates.
	Rect place(Vec2 window);
	/// Shows whether the window is kept on top, on the pin toggle.
	/// @param pinned Whether it is.
	void markPinned(bool pinned);
	/// The control a panel is, or holds the panel.
	/// @param panel The panel, or nullptr.
	/// @return The control, or nothing.
	[[nodiscard]] std::optional<FrameControl> controlOf(const Panel* panel) const noexcept;

private:
	Label* grip_ = nullptr;  ///< The icon and the title; a child.
	Label* pin_ = nullptr;   ///< The pin toggle, or nullptr; a child.
	Label* open_ = nullptr;  ///< "Open the app", or nullptr; a child.
	Label* close_ = nullptr; ///< Close, or nullptr; a child.
};

} // namespace detail

/// The frame (Window::setFrame()): what it shows and does, its bar, and the press, the drag and the key on their
/// way. Main thread only.
struct Window::Framing {
	FrameOptions options{};                          ///< What it shows and what its controls do.
	std::unique_ptr<detail::FrameBar> bar{};         ///< The bar.
	Rect area{};                                     ///< Where the bar was laid out; empty while the pick layer hides.
	bool pinned = false;                             ///< Whether the pin toggle shows the window on top.
	bool pressed = false;                            ///< A left press began on the bar, not let go yet.
	std::optional<detail::FrameControl> pressedOn{}; ///< The control that press began on, if any.
	bool dragging = false;                           ///< The grip is being dragged: the window follows the pointer.
	Vec2 grabbedAt{};                                ///< Where the pointer took the grip, in window coordinates.
	std::optional<Key> heldKey{};                    ///< A key the frame took on its press, until let go.

	/// The control of the bar at a point.
	/// @param at The point, in window coordinates.
	/// @param over Whether it is over the bar.
	/// @return The control, or std::nullopt when it isn't over one.
	[[nodiscard]] std::optional<detail::FrameControl> controlAt(Vec2 at, bool over) const {
		return over ? bar->controlOf(bar->hitTest(at)) : std::nullopt;
	}
	/// Takes a left press on the bar: on the grip, the person's own press starts dragging the window.
	/// @param on The control it is on, if any.
	/// @param at Where, in window coordinates.
	/// @param personsOwn Whether the press is the person's own (Window::routingOwnPress()).
	void press(std::optional<detail::FrameControl> on, Vec2 at, bool personsOwn) {
		pressed = true;
		pressedOn = on;
		dragging = on == detail::FrameControl::Grip && personsOwn;
		grabbedAt = at;
	}
	/// Ends the press on a release: the control it clicked, the one it began on if it ends there too.
	/// @param on The control the release is on, if any.
	/// @return The control clicked, or std::nullopt.
	[[nodiscard]] std::optional<detail::FrameControl> releasedOn(std::optional<detail::FrameControl> on) {
		const std::optional<detail::FrameControl> began = std::exchange(pressedOn, std::nullopt);
		return began && on == began ? began : std::nullopt;
	}
	/// Runs a control the person clicked: the pin toggles whether the window stays on top and tells FrameOptions::pin;
	/// the others call their callback. Each callback is a copy, called last: it may take the frame away.
	/// @param control The control.
	/// @param window The window it frames.
	void run(detail::FrameControl control, Window& window) const;
};

} // namespace affresco
