#pragma once

/// @file
/// Window::Listening: the microphone's mark Window::showListening() keeps up while the microphone is on, and what
/// ends it.

#include "affresco/render/Label.hpp"
#include "affresco/render/Window.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace affresco {

namespace detail {

/// What the mark draws: a red dot and the text beside it, on a dark pill at the window's top centre, above everything
/// a screen draws. It is never hit: the window lays it out after the tree, and hit tests never reach it.
class ListeningLayer final : public Panel {
public:
	/// Makes it.
	/// @param text What it says.
	explicit ListeningLayer(const std::string& text);

	/// Whether a window has the room for the mark, at least for its dot.
	/// @param width The window's width.
	/// @param height The window's height.
	/// @return true if it has.
	[[nodiscard]] static bool fits(int width, int height) noexcept;
	/// Places the pill at the top centre of a window: whole if it fits, else with the dot alone.
	/// @param top Where its top goes, in window units; higher up if there is no room below.
	/// @param window The window's size.
	void place(float top, Vec2 window);

private:
	Panel* pill_ = nullptr; ///< The dark background; a child, never null.
	Panel* dot_ = nullptr;  ///< The red dot; the pill's child, never null.
	Label* text_ = nullptr; ///< The text, a polite live region; the pill's child, never null.
};

} // namespace detail

/// The mark shown and what is listened for meanwhile. Main thread only.
struct Window::Listening {
	std::uint64_t id = 0;                          ///< See Window::showListening().
	ListeningMark mark;                            ///< What it says, and who hears its end.
	bool live = false;                             ///< The microphone is on (Window::listeningLive()).
	bool told = false;                             ///< The window ended it, and waits for the microphone to go off.
	std::optional<double> heldSince;               ///< When the press still held began it, in the clock's seconds.
	std::uint64_t graceTimer = 0;                  ///< Ends it if the focus doesn't come back, if running.
	std::unique_ptr<detail::ListeningLayer> layer; ///< What it draws.
};

} // namespace affresco
