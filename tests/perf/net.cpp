/// @file
/// @brief The "net" workloads: a burst of small masked WebSocket frames, as a peer sends them, read by the server's
/// frame reader from one buffer: 10,000 frames and 400,000. Reading is linear in the bytes, so the larger burst takes
/// about forty times the smaller one, not the square of it. No window, no socket.

#include "Bench.hpp"

#include "websocket/WebSocketFrames.hpp" // modules/net/src

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace affresco::bench {
namespace {

/// @brief A burst of frames and the reader's count of what it read.
struct Burst {
	std::string bytes{};    ///< The frames, one after another.
	std::size_t frames = 0; ///< How many.

	/// @brief Encodes the frames: each a masked text frame "hi", as a client sends it.
	/// @param count How many.
	explicit Burst(std::size_t count) : frames(count) {
		const std::string frame = net::encodeFrame(net::Opcode::Text, "hi", std::array<std::uint8_t, 4>{1, 2, 3, 4});
		bytes.reserve(frame.size() * count);
		for(std::size_t i = 0; i < count; ++i) bytes += frame;
	}

	/// @brief Feeds the whole burst to a server-side reader and reads every frame.
	/// @throws std::runtime_error If it reads another number of messages.
	void read() const {
		net::FrameReader reader(true, std::size_t{1} << 20);
		reader.feed(bytes);
		std::size_t messages = 0;
		while(const auto event = reader.next()) {
			if(event->kind != net::FrameEvent::Kind::Message) throw std::runtime_error("net: a frame wasn't a message");
			++messages;
		}
		if(messages != frames) throw std::runtime_error("net: the reader didn't read every frame");
	}
};

} // namespace

std::vector<Workload> netWorkloads(Context& /*context*/) {
	std::vector<Workload> workloads;
	for(const std::size_t count : {std::size_t{10'000}, std::size_t{400'000}}) {
		const auto burst = std::make_shared<Burst>(count);
		workloads.push_back(
		    {.name = "net/frames-" + std::to_string(count / 1000) + "k", .unit = "ms", .runs = 9, .step = [burst] {
			     burst->read();
		     }});
	}
	return workloads;
}

} // namespace affresco::bench
