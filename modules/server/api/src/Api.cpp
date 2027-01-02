/// @file
/// The binding's own paths: queries, commands, topics, records, and what describes them (Api.hpp).

#include "affresco/api/Api.hpp"

#include "Binding.hpp"
#include "affresco/api/Reading.hpp"
#include "affresco/api/Writing.hpp"

#include <affresco/core/Sha256.hpp>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace affresco::api {

namespace {

using Shared = std::shared_ptr<const Binding>; ///< The binding, held by each of its routes.
using server::RefusalKind;

/// Whether a viewer is offered a query or a command. @param found The programs' of that kind. @param name Its name.
/// @param program The program. @param viewer Who. @return It, or nullptr: then the server says why in its own words,
/// the same for what isn't there and what isn't for them.
template <class Definitions>
auto offered(const Definitions& found, const std::string& name, const server::Program& program,
             const server::Viewer& viewer) {
	const auto one = found.find(name);
	const bool is = one != found.end() && !viewer.id.empty() && program.offers(one->second, viewer.roles);
	return is ? &one->second : nullptr;
}

/// Answers `GET /api/<query>`. @param binding The binding. @param call The request. @return The answer.
http::Answer query(const Binding& binding, const http::Call& call) {
	const auto who = binding.whoSent(call);
	if(const auto* refusal = std::get_if<server::Refusal>(&who)) return binding.refused(*refusal);
	const auto& caller = std::get<Caller>(who);
	const std::string& name = call.parameters.at("name");
	const auto read = [&](const server::Program& program) -> Read<server::Request> {
		if(const server::Query* query = offered(program.queries(), name, program, caller.viewer))
			return readQuery(call, name, query->arguments);
		server::Request bare;
		bare.name = name;
		return bare;
	};
	return binding.readOrWatch(call, caller, read, "");
}

/// Answers `GET /api/nodes/<id>`. @param binding The binding. @param call The request. @return The answer.
http::Answer node(const Binding& binding, const http::Call& call) {
	const auto who = binding.whoSent(call);
	if(const auto* refusal = std::get_if<server::Refusal>(&who)) return binding.refused(*refusal);
	const auto& caller = std::get<Caller>(who);
	const auto read = [&](const server::Program&) -> Read<server::Request> {
		Read<server::Request> request = readQuery(call, "", {});
		if(auto* asked = std::get_if<server::Request>(&request)) asked->node = call.parameters.at("id");
		return caller.viewer.id.empty() ? server::Request{} : request;
	};
	return binding.readOrWatch(call, caller, read, "");
}

/// Answers `GET /api/topics/<topic>`. @param binding The binding. @param call The request. @return The answer.
http::Answer topic(const Binding& binding, http::Call call) {
	const auto who = binding.whoSent(call);
	if(const auto* refusal = std::get_if<server::Refusal>(&who)) return binding.refused(*refusal);
	const auto& caller = std::get<Caller>(who);
	const std::string name = call.parameters.at("name");
	call.wantsEvents = true; // it has no other form
	const auto read = [&](const server::Program& program) -> Read<server::Request> {
		const server::Definition* found = program.find("deftopic", name);
		const bool hears = found && caller.viewer.hasOneOf(found->options.at("who").get<std::vector<std::string>>());
		if(!caller.viewer.id.empty() && !hears)
			return server::Refusal{
			    .kind = RefusalKind::Missing, .message = "There is no such topic for you.", .at = "topic"};
		server::Request request;
		request.verb = server::Verb::Watch;
		request.name = name;
		request.trace = traceOf(call);
		return request;
	};
	return binding.readOrWatch(call, caller, read, name);
}

/// The answer to something done. @param binding The binding. @param answer The server's. @return It.
http::Answer done(const Binding& binding, const server::Answer& answer) {
	if(const auto* refusal = std::get_if<server::Refusal>(&answer)) return binding.refused(*refusal);
	return runAnswer(std::get<server::Result>(answer));
}

/// Answers `POST /api/<command>`. @param binding The binding. @param call The request. @return The answer.
http::Answer command(const Binding& binding, const http::Call& call) {
	const auto who = binding.whoSent(call);
	if(const auto* refusal = std::get_if<server::Refusal>(&who)) return binding.refused(*refusal);
	const auto& caller = std::get<Caller>(who);
	const std::string& name = call.parameters.at("name");
	if(name == "ask" && !caller.viewer.id.empty())
		return binding.refused(
		    {.kind = RefusalKind::Missing, .message = "This server isn't asked in words.", .at = "command"});
	const Read<server::Request> request = readRun(call, name);
	return done(binding, binding.ask([&](server::Server& server) -> server::Answer {
		if(!offered(server.program().commands(), name, server.program(), caller.viewer)) {
			server::Request bare;
			bare.verb = server::Verb::Run;
			bare.name = name;
			return server.call(caller.viewer, bare);
		}
		if(const auto* refusal = std::get_if<server::Refusal>(&request)) return *refusal;
		return server.call(caller.viewer, std::get<server::Request>(request));
	}));
}

/// Answers `POST /api/undo/<token>`. @param binding The binding. @param call The request. @return The answer.
http::Answer undo(const Binding& binding, const http::Call& call) {
	const auto who = binding.whoSent(call);
	if(const auto* refusal = std::get_if<server::Refusal>(&who)) return binding.refused(*refusal);
	const auto& caller = std::get<Caller>(who);
	const Read<server::Request> request = readRun(call, "undo");
	return done(binding, binding.ask([&](server::Server& server) -> server::Answer {
		const auto* read = std::get_if<server::Request>(&request);
		if(!read && !caller.viewer.id.empty()) return std::get<server::Refusal>(request);
		return server.undo(caller.viewer, call.parameters.at("token"), read ? read->key : "");
	}));
}

/// Answers `GET /api/contract` and `GET /api/openapi.json`, for one of the caller's roles.
/// @param binding The binding. @param call The request. @param openApi Which. @return The answer.
http::Answer contractOf(const Binding& binding, const http::Call& call, bool openApi) {
	const auto who = binding.whoSent(call);
	if(const auto* refusal = std::get_if<server::Refusal>(&who)) return binding.refused(*refusal);
	const server::Viewer& viewer = std::get<Caller>(who).viewer;
	if(viewer.id.empty()) return binding.refused({.kind = RefusalKind::SignIn, .message = "Sign in first.", .at = ""});
	const std::string role = http::queryField(call.query, "role").value_or(viewer.roles.empty() ? "" : viewer.roles[0]);
	if(!std::ranges::contains(viewer.roles, role) || !binding.program().roles().contains(role))
		return binding.refused(
		    {.kind = RefusalKind::Missing, .message = "There is no contract for this role.", .at = "role"});
	http::Answer answer;
	answer.type = "application/json";
	answer.body = binding.contractText(role, openApi);
	answer.tag = '"' + sha256::hex(*answer.body).substr(0, 16) + '"';
	return answer;
}

/// Checks that no name of the program's is one of the binding's own paths. @param program The program.
/// @throws std::invalid_argument If one is.
void checkNames(const server::Program& program) {
	if(program.queries().contains("contract"))
		throw std::invalid_argument(
		    "The query \"contract\" has the name of the path that gives a contract: rename it.");
	if(program.commands().contains("ask"))
		throw std::invalid_argument("The command \"ask\" has the name of the path that is asked in words: rename it.");
}

} // namespace

void addApi(http::Router& router, std::shared_ptr<const server::Program> program, ApiOptions options) {
	checkNames(*program);
	const std::size_t bodyBytes = program->bounds().bodyKb * 1024;
	const Shared binding = std::make_shared<const Binding>(std::move(program), std::move(options));
	const auto add = [&](const char* method, const std::string& path, http::Handler handler) {
		http::Route route;
		route.method = method;
		route.path = binding->options().path + path;
		route.headers = Binding::headers();
		route.cookies = binding->cookies();
		route.engine = true;
		route.handler = std::move(handler);
		if(route.method == "POST") {
			route.headers.emplace_back("idempotency-key");
			route.bodyBytes = bodyBytes;
		}
		router.add(std::move(route));
	};
	add("GET", "/{name}", [binding](const http::Call& call) { return query(*binding, call); });
	add("GET", "/nodes/{id}", [binding](const http::Call& call) { return node(*binding, call); });
	add("GET", "/topics/{name}", [binding](const http::Call& call) { return topic(*binding, call); });
	add("GET", "/contract", [binding](const http::Call& call) { return contractOf(*binding, call, false); });
	add("GET", "/openapi.json", [binding](const http::Call& call) { return contractOf(*binding, call, true); });
	add("POST", "/{name}", [binding](const http::Call& call) { return command(*binding, call); });
	add("POST", "/undo/{token}", [binding](const http::Call& call) { return undo(*binding, call); });
	addOwnRoutes(router, binding);
}

} // namespace affresco::api
