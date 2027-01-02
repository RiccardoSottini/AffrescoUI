/// @file
/// Signing in over HTTP (Routes.hpp).

#include "affresco/signin/Routes.hpp"

#include <algorithm>
#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <utility>

namespace affresco::signin {

namespace {

using server::Refusal;
using server::RefusalKind;

/// The computer's clock. @return Ms since 1970.
std::int64_t timeNow() {
	return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
	    .count();
}

/// An answer as JSON. @param status The status. @param value The body. @return It.
http::Answer jsonAnswer(int status, const json& value) {
	return http::textAnswer(status, "application/json", value.dump(-1, ' ', false, json::error_handler_t::replace));
}

/// A refusal as HTTP says it. @param refusal It. @return The answer.
http::Answer refusedAnswer(const Refusal& refusal) {
	int status = 500;
	if(refusal.kind == RefusalKind::Shape) status = 422;
	else if(refusal.kind == RefusalKind::SignIn) status = 401;
	else if(refusal.kind == RefusalKind::Rule) status = 403;
	else if(refusal.kind == RefusalKind::Missing) status = 404;
	else if(refusal.kind == RefusalKind::Limit) status = 429;
	return jsonAnswer(status, refusal.toJson());
}

/// What a sign-in's body shows. @param body The body. @param device Gets whether a device asks.
/// @return It; std::nullopt if it isn't `{"code"}` or `{"token"}`.
std::optional<Proof> proofIn(const std::string& body, bool& device) {
	try {
		const json said = parseUntrusted(body);
		if(!said.is_object()) return std::nullopt;
		device = said.value("device", false);
		for(const char* way : {"code", "token"})
			if(said.contains(way) && said[way].is_string())
				return Proof{.way = way, .secret = said[way].get<std::string>()};
	} catch(const std::exception&) {
		return std::nullopt;
	}
	return std::nullopt;
}

/// Answers `POST /sign-in`. @param home Where the server is. @param signIn Who is who. @param call The request.
/// @return The answer.
http::Answer entering(server::Home& home, SignIn& signIn, const http::Call& call) {
	bool device = false;
	const std::optional<Proof> proof = proofIn(call.body, device);
	if(!proof)
		return refusedAnswer({.kind = RefusalKind::Shape, .message = R"(Send {"code": ...} or {"token": ...}.)"});
	SignedIn who;
	const server::Answer answer = home.ask([&](server::Server& server) -> server::Answer {
		auto entered = signIn.enter(server, *proof, call.client.address);
		if(auto* refusal = std::get_if<Refusal>(&entered)) return std::move(*refusal);
		who = std::get<SignedIn>(std::move(entered));
		return server::Result{};
	});
	if(const auto* refusal = std::get_if<Refusal>(&answer)) return refusedAnswer(*refusal);
	json said = {{"viewer", {{"id", who.viewer.id}, {"roles", who.viewer.roles}}}, {"until", who.until}};
	if(device) said["session"] = who.session;
	http::Answer entered = jsonAnswer(200, said);
	if(!device) entered.cookies.push_back(cookieOf(who.session, who.until, timeNow()));
	return entered;
}

/// Answers somebody who is signed in, about their grants. @param home Where the server is. @param signIn Who is who.
/// @param call The request. @param says What is answered: a job of the home's. @return The answer.
http::Answer aboutGrants(server::Home& home, SignIn& signIn, const http::Call& call,
                         const std::function<server::Answer(server::Server&, const server::Viewer&)>& says) {
	if(call.crossOrigin) return http::plainAnswer(403);
	const server::Answer answer = home.ask([&](server::Server& server) -> server::Answer {
		auto entered = signIn.enter(server, proofOf(call), call.client.address);
		if(auto* refusal = std::get_if<Refusal>(&entered)) return std::move(*refusal);
		return says(server, std::get<SignedIn>(entered).viewer);
	});
	if(const auto* refusal = std::get_if<Refusal>(&answer)) return refusedAnswer(*refusal);
	return jsonAnswer(200, std::get<server::Result>(answer).value);
}

/// The body of a request about grants. @param body It. @return It; std::nullopt if it isn't an object of JSON.
std::optional<json> objectIn(const std::string& body) {
	try {
		json said = parseUntrusted(body);
		if(said.is_object()) return said;
	} catch(const std::exception&) {
		return std::nullopt;
	}
	return std::nullopt;
}

/// Hands a grant on: `POST /sign-in/grants`. @param home Where the server is. @param signIn Who is who.
/// @param call The request. @return The answer.
http::Answer handingOn(server::Home& home, SignIn& signIn, const http::Call& call) {
	std::optional<json> asked = objectIn(call.body);
	if(!asked) return refusedAnswer({.kind = RefusalKind::Shape, .message = R"(Send {"to": ..., "may": [...]}.)"});
	try {
		if(asked->size() == 1 && asked->contains("grant") && (*asked)["grant"].is_string())
			asked = server::readGrantForm((*asked)["grant"].get<std::string>());
	} catch(const DocumentError& error) {
		return refusedAnswer({.kind = RefusalKind::Shape, .message = error.what(), .at = "grant"});
	}
	return aboutGrants(home, signIn, call, [&](server::Server& server, const server::Viewer& viewer) -> server::Answer {
		auto given = signIn.handOn(server, viewer, *asked);
		if(auto* refusal = std::get_if<Refusal>(&given)) return std::move(*refusal);
		const auto& made = std::get<HandedOn>(given);
		json said = {{viewer.way, made.secret}, {"place", made.place}};
		if(made.until != 0) said["until"] = made.until;
		return server::Result{.value = std::move(said)};
	});
}

/// Takes a grant back: `POST /sign-in/grants/take-back`. @param home Where the server is. @param signIn Who is who.
/// @param call The request. @return The answer.
http::Answer takingBack(server::Home& home, SignIn& signIn, const http::Call& call) {
	const std::optional<json> asked = objectIn(call.body);
	if(!asked || !asked->contains("place") || !(*asked)["place"].is_string())
		return refusedAnswer({.kind = RefusalKind::Shape, .message = R"(Send {"place": ...}.)"});
	return aboutGrants(home, signIn, call, [&](server::Server&, const server::Viewer& viewer) -> server::Answer {
		if(!signIn.takeBack(viewer, (*asked)["place"].get<std::string>()))
			return Refusal{.kind = RefusalKind::Missing, .message = "You handed on nothing under that name."};
		return server::Result{.value = json::object()};
	});
}

/// Adds the routes about grants. @param router Gets them. @param home Where the server is. @param signIn Who is who.
void addGrantRoutes(http::Router& router, server::Home& home, const std::shared_ptr<SignIn>& signIn) {
	const auto add = [&](const std::string& method, const std::string& path, http::Handler handler) {
		http::Route route;
		route.method = method;
		route.path = "/sign-in/grants" + path;
		route.headers = {"authorization"};
		route.cookies = {std::string(sessionCookie)};
		route.bodyBytes = GrantLimits::bytes;
		route.engine = true;
		route.handler = std::move(handler);
		router.add(std::move(route));
	};
	add("POST", "", [&home, signIn](const http::Call& call) { return handingOn(home, *signIn, call); });
	add("POST", "/take-back", [&home, signIn](const http::Call& call) { return takingBack(home, *signIn, call); });
	add("GET", "", [&home, signIn](const http::Call& call) {
		return aboutGrants(home, *signIn, call, [&](server::Server&, const server::Viewer& viewer) -> server::Answer {
			return server::Result{.value = {{"grants", signIn->handedOn(viewer)}}};
		});
	});
}

} // namespace

Proof proofOf(const http::Call& call) {
	constexpr std::string_view bearer = "Bearer ";
	const auto header = call.headers.find("authorization");
	if(header != call.headers.end() && header->second.starts_with(bearer))
		return {.way = "bearer", .secret = header->second.substr(bearer.size()), .stays = false};
	const auto cookie = call.cookies.find(sessionCookie);
	return {.way = "session", .secret = cookie == call.cookies.end() ? "" : cookie->second};
}

http::Cookie cookieOf(const std::string& secret, std::int64_t until, std::int64_t now) {
	const std::int64_t left = secret.empty() ? 0 : std::max<std::int64_t>(0, until - now) / 1000;
	return {.name = std::string(sessionCookie), .value = secret, .keep = std::chrono::seconds(left)};
}

void addRoutes(http::Router& router, server::Home& home, std::shared_ptr<SignIn> signIn) {
	addGrantRoutes(router, home, signIn);
	router.add({.method = "POST",
	            .path = "/sign-in",
	            .bodyBytes = 2048,
	            .engine = true,
	            .handler = [&home, signIn](const http::Call& call) {
		            if(call.crossOrigin) return http::plainAnswer(403);
		            return entering(home, *signIn, call);
	            }});
	router.add({.method = "POST",
	            .path = "/sign-out",
	            .cookies = {std::string(sessionCookie)},
	            .bodyBytes = 2048,
	            .engine = true,
	            .handler = [signIn = std::move(signIn)](const http::Call& call) {
		            const auto cookie = call.cookies.find(sessionCookie);
		            if(cookie != call.cookies.end() && !cookie->second.empty()) signIn->leaveWith(cookie->second);
		            http::Answer left = jsonAnswer(200, json::object());
		            left.cookies.push_back(cookieOf("", 0, 0));
		            return left;
	            }});
}

} // namespace affresco::signin
