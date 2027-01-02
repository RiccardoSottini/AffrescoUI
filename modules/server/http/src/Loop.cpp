/// @file
/// Server, and its loop: connections come, are read and written, and go.

#include "Loop.hpp"

#include <affresco/core/Log.hpp>
#include <affresco/net/Url.hpp>

#include <algorithm>
#include <charconv>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace affresco::http {

namespace {

constexpr std::uint64_t mailboxId = 0;                   ///< The mailbox's name in the wait.
constexpr std::uint64_t listenerId = 1;                  ///< The listener's.
constexpr std::size_t readBytes = std::size_t{64} << 10; ///< The most one read takes.
constexpr std::size_t sendUnit = std::size_t{64} << 10;  ///< What Limits::sendTime is for.
constexpr std::chrono::milliseconds sweepRest{20};       ///< The least time between two sweeps.
constexpr std::chrono::milliseconds acceptRest{100};     ///< How long after a failure accepting is tried again.

/// Reads "host:port" and listens there.
/// @param options The server's.
/// @return The socket.
/// @throws std::runtime_error If it can't be.
NativeSocket listenAt(const ServerOptions& options) {
	const std::string& listen = options.listen;
	const auto refuse = [&listen](const std::string& why) { throw std::runtime_error("'" + listen + "' " + why); };
	const std::size_t colon = listen.rfind(':');
	unsigned port = 65'536;
	if(colon != std::string::npos && colon + 1 < listen.size()) {
		const char* const end = listen.data() + listen.size();
		const auto [stopped, error] = std::from_chars(listen.data() + colon + 1, end, port);
		if(error != std::errc{} || stopped != end) port = 65'536;
	}
	if(port > 65'535 || colon == 0) refuse("isn't a host:port address");
	std::string host = listen.substr(0, colon);
	if(host.starts_with('[') && host.ends_with(']')) host = host.substr(1, host.size() - 2);
	if(host == "localhost") host = "127.0.0.1";
	if(!options.allowRemote && !net::isLoopback(host))
		refuse("isn't on this computer's loopback: remote connections must be allowed first (put a proxy that ends "
		       "TLS in front instead)");
	std::string error;
	NativeSocket socket = NativeSocket::listenOn(host, static_cast<std::uint16_t>(port), error);
	if(!socket) refuse("can't be listened on: " + error);
	return socket;
}

} // namespace

/* Server */

Server::Server(std::shared_ptr<const Router> routes, ServerOptions options)
    : loop_(std::make_unique<Loop>(std::move(routes), std::move(options))) {}

Server::~Server() = default;

void Server::setRoutes(std::shared_ptr<const Router> routes) { loop_->setRoutes(std::move(routes)); }

bool Server::drain(std::chrono::milliseconds most) { return loop_->drain(most); }

std::uint16_t Server::port() const noexcept { return loop_->port(); }

std::size_t Server::connections() const { return loop_->connections(); }

std::string Server::url() const { return loop_->url(); }

/* The loop */

Server::Loop::Loop(std::shared_ptr<const Router> routes, ServerOptions options)
    : options_(std::move(options)), listener_(listenAt(options_)), port_(listener_.port()), gate_(options_, port_),
      rate_(options_.limits.requestBurst, options_.limits.requestsPerSecond), routes_(std::move(routes)),
      buffer_(readBytes), pool_(options_.threads) {
	if(!routes_) routes_ = std::make_shared<const Router>();
	const std::chrono::milliseconds idle = options_.entry.idle;
	heartbeat_ = std::max(options_.limits.heartbeat, std::chrono::milliseconds(1));
	idleTime_ = options_.limits.idleTime;
	if(idle.count() > 0) {
		heartbeat_ = std::clamp(idle / 2, std::chrono::milliseconds(1), heartbeat_);
		// The entry closes a quiet connection first: a request it sends as we close one would be lost
		idleTime_ = std::max(idleTime_, idle + std::chrono::seconds(5));
	}
	ready_.path = "/readyz";
	ready_.handler = [ready = options_.ready](const Call&) { return plainAnswer(!ready || ready() ? 200 : 503); };
	watch(mailboxSlot_, mailbox_->handle(), mailboxId, {.read = true});
	watch(listenerSlot_, listener_.handle(), listenerId, {.read = true});
	thread_ = std::thread([this] { run(); });
}

// NOLINTNEXTLINE(bugprone-exception-escape): only running out of memory throws, which ends the program
Server::Loop::~Loop() {
	stopping_ = true;
	mailbox_->post([] {});
	thread_.join();
	mailbox_->close();
	pool_.stop();
}

void Server::Loop::setRoutes(std::shared_ptr<const Router> routes) {
	if(!routes) routes = std::make_shared<const Router>();
	const std::scoped_lock lock(routesMutex_);
	routes_.swap(routes); // the old ones go after the lock, with the last request that has them
}

bool Server::Loop::drain(std::chrono::milliseconds most) {
	const Clock::time_point until = Clock::now() + most;
	mailbox_->post([this] { beginDrain(); });
	while(!draining_ || count_ > 0 || !pool_.idle()) {
		if(Clock::now() >= until) return false;
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	return true;
}

void Server::Loop::beginDrain() {
	if(draining_) return;
	acceptAgain_ = Clock::time_point::max();
	watch(listenerSlot_, listener_.handle(), listenerId, {});
	listener_.reset();
	draining_ = true;
	std::vector<std::uint64_t> ids;
	ids.reserve(connections_.size());
	for(const auto& [id, connection] : connections_) ids.push_back(id);
	for(const std::uint64_t id : ids) {
		Connection& connection = *find(id);
		if(connection.phase == Phase::Reading && !connection.begun) drop(connection);
		else if(connection.phase == Phase::Stream) connection.live->outbox->put({}, true);
		else if(connection.phase == Phase::Socket)
			connection.live->outbox->put(
			    net::encodeFrame(net::Opcode::Close, net::closePayload(1001, "the server is stopping")), true);
	}
}

void Server::Loop::wait(std::vector<Poller::Ready>& ready) {
	const Clock::time_point next = std::min(soonest_, acceptAgain_);
	std::optional<std::chrono::milliseconds> most;
	if(next != Clock::time_point::max())
		most = std::chrono::ceil<std::chrono::milliseconds>(std::max(next - Clock::now(), Clock::duration::zero()));
	if(!poller_.wait(most, ready)) {
		log(LogLevel::Error, "http: waiting for the connections failed");
		std::this_thread::sleep_for(acceptRest); // an error that lasts mustn't spin
	}
	now_ = Clock::now();
}

void Server::Loop::goOn(const Poller::Ready& one) {
	if(one.id == listenerId) return acceptAll();
	Connection* const connection = find(one.id);
	if(connection == nullptr) return;
	if(one.read && connection->phase != Phase::Handling && connection->phase != Phase::Answering) readFrom(*connection);
	else pump(*connection);
}

void Server::Loop::run() {
	std::vector<Poller::Ready> ready;
	while(!stopping_) {
		wait(ready);
		bool mail = false;
		for(const Poller::Ready& one : ready) {
			if(one.id == mailboxId) mail = true;
			else goOn(one);
		}
		if(mail)
			for(const Task& task : mailbox_->take()) task();
		if(now_ >= acceptAgain_ && !draining_) {
			acceptAgain_ = Clock::time_point::max();
			watch(listenerSlot_, listener_.handle(), listenerId, {.read = true});
		}
		if(now_ >= soonest_) sweep();
	}
}

Server::Loop::Connection* Server::Loop::find(std::uint64_t id) const {
	const auto found = connections_.find(id);
	return found == connections_.end() ? nullptr : found->second.get();
}

bool Server::Loop::enter(const std::string& counted) {
	if(count_ >= options_.limits.connections) return false;
	if(!counted.empty()) {
		std::size_t& own = byAddress_[counted];
		if(own >= options_.limits.connectionsEach) return false;
		++own;
	}
	++count_;
	return true;
}

bool Server::Loop::countLive(Connection& connection) {
	if(!connection.counted.empty()) return true; // since it came
	const std::string& client = connection.exchange->client.address;
	std::size_t& own = byAddress_[client];
	if(own >= options_.limits.connectionsEach) return false;
	++own;
	connection.counted = client;
	return true;
}

void Server::Loop::acceptAll() {
	constexpr int most = 64; // in a turn, so that the others have theirs
	for(int i = 0; i < most; ++i) {
		std::string address;
		bool failed = false;
		NativeSocket socket = listener_.accept(address, failed);
		if(!socket) {
			if(!failed) return;
			log(LogLevel::Warning, "http: a connection couldn't be accepted: too many open files?");
			watch(listenerSlot_, listener_.handle(), listenerId, {});
			acceptAgain_ = now_ + acceptRest;
			return;
		}
		// Behind an entry every connection is the entry's: only the requests are counted by whom they come from
		const std::string counted = gate_.isEntry(address) ? std::string() : net::countedAddress(address);
		if(!enter(counted)) continue; // full: an answer to each would cost more than it says
		auto connection = std::make_unique<Connection>();
		connection->id = nextId_++;
		connection->socket = std::move(socket);
		connection->address = std::move(address);
		connection->counted = counted;
		connection->reader = std::make_unique<RequestReader>(options_.limits.request);
		Connection& made = *connections_.emplace(connection->id, std::move(connection)).first->second;
		waitAtMost(made, idleTime_);
		rearm(made);
	}
}

void Server::Loop::readFrom(Connection& connection) {
	const std::ptrdiff_t count = connection.socket.read(buffer_.data(), buffer_.size());
	if(count < 0) return drop(connection);
	const std::string_view bytes(buffer_.data(), static_cast<std::size_t>(count));
	switch(connection.phase) {
	case Phase::Reading:
		connection.reader->feed(bytes);
		break;
	case Phase::Socket:
		if(count > 0) connection.live->heard = now_;
		if(connection.live->frames) connection.live->frames->feed(bytes);
		readFrames(connection);
		break;
	case Phase::Stream:
		if(count > 0) return drop(connection); // a stream is its connection's last answer
		break;
	default: // what comes after the end is nobody's
		break;
	}
	pump(connection);
}

void Server::Loop::pump(Connection& connection) {
	for(Step step = Step::Again; step == Step::Again;) {
		step = Step::Wait;
		if(connection.pending() && !write(connection)) return drop(connection);
		if(connection.pending()) break;
		switch(connection.phase) {
		case Phase::Reading:
			step = readRequest(connection);
			break;
		case Phase::Answering:
			if(connection.exchange->keepAlive && !draining_) {
				connection.exchange.reset();
				connection.phase = Phase::Reading;
				connection.begun = false;
				waitAtMost(connection, idleTime_);
				step = Step::Again;
			} else end(connection);
			break;
		case Phase::Socket:
		case Phase::Stream:
			if(connection.live->last) end(connection);
			break;
		default:
			break;
		}
		if(step == Step::Drop) return drop(connection);
	}
	rearm(connection);
}

bool Server::Loop::write(Connection& connection) {
	while(connection.pending()) {
		const std::string_view left = connection.output[connection.at].bytes().substr(connection.sent);
		const std::ptrdiff_t count = left.empty() ? 0 : connection.socket.write(left);
		if(count < 0) return false;
		if(count == 0 && !left.empty()) return true;
		const auto gone = static_cast<std::size_t>(count);
		connection.sent += gone;
		connection.sentSince += gone;
		if(connection.live) connection.live->outbox->left(gone);
		if(connection.sentSince >= sendUnit) {
			connection.sentSince = 0;
			connection.sendBy = now_ + options_.limits.sendTime;
			soonest_ = std::min(soonest_, connection.sendBy);
		}
		if(gone < left.size()) continue;
		connection.sent = 0;
		connection.output[connection.at++] = {}; // what has left is held no longer
	}
	connection.output = std::vector<Piece>(); // an idle connection holds nothing
	connection.at = connection.sentSince = 0;
	return true;
}

void Server::Loop::push(Connection& connection, Piece piece) {
	if(piece.bytes().empty()) return;
	if(!connection.pending()) {
		connection.sentSince = 0;
		connection.sendBy = now_ + options_.limits.sendTime;
		soonest_ = std::min(soonest_, connection.sendBy);
	}
	connection.output.push_back(std::move(piece));
}

void Server::Loop::end(Connection& connection) {
	tellClosed(connection);
	connection.phase = Phase::Ending;
	connection.exchange.reset();
	connection.socket.finishWriting();
	waitAtMost(connection, options_.limits.lingerTime);
}

void Server::Loop::drop(Connection& connection) {
	tellClosed(connection);
	watch(connection.slot, connection.socket.handle(), connection.id, {});
	if(const auto found = byAddress_.find(connection.counted); found != byAddress_.end() && --found->second == 0)
		byAddress_.erase(found);
	connections_.erase(connection.id);
	--count_;
}

void Server::Loop::watch(Poller::Slot& slot, Handle handle, std::uint64_t id, Poller::Wanted wanted) {
	const Poller::Slot before = slot;
	const std::optional<std::uint64_t> moved = poller_.want(slot, handle, id, wanted);
	if(!moved) return;
	if(*moved == mailboxId) mailboxSlot_ = before;
	else if(*moved == listenerId) listenerSlot_ = before;
	else if(Connection* const other = find(*moved); other != nullptr) other->slot = before;
}

void Server::Loop::rearm(Connection& connection) {
	const Phase phase = connection.phase;
	const bool read = phase == Phase::Reading || phase == Phase::Ending || phase == Phase::Stream ||
	                  (phase == Phase::Socket && !connection.live->paused && !connection.live->ending);
	watch(connection.slot, connection.socket.handle(), connection.id, {.read = read, .write = connection.pending()});
}

void Server::Loop::waitAtMost(Connection& connection, std::chrono::milliseconds wait) {
	connection.deadline = now_ + wait;
	soonest_ = std::min(soonest_, connection.deadline);
}

void Server::Loop::sweep() {
	const auto due = [this](const Connection& connection) {
		return connection.deadline <= now_ || (connection.pending() && connection.sendBy <= now_);
	};
	std::vector<std::uint64_t> over;
	for(const auto& [id, connection] : connections_)
		if(due(*connection)) over.push_back(id);
	for(const std::uint64_t id : over) expire(*find(id));
	soonest_ = Clock::time_point::max();
	for(const auto& [id, connection] : connections_) {
		soonest_ = std::min(soonest_, connection->deadline);
		if(connection->pending()) soonest_ = std::min(soonest_, connection->sendBy);
	}
	if(soonest_ != Clock::time_point::max()) soonest_ = std::max(soonest_, now_ + sweepRest);
}

void Server::Loop::expire(Connection& connection) {
	const bool stuck = connection.pending() && connection.sendBy <= now_;
	switch(connection.phase) {
	case Phase::Reading:
		if(stuck || !connection.begun) return drop(connection);
		if(!connection.exchange) connection.exchange = std::make_shared<Exchange>();
		connection.exchange->keepAlive = false;
		respond(connection, plainAnswer(408));
		return pump(connection);
	case Phase::Socket:
	case Phase::Stream:
		if(stuck || !beat(connection)) return drop(connection);
		return;
	default:
		return drop(connection);
	}
}

} // namespace affresco::http
