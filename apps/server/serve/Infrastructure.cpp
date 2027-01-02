/// @file
/// From an app's infrastructure to what a server is given (Infrastructure.hpp).

#include "Infrastructure.hpp"

#include "Collector.hpp"
#include "Serving.hpp"

#include <affresco/net/Url.hpp>
#include <affresco/server/Exchanges.hpp>

#include <optional>
#include <stdexcept>
#include <utility>

namespace affresco::serving {

namespace {

/// The host a connection has in the program. @param program It. @param name The connection. @return It, or "".
std::string hostOf(const server::Program& program, const std::string& name) {
	const server::Definition* connection = program.find("defconnection", name);
	const std::string url = connection ? connection->options.value("url", "") : "";
	return net::parseUrl(url).value_or(net::Url{}).host;
}

/// Where calls to other systems go, as an infrastructure says it: to an address of its own, to a host on a private
/// network, to answers written down, or nowhere. @param given The infrastructure. @param program The server.
/// @param made Gets it.
void addConnections(const infrastructure::Provided& given, const server::Program& program, Infrastructure& made) {
	made.refused = given.refused;
	for(const auto& [name, says] : given.connections) {
		if(says.isRecorded) {
			made.recorded[name] = says.answers;
			continue;
		}
		if(!says.url.empty()) made.connections[name] = says.url;
		if(!says.isPrivate) continue;
		const std::string host =
		    says.url.empty() ? hostOf(program, name) : net::parseUrl(says.url).value_or(net::Url{}).host;
		if(!host.empty()) made.privateHosts.insert(host);
	}
}

/// Who answers what people ask, as an infrastructure provides them. @param given The infrastructure. @param program The
/// server. @param made Gets them, or a note that says what is missing.
/// @throws DocumentError If a file of answers can't be read.
void addModel(const infrastructure::Provided& given, const server::Program& program, Infrastructure& made) {
	const std::optional<ask::Terms> terms = ask::termsOf(program);
	if(!terms) return;
	const auto found = given.models.find(terms->resource);
	if(found == given.models.end()) return;
	const infrastructure::Answering& says = found->second;
	if(says.isRecorded && !says.answers.empty()) {
		made.model = ask::writtenAnswers(says.answers.string());
	} else if(!says.url.empty()) {
		made.modelUrl = says.url;
	} else {
		made.notes.push_back("Nobody answers what people ask: the resource \"" + terms->resource +
		                     R"(" gives no address. (model :url "http://127.0.0.1:11434") names one on this machine.)");
	}
}

/// What a server is given, of what an infrastructure provides. @param given It. @param program The server. @return It.
/// @throws std::runtime_error If nothing can be served from it.
Infrastructure served(infrastructure::Provided given, const server::Program& program) {
	const infrastructure::Entry& entry = given.entry;
	if(entry.listen.empty())
		throw std::runtime_error("nothing is served from the infrastructure \"" + given.name +
		                         "\": its clients are in the same process, for the cases");
	if(given.stores.size() != 1) throw std::runtime_error("this build serves an app with one store");
	Infrastructure made;
	made.name = given.name;
	made.store = given.stores.begin()->second;
	made.signing = given.signing;
	made.listen = entry.listen;
	made.allowRemote = given.allowRemote;
	if(!entry.host.empty()) made.entry.url = "https://" + entry.host;
	made.entry.idle = std::chrono::milliseconds(entry.idleMs);
	made.drain = std::chrono::milliseconds(entry.drainMs);
	made.sample = given.telemetry.sample;
	made.keepMs = given.telemetry.keepMs;
	if(given.telemetry.to == infrastructure::Telemetered::To::Otlp) {
		if(mayCollect(given.telemetry.address)) made.collector = given.telemetry.address;
		else
			made.notes.push_back("Telemetry is kept here for a day and not sent: a collector is reached over https, or "
			                     "on this machine, and " +
			                     given.telemetry.address + " is neither.");
	}
	if(made.store.isShared()) {
		made.recordCalls = false; // what people sent stays out of a database several processes write
		made.notes.emplace_back("Calls aren't recorded: the records are in " + made.store.text() +
		                        ", and they are kept beside a file only.");
	}
	if(given.hasRollout)
		made.notes.emplace_back(
		    "A new program isn't let in by steps yet: the infrastructure's :rollout is checked, and "
		    "nothing here follows it. Whoever starts the processes does.");
	addConnections(given, program, made);
	addModel(given, program, made);
	made.secret = given.secret;
	made.everySecret = given.allowRemote;
	made.frozen = !given.isLive;
	made.openGraphql = !given.allowRemote && !entry.behindProxy && made.entry.url.empty();
	made.provided = std::make_shared<const infrastructure::Provided>(std::move(given));
	return made;
}

} // namespace

Infrastructure infrastructureOf(const ServerApp& app, const std::string& name, const std::string& process) {
	return served(infrastructure::openInfrastructure(app.folder, name, *app.program, {}, process).provided,
	              *app.program);
}

Infrastructure laptop(const std::filesystem::path& folder, const server::Program& program) {
	const infrastructure::Infrastructure usual(infrastructure::usualInfrastructure("laptop", program), program);
	return served(infrastructure::provide(usual, program, {.app = folder, .file = {}, .data = {}, .process = ""}),
	              program);
}

http::Entry entryOf(const Infrastructure& infrastructure) {
	http::Entry entry = infrastructure.entry;
	if(entry.url.empty() || !entry.from.empty()) return entry;
	entry.from = {"127.0.0.0/8", "::1"};
	if(infrastructure.allowRemote) // a container is reached from its bridge, which has one of these addresses
		for(const char* network : {"10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16", "fc00::/7"})
			entry.from.emplace_back(network);
	return entry;
}

std::shared_ptr<ask::Model> modelOf(const Infrastructure& infrastructure, const server::Program& program) {
	if(infrastructure.model || infrastructure.modelUrl.empty()) return infrastructure.model;
	Infrastructure reached = infrastructure; // whoever wrote the address may name one of their own network
	reached.privateHosts.insert(net::parseUrl(infrastructure.modelUrl).value_or(net::Url{}).host);
	return ask::modelOverHttp({.url = infrastructure.modelUrl, .name = {}, .key = {}, .isPrivate = true},
	                          [connections = connectionsOf(reached, program)](const server::OutgoingCall& call) {
		                          return connections->send(call);
	                          });
}

std::shared_ptr<const server::Connections> connectionsOf(const Infrastructure& infrastructure,
                                                         const server::Program& program) {
	server::ConnectionOptions options{.urls = infrastructure.connections,
	                                  .privateHosts = infrastructure.privateHosts,
	                                  .anyHost = static_cast<bool>(infrastructure.exchange), // no call leaves then
	                                  .secret = infrastructure.secret};
	if(infrastructure.exchange)
		return std::make_shared<const server::Connections>(std::move(options), infrastructure.exchange);

	const auto answers = std::make_shared<server::Answers>();
	for(const auto& [name, file] : infrastructure.recorded) {
		answers->read(file.string());
		options.privateHosts.insert(hostOf(program, name)); // never reached: its answers are here
	}
	for(const auto& [name, why] : infrastructure.refused)
		options.privateHosts.insert(hostOf(program, name)); // nor these
	return std::make_shared<const server::Connections>(
	    std::move(options),
	    [answers, recorded = infrastructure.recorded, refused = infrastructure.refused,
		 network = server::networkExchange({.privateHosts = infrastructure.privateHosts, .caFile = "", .proxy = {}})](
	        const server::OutgoingCall& call) {
		    if(const auto why = refused.find(call.connection); why != refused.end())
			    throw server::CallFailed(why->second, false);
		    return recorded.contains(call.connection) ? answers->answer(call) : network(call);
	    });
}

} // namespace affresco::serving
