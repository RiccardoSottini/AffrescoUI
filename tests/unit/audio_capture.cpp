/// @file
/// affresco::audio::Capture on a device without hardware: the blocks come and stop. No test opens a real microphone.

#include "affresco/audio/Capture.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <thread>

using affresco::audio::Capture;

TEST_CASE("audio capture: a device without hardware gives silence until it is let go") {
	std::atomic<std::size_t> heard = 0;
	std::atomic<bool> loud = false;
	std::string error;
	auto capture = Capture::open(
	    [&](std::span<const std::int16_t> samples) {
		    heard += samples.size();
		    if(std::ranges::any_of(samples, [](std::int16_t sample) { return sample != 0; })) loud = true;
	    },
	    error, true);
	REQUIRE_MESSAGE(capture, error);
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
	while(heard < Capture::sampleRate / 10 && std::chrono::steady_clock::now() < deadline)
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	CHECK(heard >= Capture::sampleRate / 10);
	CHECK_FALSE(loud);

	capture.reset(); // waits for the audio thread
	const std::size_t before = heard;
	std::this_thread::sleep_for(std::chrono::milliseconds(120));
	CHECK(heard == before);
}
