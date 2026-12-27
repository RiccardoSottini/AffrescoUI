/// @file
/// The device's end of the link, natively and in a page: the opening, then records, over a DeviceSocket.

#include "affresco/net/DeviceLink.hpp"
#include "affresco/net/Url.hpp"

#include "devices/DeviceAddress.hpp"
#include "devices/DeviceProtocol.hpp"
#include "devices/DeviceSocket.hpp"

#include <deque>
#include <optional>
#include <utility>

namespace affresco::net {

namespace {

/// The most bytes of messages kept until the link opens.
constexpr std::size_t maxWaitingBytes = std::size_t{16} << 20;

/// The longest link readDeviceLink() reads: an address and a code are about 90 bytes.
constexpr std::size_t longestLink = 256;

/// The device's end, as a Channel. Main thread only.
class DeviceLink final : public Channel {
public:
	/// Starts connecting.
	/// @param executor Delivers messages.
	/// @param url The server.
	/// @param credential What the device proves it has.
	/// @param onTicket See openDeviceLink().
	DeviceLink(Executor& executor, const device::DeviceUrl& url, device::Credential credential,
	           std::function<void(const std::string&)> onTicket)
	    : byTicket_(credential.kind == device::SecretKind::Ticket), onTicket_(std::move(onTicket)),
	      opening_(std::in_place, std::move(credential), device::Fresh::random()) {
		device::DeviceSocketEvents events;
		events.opened = [this] { static_cast<void>(socket_->send(opening_->hello())); };
		events.message = [this](const std::string& message) { receive(message); };
		events.closed = [this](int code) { closed(code); };
		socket_ = device::openDeviceSocket(executor, url.address, url.port, std::move(events));
	}

	/// Seals and sends a message, or keeps it until the link is open. If too much waits, the link closes.
	/// @param message The message.
	void send(std::string_view message) override {
		if(ended_) return;
		if(sealer_) {
			sendNow(message);
			return;
		}
		waitingBytes_ += message.size();
		if(waitingBytes_ > maxWaitingBytes) socket_->close();
		else waiting_.emplace_back(message);
	}

private:
	/// Sends a message in records.
	/// @param message The message.
	void sendNow(std::string_view message) {
		device::RecordKind kind = device::RecordKind::Part;
		while(kind == device::RecordKind::Part) {
			const std::string_view part = device::nextPart(message, kind);
			if(!sendRecord(kind, part)) return;
		}
	}

	/// Seals and sends a record; if it can't be sent, the link closes.
	/// @param kind What it holds.
	/// @param data What it carries.
	/// @return Whether it was sent.
	bool sendRecord(device::RecordKind kind, std::string_view data = {}) {
		if(sealer_ && socket_->send(sealer_->seal(kind, data))) return true;
		socket_->close();
		return false;
	}

	/// Handles what the server sent.
	/// @param message A message of the opening, or a record.
	void receive(const std::string& message) {
		if(!opener_) {
			finishOpening(message);
			return;
		}
		const auto record = opener_->open(message);
		if(record) handle(*record); // the last thing done: a handler may destroy this
		else socket_->close();
	}

	/// Answers the server's Challenge, and starts the link.
	/// @param challenge The message.
	void finishOpening(std::string_view challenge) {
		if(!opening_) return; // it failed already
		device::LinkKeys keys;
		const auto proof = opening_->answer(challenge, keys);
		opening_.reset();
		if(!proof || !socket_->send(*proof)) { // not the server that showed the code
			socket_->close();
			return;
		}
		opener_.emplace(std::move(keys.toDevice));
		sealer_.emplace(std::move(keys.toServer));
		for(const std::string& message : std::exchange(waiting_, {})) sendNow(message);
		waitingBytes_ = 0;
	}

	/// Handles a record.
	/// @param record The record.
	void handle(const device::Record& record) {
		switch(record.kind) {
		case device::RecordKind::Part:
		case device::RecordKind::Last: {
			const auto added = parts_.add(record);
			if(added == device::MessageParts::Added::Refused) socket_->close();
			if(added == device::MessageParts::Added::Whole) onMessage(parts_.take());
			return;
		}
		case device::RecordKind::Ping:
			static_cast<void>(sendRecord(device::RecordKind::Pong));
			return;
		case device::RecordKind::Pong:
			return;
		case device::RecordKind::Ticket:
			keepTicket(record.data);
			return;
		case device::RecordKind::TicketKept:
			socket_->close();
			return; // only a device says it
		}
	}

	/// Gives the page its new ticket, then tells the server that the page has it.
	/// @param ticket The ticket.
	void keepTicket(const std::string& ticket) {
		if(!device::Secret::parse(ticket)) {
			socket_->close();
			return;
		}
		if(onTicket_) onTicket_(ticket);
		static_cast<void>(sendRecord(device::RecordKind::TicketKept));
	}

	/// The socket is over.
	/// @param code Its close code.
	void closed(int code) {
		ended_ = true;
		if(byTicket_ && code == static_cast<int>(device::CloseCode::Refused) && onTicket_) onTicket_({});
		onClosed();
	}

	bool byTicket_;                                    ///< It connects again, with a ticket.
	std::function<void(const std::string&)> onTicket_; ///< See openDeviceLink().
	std::optional<device::DeviceOpening> opening_;     ///< Until the link is open.
	std::optional<device::Opener> opener_;             ///< Opens what the server sends, once open.
	std::optional<device::Sealer> sealer_;             ///< Seals what is sent, once open.
	device::MessageParts parts_{maxMessageBytes};      ///< The message being received.
	std::deque<std::string> waiting_;                  ///< Messages sent before the link was open.
	std::size_t waitingBytes_ = 0;                     ///< Their bytes.
	bool ended_ = false;                               ///< onClosed fired.
	std::unique_ptr<device::DeviceSocket> socket_;     ///< The connection; destroyed first, so no event comes after.
};

} // namespace

DeviceLinkText readDeviceLink(std::string_view text) {
	static constexpr std::string_view blank = " \t\r\n";
	static constexpr std::string_view appScheme = "affrescoui:";
	const auto refused = [](LinkProblem problem) { return DeviceLinkText{.url = {}, .problem = problem}; };
	const std::size_t start = text.find_first_not_of(blank);
	if(start == std::string_view::npos) return refused(LinkProblem::Empty);
	text = text.substr(start, text.find_last_not_of(blank) - start + 1U);
	if(text.size() > longestLink) return refused(LinkProblem::NotALink);
	std::string url(text);
	if(url.starts_with(appScheme)) url.replace(0, appScheme.size(), "http:");
	const auto address = parseUrl(std::string_view(url).substr(0, url.find('#')));
	if(!address || address->scheme != "http" || address->target != device::pagePath)
		return refused(LinkProblem::NotALink);
	if(!device::isPrivateAddress(address->host) && !device::isLoopbackAddress(address->host))
		return refused(LinkProblem::NotPrivate);
	const auto read = device::parseDeviceUrl(url);
	if(!read || !read->secret) return refused(LinkProblem::NoCode);
	return {.url = std::move(url), .problem = LinkProblem::None};
}

std::unique_ptr<Channel> openDeviceLink(Executor& executor, std::string_view url, std::string_view ticket,
                                        std::function<void(const std::string&)> onTicket) {
	const auto server = device::parseDeviceUrl(url);
	if(!server) return nullptr;
	const auto secret = server->secret ? server->secret : device::Secret::parse(ticket);
	if(!secret) return nullptr;
	const auto kind = server->secret ? device::SecretKind::Code : device::SecretKind::Ticket;
	return std::make_unique<DeviceLink>(executor, *server, device::credentialOf(kind, *secret), std::move(onTicket));
}

} // namespace affresco::net
