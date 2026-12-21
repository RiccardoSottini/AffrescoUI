#pragma once

/// @file
/// The spring of a part's weight (affresco/render/Material.hpp's Weight), in closed form: where it is at any time,
/// so every frame is a pure function of the window's clock, as Morph's curves are (morph/MorphCurves.hpp). Morph's
/// moves of a part with a weight follow it, and a carried part trails the pointer on it (Carry).

#include "affresco/render/Material.hpp"

#include <algorithm>
#include <cmath>

namespace affresco::detail {

/// A damped spring's state: how far from its rest it is, and how fast it moves.
struct SpringState {
	double displacement = 0.0; ///< Distance from the rest, in any unit.
	double velocity = 0.0;     ///< Its rate, in that unit per second.
};

/// A damped spring of unit stiffness per its weight: its natural frequency and damping ratio. Under-damped (a
/// ratio below 1) it overshoots and settles; critically damped (1) and over-damped (above 1) it creeps to its rest.
class Spring {
public:
	static constexpr double stiffness = 200.0;     ///< Its stiffness, per unit of mass's weight: ω² = 200 / mass.
	static constexpr double leastDamping = 0.1;    ///< The lowest damping ratio a weight gives (a bounce of 0.9).
	static constexpr double settledShare = 0.002;  ///< Its envelope under this share of the distance: settled.
	static constexpr double longestSeconds = 2.0;  ///< The longest a spring lasts (Morph's longest morph).

	/// A spring of a frequency and a damping ratio, as it is: no cap on its duration.
	/// @param frequency Its natural frequency ω, in radians per second; above 0.
	/// @param damping Its damping ratio ζ; above 0.
	Spring(double frequency, double damping) noexcept : frequency_(frequency), damping_(damping) {}

	/// The spring of a weight: ω = √(200 / mass), ζ = max(1 − bounce, 0.1). One that would take longer than
	/// longestSeconds to settle is stiffened (its frequency raised) so that it settles then: the same shape, faster,
	/// so that it never ends with a jump.
	/// @param weight The weight; clamped here (Weight::clamped()).
	/// @return Its spring.
	[[nodiscard]] static Spring of(const Weight& weight) noexcept {
		const Weight clamped = weight.clamped();
		const Spring natural(std::sqrt(stiffness / static_cast<double>(clamped.mass)),
		                     std::max(1.0 - static_cast<double>(clamped.bounce), leastDamping));
		const double seconds = natural.settlingSeconds();
		if(seconds <= longestSeconds) return natural;
		return {natural.frequency_ * seconds / longestSeconds, natural.damping_}; // settling time ∝ 1 / ω
	}

	/// Its natural frequency ω, in radians per second.
	[[nodiscard]] double frequency() const noexcept { return frequency_; }
	/// Its damping ratio ζ.
	[[nodiscard]] double damping() const noexcept { return damping_; }

	/// Where a spring released from a state is after a time, with its rest at 0: the exact solution of
	/// x'' + 2ζω x' + ω² x = 0 for each kind of damping.
	/// @param from Its state at time 0.
	/// @param seconds The time; 0 or more.
	/// @return Its state then.
	[[nodiscard]] SpringState after(SpringState from, double seconds) const noexcept {
		const double w = frequency_;
		const double x0 = from.displacement;
		const double v0 = from.velocity;
		if(std::fabs(damping_ - 1.0) < 1e-9) { // critical: x = (x0 + (v0 + ω x0) t) e^{-ωt}
			const double decay = std::exp(-w * seconds);
			const double b = v0 + w * x0;
			return {(x0 + b * seconds) * decay, (v0 - w * b * seconds) * decay};
		}
		if(damping_ < 1.0) { // under: e^{-ζωt} (x0 cos ω_d t + (v0 + ζω x0) / ω_d sin ω_d t)
			const double damped = w * std::sqrt(1.0 - damping_ * damping_);
			const double decay = std::exp(-damping_ * w * seconds);
			const double c = std::cos(damped * seconds);
			const double s = std::sin(damped * seconds);
			return {decay * (x0 * c + (v0 + damping_ * w * x0) / damped * s),
			        decay * (v0 * c - (w * w * x0 + damping_ * w * v0) / damped * s)};
		}
		// over: two decaying exponentials, at the roots r1 (the slower) and r2 of r² + 2ζω r + ω² = 0
		const double root = w * std::sqrt(damping_ * damping_ - 1.0);
		const double r1 = -damping_ * w + root;
		const double r2 = -damping_ * w - root;
		const double c1 = (v0 - r2 * x0) / (r1 - r2);
		const double c2 = x0 - c1;
		const double e1 = std::exp(r1 * seconds);
		const double e2 = std::exp(r2 * seconds);
		return {c1 * e1 + c2 * e2, r1 * c1 * e1 + r2 * c2 * e2};
	}

	/// A move's progress along the spring, from rest at 0 towards 1, as Morph's curves give theirs.
	/// @param seconds Time since the move started; 0 or less is 0.
	/// @return The progress: 0 at the start, near 1 once settled; an under-damped spring passes 1 on the way.
	[[nodiscard]] double progressAt(double seconds) const noexcept {
		if(seconds <= 0.0) return 0.0;
		return 1.0 + after({-1.0, 0.0}, seconds).displacement;
	}

	/// How long a move from rest takes to settle: until its envelope stays under settledShare of the distance.
	/// Under-damped, the envelope is e^{-ζωt} / √(1 − ζ²); otherwise the distance left itself, which only falls.
	/// @return Seconds; at most longestSeconds for a spring of a weight (of()).
	[[nodiscard]] double settlingSeconds() const noexcept {
		if(damping_ < 1.0 && std::fabs(damping_ - 1.0) >= 1e-9) {
			const double amplitude = 1.0 / std::sqrt(1.0 - damping_ * damping_);
			return std::log(amplitude / settledShare) / (damping_ * frequency_);
		}
		double low = 0.0; // the distance left at low is over settledShare, at high under it
		double high = 1.0 / frequency_;
		while(std::fabs(after({-1.0, 0.0}, high).displacement) > settledShare) high *= 2.0;
		for(int i = 0; i < 48; ++i) {
			const double middle = (low + high) * 0.5;
			if(std::fabs(after({-1.0, 0.0}, middle).displacement) > settledShare) low = middle;
			else high = middle;
		}
		return high;
	}

private:
	double frequency_; ///< ω, in radians per second.
	double damping_;   ///< ζ.
};

} // namespace affresco::detail
