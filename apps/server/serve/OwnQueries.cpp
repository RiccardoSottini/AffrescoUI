/// @file
/// What a served app tells whoever keeps it (server::Program::ownQueries): what the engine itself knows. The parts give
/// theirs: what was asked, what waits to be decided, who uses what.

#include "Parts.hpp"
#include "TelemetryFile.hpp"

#include <affresco/contract/Contract.hpp>
#include <affresco/data/Unit.hpp>
#include <affresco/telemetry/Words.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace affresco::serving {

namespace {

/// What the program offers the role a viewer keeps it as. @param program The program. @param viewer Who. @return It.
json contractFor(const server::Program& program, const server::Viewer& viewer) {
	for(const std::string& role : program.keepers())
		if(viewer.hasOneOf({role})) return contract::toJson(contract::contractOf(program, role));
	return nullptr;
}

/// The newest runs. What each answered is left out: it may hold what an agent isn't shown. @param store The records.
/// @param most How many. @return They.
json runsOf(data::Store& store, std::size_t most) {
	json rows = json::array();
	for(const data::RunNote& run : data::runs(store, most))
		rows.push_back({{"id", std::to_string(run.version)},
		                {"command", run.command},
		                {"viewer", run.viewer},
		                {"agent", run.agent},
		                {"at", run.time},
		                {"trace", run.trace},
		                {"commit", run.commit},
		                {"wrote", run.group != 0}});
	return rows;
}

/// A call as a row. @param call It. @return It.
json rowOf(const telemetry::CallText& call) {
	const telemetry::SpanText& own = call.spans.front(); // a call that is read back has one
	return {{"id", call.span},
	        {"trace", call.trace},
	        {"name", own.name},
	        {"about", own.sentence},
	        {"at", call.unixNanos / 1'000'000},
	        {"role", call.role},
	        {"binding", telemetry::word(call.binding)},
	        {"commit", call.commit},
	        {"outcome", telemetry::word(own.outcome)},
	        {"refusal", call.refusal},
	        {"ms", static_cast<double>(std::max<std::int64_t>(own.duration, 0)) / 1e6}};
}

/// The newest calls, or one trace told in sentences. @param table Where they are kept. @param arguments Which.
/// @return They.
json tracesAs(const telemetry::Table& table, const json& arguments) {
	const std::string trace = arguments.value("trace", "");
	const std::vector<telemetry::CallText> calls =
	    telemetry::readCalls(table, {.trace = trace, .limit = arguments.value("limit", std::size_t{50})});
	if(!trace.empty() && !calls.empty())
		return json::array({json{{"id", trace}, {"trace", trace}, {"text", telemetry::traceText(calls)}}});
	json rows = json::array();
	for(const telemetry::CallText& call : calls) rows.push_back(rowOf(call));
	return rows;
}

/// How the calls of each query and command went in the last hour; of those that had any. @param program Its names.
/// @param telemetry Where they are counted. @return They.
json measurementsOf(const server::Program& program, const telemetry::Telemetry& telemetry) {
	json rows = json::array();
	const auto add = [&](const server::Definition& definition) {
		const auto read = [&](telemetry::Statistic what, double share = 0) {
			const telemetry::Measure measure{.statistic = what, .share = share, .name = definition.name};
			const std::optional<telemetry::Reading> reading = telemetry.read(measure, std::chrono::hours(1));
			return reading ? reading->value : 0.0;
		};
		const double calls = read(telemetry::Statistic::calls);
		if(calls <= 0) return;
		rows.push_back({{"id", definition.name},
		                {"kind", definition.kind},
		                {"about", definition.about},
		                {"calls", calls},
		                {"p50", read(telemetry::Statistic::quantile, 0.5)},
		                {"p95", read(telemetry::Statistic::quantile, 0.95)},
		                {"refused", read(telemetry::Statistic::refused)},
		                {"failed", read(telemetry::Statistic::failed)}});
	};
	for(const auto& [name, query] : program.queries()) add(query);
	for(const auto& [name, command] : program.commands()) add(command);
	return rows;
}

} // namespace

void addOwnQueries(Running& running) {
	auto& own = running.links.own;
	own["contract"] = [](const server::Program& program, const json& /*arguments*/, const server::Viewer& viewer) {
		return contractFor(program, viewer);
	};
	own["runs"] = [store = &running.store](const server::Program& /*program*/, const json& arguments,
	                                       const server::Viewer& /*viewer*/) {
		return runsOf(*store, arguments.value("limit", std::size_t{50}));
	};
	const std::shared_ptr<telemetry::Table> table = openTelemetry(running.infrastructure.store);
	own["traces"] = [table](const server::Program& /*program*/, const json& arguments,
	                        const server::Viewer& /*viewer*/) { return tracesAs(*table, arguments); };
	own["logs"] = [table](const server::Program& /*program*/, const json& arguments, const server::Viewer& /*viewer*/) {
		json rows = json::array();
		for(json& line :
		    telemetry::readLines(*table, {.trace = {}, .limit = arguments.value("limit", std::size_t{50})}))
			rows.push_back(std::move(line));
		return rows;
	};
	own["measurements"] = [telemetry = &running.telemetry](const server::Program& program, const json& /*arguments*/,
	                                                       const server::Viewer& /*viewer*/) {
		return measurementsOf(program, *telemetry);
	};
}

} // namespace affresco::serving
