/// @file
/// The servers a document reads from, checked against their contracts (ServerSpec.hpp).

#include "ServerSpec.hpp"

#include "NodeKeys.hpp"
#include "Requests.hpp"

#include "affresco/data/Model.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <memory>

namespace affresco::format {

namespace {

/// The most topics one screen hears.
constexpr std::size_t maxTopics = 64;

/// Refuses a key that isn't one of those allowed. @param value The object. @param allowed They. @param at Its place.
template <std::size_t N>
void onlyKeys(const json& value, const std::array<std::string_view, N>& allowed, const std::string& at) {
	for(const auto& [key, item] : value.items())
		if(std::ranges::find(allowed, key) == allowed.end())
			expect::fail(std::format("{}.{}", at, key), "unknown property");
}

/// The operations of a server's connection: its commands, then the queries whose name no command has, and `undo`.
/// @param contract The contract. @param connection Receives them.
void addOperations(const remote::Contract& contract, ConnectionSpec& connection) {
	for(const char* section : {"commands", "queries"}) {
		const bool commands = std::string_view(section) == "commands";
		for(const std::string& name : contract.names(section)) {
			const json& one = commands ? *contract.command(name) : *contract.query(name);
			Operation operation;
			operation.name = name;
			operation.about = remote::Contract::about(one);
			operation.effect =
			    commands && one.value("reads", json(false)) != true ? services::Effect::Write : services::Effect::Read;
			connection.operations.try_emplace(name, std::move(operation));
		}
	}
	Operation undo;
	undo.name = "undo";
	undo.about = "Takes back the last command that says it can be.";
	undo.effect = services::Effect::Write;
	connection.operations.try_emplace(undo.name, undo);
}

/// The servers of a document. @param document It. @return Its connections; none if the section is wrong.
ConnectionMap connectionsOf(const json& document) {
	if(!document.is_object() || !document.contains("connections")) return {};
	return parseConnections(document["connections"]);
}

/// The contract of a server a document names.
/// @param connections The document's connections. @param name The name on the server. @param at The place that names
/// it.
/// @return The contract.
const remote::Contract& contractFor(const ConnectionMap& connections, const RemoteName& name, const std::string& at) {
	const auto found = connections.find(name.server);
	if(found == connections.end() || !found->second.contract)
		expect::fail(at, "no connection to a server is called \"" + name.server + "\"");
	return *found->second.contract;
}

/// Refuses a name a contract doesn't have, saying which it has.
/// @param contract The contract. @param section "queries", "commands" or "topics". @param word "query"...
/// @param name The name. @param at Its place.
[[noreturn]] void notOffered(const remote::Contract& contract, std::string_view section, std::string_view word,
                             const std::string& name, const std::string& at) {
	std::string all;
	for(const std::string& one : contract.names(section)) all.append(all.empty() ? "" : ", ").append(one);
	expect::fail(at, std::format("{} offers the role {} no {} \"{}\" (it has {})", contract.server(), contract.role(),
	                             word, name, all.empty() ? "none" : all));
}

/// What a query or a topic of the document reads from. @param declaration It, of any shape. @return The name on a
/// server, or nothing.
std::optional<RemoteName> sourceOf(const json& declaration) {
	return declaration.is_object() ? remoteName(declaration.value("from", json())) : std::nullopt;
}

/// Checks a query of a server. @param connections The document's connections. @param declaration The query.
/// @param from Its name there. @param at Its place.
void checkQuery(const ConnectionMap& connections, const json& declaration, const RemoteName& from,
                const std::string& at) {
	static constexpr std::array<std::string_view, 4> keys = {"from", "with", "pull", "note"};
	onlyKeys(declaration, keys, at);
	const std::string place = at + ".from";
	const remote::Contract& contract = contractFor(connections, from, place);
	const json* query = contract.query(from.name);
	if(!query) notOffered(contract, "queries", "query", from.name, place);
	remote::Contract::checkArguments(*query, declaration.value("with", json()), at + ".with");
	contract.checkPull(*query, declaration.value("pull", json()), at + ".pull");
}

/// Checks a topic a screen hears. @param connections The document's connections. @param topic It. @param at Its place.
void checkTopic(const ConnectionMap& connections, const json& topic, const std::string& at) {
	const std::optional<RemoteName> from = sourceOf(topic);
	const std::string place = at + ".from";
	if(!from) expect::fail(place, "expected a server's topic: connection/topic");
	const remote::Contract& contract = contractFor(connections, *from, place);
	if(!contract.topic(from->name)) notOffered(contract, "topics", "topic", from->name, place);
}

/// Checks the operations of servers that a document's steps name. @param connections The document's connections.
/// @param document The document.
void checkRequests(const ConnectionMap& connections, const json& document) {
	for(const RequestUse& use : requestsIn(document)) {
		const std::size_t dot = use.name.find('.');
		const auto connection = connections.find(use.name.substr(0, dot));
		if(dot == std::string::npos || connection == connections.end() || !connection->second.contract) continue;
		const remote::Contract& contract = *connection->second.contract;
		const std::string name = use.name.substr(dot + 1);
		const std::string at = use.at + ": request " + use.name;
		if(name == "undo") continue; // the connection's own: what a command gave to take it back
		const json* one = contract.command(name);
		if(!one) one = contract.query(name);
		if(!one) notOffered(contract, "commands", "command", name, at);
		if(use.with) remote::Contract::checkArguments(*one, *use.with, at + " :with");
	}
}

/// Whether a document has anything to do with a server: a connection to one, a topic, or a query of one.
/// @param document It. @return Whether it has.
bool reachesServers(const json& document) {
	if(!document.is_object()) return false;
	const auto server = [](const json& one) { return one.is_object() && one.contains("server"); };
	const auto remote = [](const json& one) { return sourceOf(one).has_value(); };
	const auto any = [&](const char* section, const auto& is) {
		const auto found = document.find(section);
		return found != document.end() && found->is_object() && std::ranges::any_of(*found, is);
	};
	return any("connections", server) || any("topics", [](const json&) { return true; }) || any("queries", remote);
}

} // namespace

std::optional<RemoteName> remoteName(const json& from) {
	if(!from.is_string()) return std::nullopt;
	const auto& text = from.get_ref<const std::string&>();
	const std::size_t slash = text.find('/');
	if(slash == std::string::npos) return std::nullopt;
	return RemoteName{.server = text.substr(0, slash), .name = text.substr(slash + 1)};
}

ConnectionSpec readServerConnection(const json& definition, const std::string& name, const std::string& at) {
	static constexpr std::array<std::string_view, 4> keys = {"server", "contract", "client", "note"};
	onlyKeys(definition, keys, at);
	if(!data::isName(name)) expect::fail(at, "a server's name is a letter, then letters, digits and _");
	ConnectionSpec connection;
	connection.name = name;
	connection.url = expect::string(definition["server"], at + ".server");
	while(connection.url.ends_with('/')) connection.url.pop_back();
	const std::string& url = connection.url;
	if((!url.starts_with("https://") && !url.starts_with("http://")) || url.size() > 2048 || url.contains("{{") ||
	   url.find_first_of("?#@ \r\n") != std::string::npos)
		expect::fail(at + ".server", "an https:// address, written out (http:// reaches only this machine)");
	const json contract = definition.value("contract", json());
	if(contract.is_string())
		expect::fail(at + ".contract",
		             "\"" + contract.get<std::string>() + "\" wasn't read: open the app from its folder");
	if(!contract.is_object())
		expect::fail(at + ".contract", "expected the file of what the server offers (affrescoui contract writes it)");
	connection.contract = std::make_shared<const remote::Contract>(contract, at + ".contract");
	connection.client = definition.contains("client") ? expect::string(definition["client"], at + ".client")
	                                                  : connection.contract->role();
	addOperations(*connection.contract, connection);
	return connection;
}

void checkTopicsSection(const json& value, const std::string& name) {
	static constexpr std::array<std::string_view, 4> keys = {"from", "run", "with", "note"};
	if(!value.is_object()) expect::fail(name, R"(expected an object: name -> {"from", "run", "with"})");
	if(value.size() > maxTopics) expect::fail(name, "at most 64 topics");
	for(const auto& [topic, declaration] : value.items()) {
		const std::string at = std::format("{}.{}", name, topic);
		if(!declaration.is_object()) expect::fail(at, R"(expected {"from", "run", "with"})");
		onlyKeys(declaration, keys, at);
		for(const char* key : {"from", "run"})
			if(!declaration.contains(key) || !declaration[key].is_string())
				expect::fail(std::format("{}.{}", at, key), "expected a name");
		if(declaration.contains("with") && !declaration["with"].is_object())
			expect::fail(at + ".with", "expected what the command is given, by name");
	}
}

void checkServerUses(const json& document) {
	if(!reachesServers(document)) return;
	const ConnectionMap connections = connectionsOf(document);
	const json queries = document.value("queries", json());
	if(queries.is_object())
		for(const auto& [name, declaration] : queries.items())
			if(const auto from = sourceOf(declaration)) checkQuery(connections, declaration, *from, "queries." + name);
	const json topics = document.value("topics", json());
	if(topics.is_object())
		for(const auto& [name, topic] : topics.items()) checkTopic(connections, topic, "topics." + name);
	checkRequests(connections, document);
}

remote::Uses usesOf(const json& document, const std::string& server) {
	remote::Uses uses;
	const json queries = document.value("queries", json::object());
	for(const auto& [name, declaration] : queries.items())
		if(const auto from = sourceOf(declaration); from && from->server == server)
			uses.read(from->name, declaration.value("pull", json()));
	const json topics = document.value("topics", json::object());
	for(const auto& [name, topic] : topics.items())
		if(const auto from = sourceOf(topic); from && from->server == server) uses.topics.insert(from->name);
	for(const RequestUse& use : requestsIn(document))
		if(use.name.starts_with(server + ".") && !use.name.ends_with(".undo"))
			uses.commands.insert(use.name.substr(server.size() + 1));
	return uses;
}

json remoteShape(const json& document, const json& query) {
	const std::optional<RemoteName> from = remoteName(query.value("from", json()));
	if(!from) return true;
	try {
		const ConnectionMap connections = connectionsOf(document);
		const auto found = connections.find(from->server);
		if(found == connections.end() || !found->second.contract) return true;
		const json* offered = found->second.contract->query(from->name);
		return offered ? found->second.contract->shapeOf(*offered, query.value("pull", json())) : json(true);
	} catch(const DocumentError&) {
		return true; // the section's to report
	}
}

} // namespace affresco::format
