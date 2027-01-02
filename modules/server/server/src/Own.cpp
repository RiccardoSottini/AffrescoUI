/// @file
/// What every server answers whoever keeps it, whatever its program says: its records, and what the engine knows of it
/// (Program::ownQueries, Environment::own).

#include "ProgramParts.hpp"
#include "Runtime.hpp"

#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::server {

namespace {

/// The most rows one of them gives.
constexpr std::size_t mostRows = 200;

/// One of them. @param name Its name. @param about Its sentence. @param arguments `{name: {"type", "description"}}`.
/// @return It.
Query own(std::string name, std::string about, json arguments) {
	Query query;
	query.kind = "defquery";
	query.name = std::move(name);
	query.about = std::move(about);
	query.own = true;
	query.arguments = argumentsOf(arguments, query.name);
	query.options["arguments"] = std::move(arguments);
	return query;
}

/// The argument that says how many rows to give. @return It.
json most() {
	return {{"type", {{"type", "integer"}, {"minimum", 1}, {"maximum", mostRows}}},
	        {"description", "How many, 50 if not said."}};
}

/// A name, a word or an id. @param about What it is for. @param required Whether it must be given. @return It.
json word(const std::string& about, bool required = false) {
	return {{"type", {{"type", "string"}, {"maxLength", 128}, {"required", required}}}, {"description", about}};
}

/// Whether something is so. @param about What it is for. @return It.
json flag(const std::string& about) { return {{"type", {{"type", "boolean"}}}, {"description", about}}; }

/// All of them. @return They, by name.
std::map<std::string, Query, std::less<>> made() {
	const json limit = most();
	std::map<std::string, Query, std::less<>> all;
	const auto add = [&](std::string name, std::string about, const json& arguments) {
		all.emplace(name, own(name, std::move(about), arguments));
	};
	add("asks", "What people asked for in words, and what came of it, the latest first.",
	    {{"limit", limit}, {"wanted", flag("Only what the app couldn't do: what its people want next.")}});
	add("clients", "Who uses this server, and which queries, commands and fields.", json::object());
	add("contract", "What the server offers you: its models, queries, commands and topics, and its rules as sentences.",
	    json::object());
	add("decisions", "The changes of the app that were decided, by whom, the latest first.", {{"limit", limit}});
	add("logs", "What the server and its program wrote down, the latest first.", {{"limit", limit}});
	add("measurements",
	    "How many calls each definition had in the last hour, how long they took, how many were refused.",
	    json::object());
	add("proposals", "The changes that wait for somebody to decide, with the evidence for each.", json::object());
	add("records", "The records of a model, the latest first, as the rules let you read them.",
	    {{"model", word("The model.", true)}, {"limit", limit}});
	add("runs", "Who ran what, the latest first.", {{"limit", limit}});
	add("traces", "What each call did, the latest first; one trace as sentences.",
	    {{"limit", limit}, {"trace", word("Only this one, told in sentences.")}});
	return all;
}

/// The role a permission names: `agent` of `agent(/queries)`. @param rule The permission. @return It.
std::string roleIn(const json& rule) {
	if(!rule.is_string()) return {};
	const auto& text = rule.get_ref<const std::string&>();
	return text.substr(0, text.find_first_of("(/"));
}

} // namespace

const std::map<std::string, Query, std::less<>>& Program::ownQueries() {
	static const std::map<std::string, Query, std::less<>> all = made();
	return all;
}

std::vector<std::string> Program::keepers() const { return impl_->keepers; }

bool keeps(const Program& program, const Viewer& viewer) { return !viewer.part && viewer.hasOneOf(program.keepers()); }

std::vector<std::string> keepersOf(const Program::Impl& built) {
	std::set<std::string> found;
	const json permissions = built.server.options.value("permissions", json::object());
	if(!permissions.is_object()) return {};
	for(const char* key : {"allow", "ask", "reviewers"}) {
		const json named = permissions.value(key, json::array());
		if(!named.is_array()) continue;
		for(const json& rule : named)
			if(const std::string role = roleIn(rule); role != "agent" && built.roles.contains(role)) found.insert(role);
	}
	return {found.begin(), found.end()};
}

json Server::Impl::own(const Query& query, const json& arguments) {
	const auto limit = arguments.value("limit", std::size_t{50});
	if(query.name != "records") {
		if(session->viewer.part) refuseMissing("query"); // no condition of a grant can narrow these
		session->looks.push_back({std::string(ownLook), "", json::object()});
		std::optional<json> value;
		if(environment.own) value = environment.own(query.name, arguments, session->viewer);
		if(!value) refuse(RefusalKind::Missing, "This server doesn't keep \"" + query.name + "\".");
		return std::move(*value);
	}
	const std::string model = arguments.at("model");
	if(!program->models().contains(model))
		refuse(RefusalKind::Missing, "There is no model \"" + model + "\".", "with.model");
	Query rows;
	rows.name = query.name;
	rows.from = model;
	rows.limit = limit;
	rows.sort = json::array({json{{"field", "created"}, {"descending", true}}});
	json list = json::array();
	for(json& record : shaped(model, found(rows, json::object()), nullptr))
		if(!record.is_null()) list.push_back(std::move(record));
	return list;
}

} // namespace affresco::server
