/// @file
/// The spring of a weight (physics/Spring.hpp): known values of its closed form, under-, critically and over-damped;
/// that it composes (two steps are one); the spring a weight gives and how long it takes to settle, for several
/// masses and bounces; the cap of a slow spring; and its ends.

#include "physics/Spring.hpp"

#include <affresco/render/Material.hpp>

#include <doctest/doctest.h>

#include <cmath>
#include <numbers>

using affresco::Weight;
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

TEST_CASE("Spring: a weight's spring and how long it takes to settle") {
	SUBCASE("ω = √(200 / mass), ζ = max(1 − bounce, 0.1)") {
		const Spring spring = Spring::of(Weight{.mass = 2.0f, .bounce = 0.4f});
		CHECK(spring.frequency() == doctest::Approx(10.0));
		CHECK(spring.damping() == doctest::Approx(0.6));
		CHECK(Spring::of(Weight{.mass = 1.0f, .bounce = 0.0f}).damping() == doctest::Approx(1.0)); // critical
	}
	SUBCASE("the default weight settles in about half a second") {
		const Spring spring = Spring::of(Weight{});
		CHECK(spring.settlingSeconds() == doctest::Approx(0.5703).epsilon(1e-3));
		CHECK(std::fabs(spring.progressAt(spring.settlingSeconds()) - 1.0) <= Spring::settledShare + 1e-12);
	}
	SUBCASE("a heavy bouncy part takes about 1.1 s and overshoots by about 5%") {
		const Spring spring = Spring::of(Weight{.mass = 3.0f, .bounce = 0.3f});
		CHECK(spring.settlingSeconds() == doctest::Approx(1.146).epsilon(1e-3));
		const double peak = std::numbers::pi / (spring.frequency() * std::sqrt(1.0 - 0.49)); // the first overshoot
		CHECK(spring.progressAt(peak) == doctest::Approx(1.0 + std::exp(-0.7 * std::numbers::pi / std::sqrt(0.51))));
		CHECK(spring.progressAt(peak) == doctest::Approx(1.046).epsilon(1e-3));
	}
	SUBCASE("heavier is slower, and settled stays settled") {
		double before = 0.0;
		for(const float mass : {0.25f, 0.5f, 1.0f, 2.0f, 4.0f}) {
			const Spring spring = Spring::of(Weight{.mass = mass, .bounce = 0.2f});
			const double seconds = spring.settlingSeconds();
			CHECK(seconds > before);
			before = seconds;
			for(int step = 0; step < 100; ++step) // every 10 ms for a second
				CHECK(std::fabs(spring.progressAt(seconds + step * 0.01) - 1.0) <= Spring::settledShare * 1.0001);
		}
	}
	SUBCASE("critical and over-damped springs settle without passing their end") {
		for(const Spring spring : {Spring::of(Weight{.mass = 1.0f, .bounce = 0.0f}), Spring(10.0, 3.0)}) {
			const double seconds = spring.settlingSeconds();
			CHECK(1.0 - spring.progressAt(seconds) == doctest::Approx(Spring::settledShare).epsilon(1e-6));
			for(int step = 0; step * 0.005 < seconds * 2.0; ++step) CHECK(spring.progressAt(step * 0.005) <= 1.0);
		}
	}
}

TEST_CASE("Spring: a slow spring is stiffened to settle within the cap, never cut") {
	const Weight slowest{.mass = 8.0f, .bounce = 0.9f}; // ω = 5, ζ = 0.1: about 12 s as it is
	const Spring natural(5.0, 0.1);
	CHECK(natural.settlingSeconds() > 10.0);
	const Spring spring = Spring::of(slowest);
	CHECK(spring.damping() == doctest::Approx(0.1)); // the same bounce, faster
	CHECK(spring.settlingSeconds() == doctest::Approx(Spring::longestSeconds).epsilon(1e-9));
	CHECK(Spring::of(Weight{.mass = 100.0f, .bounce = 5.0f}).settlingSeconds() <= Spring::longestSeconds + 1e-9);
}

TEST_CASE("Spring: its ends") {
	const Spring spring = Spring::of(Weight{});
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
