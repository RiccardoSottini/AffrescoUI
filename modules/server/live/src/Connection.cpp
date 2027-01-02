/// @file
/// What a client's messages do, and what it is told (Hub.hpp).

#include "Hub.hpp"

#include <algorithm>
#include <utility>
#include <variant>
#include <vector>

namespace affresco::live {

namespace {

using server::Refusal;
using server::RefusalKind;

/// The refusal of whoever hasn't signed in. @return It.
Refusal stranger() { return {.kind = RefusalKind::SignIn, .message = "Say hello first: sign in."}; }

/// The refusal of a verb nobody added. @param verb It. @return It.
Refusal unknown(const std::string& verb) {
	return {.kind = RefusalKind::Missing, .message = "This server doesn't take \"" + verb + "\".", .at = "type"};
}

/// The refusal of a sign-in that has ended. @return It.
Refusal ended() { return {.kind = RefusalKind::SignIn, .message = "You are signed out: sign in again."}; }

} // namespace

Hub::Hub(server::Home& home_, std::shared_ptr<signin::SignIn> signIn_, Options options_)
    : home(home_), signIn(std::move(signIn_)), options(std::move(options_)) {}

void Hub::send(const std::shared_ptr<Connection>& to, std::string text, bool first) {
	server::Home::Word word = [socket = to->socket, text = std::move(text)] { (void)socket->send(text); };
	if(first) home.answer(std::move(word));
	else home.say(std::move(word));
}

void Hub::take(server::Server& server, const std::shared_ptr<Connection>& from, const Incoming& message) {
	if(const auto* hello = std::get_if<Hello>(&message)) return greet(server, from, *hello);
	if(const auto* fault = std::get_if<Fault>(&message)) return send(from, refusedText(fault->id, fault->refusal));
	const auto idOf = [](const auto& asked) -> std::optional<std::uint64_t> {
		if constexpr(requires { asked.id; }) return asked.id;
		else return std::nullopt;
	};
	if(!from->who) return send(from, refusedText(std::visit(idOf, message), stranger()));
	if(const auto* asked = std::get_if<Call>(&message)) return call(server, from, *asked);
	if(const auto* undo = std::get_if<Undo>(&message))
		return send(from,
		            answerText(undo->id, server::Verb::Run, server.undo(from->who->viewer, undo->token, undo->key)));
	if(const auto* unwatch = std::get_if<Unwatch>(&message)) {
		const auto watched = from->watches.find(unwatch->id);
		if(watched == from->watches.end()) return;
		server.unwatch(watched->second);
		from->watches.erase(watched);
		return;
	}
	if(const auto* used = std::get_if<Used>(&message)) return use(from, *used);
	if(const auto* other = std::get_if<Other>(&message)) {
		const auto verb = verbs.find(other->verb);
		if(verb == verbs.end()) return send(from, refusedText(other->id, unknown(other->verb)));
		return verb->second(server, from->who->viewer, *other, [socket = from->socket](const json& reply) {
			(void)socket->send(reply.dump(-1, ' ', false, json::error_handler_t::replace));
		});
	}
	signOut(server, from);
}

void Hub::greet(server::Server& server, const std::shared_ptr<Connection>& from, const Hello& hello) {
	const auto refuse = [&](const Refusal& refusal) { send(from, refusedText(std::nullopt, refusal)); };
	if(from->who) { // it has taken another contract, and says so
		if(!hello.contract.empty() && hello.code.empty() && hello.token.empty() && hello.session.empty())
			return welcome(server, from, hello);
		return refuse({.kind = RefusalKind::Shape, .message = "You have said hello already."});
	}
	if(hello.protocol != protocol)
		return refuse({.kind = RefusalKind::Behind, .message = "This server speaks protocol 1.", .at = "protocol"});
	signin::Proof proof{.way = "session", .secret = from->cookie, .stays = !from->page};
	if(!hello.code.empty()) proof = {.way = "code", .secret = hello.code, .stays = !from->page};
	else if(!hello.token.empty()) proof = {.way = "bearer", .secret = hello.token, .stays = !from->page};
	else if(!hello.session.empty()) proof = {.way = "session", .secret = hello.session, .stays = !from->page};
	else if(from->cookie.empty()) return refuse(stranger());
	auto entered = signIn->enter(server, proof, from->address);
	if(const auto* refusal = std::get_if<Refusal>(&entered)) return refuse(*refusal);
	from->who = std::get<signin::SignedIn>(std::move(entered));
	from->client = hello.client;
	from->caller = "as " + from->who->viewer.id;
	welcome(server, from, hello);
}

void Hub::welcome(server::Server& server, const std::shared_ptr<Connection>& from, const Hello& hello) {
	if(!from->who) return;
	const std::string& contract = hello.contract;
	Welcome said;
	said.viewer = &from->who->viewer;
	said.contract = options.contract ? options.contract(server, from->who->viewer) : server.program().commit();
	from->knows = server.program().versions();
	if(!contract.empty() && contract != said.contract) {
		const auto older = options.versions ? options.versions(contract) : nullptr;
		if(older) from->knows = older;
		said.behind = !older;
	}
	said.version = server.version();
	said.session = std::exchange(from->who->session, {});
	said.until = from->who->until;
	said.wantsUses =
	    !hello.uses.empty() && options.knowsUses && !options.knowsUses(from->who->viewer, from->client, hello.uses);
	send(from, welcomeText(said));
}

// Without a number nobody waits for an answer, and a refusal without one would end the connection
void Hub::use(const std::shared_ptr<Connection>& from, const Used& used) {
	if(!from->who) return;
	const auto why = options.takesUses ? options.takesUses(from->who->viewer, from->client, used.hash, used.uses)
	                                   : std::optional<Refusal>(unknown("uses"));
	if(!used.id) return;
	send(from, why ? refusedText(used.id, *why) : json({{"type", "done"}, {"id", *used.id}}).dump());
}

void Hub::call(server::Server& server, const std::shared_ptr<Connection>& from, const Call& call) {
	if(!from->who) return;
	if(call.request.verb == server::Verb::Watch) return watch(server, from, call);
	server::Request request = call.request;
	request.binding = "live";
	request.knows = from->knows;
	send(from, answerText(call.id, request.verb, server.call(from->who->viewer, request)));
}

void Hub::watch(server::Server& server, const std::shared_ptr<Connection>& from, const Call& call) {
	if(!from->who) return;
	if(from->watches.contains(call.id))
		return send(from, refusedText(call.id, {.kind = RefusalKind::Shape,
		                                        .message = "You watch by this number already.",
		                                        .at = "id"}));
	const bool isTopic = server.program().find("deftopic", call.request.name) != nullptr;
	if(isTopic != call.topic)
		return send(from, refusedText(call.id, {.kind = RefusalKind::Missing,
		                                        .message = "There is no such thing for you.",
		                                        .at = call.topic ? "topic" : "query"}));
	server::Request request = call.request;
	request.binding = "live";
	request.knows = from->knows;
	std::uint64_t number = 0;
	const server::Answer answer = server.watch(
	    from->who->viewer, request, from->key,
	    [this, to = std::weak_ptr(from), id = call.id,
		 topic = call.topic ? call.request.name : ""](const server::Change& change) {
		    if(const auto connection = to.lock()) tell(connection, id, topic, change);
	    },
	    number);
	const auto* result = std::get_if<server::Result>(&answer);
	if(!result) return send(from, answerText(call.id, request.verb, answer));
	from->watches.emplace(call.id, number);
	if(!call.topic) send(from, watchText(call.id, *result)); // a topic has nothing to say until something happens
}

void Hub::tell(const std::shared_ptr<Connection>& to, std::uint64_t id, const std::string& topic,
               const server::Change& change) {
	if(change.ended) {
		to->watches.erase(id);
		return send(to, refusedText(id, *change.ended), false);
	}
	if(!last_ || change.number != lastNumber_) { // written out once, however many are told
		lastNumber_ = change.number;
		last_ = std::make_shared<const std::string>(topic.empty() ? sharedText(change.version, "patch", change.patch)
		                                                          : sharedText(change.version, "value", change.value));
	}
	// NOLINTNEXTLINE(bugprone-exception-escape): only running out of memory escapes, and the home goes on
	home.say([socket = to->socket, id, topic, shared = last_] {
		(void)socket->send(topic.empty() ? changeText(id, *shared) : eventText(id, topic, *shared));
	});
}

void Hub::signOut(server::Server& server, const std::shared_ptr<Connection>& from) {
	if(!from->who) return;
	const std::string place = from->who->place;
	if(!place.empty()) signIn->leave(place); // whoever else has the session ends with it, below
	std::vector<std::shared_ptr<Connection>> same;
	for(const auto& [key, one] : connections)
		if(one == from || (!place.empty() && one->who && one->who->place == place)) same.push_back(one);
	for(const auto& one : same) end(server, one, ended());
}

void Hub::end(server::Server& server, const std::shared_ptr<Connection>& one, const Refusal& why) {
	server.leave(one->key);
	one->watches.clear();
	one->who.reset();
	home.say([socket = one->socket, text = refusedText(std::nullopt, why)] {
		(void)socket->send(text);
		socket->close(1008, "signed out");
	});
}

void Hub::leave(server::Server& server, const std::shared_ptr<Connection>& gone) {
	if(connections.erase(gone->key) == 0) return;
	server.leave(gone->key);
	gone->watches.clear();
	--open;
}

bool Hub::stands(server::Server& server, Connection& one) const { return !one.who || signIn->stands(server, *one.who); }

void Hub::checkAll(server::Server& server) {
	endings_ = signIn->endings();
	std::vector<std::shared_ptr<Connection>> gone;
	for(const auto& [key, one] : connections)
		if(!stands(server, *one)) gone.push_back(one);
	for(const auto& one : gone) end(server, one, ended());
}

void Hub::tend(server::Server& server) {
	std::vector<std::shared_ptr<Connection>> closed;
	const auto now = std::chrono::steady_clock::now();
	for(const auto& [key, one] : connections) {
		if(one->closed) closed.push_back(one);
		else if(!one->who && now - one->opened > options.hello)
			home.say([socket = one->socket] { socket->close(1008, "nobody signed in"); });
	}
	for(const auto& one : closed) leave(server, one);
	if(signIn->endings() != endings_) return checkAll(server);
	// Each is looked at about once a minute, a few at a time
	auto next = connections.upper_bound(looked_);
	for(std::size_t left = connections.size() / 60 + 1; left > 0 && !connections.empty(); --left) {
		if(next == connections.end()) next = connections.begin();
		looked_ = next->first;
		const std::shared_ptr<Connection> one = next->second;
		++next;
		if(!stands(server, *one)) end(server, one, ended());
	}
}

} // namespace affresco::live
