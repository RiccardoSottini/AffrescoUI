/// @file
/// A WebSocket as a Channel.

#include "affresco/http/SocketChannel.hpp"

#include <atomic>
#include <string>
#include <string_view>
#include <utility>

namespace affresco::http {

namespace {

/// What a channel shares with the handlers of its socket.
struct Link {
	/// Over a socket.
	/// @param socket_ It.
	explicit Link(std::shared_ptr<Socket> socket_) : socket(std::move(socket_)) {}
	std::shared_ptr<Socket> socket;      ///< The socket.
	Channel* channel = nullptr;          ///< The channel while it lives. The executor's thread only.
	std::atomic<std::size_t> waiting{0}; ///< Messages the executor hasn't told yet.
};

/// The channel. Lives on the executor's thread.
class SocketChannel final : public Channel {
public:
	/// Over a socket.
	/// @param link What it shares with the socket's handlers.
	explicit SocketChannel(std::shared_ptr<Link> link) : link_(std::move(link)) { link_->channel = this; }
	/// Closes the socket.
	~SocketChannel() override {
		link_->channel = nullptr;
		link_->socket->close(1000, {});
	}
	SocketChannel(const SocketChannel&) = delete;
	SocketChannel& operator=(const SocketChannel&) = delete;
	SocketChannel(SocketChannel&&) = delete;
	SocketChannel& operator=(SocketChannel&&) = delete;
	/// Sends a message.
	/// @param message The message.
	void send(std::string_view message) override { link_->socket->send(message); }

private:
	std::shared_ptr<Link> link_; ///< See the constructor.
};

} // namespace

std::function<SocketEvents(std::shared_ptr<Socket>)> openChannel(Executor& executor, ChannelOpened opened,
                                                                 std::size_t waiting) {
	return [&executor, opened = std::move(opened), waiting](std::shared_ptr<Socket> socket) {
		const auto link = std::make_shared<Link>(std::move(socket));
		executor.post([link, opened] { opened(std::make_unique<SocketChannel>(link)); });
		return SocketEvents{.message =
		                        [&executor, link, waiting](const std::string& message) {
			                        if(link->waiting.fetch_add(1) >= waiting) {
				                        --link->waiting;
				                        link->socket->close(1008, "too many messages");
				                        return;
			                        }
			                        executor.post([link, text = message] {
				                        --link->waiting;
				                        if(link->channel != nullptr) link->channel->onMessage.emit(text);
			                        });
		                        },
		                    .closed =
		                        [&executor, link] {
			                        executor.post([link] {
				                        if(link->channel != nullptr) link->channel->onClosed.emit();
			                        });
		                        }};
	};
}

} // namespace affresco::http
