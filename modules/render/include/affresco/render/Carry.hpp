#pragma once

/// @file
/// Carry: a part with momentum (Panel::setMomentum()) carried by a drag. It trails the pointer on a spring, as a
/// picture only (layout and hit-testing never see it), and a flick at the release projects where it lands.

#include "affresco/render/Geometry.hpp"

#include <cstdint>
#include <memory>
#include <optional>

namespace affresco {

class Panel;
class Window;

/// Where a carried part lands when it is let go (Carry::release()).
struct CarryLanding {
	Vec2 point{};       ///< Where it lands, in window units: the pointer, or for a flick its projection.
	Vec2 velocity{};    ///< How fast the pointer moved at the release, in window units per second.
	bool flick = false; ///< Whether it was thrown: released faster than a flick's speed, so point is projected.
};

/// What a window's Carry did since its statistics were last reset: the tests' exact proof.
struct CarryStatistics {
	std::uint64_t carries = 0; ///< Carries started (Carry::start()).
	std::uint64_t steps = 0;   ///< Fixed steps of the spring taken while a part trailed the pointer.
	std::uint64_t flicks = 0;  ///< Releases that were flicks.
	std::uint64_t frames = 0;  ///< Frames requested while a carried part moved.
};

/// A window's carry (Window::carry()): while a part with momentum is dragged, its presentation follows the pointer
/// through a spring stepped at a fixed rate on the window's clock; at the release, the pointer's last samples give
/// its velocity and, for a flick, where it lands. It requests frames only while the part moves. With reduced motion
/// the part follows the pointer exactly. A part without momentum is never carried: its drag is the format's alone.
///
/// It knows parts and points, never drop targets: whoever drives it (the format's drag and drop) finds the target
/// at the point release() returns. Letting go (release(), cancel()) captures a morph (MorphCause::Drop) with the
/// part where it is drawn, so it flies from there to wherever the next layout puts it: its place, or the place the
/// drop gave it when the drop's change follows the release before that layout. Every time is the window's clock.
///
/// Belongs to one Window and runs on its thread (the main thread).
class Carry {
public:
	/// Creates the carry of a window, carrying nothing.
	/// @param window The window; it owns the carry, which never outlives it.
	explicit Carry(Window& window);
	/// Stops its timer. The window's tree goes first (Window's members), so a part carried was let go then (forget()).
	~Carry();

	Carry(const Carry&) = delete;
	Carry& operator=(const Carry&) = delete;
	Carry(Carry&&) = delete;
	Carry& operator=(Carry&&) = delete;

	/// Starts carrying a part, at the pointer's press: lifted from where it is drawn (a morph's offset included) and
	/// drawn above the rest. A part without momentum, or a second start while one is carried, does nothing.
	/// @param part The part, in the window's tree; the carry lets it go when it leaves the tree.
	/// @param pointer Where the pointer is, in window units.
	void start(Panel& part, Vec2 pointer);
	/// Moves the pointer that carries the part; does nothing while nothing is carried.
	/// @param pointer Where it is now, in window units.
	void move(Vec2 pointer);
	/// Lets the part go where the pointer is released; it flies from where it is drawn to its place (a morph). A
	/// drop's change that gives it another place comes after the release, before the next layout.
	/// @param pointer Where it is released, in window units; not finite: where it last moved.
	/// @return Where the part lands, measured with reduced motion too; std::nullopt when nothing was carried.
	[[nodiscard]] std::optional<CarryLanding> release(Vec2 pointer);
	/// Lets the part go without a landing: it flies back to its place, on its spring (an Escape, a lost pointer).
	void cancel();

	/// Draws the part carried where the carry has it again, after something moved its place under it: a layout pass,
	/// a morph's frame of its ancestors (Window and Morph call it after each).
	void refresh();
	/// Lets go of the part carried, with no morph, when it or one of its ancestors leaves the window's tree (Window
	/// calls it for each panel that leaves, from Panel's destructor too).
	/// @param panel The panel leaving; still whole, as its ancestors are.
	void forget(const Panel& panel) noexcept;

	/// Whether a part is carried now.
	[[nodiscard]] bool carrying() const noexcept;
	/// The part carried now.
	/// @return It, or nullptr when nothing is carried.
	[[nodiscard]] const Panel* part() const noexcept;

	/// What the carry did since the statistics were last reset.
	[[nodiscard]] const CarryStatistics& statistics() const noexcept;
	/// Sets every counter of statistics() to 0.
	void resetStatistics() noexcept;

private:
	struct Impl;                 ///< Its state (src/physics/).
	std::unique_ptr<Impl> impl_; ///< Never null.
};

} // namespace affresco
