#pragma once

/// @file
/// What the "audio" section and the "audio" step may say, for the rules, the checker and the reference.
/// AudioPlayers.hpp plays it.

#include <cstddef>
#include <string>
#include <vector>

namespace affresco::format {

/// The limits of the "audio" section.
namespace audioLimits {
inline constexpr std::size_t maxSounds = 32; ///< The most sounds a section declares.
inline constexpr std::size_t maxBands = 64;  ///< The most "bands" a sound's spectrum has (audio::maxSpectrumBands).
/// The most bytes a URL's stream buffers, and its default.
inline constexpr std::size_t maxStreamBytes = std::size_t{64} << 20;
} // namespace audioLimits

/// The operations of the "audio" step, for the checker and the reference.
/// @return Their names.
[[nodiscard]] const std::vector<std::string>& audioOperations();

} // namespace affresco::format
