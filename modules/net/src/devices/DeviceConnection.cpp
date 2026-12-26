/// @file
/// One connection to a device server.

#include "devices/DeviceConnection.hpp"

#include "peers/PeerHandshake.hpp"

#include "affresco/core/Log.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace affresco::net::device {

namespace {

constexpr std::size_t maxConnections = 32;           ///< Connections open at once.
constexpr std::size_t maxConnectionsPerAddress = 12; ///< Of one address: a browser loads with six, and links with one.
constexpr std::size_t maxFiles = 20;                 ///< Of them, those a file is sent on: the rest is for links.
constexpr std::size_t maxFilesPerAddress = 8;        ///< Of one address: a browser's six, and two that just ended.
constexpr double failureBurst = 5;                   ///< Wrong secrets one address may try at once.
constexpr double failuresPerSecond = 0.1;            ///< And then, one in ten seconds.

/// The longest the reader waits to write while the link opens.
constexpr std::chrono::seconds openingWriteTimeout{2};
/// The longest one record may take to send: a device that reads nothing for longer is closed.
constexpr std::chrono::seconds writeTimeout{15};
/// The longest one receive() waits on an open link (close() ends it sooner).
constexpr std::chrono::minutes idleWait{10};
/// The most bytes queued for a device: the longest message, and what comes after it. Past it, the device reads too
/// slowly.
constexpr std::size_t maxQueuedBytes = maxMessageBytes;
/// What a queued thing counts for besides its bytes, so that empty ones are bounded too.
constexpr std::size_t queuedOverhead = 64;
/// The most messages posted to the main thread and not handled yet, and their bytes: a device can't make the
/// application hold more.
constexpr std::size_t maxUnhandledMessages = 4096;
constexpr std::size_t maxUnhandledBytes = std::size_t{64} << 20; ///< See maxUnhandledMessages.
/// How many heartbeats a device may be silent for.
constexpr double silentBeats = std::chrono::duration<double>(silenceLimit) / std::chrono::duration<double>(heartbeat);

/// A close frame.
/// @param code The code.
/// @param reason Why, or empty.
std::string closeFrame(std::uint16_t code, std::string_view reason = {}) {
	return encodeFrame(Opcode::Close, closePayload(code, reason));
}

} // namespace

bool OpenConnections::enter(const std::string& address) {
	const std::scoped_lock lock(mutex_);
	if(total_ >= maxConnections) return false;
	Counts& counts = byAddress_[address];
	if(counts.open >= maxConnectionsPerAddress) return false;
	++counts.open;
	++total_;
	return true;
}

bool OpenConnections::enterFile(const std::string& address) {
	const std::scoped_lock lock(mutex_);
	const auto found = byAddress_.find(address);
	if(found == byAddress_.end() || files_ >= maxFiles || found->second.files >= maxFilesPerAddress) return false;
	++found->second.files;
	++files_;
	return true;
}

void OpenConnections::leaveFile(const std::string& address) {
	const std::scoped_lock lock(mutex_);
	const auto found = byAddress_.find(address);
	if(found == byAddress_.end() || found->second.files == 0) return;
	--found->second.files;
	--files_;
}

void OpenConnections::leave(const std::string& address) {
	const std::scoped_lock lock(mutex_);
	const auto found = byAddress_.find(address);
	if(found == byAddress_.end()) return;
	--total_;
	if(--found->second.open == 0) byAddress_.erase(found);
}

DeviceShared::DeviceShared(Executor& mainThread, DeviceServerOptions given)
    : executor(mainThread), options(std::move(given)), site(options.site),
      keys(options.codeLifetime, options.maxDevices), failures(failureBurst, failuresPerSecond) {}

void DeviceShared::setHosts(std::vector<std::string> names) {
	const std::scoped_lock lock(mutex_);
	hosts_ = std::move(names);
}

bool DeviceShared::isHost(std::string_view host) const {
	const std::scoped_lock lock(mutex_);
	return std::ranges::contains(hosts_, host);
}

DeviceConnection::DeviceConnection(std::shared_ptr<DeviceShared> shared, std::unique_ptr<tcp::Connection> connection,
                                   Settled settled)
    : shared_(std::move(shared)), connection_(std::move(connection)), address_(countedAddress(connection_->peer())),
      settled_(std::move(settled)), deadline_(Clock::now() + shared_->options.handshakeTimeout),
      frames_(true, maxOpeningBytes, Opcode::Binary), parts_(shared_->options.maxMessageBytes) {
	reader_ = std::thread([this] { readLoop(); });
}

DeviceConnection::~DeviceConnection() {
	*alive_ = false;
	{
		const std::scoped_lock lock(mutex_);
		stopping_ = true;
	}
	wake_.notify_all();
	connection_->close();
	reader_.join(); // first: it is what starts the writer
	if(writer_.joinable()) writer_.join();
	if(handedOver_) {
		const auto found = shared_->devices.find(device_.id);
		if(found != shared_->devices.end() && found->second == this) shared_->devices.erase(found);
	}
	shared_->connections.leave(address_);
}

void DeviceConnection::send(std::string_view message) {
	queue({.what = Outgoing::What::Message, .data = std::string(message)});
}

void DeviceConnection::handOver() {
	handedOver_ = true;
	shared_->devices[device_.id] = this;
}

void DeviceConnection::replace() {
	hangUp();
	tellClosed();
}

void DeviceConnection::tellClosed() {
	if(!std::exchange(toldClosed_, true)) onClosed();
}

/* The request */

void DeviceConnection::readLoop() {
	const bool accepted = open();
	if(!accepted) connection_->close();
	settled_(*this, accepted);
	if(!accepted) return;
	readRecords();
	shared_->keys.release(device_.id);
	shared_->executor.post([this, alive = alive_] {
		if(*alive) tellClosed();
	});
}

bool DeviceConnection::open() {
	const auto end = readHead();
	if(!end) return false;
	const std::string head = input_.substr(0, *end);
	input_.erase(0, *end);
	const DeviceRequest request = parseDeviceRequest(head);
	if(request.status != 0) return refuse(request.status);
	if(!shared_->isHost(request.host)) return refuse(403);
	if(request.path == linkPath) return upgrade(head, request) && openLink(request.agent);
	if(!shared_->connections.enterFile(address_)) return refuse(503);
	shared_->site.serve(*connection_, request);
	shared_->connections.leaveFile(address_);
	return false;
}

std::optional<std::size_t> DeviceConnection::readHead() {
	std::optional<std::size_t> end;
	while(!(end = peer::headEnd(input_))) {
		if(input_.size() > maxRequestBytes) return refuse(431), std::nullopt;
		const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline_ - Clock::now());
		const tcp::Received got =
		    left.count() > 0 ? connection_->receive(input_, left) : tcp::Received::TimedOut; // the whole head's time
		if(got == tcp::Received::TimedOut) return refuse(408), std::nullopt;
		if(got != tcp::Received::Data) return std::nullopt;
	}
	return end;
}

bool DeviceConnection::refuse(int status) {
	static_cast<void>(connection_->send(deviceRefusal(status), openingWriteTimeout));
	return false;
}

bool DeviceConnection::upgrade(std::string_view head, const DeviceRequest& request) {
	const peer::Upgrade asked = peer::parseUpgrade(head);
	if(asked.status != 0) {
		static_cast<void>(connection_->send(peer::refusalResponse(asked.status, asked.reason), openingWriteTimeout));
		return false;
	}
	// Only the page this server gave out: its address was checked to be this server's
	if(!asked.hasOrigin || asked.origin != "http://" + request.host) return refuse(403);
	return connection_->send(peer::acceptResponse(asked.key), openingWriteTimeout);
}

/* The opening */

bool DeviceConnection::openLink(std::string_view agent) {
	const auto first = openingMessage();
	if(!first) return false;
	const auto hello = parseHello(*first);
	if(!hello) return closeOpening(CloseCode::Protocol, "it speaks another protocol");
	const auto credential = credentialFor(*hello);
	if(!credential) return false;
	ServerOpening opening(*credential, *first, Fresh::random());
	if(opening.challenge().empty()) return closeOpening(CloseCode::Protocol, "its public key is not one");
	if(!connection_->send(encodeFrame(Opcode::Binary, opening.challenge()), openingWriteTimeout)) return false;
	const auto proof = openingMessage();
	if(!proof) return false;
	auto keys = opening.finish(*proof);
	if(keys) return letIn(*hello, agent, std::move(*keys));
	shared_->keys.failed(*hello);
	static_cast<void>(shared_->failures.admit(address_));
	return closeOpening(CloseCode::Refused, "its proof is wrong");
}

std::optional<Credential> DeviceConnection::credentialFor(const Hello& hello) {
	if(!shared_->failures.allows(address_)) {
		closeOpening(CloseCode::Busy, "too many wrong attempts from its address");
		return std::nullopt;
	}
	auto credential = shared_->keys.find(hello);
	if(credential) return credential;
	// It counts against the address, not against the code it doesn't name. A page left open tries an old code: that is
	// no guess
	if(!shared_->keys.wasCode(hello)) static_cast<void>(shared_->failures.admit(address_));
	closeOpening(CloseCode::Refused, "its code or its ticket doesn't work any more");
	return std::nullopt;
}

bool DeviceConnection::letIn(const Hello& hello, std::string_view agent, LinkKeys keys) {
	DeviceKeys::Take take = shared_->keys.take(hello, deviceName(agent));
	if(take.taken == DeviceKeys::Taken::Gone) return closeOpening(CloseCode::Refused, "its code was used or ran out");
	if(take.taken == DeviceKeys::Taken::Full)
		return closeOpening(CloseCode::Busy, "as many devices as allowed are connected");
	device_ = std::move(take.device);
	opener_.emplace(std::move(keys.toServer));
	sealer_.emplace(std::move(keys.toDevice));
	frames_.raiseLimit(maxSealedBytes);
	heard_ = Clock::now().time_since_epoch().count();
	pingAt_ = Clock::now() + shared_->options.heartbeat;
	connection_->waitQuietly();
	queue({.what = Outgoing::What::Ticket, .data = take.ticket.text()});
	writer_ = std::thread([this] { writeLoop(); });
	return true;
}

std::optional<std::string> DeviceConnection::openingMessage() {
	for(;;) {
		frames_.feed(input_);
		input_.clear();
		while(auto event = frames_.next()) {
			if(event->kind == FrameEvent::Kind::Message) return std::move(event->data);
			if(event->kind == FrameEvent::Kind::Close) return std::nullopt;
			if(event->kind == FrameEvent::Kind::Error)
				return closeOpening(CloseCode::Protocol, event->data), std::nullopt;
			// a ping or a pong: no browser sends one, and it buys no time
		}
		const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline_ - Clock::now());
		const tcp::Received got = left.count() > 0 ? connection_->receive(input_, left) : tcp::Received::TimedOut;
		if(got == tcp::Received::TimedOut) return closeOpening(CloseCode::Protocol, "it was too slow"), std::nullopt;
		if(got != tcp::Received::Data) return std::nullopt;
	}
}

bool DeviceConnection::closeOpening(CloseCode code, std::string_view reason) {
	log(LogLevel::Warning, "A device at " + connection_->peer() + " was refused: " + std::string(reason));
	static_cast<void>(connection_->send(closeFrame(static_cast<std::uint16_t>(code)), openingWriteTimeout));
	return false;
}

/* The open link: receiving */

void DeviceConnection::readRecords() {
	for(;;) {
		while(auto event = frames_.next())
			if(!handleFrame(*event)) return;
		const tcp::Received got = connection_->receive(input_, idleWait);
		if(got == tcp::Received::TimedOut) continue;
		if(got != tcp::Received::Data) return;
		frames_.feed(input_);
		input_.clear();
	}
}

bool DeviceConnection::handleFrame(FrameEvent& event) {
	switch(event.kind) {
	case FrameEvent::Kind::Message: {
		if(!opener_) return false; // no link was made yet
		const auto record = opener_->open(event.data);
		if(!record)
			return endLink(static_cast<std::uint16_t>(CloseCode::Protocol), "a message was altered or out of order");
		heard_ = Clock::now().time_since_epoch().count();
		return handleRecord(*record);
	}
	case FrameEvent::Kind::Ping:
		queue({.what = Outgoing::What::Frame, .data = encodeFrame(Opcode::Pong, event.data)});
		return true;
	case FrameEvent::Kind::Pong:
		return true;
	case FrameEvent::Kind::Close:
		queue({.what = Outgoing::What::Close, .data = closeFrame(1000)});
		return false;
	case FrameEvent::Kind::Error:
		return endLink(event.code, event.data);
	}
	return false;
}

bool DeviceConnection::handleRecord(const Record& record) {
	switch(record.kind) {
	case RecordKind::Part:
	case RecordKind::Last:
		switch(parts_.add(record)) {
		case MessageParts::Added::More:
			return true;
		case MessageParts::Added::Whole:
			return deliver(parts_.take());
		case MessageParts::Added::Refused:
			return endLink(1009, "a message is too long, or isn't text");
		}
		return false;
	case RecordKind::Ping:
		queue({.what = Outgoing::What::Pong, .data = {}});
		return true;
	case RecordKind::Pong:
		return true;
	case RecordKind::TicketKept:
		shared_->keys.ticketKept(device_.id);
		return true;
	case RecordKind::Ticket:
		break; // only the server gives tickets
	}
	return endLink(static_cast<std::uint16_t>(CloseCode::Protocol), "it sent what only a server sends");
}

bool DeviceConnection::deliver(std::string message) {
	const std::size_t size = message.size();
	if(unhandled_.fetch_add(1) >= maxUnhandledMessages || unhandledBytes_.fetch_add(size) + size > maxUnhandledBytes)
		return endLink(static_cast<std::uint16_t>(CloseCode::Protocol),
		               "it sends faster than its messages are handled");
	shared_->executor.post([this, alive = alive_, message = std::move(message)] {
		if(!*alive) return;
		--unhandled_;
		unhandledBytes_ -= message.size();
		if(!toldClosed_) onMessage(message);
	});
	return true;
}

bool DeviceConnection::endLink(std::uint16_t code, std::string_view reason) {
	log(LogLevel::Warning, "The link of a device at " + connection_->peer() + " was closed: " + std::string(reason));
	queue({.what = Outgoing::What::Close, .data = closeFrame(code)});
	return false;
}

/* The open link: sending */

void DeviceConnection::queue(Outgoing outgoing) {
	bool overflow = false;
	{
		const std::scoped_lock lock(mutex_);
		if(closing_ || stopping_) return;
		const std::size_t size = outgoing.data.size() + queuedOverhead;
		overflow = size > maxQueuedBytes - queuedBytes_;
		if(!overflow) {
			closing_ = outgoing.what == Outgoing::What::Close;
			queuedBytes_ += size;
			output_.push_back(std::move(outgoing));
		}
	}
	if(overflow) {
		log(LogLevel::Warning, "The link of a device at " + connection_->peer() + " was closed: it reads too slowly");
		connection_->close(); // the reader ends, and posts the close
		return;
	}
	wake_.notify_one();
}

void DeviceConnection::writeLoop() {
	for(bool going = true; going;) {
		std::optional<Outgoing> next; // nothing when it only is time for a Ping
		{
			std::unique_lock lock(mutex_);
			wake_.wait_until(lock, pingAt_, [this] { return stopping_ || !output_.empty(); });
			if(stopping_) return;
			if(!output_.empty()) {
				next = std::move(output_.front());
				output_.pop_front();
				queuedBytes_ -= next->data.size() + queuedOverhead;
			}
		}
		going = (!next || write(*next)) && beat();
	}
	connection_->close();
}

bool DeviceConnection::write(Outgoing& outgoing) {
	switch(outgoing.what) {
	case Outgoing::What::Message: {
		std::string_view rest = outgoing.data;
		RecordKind kind = RecordKind::Part;
		while(kind == RecordKind::Part) {
			const std::string_view part = nextPart(rest, kind);
			if(!sendRecord(kind, part) || !beat()) return false;
		}
		return true;
	}
	case Outgoing::What::Ticket: {
		const bool sent = sendRecord(RecordKind::Ticket, outgoing.data);
		eraseText(outgoing.data);
		return sent;
	}
	case Outgoing::What::Pong:
		return sendRecord(RecordKind::Pong);
	case Outgoing::What::Frame:
		return connection_->send(outgoing.data, writeTimeout);
	case Outgoing::What::Close:
		static_cast<void>(connection_->send(outgoing.data, writeTimeout));
		return false;
	}
	return false;
}

bool DeviceConnection::sendRecord(RecordKind kind, std::string_view data) {
	if(!sealer_) return false; // no link was made yet
	return connection_->send(encodeFrame(Opcode::Binary, sealer_->seal(kind, data)), writeTimeout);
}

bool DeviceConnection::beat() {
	const auto now = Clock::now();
	if(now < pingAt_) return true;
	pingAt_ = now + shared_->options.heartbeat;
	const Clock::duration silence = now.time_since_epoch() - Clock::duration(heard_.load());
	if(silence > shared_->options.heartbeat * silentBeats) {
		log(LogLevel::Info, "The link of a device at " + connection_->peer() + " was closed: it went silent");
		return false;
	}
	return sendRecord(RecordKind::Ping);
}

} // namespace affresco::net::device
