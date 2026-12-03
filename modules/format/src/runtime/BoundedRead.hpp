#pragma once

/// @file
/// @brief format::readUpTo: a stream read whole, but never past a limit.

#include <cstddef>
#include <istream>
#include <optional>
#include <string>

namespace affresco::format {

/// @brief Reads a stream to its end, stopping past a limit: a file whose size was checked before can still grow, or
/// be one with no size (a pipe), so the read itself is bounded too.
/// @param in The stream.
/// @param limit The most bytes it may hold.
/// @return Its bytes, or std::nullopt if it holds more than the limit.
[[nodiscard]] inline std::optional<std::string> readUpTo(std::istream& in, std::size_t limit) {
	constexpr std::size_t chunk = std::size_t{64} * 1024U;
	std::string text;
	while(in && text.size() <= limit) {
		const std::size_t at = text.size();
		text.resize(at + chunk);
		in.read(text.data() + at, static_cast<std::streamsize>(chunk));
		text.resize(at + static_cast<std::size_t>(in.gcount()));
	}
	if(text.size() > limit) return std::nullopt;
	return text;
}

} // namespace affresco::format
