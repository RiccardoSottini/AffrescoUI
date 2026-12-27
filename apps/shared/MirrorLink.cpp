/// @file
/// host::MirrorLink: when to connect, with what, and what a closed connection means.

#include "MirrorLink.hpp"

#include <algorithm>
#include <string_view>
#include <utility>

namespace host {

namespace {

/// A channel that also tells when its first message arrives: the other end proved itself, so this one is accepted.
class HeardChannel final : public affresco::Channel {
public:
	/// Takes the channel.
	/// @param inner The channel.
	/// @param heard Told of each message, before it is delivered.
	HeardChannel(std::unique_ptr<affresco::Channel> inner, std::function<void()> heard)
	    : inner_(std::move(inner)), heard_(std::move(heard)) {
		inner_->onMessage.connect([this](const std::string& message) {
			heard_();
			onMessage.emit(message);
		});
		inner_->onClosed.connect([this] { onClosed.emit(); });
	}

	/// Sends a message on it.
	/// @param message The message.
	void send(std::string_view message) override { inner_->send(message); }

private:
	std::unique_ptr<affresco::Channel> inner_; ///< The channel.
	std::function<void()> heard_;              ///< See the constructor.
};

} // namespace

MirrorLink::MirrorLink(MirrorPage page) : page_(std::move(page)), attempt_(std::make_shared<int>(0)) {
	const std::size_t mark = page_.url.find('#');
	address_ = page_.url.substr(0, mark);
	if(mark != std::string::npos && mark + 1U < page_.url.size()) code_ = std::move(page_.url);
	page_.url.clear(); // the secret is kept once, and only until it is used
}

MirrorLink::~MirrorLink() = default;

std::function<void()> MirrorLink::guarded(std::function<void()> task) const {
	return [weak = std::weak_ptr<int>(attempt_), when = *attempt_, task = std::move(task)] {
		const std::shared_ptr<int> attempt = weak.lock();
		if(attempt && *attempt == when) task();
	};
}

void MirrorLink::connect() {
	++*attempt_;
	waiting_ = false;
	accepted_ = false;
	withCode_ = !code_.empty();
	if(!withCode_ && page_.ticket.empty()) return expire();
	if(!opened_) page_.show(MirrorState::Connecting);
	const std::weak_ptr<int> alive = attempt_;
	std::unique_ptr<affresco::Channel> channel =
	    page_.open(withCode_ ? code_ : address_, withCode_ ? std::string() : page_.ticket,
		           [this, alive](const std::string& ticket) {
		               if(alive.expired()) return;
		               if(ticket.empty()) { // the computer doesn't take the one kept any more: closed() follows
			               page_.ticket.clear();
			               return page_.forgetTicket();
		               }
		               page_.ticket = ticket;
		               page_.keepTicket(ticket);
		               code_.clear(); // used: from now on the ticket connects
		               accepted_ = true;
	               });
	if(!channel) return refused();
	page_.use(std::make_unique<HeardChannel>(std::move(channel), [this, alive] {
		if(alive.expired()) return;
		wait_ = firstWaitMs;
		refusals_ = 0;
		accepted_ = true;
		if(opened_ && std::exchange(lost_, false)) page_.show(MirrorState::Open);
	}));
}

void MirrorLink::closed() {
	if(waiting_) return;
	if(accepted_) return retry();
	if(code_.empty() && page_.ticket.empty()) return expire(); // it said so itself
	// Never accepted: the computer refused it, or it isn't there
	page_.probe(address_, [this, attempt = std::weak_ptr<int>(attempt_), when = *attempt_](bool reachable) {
		const std::shared_ptr<int> now = attempt.lock();
		if(!now || *now != when || waiting_) return;
		if(reachable) refused();
		else retry();
	});
}

void MirrorLink::opened() {
	opened_ = true;
	page_.show(MirrorState::Open);
}

void MirrorLink::showing() { opened_ = lost_ = true; }

void MirrorLink::woken() {
	if(waiting_) {
		wait_ = firstWaitMs;
		connect();
	}
}

void MirrorLink::refused() {
	if(withCode_) {
		code_.clear();
		if(page_.ticket.empty()) return expire();
		// The code was scanned before: this device may still be known. After this, outside what refused it
		return page_.after(0.0, guarded([this] { connect(); }));
	}
	if(++refusals_ < mostRefusals) return retry();
	page_.ticket.clear();
	page_.forgetTicket();
	expire();
}

void MirrorLink::retry() {
	waiting_ = lost_ = true;
	page_.show(MirrorState::Lost);
	page_.after(wait_, guarded([this] { connect(); }));
	wait_ = std::min(wait_ * 2.0, longestWaitMs);
}

void MirrorLink::expire() const { page_.show(MirrorState::Expired); }

} // namespace host
