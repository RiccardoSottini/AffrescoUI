/// @file
/// The speech helper's frames, written and read (Frames.hpp).

#include "Frames.hpp"

#include <algorithm>

namespace affresco::speech {

namespace {

constexpr std::size_t headBytes = 5; ///< A kind and a length.

/// Whether a byte names a kind.
/// @param kind The byte.
/// @return true if it does.
bool known(char kind) { return std::string_view("SPFLAE").find(kind) != std::string_view::npos; }

} // namespace

std::string frameOf(FrameKind kind, std::string_view carried) {
	carried = carried.substr(0, std::min(carried.size(), maxFrameBytes));
	std::string bytes(1, static_cast<char>(kind));
	for(unsigned byte = 0; byte < 4; ++byte) bytes += static_cast<char>((carried.size() >> (8U * byte)) & 0xFFU);
	return bytes.append(carried);
}

bool FrameReader::read(std::string_view bytes, const Frame& frame) {
	if(broken_) return false;
	waiting_ += bytes;
	std::size_t at = 0;
	while(waiting_.size() - at >= headBytes) {
		std::size_t size = 0;
		for(unsigned byte = 0; byte < 4; ++byte)
			size |= std::size_t{static_cast<unsigned char>(waiting_[at + 1U + byte])} << (8U * byte);
		if(!known(waiting_[at]) || size > maxFrameBytes) {
			broken_ = true;
			waiting_.clear();
			return false;
		}
		if(waiting_.size() - at - headBytes < size) break;
		frame(static_cast<FrameKind>(waiting_[at]), std::string_view(waiting_).substr(at + headBytes, size));
		at += headBytes + size;
	}
	waiting_.erase(0, at);
	return true;
}

} // namespace affresco::speech
