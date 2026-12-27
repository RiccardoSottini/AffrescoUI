/// @file
/// One connection to a WebListener.

#include "WebConnection.hpp"

#include <affresco/core/Log.hpp>

#include <algorithm>

namespace affresco::server {

namespace {

constexpr std::size_t chunkBytes = std::size_t{64} << 10; ///< What of an answer is sent at once.
constexpr std::size_t maxUnhandledMessages = 512; ///< Messages of one page waiting for the main thread; more end it.
constexpr std::chrono::milliseconds frameWriteTime{10'000}; ///< How long one queued write may wait for room.

} // namespace

bool WebShared::enter(const std::string& address) {
	const std::scoped_lock lock(mutex);
	if(total >= limits.connections) return false;
	std::size_t& own = byAddress[address];
	// Behind a proxy every connection is the proxy's: only the requests are counted by whom they come from
	if(publicUrl.empty() && own >= limits.connectionsEach) return false;
	++own;
	++total;
	return true;
}

void WebShared::leave(const std::string& address) {
	const std::scoped_lock lock(mutex);
	const auto found = byAddress.find(address);
	if(found == byAddress.end()) return;
	--total;
	if(--found->second == 0) byAddress.erase(found);
}

bool WebShared::isHost(std::string_view host) const { return std::ranges::find(hosts, host) != hosts.end(); }

bool WebShared::isOrigin(std::string_view origin) const {
	if(!publicUrl.empty()) return origin == publicUrl;
	constexpr std::string_view scheme = "http://";
	return origin.starts_with(scheme) && isHost(origin.substr(scheme.size()));
}

WebConnection::WebConnection(std::shared_ptr<WebShared> shared, std::unique_ptr<net::tcp::Connection> connection,
                             Settled settled)
    : shared_(std::move(shared)), connection_(std::move(connection)),
      counted_(net::countedAddress(connection_->peer())), settled_(std::move(settled)) {
	reader_ = std::thread([this] { readLoop(); });
}

WebConnection::~WebConnection() {
	*alive_ = false;
	{
		const std::scoped_lock lock(mutex_);
		stopping_ = true;
	}
	wake_.notify_all();
	connection_->close();
	reader_.join(); // before the writer: an upgrade under way may still start it
	if(writer_.joinable()) writer_.join();
	shared_->leave(counted_);
}

void WebConnection::send(std::string_view message) { queue(net::encodeFrame(net::Opcode::Text, message)); }

void WebConnection::readLoop() {
	const bool socket = serve();
	if(!socket) connection_->close();
	settled_(*this, socket);
	if(!socket) return;
	readFrames();
	post([](WebConnection& connection) { connection.onClosed(); });
}

bool WebConnection::serve() {
	for(std::size_t served = 1;; ++served) {
		const std::size_t head = readUntil(0, true);
		if(head == 0) return false;
		const HttpRequest request = parseRequest(std::string_view(input_).substr(0, head));
		input_.erase(0, head);
		readClient(request);
		if(!admits(request)) return false;
		if(request.upgrade) return upgrade(request);
		if(request.bodyBytes > 0 && input_.size() < request.bodyBytes && readUntil(request.bodyBytes, false) == 0)
			return false;
		const std::string body = input_.substr(0, request.bodyBytes);
		input_.erase(0, request.bodyBytes);
		if(!answer(request, body, served >= shared_->limits.requestsOnOne)) return false;
	}
}

bool WebConnection::admits(const HttpRequest& request) {
	const auto refuse = [&](int status) {
		static_cast<void>(sendAnswer(plainAnswer(status), request, false));
		return false;
	};
	if(request.status != 0) return refuse(request.status);
	if(!shared_->isHost(request.host)) return refuse(403);
	switch(shared_->rate.admit(client_.address)) {
	case net::Admission::Admitted:
		break;
	case net::Admission::Refused:
		return refuse(429);
	case net::Admission::Dropped:
		return false;
	}
	// What changes something, and a WebSocket, must come from a page of this server's own
	const bool changes = request.upgrade || request.method == "POST";
	return !changes || (request.hasOrigin && shared_->isOrigin(request.origin)) || refuse(403);
}

std::size_t WebConnection::readUntil(std::size_t bytes, bool first) {
	const WebLimits& limits = shared_->limits;
	bool begun = !first || !input_.empty();
	auto deadline = Clock::now() + (begun ? limits.headTime : limits.idleTime);
	for(;;) {
		if(bytes > 0 && input_.size() >= bytes) return bytes;
		if(bytes == 0) {
			if(const auto end = requestHeadEnd(input_)) return *end;
			if(input_.size() > maxRequestHeadBytes) {
				static_cast<void>(sendAnswer(plainAnswer(431), {}, false));
				return 0;
			}
		}
		const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now());
		const net::tcp::Received got =
		    left.count() > 0 ? connection_->receive(input_, left) : net::tcp::Received::TimedOut;
		if(got == net::tcp::Received::TimedOut && begun) static_cast<void>(sendAnswer(plainAnswer(408), {}, false));
		if(got != net::tcp::Received::Data) return 0;
		if(!std::exchange(begun, true)) deadline = Clock::now() + limits.headTime;
	}
}

void WebConnection::readClient(const HttpRequest& request) {
	client_ = {.address = counted_, .secure = !shared_->publicUrl.empty()};
	// Only the proxy reaches a server with a public address, and it says whom it speaks for
	if(client_.secure && !request.forwardedFor.empty()) client_.address = net::countedAddress(request.forwardedFor);
}

bool WebConnection::answer(const HttpRequest& request, const std::string& body, bool last) {
	HttpAnswer answer = plainAnswer(500);
	try {
		answer = shared_->handlers.answer(request, body, client_);
	} catch(const std::exception& error) {
		log(LogLevel::Error, std::string("affrescoui_server: a request failed: ") + error.what());
	}
	const bool keepAlive = request.keepAlive && !last;
	return sendAnswer(answer, request, keepAlive) && keepAlive;
}

bool WebConnection::sendAnswer(const HttpAnswer& answer, const HttpRequest& request, bool keepAlive) {
	std::string bytes = answerHead(answer, keepAlive);
	std::string_view rest;
	if(answer.body && request.method != "HEAD" && answer.status != 304) rest = *answer.body;
	bytes += rest.substr(0, chunkBytes); // a small page leaves with its head, in one packet if it fits
	rest.remove_prefix(std::min(rest.size(), chunkBytes));
	if(!connection_->send(bytes, shared_->limits.chunkTime)) return false;
	while(!rest.empty()) {
		if(!connection_->send(rest.substr(0, chunkBytes), shared_->limits.chunkTime)) return false;
		rest.remove_prefix(std::min(rest.size(), chunkBytes));
	}
	return true;
}

bool WebConnection::upgrade(const HttpRequest& request) {
	WebAdmission admission{.status = 500};
	try {
		admission = shared_->handlers.admit(request, client_);
	} catch(const std::exception& error) {
		log(LogLevel::Error, std::string("affrescoui_server: a request failed: ") + error.what());
	}
	if(admission.status != 0) {
		static_cast<void>(sendAnswer(plainAnswer(admission.status), request, false));
		return false;
	}
	path_ = request.path;
	pass_ = std::move(admission.pass);
	std::string head = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
	                   "Sec-WebSocket-Accept: " +
	                   net::acceptKey(request.webSocketKey);
	if(admission.cookie) head += "\r\nSet-Cookie: " + *admission.cookie;
	if(!connection_->send(head + "\r\n\r\n", shared_->limits.chunkTime)) return false;
	frames_.emplace(true, admission.messageBytes > 0 ? admission.messageBytes : shared_->limits.messageBytes)
	    .feed(input_);
	input_.clear();
	writer_ = std::thread([this] { writeLoop(); });
	return true;
}

void WebConnection::readFrames() {
	if(!frames_) return;
	auto& frames = *frames_;
	for(;;) {
		while(auto event = frames.next())
			if(!handle(*event)) return;
		// The writer pings a quiet page, and a page that is there answers
		const net::tcp::Received got =
		    connection_->receive(input_, shared_->limits.heartbeat * 2 + shared_->limits.heartbeat / 2);
		if(got == net::tcp::Received::TimedOut) connection_->close();
		if(got != net::tcp::Received::Data) return;
		frames.feed(input_);
		input_.clear();
	}
}

bool WebConnection::handle(net::FrameEvent& event) {
	using Kind = net::FrameEvent::Kind;
	const auto end = [this](std::uint16_t code, std::string_view reason) {
		queue(net::encodeFrame(net::Opcode::Close, net::closePayload(code, reason)), true);
		return false;
	};
	switch(event.kind) {
	case Kind::Message:
		if(unhandled_.fetch_add(1) >= maxUnhandledMessages) return end(1008, "too many messages");
		post([message = std::move(event.data)](WebConnection& connection) {
			--connection.unhandled_;
			connection.onMessage(message);
		});
		return true;
	case Kind::Ping:
		queue(net::encodeFrame(net::Opcode::Pong, event.data));
		return true;
	case Kind::Pong:
		return true;
	case Kind::Close:
		return end(1000, "");
	case Kind::Error:
		return end(event.code, event.data);
	}
	return false;
}

void WebConnection::queue(std::string bytes, bool last) {
	bool overflow = false;
	{
		const std::scoped_lock lock(mutex_);
		if(finishing_ || stopping_) return;
		overflow = queuedBytes_ + bytes.size() > shared_->limits.queuedBytes;
		if(!overflow) {
			queuedBytes_ += bytes.size();
			output_.push_back(std::move(bytes));
			finishing_ = last;
		}
	}
	if(overflow) connection_->close(); // it reads too slowly: the reader ends, and posts onClosed
	else wake_.notify_one();
}

void WebConnection::writeLoop() {
	for(;;) {
		std::string bytes;
		{
			std::unique_lock lock(mutex_);
			const bool woken = wake_.wait_for(lock, shared_->limits.heartbeat,
			                                  [this] { return stopping_ || finishing_ || !output_.empty(); });
			if(stopping_) return;
			if(!output_.empty()) {
				bytes = std::move(output_.front());
				output_.pop_front();
				queuedBytes_ -= bytes.size();
			} else if(woken) break; // finishing, and all sent
		}
		if(bytes.empty()) bytes = net::encodeFrame(net::Opcode::Ping, {});
		if(!connection_->send(bytes, frameWriteTime)) break;
	}
	connection_->close();
}

void WebConnection::post(std::function<void(WebConnection&)> task) {
	shared_->executor.post([this, alive = alive_, task = std::move(task)] {
		if(*alive) task(*this);
	});
}

} // namespace affresco::server
