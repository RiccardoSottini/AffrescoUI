/// @file
/// The spring of a part's momentum (physics/Spring.hpp): known values of its closed form, under-, critically and
/// over-damped; that it composes (two steps are one); the spring each named feel gives and how long it takes to
/// settle; the cap of a slow spring; and its ends.

#include "physics/Spring.hpp"

#include <affresco/render/Momentum.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <numbers>

using affresco::DragSpring;
using affresco::Momentum;
using affresco::detail::Spring;
using affresco::detail::SpringState;

TEST_CASE("Spring: known values of its closed form") {
	SUBCASE("under-damped: e^(-ζωt)(cos ω_d t + ζω/ω_d sin ω_d t) from 1, still") {
		const Spring spring(10.0, 0.5);
		const SpringState at = spring.after({1.0, 0.0}, 0.1);
		CHECK(at.displacement == doctest::Approx(0.659714).epsilon(1e-5));
		const double damped = 10.0 * std::sqrt(0.75); // its velocity: -ω²/ω_d · e^(-ζωt) sin ω_d t
		CHECK(at.velocity == doctest::Approx(-100.0 / damped * std::exp(-0.5) * std::sin(damped * 0.1)).epsilon(1e-9));
	}
	SUBCASE("critically damped: (x0 + (v0 + ω x0) t) e^(-ωt)") {
		const Spring spring(10.0, 1.0);
		CHECK(spring.after({-1.0, 0.0}, 0.1).displacement == doctest::Approx(-2.0 * std::exp(-1.0)).epsilon(1e-12));
		CHECK(spring.after({0.0, 5.0}, 0.1).displacement == doctest::Approx(0.5 * std::exp(-1.0)).epsilon(1e-12));
		CHECK(spring.progressAt(0.1) == doctest::Approx(1.0 - 2.0 * std::exp(-1.0)).epsilon(1e-12));
	}
	SUBCASE("over-damped: two decaying exponentials") {
		const Spring spring(10.0, 2.0);
		const double slow = -10.0 * (2.0 - std::numbers::sqrt3);
		const double fast = -10.0 * (2.0 + std::numbers::sqrt3);
		const double share = fast / (fast - slow); // of the slow one, from 1, still
		const double expected = share * std::exp(slow * 0.1) + (1.0 - share) * std::exp(fast * 0.1);
		CHECK(spring.after({1.0, 0.0}, 0.1).displacement == doctest::Approx(expected).epsilon(1e-12));
		CHECK(expected == doctest::Approx(0.82227).epsilon(1e-4));
	}
}

TEST_CASE("Spring: two steps are one, so any number of fixed steps can be taken at once") {
	for(const Spring spring : {Spring(14.0, 0.3), Spring(14.0, 1.0), Spring(14.0, 1.7)}) {
		const SpringState from{-3.0, 40.0};
		const SpringState twice = spring.after(spring.after(from, 0.013), 0.029);
		const SpringState once = spring.after(from, 0.042);
		CHECK(twice.displacement == doctest::Approx(once.displacement).epsilon(1e-9));
		CHECK(twice.velocity == doctest::Approx(once.velocity).epsilon(1e-9));
		SpringState stepped = from; // 240 fixed steps, one at a time, are one second
		for(int i = 0; i < 240; ++i) stepped = spring.after(stepped, 1.0 / 240.0);
		CHECK(stepped.displacement == doctest::Approx(spring.after(from, 1.0).displacement).epsilon(1e-9));
	}
}

TEST_CASE("Spring: a named spring and how long it takes to settle") {
	SUBCASE("ω = √(200 / mass), ζ = max(1 − bounce, 0.1), from the spring's values") {
		for(const DragSpring named : {DragSpring::Smooth, DragSpring::Gentle, DragSpring::Snappy, DragSpring::Bouncy}) {
			CAPTURE(static_cast<int>(named));
			const affresco::detail::SpringValues values = affresco::detail::springValues(named);
			const Spring spring = Spring::of(Momentum{.spring = named});
			CHECK(spring.frequency() == doctest::Approx(std::sqrt(200.0 / values.mass)));
			CHECK(spring.damping() == doctest::Approx(std::max(1.0 - values.bounce, 0.1)));
		}
	}
	SUBCASE("smooth, the default, settles in about half a second") {
		const Spring spring = Spring::of(Momentum{});
		CHECK(spring.settlingSeconds() == doctest::Approx(0.5703).epsilon(1e-3));
		CHECK(std::fabs(spring.progressAt(spring.settlingSeconds()) - 1.0) <= Spring::settledShare + 1e-12);
	}
	SUBCASE("bouncy overshoots by about a fifth; the others by under 1%") {
		const Spring spring = Spring::of(Momentum{.spring = DragSpring::Bouncy});
		const double zeta = spring.damping();
		const double peak = std::numbers::pi / (spring.frequency() * std::sqrt(1.0 - zeta * zeta)); // first overshoot
		CHECK(spring.progressAt(peak) ==
		      doctest::Approx(1.0 + std::exp(-zeta * std::numbers::pi / std::sqrt(1.0 - zeta * zeta))));
		CHECK(spring.progressAt(peak) == doctest::Approx(1.205).epsilon(1e-3));
		for(const DragSpring calm : {DragSpring::Smooth, DragSpring::Gentle, DragSpring::Snappy}) {
			const Spring other = Spring::of(Momentum{.spring = calm});
			for(int step = 0; step < 300; ++step) CHECK(other.progressAt(step * 0.01) < 1.01);
		}
	}
	SUBCASE("snappy is quickest and gentle slowest, and settled stays settled") {
		const double snappy = Spring::of(Momentum{.spring = DragSpring::Snappy}).settlingSeconds();
		const double smooth = Spring::of(Momentum{.spring = DragSpring::Smooth}).settlingSeconds();
		const double gentle = Spring::of(Momentum{.spring = DragSpring::Gentle}).settlingSeconds();
		CHECK(snappy < smooth);
		CHECK(smooth < gentle);
		for(const DragSpring named : {DragSpring::Smooth, DragSpring::Gentle, DragSpring::Snappy, DragSpring::Bouncy}) {
			const Spring spring = Spring::of(Momentum{.spring = named});
			const double seconds = spring.settlingSeconds();
			CHECK(seconds <= Spring::longestSeconds + 1e-9);
			for(int step = 0; step < 100; ++step) // every 10 ms for a second
				CHECK(std::fabs(spring.progressAt(seconds + step * 0.01) - 1.0) <= Spring::settledShare * 1.0001);
		}
	}
	SUBCASE("critical and over-damped springs settle without passing their end") {
		for(const Spring spring : {Spring(std::sqrt(200.0), 1.0), Spring(10.0, 3.0)}) {
			const double seconds = spring.settlingSeconds();
			CHECK(1.0 - spring.progressAt(seconds) == doctest::Approx(Spring::settledShare).epsilon(1e-6));
			for(int step = 0; step * 0.005 < seconds * 2.0; ++step) CHECK(spring.progressAt(step * 0.005) <= 1.0);
		}
	}
}

TEST_CASE("Spring: a slow spring takes long as it is; the named ones settle within the cap") {
	const Spring natural(5.0, 0.1); // mass 8, bounce 0.9: about 12 s as it is
	CHECK(natural.settlingSeconds() > 10.0);
	for(const DragSpring named : {DragSpring::Smooth, DragSpring::Gentle, DragSpring::Snappy, DragSpring::Bouncy})
		CHECK(Spring::of(Momentum{.spring = named}).settlingSeconds() <= Spring::longestSeconds + 1e-9);
}

TEST_CASE("Spring: its ends") {
	const Spring spring = Spring::of(Momentum{});
	CHECK(spring.progressAt(0.0) == 0.0);
	CHECK(spring.progressAt(-1.0) == 0.0);
	CHECK(spring.progressAt(60.0) == doctest::Approx(1.0).epsilon(1e-12));
	const SpringState still = spring.after({2.5, -7.0}, 0.0);
	CHECK(still.displacement == doctest::Approx(2.5));
	CHECK(still.velocity == doctest::Approx(-7.0));
	const SpringState rest = spring.after({0.0, 0.0}, 0.3);
	CHECK(rest.displacement == 0.0);
	CHECK(rest.velocity == 0.0);
}
