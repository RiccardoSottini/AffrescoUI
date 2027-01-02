#pragma once

/// @file
/// speech::Microphone: where a server recogniser's samples come from: the audio module's capture, the helper process on
/// macOS, or a test's.

#include "affresco/core/Executor.hpp"
#include "affresco/core/Speech.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>

namespace affresco::speech {

/// The microphone, on until it is destroyed: nothing of MicrophoneEvents is called after that.
class Microphone {
public:
	/// Makes one.
	Microphone() = default;
	virtual ~Microphone() = default;
	Microphone(const Microphone&) = delete;
	Microphone(Microphone&&) = delete;
	Microphone& operator=(const Microphone&) = delete;
	Microphone& operator=(Microphone&&) = delete;
};

/// What a microphone tells.
struct MicrophoneEvents {
	std::function<void()> started; ///< It is on: on the main thread, never inside the call that opened it.
	/// A block of samples, mono, 16,000 a second: on any one thread at a time.
	std::function<void(std::span<const std::int16_t> samples)> samples;
	std::function<void(const Problem& problem)> failed; ///< It isn't on, or no more: on the main thread, as started.
};

/// Opens a microphone, asking the person first where the system does. It returns at once.
using OpenMicrophone = std::function<std::unique_ptr<Microphone>(MicrophoneEvents events)>;

/// The system's default microphone: the audio module's capture, or on macOS the helper process's.
/// @param executor Runs started and failed on the main thread; outlives the microphones.
/// @param helper See RecogniserOptions::helper.
/// @return What opens it.
[[nodiscard]] OpenMicrophone systemMicrophone(Executor& executor, const std::filesystem::path& helper);

/// How loud samples are: 0 for silence, about 0.5 and more for someone speaking near the microphone, 1 at most.
/// @param samples The samples.
/// @return The level.
[[nodiscard]] float levelOf(std::span<const std::int16_t> samples) noexcept;

} // namespace affresco::speech
