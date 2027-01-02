/// @file
/// The conversations of a server's agents, and what a request of each kind does with them (Agents.hpp).

#include "affresco/agents/Agents.hpp"

#include "Conversation.hpp"

#include <affresco/net/Random.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <span>
#include <utility>
#include <vector>

namespace affresco::agents {

namespace {

constexpr std::string_view sessionHeader = "mcp-session-id";       ///< Names the conversation.
constexpr std::string_view versionHeader = "mcp-protocol-version"; ///< Names the protocol's version.

/// A name nobody can guess. @return 64 hexadecimal digits.
std::string newName() {
	std::array<std::byte, 32> random{};
	net::fillRandom(random);
	constexpr std::string_view digits = "0123456789abcdef";
	std::string name;
	for(const std::byte one : random) {
		name += digits[std::to_integer<std::size_t>(one >> 4U)];
		name += digits[std::to_integer<std::size_t>(one & std::byte{15})];
	}
	return name;
}

/// An answer that is an error of the protocol's. @param status The HTTP status. @param code The error's.
/// @param message What the client is told. @return It.
http::Answer fault(int status, mcp::ErrorCode code, const std::string& message) {
	const json said = {
	    {"jsonrpc", "2.0"}, {"id", nullptr}, {"error", {{"code", static_cast<int>(code)}, {"message", message}}}};
	return http::textAnswer(status, "application/json", said.dump());
}

/// A header of a request. @param call The request. @param name Its name. @return Its value, or "".
std::string headerOf(const http::Call& call, std::string_view name) {
	const auto found = call.headers.find(name);
	return found == call.headers.end() ? "" : found->second;
}

/// That somebody has to sign in. @param message Why. @return The answer.
http::Answer signInFirst(const std::string& message) {
	http::Answer answer = fault(401, mcp::ErrorCode::InvalidRequest, message);
	answer.headers.push_back({.name = "WWW-Authenticate", .value = "Bearer"});
	return answer;
}

} // namespace

/// The conversations, and what each set of roles is offered.
struct Agents::Impl {
	/// Holds none yet. @param program The program. @param given What the binding was handed.
	Impl(std::shared_ptr<const server::Program> program, AgentsOptions given)
	    : reach(std::make_shared<Reach>(std::move(program), std::move(given))) {}

	/// The time. @return It, in ms since 1970.
	[[nodiscard]] std::int64_t now() const {
		if(reach->options.clock) return reach->options.clock();
		using std::chrono::duration_cast;
		return duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
	}
	/// Answers a request of somebody who is signed in. @param call It. @param caller Who. @param here The
	/// conversations.
	/// @return The answer.
	http::Answer from(const http::Call& call, const Caller& caller, const std::weak_ptr<Impl>& here);
	/// Hands a message on: to the conversation it is of, or to the one it begins. @param call The request.
	/// @param caller Who. @param talk The conversation it names, or null. @param here The conversations.
	/// @return The answer.
	http::Answer handed(const http::Call& call, const Caller& caller, const std::shared_ptr<Conversation>& talk,
	                    const std::weak_ptr<Impl>& here);
	/// Begins a conversation with its first message. @param call The request. @param message The message, an
	/// `initialize`. @param caller Who. @param here The conversations. @return The answer.
	http::Answer begun(const http::Call& call, const Message& message, const Caller& caller,
	                   const std::weak_ptr<Impl>& here);
	/// What some roles are offered. @param roles They. @return It.
	std::shared_ptr<Offer> offerTo(std::vector<std::string> roles);
	/// Which conversation makes room for another, with the mutex held: the oldest of its sign-in or of its person, once
	/// they have as many as they may. @param made The other. @return Its name, or "".
	[[nodiscard]] std::string making(const Conversation& made) const;
	/// Puts a conversation among the others, and takes out those it takes the place of. @param name Its name.
	/// @param made It. @param gone Gets those. @return false if there are too many.
	bool put(const std::string& name, const std::shared_ptr<Conversation>& made,
	         std::vector<std::shared_ptr<Conversation>>& gone);
	/// A conversation that is under way. @param name Its name. @param session Whose sign-in must have begun it.
	/// @return It, or null.
	std::shared_ptr<Conversation> named(const std::string& name, const std::string& session);
	/// Ends one. @param name Its name.
	void end(const std::string& name);
	/// Ends some that were taken out. @param gone They.
	static void end(const std::vector<std::shared_ptr<Conversation>>& gone) {
		for(const auto& one : gone) {
			one->end();
			if(one->ended) one->ended();
		}
	}

	std::shared_ptr<Reach> reach;                                       ///< The way to the server.
	mutable std::mutex mutex;                                           ///< Guards the next three.
	std::map<std::string, std::shared_ptr<Conversation>> conversations; ///< By name.
	std::uint64_t turns = 0;                                            ///< Uses so far, of all of them.
	bool over = false;                                                  ///< None begins any more.
	std::mutex offering;                                                ///< Guards offers.
	std::map<std::vector<std::string>, std::shared_ptr<Offer>> offers;  ///< By the roles.
};

std::shared_ptr<Offer> Agents::Impl::offerTo(std::vector<std::string> roles) {
	std::ranges::sort(roles);
	const std::scoped_lock lock(offering);
	std::shared_ptr<Offer>& offer = offers[roles];
	try {
		if(!offer) offer = std::make_shared<Offer>(reach, roles);
	} catch(...) {
		offers.erase(roles);
		throw;
	}
	return offer;
}

std::string Agents::Impl::making(const Conversation& made) const {
	const Limits& limits = reach->options.limits;
	std::size_t ofSession = 0;
	std::size_t ofPerson = 0;
	std::map<std::string, std::size_t> ofGrants;
	for(const auto& [name, one] : conversations) {
		if(one->session() == made.session()) ++ofSession;
		if(one->viewer().id != made.viewer().id) continue;
		++ofPerson;
		++ofGrants[one->viewer().grant];
	}
	const bool full = ofPerson >= limits.conversationsOfOne;
	if(ofSession < limits.conversationsEach && !full) return "";
	const auto goes = [&](const Conversation& one) {
		if(ofSession >= limits.conversationsEach) return one.session() == made.session();
		const auto fewer = [](const auto& some, const auto& other) { return some.second < other.second; };
		return one.viewer().id == made.viewer().id &&
		       one.viewer().grant == std::ranges::max_element(ofGrants, fewer)->first;
	};
	std::string oldest;
	std::uint64_t turn = 0;
	for(const auto& [name, one] : conversations)
		if(goes(*one) && (oldest.empty() || one->turn < turn)) {
			oldest = name;
			turn = one->turn;
		}
	return oldest;
}

bool Agents::Impl::put(const std::string& name, const std::shared_ptr<Conversation>& made,
                       std::vector<std::shared_ptr<Conversation>>& gone) {
	const Limits& limits = reach->options.limits;
	const std::scoped_lock lock(mutex);
	if(over) return false;
	if(const auto oldest = conversations.find(making(*made)); oldest != conversations.end()) {
		gone.push_back(oldest->second);
		conversations.erase(oldest);
	}
	if(conversations.size() >= limits.conversations) return false;
	made->used = now();
	made->turn = ++turns;
	conversations.emplace(name, made);
	return true;
}

std::shared_ptr<Conversation> Agents::Impl::named(const std::string& name, const std::string& session) {
	const std::scoped_lock lock(mutex);
	const auto found = conversations.find(name);
	if(found == conversations.end() || found->second->session() != session) return nullptr;
	found->second->used = now();
	found->second->turn = ++turns;
	return found->second;
}

void Agents::Impl::end(const std::string& name) {
	std::vector<std::shared_ptr<Conversation>> gone;
	{
		const std::scoped_lock lock(mutex);
		const auto found = conversations.find(name);
		if(found == conversations.end()) return;
		gone.push_back(found->second);
		conversations.erase(found);
	}
	end(gone);
}

http::Answer Agents::Impl::begun(const http::Call& call, const Message& message, const Caller& caller,
                                 const std::weak_ptr<Impl>& here) {
	const std::string name = newName();
	Whom whom{.viewer = caller.viewer, .connection = "mcp " + name};
	if(whom.viewer.agent.empty()) whom.viewer.agent = "mcp"; // whoever speaks this protocol reads as an agent does
	const auto made =
	    std::make_shared<Conversation>(reach, offerTo(caller.viewer.roles), std::move(whom), caller.session);
	made->begin();
	if(reach->options.begins)
		made->ended = reach->options.begins(caller.session, [here, name = name] {
			if(const auto held = here.lock()) held->end(name);
		});
	std::vector<std::shared_ptr<Conversation>> gone;
	const bool isIn = put(name, made, gone);
	if(!isIn) gone.push_back(made);
	end(gone);
	if(!isIn) return fault(503, mcp::ErrorCode::InvalidRequest, "Too many agents are connected: try again later.");
	http::Answer answer = made->take(message, call.body);
	answer.headers.push_back({.name = "Mcp-Session-Id", .value = name});
	return answer;
}

http::Answer Agents::Impl::from(const http::Call& call, const Caller& caller, const std::weak_ptr<Impl>& here) {
	const std::string version = headerOf(call, versionHeader);
	if(!version.empty() && !mcp::speaks(version))
		return fault(400, mcp::ErrorCode::InvalidRequest, "This version of the protocol isn't spoken here.");
	const std::string name = headerOf(call, sessionHeader);
	const std::shared_ptr<Conversation> talk = name.empty() ? nullptr : named(name, caller.session);
	if(!name.empty() && !talk)
		return fault(404, mcp::ErrorCode::InvalidRequest, "This session is over: begin another.");
	if(call.method == "DELETE" && talk) {
		end(name);
		return http::plainAnswer(204);
	}
	if(call.method != "POST" && !talk)
		return fault(400, mcp::ErrorCode::InvalidRequest, "Which session? Say it in Mcp-Session-Id.");
	if(!call.wantsEvents)
		return fault(406, mcp::ErrorCode::InvalidRequest, "Accept both application/json and text/event-stream.");
	return call.method == "POST" ? handed(call, caller, talk, here) : talk->listen();
}

http::Answer Agents::Impl::handed(const http::Call& call, const Caller& caller,
                                  const std::shared_ptr<Conversation>& talk, const std::weak_ptr<Impl>& here) {
	const std::optional<Message> message = readMessage(call.body);
	if(!message) return fault(400, mcp::ErrorCode::InvalidRequest, "The body is one JSON-RPC 2.0 message.");
	const bool begins = message->method == "initialize" && !message->id.is_null();
	if(begins == (talk != nullptr))
		return fault(400, mcp::ErrorCode::InvalidRequest, "A session begins with \"initialize\", once.");
	return talk ? talk->take(*message, call.body) : begun(call, *message, caller, here);
}

Agents::Agents(std::shared_ptr<const server::Program> program, AgentsOptions options)
    : impl_(std::make_shared<Impl>(std::move(program), std::move(options))) {}

Agents::~Agents() {
	try {
		stop();
	} catch(...) { // no memory to end each in turn: they end as the requests that hold them do
		impl_->over = true;
	}
}

http::Answer Agents::answer(const http::Call& call) {
	const auto who = impl_->reach->options.signIn(call);
	if(const auto* refusal = std::get_if<server::Refusal>(&who)) {
		if(refusal->kind == server::RefusalKind::SignIn) return signInFirst(refusal->message);
		return fault(refusal->later ? 429 : 503, mcp::ErrorCode::InvalidRequest, refusal->message);
	}
	const Caller& caller = std::get<Caller>(who);
	if(caller.viewer.id.empty()) return signInFirst("Sign in first: send Authorization: Bearer with a token.");
	try {
		return impl_->from(call, caller, impl_);
	} catch(const std::exception&) { // what it says may quote a record
		return fault(500, mcp::ErrorCode::Internal, "This couldn't be answered.");
	}
}

void Agents::use(std::shared_ptr<const server::Program> program) {
	impl_->reach->use(std::move(program));
	std::vector<std::shared_ptr<Conversation>> gone;
	const std::scoped_lock lock(impl_->offering);
	for(auto one = impl_->offers.begin(); one != impl_->offers.end();) {
		try {
			one->second->renew();
			++one;
		} catch(const std::exception&) { // no such role any more
			const std::scoped_lock held(impl_->mutex);
			std::erase_if(impl_->conversations, [&](const auto& talk) {
				if(talk.second->offer() != one->second) return false;
				gone.push_back(talk.second);
				return true;
			});
			one = impl_->offers.erase(one);
		}
	}
	Impl::end(gone);
}

void Agents::tidy() {
	std::vector<std::shared_ptr<Conversation>> gone;
	{
		const std::int64_t since = impl_->now() - impl_->reach->options.limits.idleMs;
		const std::scoped_lock lock(impl_->mutex);
		std::erase_if(impl_->conversations, [&](const auto& talk) {
			if(talk.second->used >= since || talk.second->heard()) return false;
			gone.push_back(talk.second);
			return true;
		});
	}
	Impl::end(gone);
}

void Agents::stop() {
	std::vector<std::shared_ptr<Conversation>> gone;
	{
		const std::scoped_lock lock(impl_->mutex);
		impl_->over = true;
		for(const auto& [name, talk] : impl_->conversations) gone.push_back(talk);
		impl_->conversations.clear();
	}
	Impl::end(gone);
}

std::size_t Agents::open() const {
	const std::scoped_lock lock(impl_->mutex);
	return impl_->conversations.size();
}

void addTo(http::Router& router, const std::string& path, std::shared_ptr<Agents> agents, std::size_t bodyBytes) {
	const auto handler = [agents = std::move(agents)](const http::Call& call) { return agents->answer(call); };
	for(const char* method : {"POST", "GET", "DELETE"}) {
		http::Route route;
		route.method = method;
		route.path = path;
		route.headers = {"authorization", std::string(sessionHeader), std::string(versionHeader)};
		route.bodyBytes = bodyBytes;
		route.engine = true;
		route.handler = handler;
		router.add(std::move(route));
	}
}

} // namespace affresco::agents
