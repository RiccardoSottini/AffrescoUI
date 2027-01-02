/// @file
/// The way from a tool to the running server (Reach.hpp).

#include "Reach.hpp"

#include <affresco/ask/Dialogue.hpp>

#include <any>
#include <utility>
#include <variant>

namespace affresco::agents {

server::Answer Reach::call(const Whom& whom, server::Verb verb, const std::string& name, const json& with) const {
	server::Request request;
	request.verb = verb;
	request.name = name;
	request.with = with;
	request.binding = "mcp";
	if(verb == server::Verb::Run) request.key = whom.key;
	if(options.used) options.used(whom.viewer, (verb == server::Verb::Run ? "commands." : "queries.") + name);
	return options.ask([&](server::Server& server) { return server.call(whom.viewer, request); });
}

server::Answer Reach::undo(const Whom& whom, const std::string& token) const {
	return options.ask([&](server::Server& server) { return server.undo(whom.viewer, token, whom.key); });
}

const Whom& whomOf(const mcp::Request& call) {
	const auto* whom = std::any_cast<std::shared_ptr<Whom>>(&call.context());
	if(!whom || !*whom) throw mcp::ProtocolError(mcp::ErrorCode::Internal, "Nobody is signed in.");
	return **whom;
}

json marked(json value) { return {{"note", ask::dataNote}, {"data", std::move(value)}}; }

json refusedResult(const server::Refusal& refusal) {
	json result = mcp::toolValue(refusal.toJson());
	result["isError"] = true;
	return result;
}

json resultOf(const server::Answer& answer) {
	if(const auto* refusal = std::get_if<server::Refusal>(&answer)) return refusedResult(*refusal);
	const auto& result = std::get<server::Result>(answer);
	json said = marked(result.value);
	said["version"] = result.version;
	if(!result.undo.empty()) said["undo"] = result.undo;
	return mcp::toolValue(said);
}

} // namespace affresco::agents
