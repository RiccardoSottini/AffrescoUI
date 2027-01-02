/// @file
/// The wire of a client's connection: opened, signed in, lost and opened again.

#include "affresco/remote/Connection.hpp"

#include <algorithm>
#include <utility>

namespace affresco::remote {

namespace {

/// How long the wire stays after a sign-out, for the server to hear of it, in milliseconds.
constexpr int farewell = 2000;

/// The wait before a try. @param options The connection's. @param attempts The tries so far. @return Milliseconds:
/// doubled each time, and spread by chance between a half and all of it.
int waitOf(const Options& options, int attempts) {
	const int doubled = options.firstWait << std::min(attempts, 16);
	const int longest = doubled > 0 ? std::min(doubled, options.longestWait) : options.longestWait;
	return static_cast<int>(longest * (0.5 + options.chance() / 2));
}

} // namespace

std::string_view nameOf(State state) noexcept {
	return state == State::Live ? "live" : state == State::Behind ? "behind" : "offline";
}

std::string liveAddress(std::string_view server) {
	while(server.ends_with('/')) server.remove_suffix(1);
	if(server.starts_with("https://")) return "wss://" + std::string(server.substr(8)) + "/live";
	if(server.starts_with("http://")) return "ws://" + std::string(server.substr(7)) + "/live";
	return std::string(server) + "/live";
}

Connection::Connection(network::Network& network, Options options, Told told)
    : network_(network), options_(std::move(options)), told_(std::move(told)) {}

Connection::~Connection() { alive_.reset(); }

void Connection::open() {
	if(wanted_) return;
	wanted_ = true;
	connect();
}

void Connection::signIn(std::string way, std::string secret) {
	if(way == "session") session_ = std::move(secret);
	else {
		if(!session_.empty() && told_.session) told_.session("");
		session_.clear();
		way_ = std::move(way);
		secret_ = std::move(secret);
	}
	signedOut_ = false;
	refused_.reset();
	attempts_ = 0;
	drop();
	if(wanted_) connect();
}

void Connection::signOut() {
	if(ready_) say(messageText({{"type", "signOut"}}));
	if(told_.session) told_.session("");
	session_.clear();
	way_.clear();
	secret_.clear();
	viewer_ = nullptr;
	person_ = nullptr;
	signedOut_ = true;
	drop(ready_ ? farewell : 0);
	if(forgetPerson("Signed out.")) settle();
}

bool Connection::forgetPerson(const std::string& why) {
	const std::weak_ptr<bool> alive(alive_);
	kept_.clear();
	std::vector<std::function<void()>> readers; // told once nothing of the person is left to read
	for(auto& [id, watch] : watches_) {
		watch.value.reset();
		watch.version.reset();
		if(watch.changed) readers.push_back(watch.changed);
	}
	for(const std::deque<Call> calls = std::exchange(calls_, {}); const Call& call : calls)
		if(call.told) call.told(Refusal{.kind = "signIn", .message = why});
	for(const auto& reader : readers)
		if(alive.lock()) reader();
	return !alive.expired();
}

void Connection::connect() {
	const std::uint64_t wire = ++wire_;
	ready_ = false;
	const auto alive = std::weak_ptr<bool>(alive_);
	const auto current = [this, alive, wire] { return alive.lock() && wire == wire_; };
	network::SocketHandlers handlers;
	handlers.opened = [this, current] {
		if(current()) opened();
	};
	handlers.message = [this, current](const std::string& text) {
		if(current()) received(text);
	};
	handlers.closed = [this, current](const std::optional<network::Failure>&) {
		if(current()) lost();
	};
	socket_ = network_.connect(options_.address, {}, std::move(handlers));
	settle();
}

void Connection::opened() {
	if(options_.uses) uses_ = options_.uses();
	Hello hello{.client = options_.client,
	            .contract = options_.contract,
	            .uses = options_.uses ? uses_.hash() : std::string(),
	            .device = options_.device,
	            .locale = options_.locale,
	            .way = way_,
	            .secret = secret_};
	if(!session_.empty()) {
		hello.way = "session";
		hello.secret = session_;
	}
	say(helloText(hello));
	options_.later(options_.answerWithin, [this, alive = std::weak_ptr<bool>(alive_), wire = wire_] {
		if(alive.lock() && wire == wire_ && !ready_) lost(); // it was let in, and nobody spoke
	});
}

void Connection::received(const std::string& text) {
	Incoming message = readMessage(text);
	const auto alive = std::weak_ptr<bool>(alive_);
	if(const auto* welcome = std::get_if<Welcome>(&message)) return welcomed(*welcome);
	if(auto* refused = std::get_if<Refused>(&message)) {
		if(!refused->id) return refusedAll(std::move(refused->refusal));
		refusedCall(*refused->id, std::move(refused->refusal));
	} else if(auto* result = std::get_if<Result>(&message)) answered(std::move(*result), text.size());
	else if(const auto* change = std::get_if<Changed>(&message)) changed(*change, text.size());
	else if(const auto* offer = std::get_if<Offer>(&message)) offered(*offer);
	else if(const auto* event = std::get_if<Event>(&message)) {
		const auto heard = watches_.find(event->id);
		if(heard != watches_.end() && heard->second.happened) {
			const std::function<void(const json&)> happened = heard->second.happened; // it may stop hearing
			happened(event->value);
		}
	} else if(std::holds_alternative<Moving>(message)) {
		drop();
		retry(true);
	}
	if(!alive.lock()) return;
	refresh();
	settle();
}

void Connection::keepSession(const std::string& session) {
	if(session.empty() || session == session_) return;
	session_ = session;
	if(told_.session) told_.session(session_);
	if(way_ == "code") secret_.clear(); // a code is used once: the session takes its place
}

void Connection::welcomed(const Welcome& welcome) {
	const auto alive = std::weak_ptr<bool>(alive_);
	json person = welcome.viewer.value("id", welcome.viewer);
	const bool another = !person_.is_null() && person != person_;
	person_ = std::move(person);
	viewer_ = welcome.viewer;
	if(another && !forgetPerson("Somebody else signed in.")) return; // before anything is asked or sent as them
	const bool first = !std::exchange(ready_, true);                 // else it answers take()
	attempts_ = 0;
	failed_ = false;
	refused_.reset();
	contract_ = welcome.contract;
	keepSession(welcome.session);
	if(welcome.wantsUses) say(messageText({{"type", "uses"}, {"hash", uses_.hash()}, {"uses", uses_.toJson()}}));
	if(first) caughtUp_ = next_;
	if(contract_ != options_.contract) seek(contract_);
	held_ = held_ || (first && welcome.behind && seeking_ != 0);
	if(first && !held_) begin();
	if(alive.lock()) settle();
}

void Connection::refusedAll(Refusal refusal) {
	const bool signIn = refusal.kind == "signIn";
	refused_ = std::move(refusal);
	drop();
	if(!signIn) { // the contract is too old, or too many knocked: it may be let in later
		failed_ = true;
		return retry(false);
	}
	if(!session_.empty()) { // the session ended: with a token there is another way in
		session_.clear();
		if(told_.session) told_.session("");
		if(!way_.empty() && !secret_.empty()) return retry(true);
	}
	signedOut_ = true;
	settle();
}

void Connection::lost() {
	const bool was = ready_;
	drop();
	failed_ = !was;
	retry(was);
}

void Connection::drop(int linger) {
	++wire_;
	ready_ = false;
	asked_.clear();
	again_.clear();
	held_ = false;
	seeking_ = 0;
	sought_.clear();
	for(auto& [id, watch] : watches_) watch.again = false;
	for(Call& call : calls_) call.sent = false;
	if(!socket_) return;
	// It may be the one speaking: it goes once its handler has returned
	options_.later(linger,
	               [socket = std::shared_ptr<network::WebSocket>(std::move(socket_))] mutable { socket.reset(); });
}

void Connection::retry(bool soon) {
	const int wait = waitOf(options_, soon ? 0 : ++attempts_);
	options_.later(wait, [this, alive = std::weak_ptr<bool>(alive_), wire = wire_] {
		if(alive.lock() && wire == wire_ && wanted_ && !signedOut_) connect();
	});
	settle();
}

void Connection::say(const std::string& text) {
	if(socket_) static_cast<void>(socket_->send(text)); // one that can't be sent is a wire about to close
}

void Connection::settle() {
	const bool out = signedOut_ || failed_;
	const auto late = [this](std::uint64_t id) {
		const auto watch = watches_.find(id);
		return id < caughtUp_ && (watch == watches_.end() || !watch->second.again);
	};
	const bool caughtUp = ready_ && !held_ && std::ranges::none_of(asked_, late);
	const State state = out ? State::Offline : caughtUp ? State::Live : State::Behind;
	state_ = state;
	if(told_.changed) told_.changed();
}

} // namespace affresco::remote
