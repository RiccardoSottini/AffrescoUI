/// @file
/// @brief detail::ShrinkAfterPeak: when a buffer reused frame after frame gives back what a peak left it.

#pragma once

#include <algorithm>
#include <cstddef>
#include <optional>
#include <vector>

namespace affresco::detail {

/// @brief Decides when a buffer reused frame after frame gives back the capacity a peak left it: once it used less
/// than a quarter of its capacity for quietFrames frames in a row, it is shrunk to the most those frames used. Small
/// buffers are kept: they cost little, and shrinking them would only make the next frames grow them again.
class ShrinkAfterPeak {
public:
	static constexpr std::size_t quietFrames = 60;      ///< Frames under a quarter of the capacity before shrinking.
	static constexpr std::size_t smallestShrunk = 4096; ///< Capacities below this many elements are kept.

	/// @brief Notes a frame's use of the buffer.
	/// @param used The elements the frame used.
	/// @param capacity The buffer's capacity.
	/// @return The capacity to shrink it to now, or nullopt to keep it.
	[[nodiscard]] std::optional<std::size_t> note(std::size_t used, std::size_t capacity) noexcept {
		if(capacity < smallestShrunk || used >= capacity / 4) {
			quiet_ = 0;
			most_ = 0;
			return std::nullopt;
		}
		most_ = std::max(most_, used);
		if(++quiet_ < quietFrames) return std::nullopt;
		const std::size_t keep = most_;
		quiet_ = 0;
		most_ = 0;
		return keep;
	}

private:
	std::size_t quiet_ = 0; ///< Frames in a row under a quarter of the capacity.
	std::size_t most_ = 0;  ///< The most those frames used.
};

/// @brief Empties a buffer and gives it a capacity of its own size: what std::vector::shrink_to_fit only asks for.
/// @param buffer The buffer, emptied.
/// @param capacity Its new capacity.
template <typename T> void emptyWithCapacity(std::vector<T>& buffer, std::size_t capacity) {
	std::vector<T> fresh;
	fresh.reserve(capacity);
	buffer.swap(fresh);
}

} // namespace affresco::detail
