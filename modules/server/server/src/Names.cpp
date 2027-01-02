/// @file
/// A program's names, as telemetry shows and counts them (Watched.hpp).

#include "affresco/server/Watched.hpp"

#include <array>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::server {

namespace {

/// What telemetry calls each word.
constexpr std::array<std::pair<std::string_view, telemetry::Sort>, 9> sorts = {
    {{"defquery", telemetry::Sort::query},
	 {"defcommand", telemetry::Sort::command},
	 {"deftopic", telemetry::Sort::topic},
	 {"defroute", telemetry::Sort::route},
	 {"defmiddleware", telemetry::Sort::middleware},
	 {"defrule", telemetry::Sort::rule},
	 {"defworker", telemetry::Sort::worker},
	 {"defjob", telemetry::Sort::job},
	 {"defworkflow", telemetry::Sort::function}}};

/// What telemetry calls the resources it counts. @param is `queue`. @return It: a function for the others.
telemetry::Sort resourceSort(std::string_view is) {
	if(is == "store") return telemetry::Sort::store;
	if(is == "queue") return telemetry::Sort::queue;
	return is == "model" ? telemetry::Sort::model : telemetry::Sort::function;
}

/// A definition's name. @param sort What it is. @param definition It. @param refusedBy Who may refuse it. @return It.
telemetry::Named namedOf(telemetry::Sort sort, const Definition& definition, std::vector<std::string> refusedBy = {}) {
	return {.sort = sort,
	        .owner = {},
	        .name = definition.name,
	        .sentence = definition.about.substr(0, telemetry::Vocabulary::maxSentenceBytes),
	        .file = definition.file,
	        .refusedBy = std::move(refusedBy)};
}

/// The middleware and the rules that may refuse a definition: its refusals are counted by them.
/// @param program The program. @param definition A query or a command. @return Their names.
std::vector<std::string> refusers(const Program& program, const Definition& definition) {
	std::set<std::string> names;
	for(const Middleware& middleware : program.middleware())
		if(middleware.only.empty() || middleware.only.contains(definition.name)) names.insert(middleware.name);
	if(definition.kind == "defcommand")
		for(const Rule& rule : program.rules())
			if(rule.says != Rule::Kind::May || rule.actions.contains(definition.name)) names.insert(rule.name);
	return {names.begin(), names.end()};
}

/// The bindings a server answers on. @param program Its program. @return They.
std::vector<telemetry::Binding> bindingsOf(const Program& program) {
	std::vector<telemetry::Binding> bindings;
	const json serve = program.server().options.value("serve", json::object());
	for(const auto& [name, path] : serve.items())
		if(const auto binding = telemetry::bindingOf(name)) bindings.push_back(*binding);
	return bindings;
}

} // namespace

telemetry::ProgramNames telemetryNames(const Program& program) {
	telemetry::ProgramNames names;
	names.server = program.server().name;
	names.commit = program.commit().empty() ? "-" : program.commit();
	names.served = bindingsOf(program);
	for(const auto& [name, role] : program.roles()) names.roles.push_back(name);
	std::set<std::string> hidden;
	for(const auto& [name, model] : program.models())
		hidden.insert(model.privateFields.begin(), model.privateFields.end());
	names.privateFields.assign(hidden.begin(), hidden.end());
	for(const auto& [word, sort] : sorts)
		for(const Definition* definition : program.all(word))
			names.definitions.push_back(namedOf(sort, *definition,
			                                    sort == telemetry::Sort::query || sort == telemetry::Sort::command
			                                        ? refusers(program, *definition)
													: std::vector<std::string>()));
	for(const auto& [name, query] : Program::ownQueries()) // what every server answers is named too
		if(!program.queries().contains(name)) names.definitions.push_back(namedOf(telemetry::Sort::query, query));
	for(const Definition* resource : program.all("defresource"))
		names.definitions.push_back(namedOf(resourceSort(resource->options.value("is", "")), *resource));
	for(const Definition* workflow : program.all("defworkflow")) {
		const std::vector<std::string> steps = program.steps(*workflow);
		for(const std::string& step : std::set<std::string>(steps.begin(), steps.end())) {
			telemetry::Named named = namedOf(telemetry::Sort::step, *workflow);
			named.owner = std::exchange(named.name, step);
			names.definitions.push_back(std::move(named));
		}
	}
	for(const Definition* connection : program.all("defconnection")) {
		const json operations = connection->options.value("operations", json::object());
		for(const auto& [operation, says] : operations.items()) {
			telemetry::Named named = namedOf(telemetry::Sort::connection, *connection);
			named.owner = std::exchange(named.name, operation);
			named.sentence = says.value("about", "");
			names.definitions.push_back(std::move(named));
		}
	}
	return names;
}

std::shared_ptr<const telemetry::Vocabulary> vocabularyOf(const Program& program) {
	return std::make_shared<const telemetry::Vocabulary>(telemetryNames(program));
}

} // namespace affresco::server
