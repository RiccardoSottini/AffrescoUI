/// @file
/// @brief Fuzzes the WebSocket frame reader (modules/net/src/websocket/WebSocketFrames.hpp): the bytes a server sends a
/// client, and the bytes a remote peer sends the host, cut into pieces at any place.
///
/// The first byte picks the side (bit 0: the server side, which expects masked frames) and where the bytes are cut;
/// the rest is the bytes. A message is valid UTF-8 within the limit, control payloads are at most 125 bytes, an error
/// carries a close code, and after an error nothing more is read. A second reader fed the same bytes whole gives the
/// same events in the same order: where the bytes are cut never changes what is read.

#include "../../modules/net/src/websocket/WebSocketFrames.hpp" // by its path: clang-tidy reads this file without its include folders
#include "Fuzz.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

namespace {

/// @brief The reader's limit, small so inputs reach it.
constexpr std::size_t limit = 256;

/// @brief Checks one event against the rules.
/// @param event The event.
void checkEvent(const affresco::net::FrameEvent& event) {
	using Kind = affresco::net::FrameEvent::Kind;
	switch(event.kind) {
	case Kind::Message:
		if(event.data.size() > limit || !affresco::net::isUtf8(event.data))
			affresco::fuzz::broken("a message is UTF-8, within the limit");
		break;
	case Kind::Ping:
	case Kind::Pong:
	case Kind::Close:
		if(event.data.size() > 125) affresco::fuzz::broken("a control payload is at most 125 bytes");
		break;
	case Kind::Error:
		if(event.code < 1000) affresco::fuzz::broken("an error carries a close code");
		break;
	}
}

/// @brief Whether two events are the same.
/// @param left One event.
/// @param right The other.
bool same(const affresco::net::FrameEvent& left, const affresco::net::FrameEvent& right) {
	return left.kind == right.kind && left.data == right.data && left.code == right.code;
}

/// @brief Reads every event from bytes fed whole to a fresh reader.
/// @param serverSide Whether the reader expects masked frames.
/// @param bytes The bytes.
/// @return The events, in order.
std::vector<affresco::net::FrameEvent> readWhole(bool serverSide, std::string_view bytes) {
	affresco::net::FrameReader reader(serverSide, limit);
	reader.feed(bytes);
	std::vector<affresco::net::FrameEvent> events;
	while(auto event = reader.next()) events.push_back(std::move(*event));
	return events;
}

} // namespace

/// @brief libFuzzer's entry point.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	namespace net = affresco::net;
	if(size == 0) return 0;
	const bool serverSide = (data[0] & 1) != 0;
	const std::size_t piece = std::max<std::size_t>(1, data[0] >> 1);
	const auto bytes = affresco::fuzz::text(data + 1, size - 1);
	net::FrameReader reader(serverSide, limit);
	bool ended = false;
	std::vector<net::FrameEvent> events;
	for(std::size_t offset = 0; offset < bytes.size(); offset += piece) {
		reader.feed(bytes.substr(offset, piece));
		while(auto event = reader.next()) {
			if(ended) affresco::fuzz::broken("nothing is read after an error");
			checkEvent(*event);
			ended = event->kind == net::FrameEvent::Kind::Error;
			events.push_back(std::move(*event));
		}
	}
	if(!std::ranges::equal(events, readWhole(serverSide, bytes), same))
		affresco::fuzz::broken("the bytes fed whole give the same events as fed in pieces");
	return 0;
}
