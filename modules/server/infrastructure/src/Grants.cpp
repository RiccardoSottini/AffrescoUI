/// @file
/// What each process may reach, worked out from what it runs (Infrastructure.hpp, RFC 0009 section 12.3).

#include "Builder.hpp"

#include <algorithm>
#include <string>

namespace affresco::infrastructure {

namespace {

using server::Definition;
using server::Program;

/// The names of the server's resources of a kind. @param program The server. @param kind `bus`. @return They.
std::vector<std::string> resourcesOf(const Program& program, std::string_view kind) {
	std::vector<std::string> names;
	for(const Definition* one : program.all("defresource"))
		if(one->options.value("is", "") == kind) names.push_back(one->name);
	return names;
}

/// Adds the secrets some data names: `{"secret": "paymentsKey"}`, however deep. @param program The server.
/// @param data It. @param grant Gets them.
void addSecrets(const Program& program, const json& data, Grant& grant) {
	if(!data.is_structured()) return;
	for(const auto& [key, value] : data.items()) {
		if(key == "secret" && value.is_string() && program.find("defsecret", value.get<std::string>()))
			grant.secrets.insert(value.get<std::string>());
		addSecrets(program, value, grant);
	}
}

/// Adds one grant to another. @param to Gets it. @param more What to add.
void add(Grant& to, const Grant& more) {
	for(const auto& [resource, rights] : more.resources) to.resources[resource].insert(rights.begin(), rights.end());
	to.secrets.insert(more.secrets.begin(), more.secrets.end());
	to.operations.insert(more.operations.begin(), more.operations.end());
}

/// Adds what every run needs: the stores, read by its rules and its records. @param program The server.
/// @param writes Whether it writes: the journal, a lease, a step done. @param grant Gets it.
void addStores(const Program& program, bool writes, Grant& grant) {
	for(const std::string& store : resourcesOf(program, "store")) {
		grant.resources[store].insert("read");
		if(writes) grant.resources[store].insert("write");
	}
}

/// Adds what the bindings of a process reach. @param program The server. @param bindings They. @param grant Gets it.
void addBindings(const Program& program, const std::set<std::string>& bindings, Grant& grant) {
	const bool asks = std::ranges::any_of(bindings, [](const std::string& one) { return one != "clients"; });
	if(!asks) return; // the clients' pages are files
	addStores(program, true, grant);
	for(const auto& [name, query] : program.queries()) add(grant, reachOf(program, query));
	for(const auto& [name, command] : program.commands()) add(grant, reachOf(program, command));
	if(bindings.contains("http"))
		for(const Definition* route : program.all("defroute")) add(grant, reachOf(program, *route));
	for(const auto& [name, model] : program.models())
		for(const auto& [field, files] : model.files) grant.resources[files].insert({"read", "write"});
	if(!program.all("deftopic").empty()) // whoever watches a topic is told of what other processes published
		for(const std::string& bus : resourcesOf(program, "bus")) grant.resources[bus].insert("receive");
	for(const std::string& cache : resourcesOf(program, "cache")) grant.resources[cache].insert({"read", "write"});
	const std::string answers = program.server().options.value("ask", json::object()).value("answers", "");
	if(!answers.empty()) grant.resources[answers].insert("ask");
}

} // namespace

Grant reachOf(const server::Program& program, const server::Definition& definition) {
	Grant grant;
	addStores(program, definition.kind != "defquery", grant);
	if(definition.body) {
		const server::Effects effects = program.effects(definition);
		for(const std::string& queue : effects.queues) grant.resources[queue].insert("send");
		if(!effects.topics.empty())
			for(const std::string& bus : resourcesOf(program, "bus")) grant.resources[bus].insert("send");
		grant.operations = effects.operations;
	}
	for(const std::string& operation : grant.operations)
		if(const Definition* connection = program.find("defconnection", operation.substr(0, operation.find('.'))))
			addSecrets(program, connection->options, grant);
	if(definition.kind == "defroute") addSecrets(program, definition.options, grant);
	if(definition.kind == "defworker") {
		const std::string from = definition.options.value("from", "");
		if(program.find("deftopic", from))
			for(const std::string& bus : resourcesOf(program, "bus")) grant.resources[bus].insert("receive");
		else grant.resources[from].insert("receive");
	}
	return grant;
}

Grant grantOf(const Process& process, const server::Program& program) {
	Grant grant;
	addBindings(program, process.bindings, grant);
	const auto addAll = [&](std::string_view kind, const std::vector<std::string>& names) {
		for(const std::string& name : names)
			if(const Definition* one = program.find(kind, name)) add(grant, reachOf(program, *one));
	};
	addAll("defworker", process.workers);
	addAll("defworkflow", process.workflows);
	addAll("defjob", process.jobs);
	grant.resources["telemetry"] = {"write"};
	return grant;
}

std::map<std::string, Grant, std::less<>> grantsOf(const Infrastructure& infrastructure,
                                                   const server::Program& program) {
	std::map<std::string, Grant, std::less<>> grants;
	for(const Process& process : infrastructure.processes()) grants.emplace(process.name, grantOf(process, program));
	return grants;
}

} // namespace affresco::infrastructure
