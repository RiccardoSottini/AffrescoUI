/// @file
/// A program's names, as telemetry shows and counts them (Works.hpp).

#include "affresco/server/Works.hpp"

#include <array>
#include <set>
#include <string_view>
#include <utility>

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

/// A definition's name. @param sort What it is. @param definition It. @return It.
telemetry::Named namedOf(telemetry::Sort sort, const Definition& definition) {
	return {.sort = sort,
	        .owner = {},
	        .name = definition.name,
	        .sentence = definition.about.substr(0, telemetry::Vocabulary::maxSentenceBytes),
	        .file = definition.file,
	        .refusedBy = {}};
}

} // namespace

telemetry::ProgramNames telemetryNames(const Program& program) {
	telemetry::ProgramNames names;
	names.server = program.server().name;
	names.commit = program.commit().empty() ? "-" : program.commit();
	for(const auto& [name, role] : program.roles()) names.roles.push_back(name);
	std::set<std::string> hidden;
	for(const auto& [name, model] : program.models())
		hidden.insert(model.privateFields.begin(), model.privateFields.end());
	names.privateFields.assign(hidden.begin(), hidden.end());
	for(const auto& [word, sort] : sorts)
		for(const Definition* definition : program.all(word)) names.definitions.push_back(namedOf(sort, *definition));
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

} // namespace affresco::server
