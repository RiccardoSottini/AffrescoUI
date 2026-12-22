#pragma once

/// @file
/// Carry::Impl: the state of a window's carry (affresco/render/Carry.hpp): the part, where it is drawn, the spring it
/// trails the pointer on, and the pointer's last samples.

#include "affresco/render/Carry.hpp"
#include "physics/Spring.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace affresco {

namespace detail {

/// Where the pointer was, and when: what a release's velocity is measured from.
struct PointerSample {
	double seconds = 0.0; ///< The window's clock.
	Vec2 point{};         ///< Where it was, in window units.
};

} // namespace detail

/// What a window's Carry keeps between the calls. Main thread only.
struct Carry::Impl {
	static constexpr double stepSeconds = 1.0 / 240.0; ///< The spring's fixed step on the window's clock.
	static constexpr double tickMs = 16.0;             ///< The timer's period while the part moves: 60 frames a second.
	static constexpr double sampleSeconds = 0.08;      ///< A release's velocity: over the pointer's last 80 ms.
	static constexpr double stillSeconds = 0.04;       ///< No event for longer than this: the pointer stood still.
	static constexpr double flickSpeed = 900.0;        ///< Released faster than this (units per second): a flick.
	static constexpr double leastDeceleration = 2000.0; ///< How fast a flick slows at friction 0, in units/s².
	static constexpr double mostDeceleration = 8000.0;  ///< And at friction 1.
	static constexpr double settledDistance = 0.01;     ///< Nearer its target than this, in units: settled ...
	static constexpr double settledSpeed = 1.0;         ///< ... once slower than this, in units per second.
	static constexpr std::size_t sampleCount = 32U;     ///< The pointer's samples kept: the newest.

	/// Creates the state of a window's carry.
	/// @param owner The window; it owns the carry, which never outlives it.
	explicit Impl(Window& owner) noexcept : window(owner) {}
	/// Cancels the timer, whose task points here.
	~Impl();
	Impl(const Impl&) = delete;
	Impl& operator=(const Impl&) = delete;
	Impl(Impl&&) = delete;
	Impl& operator=(Impl&&) = delete;

	/// Lifts a part: from where it is drawn, in flight above the rest.
	/// @param carried The part, which has momentum.
	/// @param pointer Where the pointer is.
	void lift(Panel& carried, Vec2 pointer);
	/// Steps the spring to the last fixed step at or before the window's clock, towards the target it had.
	void advance() noexcept;
	/// Sets the part's presentation where it is drawn now.
	/// @return Whether it changed (a frame is then due).
	bool present() const;
	/// One tick of the timer: the spring stepped, the part drawn there, and the timer set again until it settles.
	void tick();
	/// Sets the timer for the next tick, if it isn't set.
	void arm();
	/// Cancels the timer.
	void disarm() noexcept;
	/// Lets go of the part.
	/// @param land true to capture a morph with it where it is drawn, so it flies to its place.
	void letGo(bool land);
	/// Keeps a pointer sample, the oldest dropped when they are all used.
	/// @param point Where the pointer is, now.
	void sample(Vec2 point) noexcept;
	/// The pointer's velocity at the release, over the last sampleSeconds of its samples, from after its last pause
	/// (stillSeconds without an event) if it paused in them.
	/// @return Units per second; 0 when it held still for that long.
	[[nodiscard]] Vec2 releaseVelocity() const noexcept;
	/// Where a part released with a velocity lands.
	/// @param pointer Where it is released.
	/// @param velocity The release's velocity.
	/// @return The landing: the pointer, or for a flick its projection, capped at the window's edges.
	[[nodiscard]] CarryLanding landingOf(Vec2 pointer, Vec2 velocity) const noexcept;
	/// Whether the spring is at its target, still.
	[[nodiscard]] bool settled() const noexcept;
	/// Where the part is drawn now: its target and the spring's displacement.
	[[nodiscard]] Vec2 position() const noexcept;

	Window& window;                         ///< The window carried in; it outlives the carry.
	CarryStatistics statistics{};           ///< See Carry::statistics().
	Panel* part = nullptr;                  ///< See Carry::part(); in the window's tree while set.
	detail::SpringValues values{};          ///< The numbers of the part's spring, at the lift.
	std::optional<detail::Spring> spring{}; ///< Its spring, while a part is carried.
	Vec2 grab{};                            ///< The pointer's offset from the part's drawn top left, at the lift.
	Vec2 target{};                          ///< Where its top left goes: the pointer less the grab, in window units.
	detail::SpringState x{};                ///< The spring across: the top left's displacement from the target.
	detail::SpringState y{};                ///< The spring down.
	double startSeconds = 0.0;              ///< The clock at the lift: the fixed steps count from it.
	std::uint64_t steps = 0;                ///< Fixed steps taken since the lift.
	std::uint64_t timer = 0;                ///< The tick's timer; 0 for none.
	std::array<detail::PointerSample, sampleCount> samples{}; ///< The pointer's samples, a ring.
	std::size_t sampled = 0;                                  ///< How many samples were taken since the lift.
};

} // namespace affresco
