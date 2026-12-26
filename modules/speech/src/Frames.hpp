#pragma once

/// @file
/// The frames the speech helper writes to the host that started it: a kind, a length and that many bytes.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace affresco::speech {

/// What a frame carries.
enum class FrameKind : char {
	Started = 'S', ///< The microphone is on; no bytes.
	Partial = 'P', ///< The whole text so far, UTF-8.
	Final = 'F',   ///< The last text, UTF-8: the helper ends.
	Level = 'L',   ///< One byte: how loud it is, from 0 to 100.
	Samples = 'A', ///< Samples, 16 bits each, in this computer's byte order.
	Off = 'O',     ///< The microphone is off, as the host asked; no bytes. The last text follows.
	Failed = 'E',  ///< A problem: its code, a line break, its message; the helper ends.
};

/// The longest frame, in bytes: a longer one ends the reading, as no helper writes it.
inline constexpr std::size_t maxFrameBytes = std::size_t{256} * 1024;

/// A frame's bytes: its kind, its length in 4 bytes (the lowest first), then what it carries.
/// @param kind The kind.
/// @param carried What it carries, cut at maxFrameBytes.
/// @return Them.
[[nodiscard]] std::string frameOf(FrameKind kind, std::string_view carried);

/// Splits a stream of bytes into frames, however they arrive.
class FrameReader {
public:
	/// Gets each frame, in order.
	using Frame = std::function<void(FrameKind kind, std::string_view carried)>;

	/// Takes more bytes, and gives the frames they complete.
	/// @param bytes The bytes.
	/// @param frame Gets each frame.
	/// @return false once the stream isn't one of frames (an unknown kind, too long a frame): nothing more is read.
	bool read(std::string_view bytes, const Frame& frame);

private:
	std::string waiting_; ///< Bytes of a frame not whole yet.
	bool broken_ = false; ///< The stream isn't one of frames.
};

} // namespace affresco::speech
