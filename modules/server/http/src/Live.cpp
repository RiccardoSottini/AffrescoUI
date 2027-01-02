/// @file
/// Server's loop: WebSockets and event streams.

#include "Loop.hpp"
#include "Text.hpp"

#include <utility>

namespace affresco::http {

/// What a handler holds of a stream: it may outlive the connection, and the server.
class Server::Loop::StreamHandle final : public EventStream {
public:
	/// For a stream.
	/// @param outbox The connection's.
	explicit StreamHandle(std::shared_ptr<Outbox> outbox) : outbox_(std::move(outbox)) {}
	bool send(const Event& event) override {
		const std::string text = eventText(event);
		return !text.empty() && outbox_->put(text);
	}
	void close() override { outbox_->put({}, true); }
	[[nodiscard]] bool open() const override { return outbox_->open(); }

private:
	std::shared_ptr<Outbox> outbox_; ///< See the constructor.
};

/// What a handler holds of a socket: it may outlive the connection, and the server.
class Server::Loop::SocketHandle final : public Socket {
public:
	/// For a socket.
	/// @param outbox The connection's.
	explicit SocketHandle(std::shared_ptr<Outbox> outbox) : outbox_(std::move(outbox)) {}
	bool send(std::string_view message) override { return outbox_->put(net::encodeFrame(net::Opcode::Text, message)); }
	void close(std::uint16_t code, std::string_view reason) override {
		outbox_->put(net::encodeFrame(net::Opcode::Close, net::closePayload(code, reason)), true);
	}
	[[nodiscard]] bool open() const override { return outbox_->open(); }

private:
	std::shared_ptr<Outbox> outbox_; ///< See the constructor.
};

namespace {

/// The frame that ends a socket whose handler failed.
/// @return It.
std::string failedFrame() { return net::encodeFrame(net::Opcode::Close, net::closePayload(1011, "the server failed")); }

} // namespace

Server::Loop::Live& Server::Loop::makeLive(Connection& connection, Phase phase) {
	connection.live = std::make_unique<Live>();
	Live& live = *connection.live;
	live.outbox =
	    std::make_shared<Outbox>(mailbox_, options_.limits.queuedBytes, [this, id = connection.id] { flush(id); });
	live.strand = std::make_shared<Strand>(pool_);
	live.heard = now_;
	connection.phase = phase;
	connection.reader.reset();
	connection.exchange.reset();
	waitAtMost(connection, heartbeat_);
	return live;
}

void Server::Loop::openStream(Connection& connection, std::function<StreamEvents(std::shared_ptr<EventStream>)> open) {
	const Live& live = makeLive(connection, Phase::Stream);
	live.strand->post([told = live.told, outbox = live.outbox, open = std::move(open)] {
		try {
			told->events.closed = open(std::make_shared<StreamHandle>(outbox)).closed;
		} catch(...) {
			outbox->put({}, true);
			throw; // the pool logs it
		}
	});
}

void Server::Loop::openSocket(Connection& connection, Admission admission, const std::string& key) {
	Exchange& exchange = *connection.exchange;
	if(admission.status == 0 && !admission.protocol.empty() &&
	   (!isToken(admission.protocol) || !lists(exchange.protocols, lowered(admission.protocol))))
		admission.status = 400; // it didn't ask for the one that is spoken here
	if(admission.status != 0 || draining_) {
		exchange.keepAlive = false;
		return respond(connection, plainAnswer(admission.status != 0 ? admission.status : 503));
	}
	if(!countLive(connection)) {
		exchange.keepAlive = false;
		return respond(connection, laterAnswer(429));
	}
	std::string head = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
	                   "Sec-WebSocket-Accept: " +
	                   net::acceptKey(key);
	if(!admission.protocol.empty()) head += "\r\nSec-WebSocket-Protocol: " + admission.protocol;
	for(const Cookie& cookie : admission.cookies)
		if(const auto text = cookieText(cookie, exchange.client.secure)) head += "\r\nSet-Cookie: " + *text;
	push(connection, {.own = head + "\r\n\r\n", .shared = nullptr});
	const std::string first = connection.reader->takeRest();
	Live& live = makeLive(connection, Phase::Socket);
	live.frames.emplace(true, admission.messageBytes > 0 ? admission.messageBytes : options_.limits.messageBytes);
	if(live.frames) live.frames->feed(first);
	live.strand->post([told = live.told, outbox = live.outbox, open = std::move(admission.open)] {
		try {
			told->events = open(std::make_shared<SocketHandle>(outbox));
		} catch(...) {
			outbox->put(failedFrame(), true);
			throw; // the pool logs it
		}
	});
	readFrames(connection);
}

void Server::Loop::readFrames(Connection& connection) {
	Live& live = *connection.live;
	while(live.frames && !live.paused && !live.ending) {
		std::optional<net::FrameEvent> event = live.frames->next();
		if(!event) return;
		handle(connection, *event);
	}
}

void Server::Loop::handle(Connection& connection, net::FrameEvent& event) {
	using Kind = net::FrameEvent::Kind;
	Live& live = *connection.live;
	switch(event.kind) {
	case Kind::Message: {
		const std::size_t most = options_.limits.messagesWaiting;
		const std::size_t waiting =
		    live.strand->post([told = live.told, outbox = live.outbox, message = std::move(event.data)] {
			    if(!told->events.message) return;
			    try {
				    told->events.message(message);
			    } catch(...) {
				    outbox->put(failedFrame(), true);
				    throw; // the pool logs it
			    }
		    });
		if(waiting < most) return;
		live.paused = true;
		live.strand->whenFewer(most / 2, [this, mailbox = mailbox_, id = connection.id] {
			mailbox->post([this, id] {
				Connection* const again = find(id);
				if(again == nullptr || !again->live) return;
				again->live->paused = false;
				again->live->heard = now_;
				readFrames(*again);
				pump(*again);
			});
		});
		return;
	}
	case Kind::Ping:
		live.outbox->put(net::encodeFrame(net::Opcode::Pong, event.data));
		return;
	case Kind::Pong:
		return;
	case Kind::Close:
	case Kind::Error: {
		live.ending = true;
		const bool broke = event.kind == Kind::Error;
		live.outbox->put(net::encodeFrame(net::Opcode::Close, net::closePayload(broke ? event.code : 1000,
		                                                                        broke ? event.data : std::string())),
		                 true);
		return;
	}
	}
}

void Server::Loop::flush(std::uint64_t id) {
	Connection* const connection = find(id);
	if(connection == nullptr || !connection->live) return;
	Live& live = *connection->live;
	bool cut = false;
	std::string bytes = live.outbox->take(cut, live.last);
	if(cut) return drop(*connection); // it reads too slowly
	if(connection->phase == Phase::Ending) return;
	live.quiet = false;
	push(*connection, {.own = std::move(bytes), .shared = nullptr});
	pump(*connection);
}

bool Server::Loop::beat(Connection& connection) {
	Live& live = *connection.live;
	if(connection.phase == Phase::Socket) {
		if(!live.paused && now_ - live.heard > heartbeat_ * 5 / 2) return false;
		if(now_ - live.heard >= heartbeat_ / 2) live.outbox->put(net::encodeFrame(net::Opcode::Ping, {}));
	} else if(std::exchange(live.quiet, true)) live.outbox->put(":\n\n");
	waitAtMost(connection, heartbeat_);
	return true;
}

void Server::Loop::tellClosed(Connection& connection) {
	if(!connection.live || std::exchange(connection.live->closed, true)) return;
	connection.live->outbox->end();
	connection.live->strand->post([told = connection.live->told] {
		const SocketEvents events = std::exchange(told->events, {}); // what they hold goes with the connection
		if(events.closed) events.closed();
	});
}

} // namespace affresco::http
