/// @file
/// The way from a route to the server (Way.hpp).

#include "Way.hpp"

namespace affresco::graphql {

std::variant<api::Caller, server::Refusal> Way::whoSent(const http::Call& call) const {
	std::variant<api::Caller, server::Refusal> who = api::Caller{};
	if(options_.signIn) who = options_.signIn(call);
	const auto* caller = std::get_if<api::Caller>(&who);
	if(caller && caller->viewer.id.empty())
		return server::Refusal{.kind = server::RefusalKind::SignIn, .message = "Sign in first."};
	return who;
}

server::Answer Way::ask(const std::function<server::Answer(server::Server&)>& question) const {
	bool asked = false;
	server::Answer answer = options_.ask([&](server::Server& server) {
		asked = true;
		return question(server);
	});
	if(auto* refusal = std::get_if<server::Refusal>(&answer); refusal && !asked) refusal->later = true; // it is busy
	return answer;
}

void Way::unwatch(std::uint64_t watch) const {
	if(options_.post([watch](server::Server& server) { server.unwatch(watch); })) return;
	(void)options_.ask([watch](server::Server& server) -> server::Answer { // too much waits: wait too
		server.unwatch(watch);
		return server::Result{};
	});
}

std::function<void()> Way::streaming(const api::Caller& caller, std::function<void()> end) const {
	if(!options_.streaming || caller.session.empty()) return {};
	return options_.streaming(caller.session, std::move(end));
}

std::vector<std::string> Way::cookies() const {
	if(options_.sessionCookie.empty()) return {};
	return {options_.sessionCookie};
}

} // namespace affresco::graphql
