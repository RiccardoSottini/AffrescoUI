#pragma once

/// @file
/// Window::Touching: the fingers on a window between two touches: the gesture under way, what it scrolls or zooms,
/// and what goes on once it ends.

#include "affresco/render/Panel.hpp"
#include "affresco/render/Window.hpp"

#include "touch/Gestures.hpp"

#include <cstdint>
#include <optional>

namespace affresco {

/// The gesture under way in a window, and what it left going on. Its panels are dropped when they are destroyed
/// (Window::forgetInTouch()).
struct Window::Touching {
	/// Where text went when it was last brought into view, to do it again only when that changes: scrolling by hand
	/// must be able to leave it.
	struct Kept {
		const Panel* panel = nullptr; ///< The panel with the focus; only compared.
		Rect entry{};                 ///< Where its text goes, from its own corner.
		SafeArea area{};              ///< What the device covered.

		/// Equal when every member is equal.
		friend bool operator==(const Kept&, const Kept&) = default;
	};

	detail::GestureRecogniser fingers{}; ///< Tells the gestures.
	std::uint64_t holdTimer = 0;         ///< Runs when a finger has rested for a long press, or 0.
	bool stopped = false; ///< The first finger stopped a scroll that was going on: its tap or its rest is no other.
	bool tapped = false;  ///< The touch being delivered tapped: see Window::settleTap().
	Vec2 reached{};       ///< How far the thin part a finger took hold of is from it.
	std::uint64_t gesture = 0;    ///< Counts the gestures (Panel::panContent()).
	Vec2 start{};                 ///< Where the finger that pans landed, or the middle of two that do.
	Vec2 at{};                    ///< Where the finger that moved last is.
	Panel* panned = nullptr;      ///< The panel under start, which hears the scroll.
	Panel* walked = nullptr;      ///< The panel being offered a pan; nullptr once destroyed by it.
	Panel* pinched = nullptr;     ///< The panel two fingers zoom, or nullptr.
	Panel* scrolled = nullptr;    ///< The panel whose scroll bars show, or nullptr.
	std::uint64_t barTimer = 0;   ///< Hides them, or 0.
	detail::Glide gliding{};      ///< The pan that goes on.
	std::uint64_t glideTimer = 0; ///< Runs its next step, or 0.
	std::optional<Kept> kept{};   ///< See Kept.
};

} // namespace affresco
