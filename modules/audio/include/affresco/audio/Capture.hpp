#pragma once

/// @file
/// affresco::audio::Capture: the microphone, as samples in memory.

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>

namespace affresco::audio {

/// The microphone while it is on: 16,000 mono samples a second, what speech recognisers take.
///
/// The microphone is on from open() until the Capture is destroyed, which waits for the audio thread: no samples come
/// afterwards. It keeps none: each block goes to the function given and is forgotten. The system may ask the person the
/// first time, and gives silence (or fails) if they refused; on macOS a program without a usage text for the microphone
/// is ended for asking, which the caller checks first (the speech module does).
class Capture {
public:
	static constexpr std::uint32_t sampleRate = 16000; ///< Samples a second.

	/// Gets a block of samples, on the audio thread: it must be quick, and must not destroy the Capture.
	using Samples = std::function<void(std::span<const std::int16_t> samples)>;

	/// Turns the default microphone on.
	/// @param samples Gets every block.
	/// @param error Why it failed, if it did.
	/// @param null true for a device without hardware that gives silence, for tests.
	/// @return It, or nullptr.
	[[nodiscard]] static std::unique_ptr<Capture> open(Samples samples, std::string& error, bool null = false);

	/// Turns it off.
	~Capture();
	Capture(const Capture&) = delete;
	Capture(Capture&&) = delete;
	Capture& operator=(const Capture&) = delete;
	Capture& operator=(Capture&&) = delete;

private:
	struct Device; ///< miniaudio's part.
	/// Wraps a device that is running.
	/// @param device It.
	explicit Capture(std::unique_ptr<Device> device);

	std::unique_ptr<Device> device_; ///< The device.
};

} // namespace affresco::audio
