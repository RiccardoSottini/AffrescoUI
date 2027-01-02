/// @file
/// The engine's own tools (Offer.hpp).

#include "Offer.hpp"

#include <affresco/ask/Definitions.hpp>
#include <affresco/contract/Contract.hpp>

#include <algorithm>
#include <utility>

namespace affresco::agents {

namespace {

constexpr std::size_t mostText = 200; ///< Of a commit, a trace or a token.

/// The schema of a tool's arguments. @param properties Each one's. @param required Those that must be given.
/// @return It.
json schema(json properties, std::vector<std::string> required) {
	return {{"type", "object"},
	        {"properties", std::move(properties)},
	        {"required", std::move(required)},
	        {"additionalProperties", false}};
}
/// The schema of a text. @param about What it is for. @param most Its longest. @return It.
json textOf(const std::string& about, std::size_t most = mostText) {
	return {{"type", "string"}, {"description", about}, {"minLength", 1}, {"maxLength", most}};
}
/// The hints of a tool that only reads. @return Them.
json onlyReads() { return {{"readOnlyHint", true}, {"openWorldHint", false}}; }

/// An argument that is a text. @param call The call. @param name Its name. @param most Its longest. @return It.
/// @throws mcp::ProtocolError If it isn't one.
std::string argument(const mcp::Request& call, const char* name, std::size_t most = mostText) {
	const auto found = call.arguments().find(name);
	if(found == call.arguments().end() || !found->is_string() || found->get_ref<const std::string&>().empty() ||
	   found->get_ref<const std::string&>().size() > most)
		throw mcp::ProtocolError(mcp::ErrorCode::InvalidParams,
		                         "\"" + std::string(name) + "\" is a text of 1 to " + std::to_string(most) + " bytes");
	return found->get<std::string>();
}

/// That there is no such thing for whoever asks. @param what What. @return The result.
json none(const std::string& what) {
	return refusedResult({.kind = server::RefusalKind::Missing, .message = "There is no such " + what + "."});
}
/// A value, as a tool gives it. @param value It. @return The result.
json given(json value) { return mcp::toolValue(marked(std::move(value))); }

/// Hands a call to another package's verb, whose answer comes later. @param verb The verb. @param call The call.
/// @param message What it is given. @param tells Whether its evidence may be told: it names the app's rules.
void handOn(const Verb& verb, const std::shared_ptr<mcp::Request>& call, const json& message, bool tells) {
	verb(whomOf(*call).viewer, message, [call, tells](const json& said) {
		json value = said.is_object() ? said : json::object();
		const bool refused = value.value("type", "") == "refused";
		for(const char* key : {"type", "id"}) value.erase(key);
		if(!tells) value.erase("evidence");
		json result = refused ? mcp::toolValue(value) : given(std::move(value));
		if(refused) result["isError"] = true;
		call->answer(std::move(result));
	});
}

/// `find` and `definition`: the program, as much of it as whoever asks may read. @param reach The way to the server.
/// @param tools Gets them.
void addReading(const std::shared_ptr<const Reach>& reach, std::vector<mcp::Tool>& tools) {
	tools.push_back({.name = "find",
	                 .description =
	                     "Finds the definitions of the app that some words fit best: names and sentences, with "
	                     "the address each is read by.",
	                 .inputSchema = schema({{"words", textOf("\"where is a price changed?\"", 500)}}, {"words"}),
	                 .annotations = onlyReads(),
	                 .run = mcp::immediately([reach](mcp::Request& call) {
		                 json list = json::array();
		                 const ask::Definitions definitions(*reach->program(), whomOf(call).viewer);
		                 for(const ask::Named& one : definitions.find(argument(call, "words", 500)))
			                 list.push_back(one.toJson());
		                 return given(std::move(list));
	                 })});
	tools.push_back({.name = "definition",
	                 .description = "Reads one definition of the app by its address: its text, or what it offers you.",
	                 .inputSchema = schema({{"address", textOf("As find gives it.", 500)}}, {"address"}),
	                 .annotations = onlyReads(),
	                 .run = mcp::immediately([reach](mcp::Request& call) {
		                 const ask::Definitions definitions(*reach->program(), whomOf(call).viewer);
		                 std::optional<json> one = definitions.one(argument(call, "address", 500));
		                 return one ? given(std::move(*one)) : none("definition");
	                 })});
}

/// `changed` and `trace`: for those who may change the app, or review its changes. @param reach The way to the server.
/// @param tools Gets them.
void addKeeping(const std::shared_ptr<const Reach>& reach, std::vector<mcp::Tool>& tools) {
	if(reach->options.programAt)
		tools.push_back({.name = "changed",
		                 .description = "Says which definitions of the app changed since a version of it.",
		                 .inputSchema = schema({{"since", textOf("The commit of the older version.")}}, {"since"}),
		                 .annotations = onlyReads(),
		                 .run = mcp::immediately([reach](mcp::Request& call) {
			                 const std::shared_ptr<const server::Program> now = reach->program();
			                 const std::string since = argument(call, "since");
			                 const std::optional<json> before =
			                     ask::keeps(*now, whomOf(call).viewer) ? reach->options.programAt(since) : std::nullopt;
			                 if(!before) return none("version");
			                 return given(
			                     ask::changedBetween(*before, now->document().value("program", json::object())));
		                 })});
	if(reach->options.trace)
		tools.push_back({.name = "trace",
		                 .description =
		                     "Tells what one call did, step by step, in sentences: why it was slow, refused or "
		                     "wrong.",
		                 .inputSchema = schema({{"trace", textOf("The trace's id: a failure says it.")}}, {"trace"}),
		                 .annotations = onlyReads(),
		                 .run = mcp::immediately([reach](mcp::Request& call) {
			                 const std::string id = argument(call, "trace");
			                 const bool may = ask::keeps(*reach->program(), whomOf(call).viewer);
			                 std::optional<std::string> said = may ? reach->options.trace(id) : std::nullopt;
			                 return said ? given(std::move(*said)) : none("trace");
		                 })});
}

} // namespace

std::vector<mcp::Tool> ownTools(const std::shared_ptr<const Reach>& reach, const std::vector<std::string>& roles) {
	const std::shared_ptr<const server::Program> program = reach->program();
	std::vector<mcp::Tool> tools;
	addReading(reach, tools);
	const std::vector<std::string> keepers = program->keepers();
	const bool tells =
	    std::ranges::any_of(roles, [&](const auto& role) { return std::ranges::contains(keepers, role); });
	if(tells) addKeeping(reach, tools);
	tools.push_back({.name = "undo",
	                 .description = "Takes back what one of your runs did, while it may be: its rules still hold.",
	                 .inputSchema = schema({{"undo", textOf("What the run gave as its \"undo\".")}}, {"undo"}),
	                 .annotations = {{"readOnlyHint", false}, {"destructiveHint", false}, {"openWorldHint", false}},
	                 .run = mcp::immediately([reach](mcp::Request& call) {
		                 return resultOf(reach->undo(whomOf(call), argument(call, "undo")));
	                 })});
	const bool asks =
	    std::ranges::any_of(roles, [&](const std::string& role) { return contract::contractOf(*program, role).ask; });
	if(asks && reach->options.asked)
		tools.push_back(
		    {.name = "ask",
			 .description = "Asks the app in words, for the person. It answers with words, with a command for you "
			                "to confirm with them, or with a change sent for review. It runs nothing.",
			 .inputSchema = schema({{"words", textOf("What the person wants, in their words.", 2000)}}, {"words"}),
			 .annotations = {{"readOnlyHint", false}, {"destructiveHint", false}, {"openWorldHint", false}},
			 .run = [reach, tells](const std::shared_ptr<mcp::Request>& call) {
			     handOn(reach->options.asked, call, {{"words", argument(*call, "words", 2000)}}, tells);
		     }});
	if(reach->options.proposed)
		tools.push_back(
		    {.name = "propose",
			 .description =
			     "Proposes a change of the app itself: whole definitions, by address. It is checked and tried, "
			     "then it waits for a person, who decides.",
			 .inputSchema = schema({{"message", textOf("What it does and why, for whoever reviews it.", 2000)},
			                        {"set",
			                         {{"type", "object"},
			                          {"description", "The new text of each definition, by its address."},
			                          {"minProperties", 1},
			                          {"additionalProperties", {{"type", "string"}}}}}},
			                       {"message", "set"}),
			 .annotations = {{"readOnlyHint", false}, {"destructiveHint", false}, {"openWorldHint", false}},
			 .run = [reach, tells](const std::shared_ptr<mcp::Request>& call) {
			     const json set = call->arguments().value("set", json());
			     if(!set.is_object() || set.empty())
				     throw mcp::ProtocolError(mcp::ErrorCode::InvalidParams, "\"set\" gives definitions by address");
			     handOn(reach->options.proposed, call,
				        {{"message", argument(*call, "message", 2000)}, {"revision", {{"set", set}}}}, tells);
		     }});
	return tools;
}

} // namespace affresco::agents
