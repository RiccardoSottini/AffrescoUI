#pragma once

/// @file
/// Carry: a part with a weight (Panel::setWeight()) carried by a drag. It trails the pointer on a spring, as a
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

/// A window's carry (Window::carry()): while a part with a weight is dragged, its presentation follows the pointer
/// through a spring stepped at a fixed rate on the window's clock; at the release, the pointer's last samples give
/// its velocity and, for a flick, where it lands. It requests frames only while the part moves. With reduced motion
/// the part follows the pointer exactly. A part without a weight is never carried: its drag is the format's alone.
///
/// Belongs to one Window and runs on its thread (the main thread).
class Carry {
public:
	/// Creates the carry of a window, carrying nothing.
	/// @param window The window; it owns the carry, which never outlives it.
	explicit Carry(Window& window);
	/// Lets go of a part carried, as cancel() does.
	~Carry();

	Carry(const Carry&) = delete;
	Carry& operator=(const Carry&) = delete;
	Carry(Carry&&) = delete;
	Carry& operator=(Carry&&) = delete;

	/// Starts carrying a part, at the pointer's press. A part without a weight, or a second start while one is
	/// carried, does nothing.
	/// @param part The part, in the window's tree; the carry lets it go when it leaves the tree.
	/// @param pointer Where the pointer is, in window units.
	void start(Panel& part, Vec2 pointer);
	/// Moves the pointer that carries the part; does nothing while nothing is carried.
	/// @param pointer Where it is now, in window units.
	void move(Vec2 pointer);
	/// Lets the part go where the pointer is released.
	/// @param pointer Where it is released, in window units.
	/// @return Where the part lands, or std::nullopt when nothing was carried.
	[[nodiscard]] std::optional<CarryLanding> release(Vec2 pointer);
	/// Lets the part go without a landing: it springs back to its place (an Escape, a lost pointer).
	void cancel();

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
