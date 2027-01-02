/// @file
/// A server that changes while a screen is its client: its new contract, held against what the screen asks of it
/// (Servers.hpp, RFC 0009 section 10.4).

#include "Requests.hpp"
#include "Servers.hpp"

#include "Engine.hpp"

#include "affresco/remote/Fit.hpp"

#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace affresco::format {

namespace {

/// Arguments as they are written, for what is asked once the program runs: their names, and no value. @param with The
/// arguments. @return They, each worked out later.
json namesOf(const json& with) {
	json names = json::object();
	if(with.is_object())
		for(const auto& [name, value] : with.items()) names[name] = "{{}}";
	return names;
}

/// Which of a server's names a part of a document asks for. @param says The part: a query or a topic.
/// @param server The connection. @return The name at the server; std::nullopt if it isn't from there.
std::optional<std::string> askedAt(const json& says, const std::string& server) {
	if(!says.is_object()) return std::nullopt;
	const auto from = remoteName(says.value("from", json()));
	return from && from->server == server ? std::optional(from->name) : std::nullopt;
}

/// Names for a sentence. @param parts What they are names of, each with its place first: `queries.menu`. @return
/// `"menu", "placeOrder" and 3 more`.
std::string listed(const std::map<std::string, std::string>& parts) {
	constexpr std::size_t most = 4;
	std::string all;
	std::size_t said = 0;
	for(const auto& [place, why] : parts) {
		if(said == most) return all + " and " + std::to_string(parts.size() - most) + " more";
		if(said > 0) all += said + 1 == parts.size() ? " and " : ", ";
		all += "\"" + place.substr(place.find('.') + 1) + "\"";
		++said;
	}
	return all;
}

} // namespace

void Servers::offered(const std::string& name, const json& contract, bool known) {
	Server* server = find(name);
	if(!server) return;
	server->known = known;
	server->unread.clear();
	try {
		server->offered = std::make_shared<const remote::Contract>(contract, "the contract of " + name);
	} catch(const DocumentError&) { // from another version of the standard, or no contract at all
		server->offered = nullptr;
		server->misfits.clear();
		server->unread = name + " has changed, and says what it offers now in a way that this app can't read.";
	}
	follow(engine_.versions.document());
	engine_.document.markVariableChanged("connection");
	engine_.requestStateUpdate();
}

void Servers::judge(Server& server, const std::string& name, const json& document) {
	if(!server.offered) return;
	const std::map<std::string, std::string> before = std::exchange(server.misfits, misfitsOf(server, name, document));
	const bool taken = server.contract == server.offered;
	if(!taken && !server.misfits.empty() && server.known) return; // it goes on as before, as far as the server can
	server.contract = server.offered;
	if(taken && before == server.misfits) return;
	for(auto& [query, held] : queries_)
		if(held.server == name && withheld(server, "queries." + query)) {
			blank(held);
			engine_.data.remoteChanged(query);
		}
	if(!taken) server.live->take(server.contract->commit());
	engine_.data.serversChanged(); // what waited for an argument, or didn't fit, may be asked now
	engine_.document.markVariableChanged("connection");
	engine_.requestStateUpdate();
}

std::map<std::string, std::string> Servers::misfitsOf(const Server& server, const std::string& name,
                                                      const json& document) {
	const remote::Fit fit(*server.spec.contract, *server.offered);
	std::map<std::string, std::string> misfits;
	const auto note = [&](const std::string& place, std::optional<std::string> why) {
		constexpr std::size_t longest = 1000; // names in it are the server's
		if(why) misfits.try_emplace(place, why->size() > longest ? "It is otherwise now." : std::move(*why));
	};
	const json queries = document.value("queries", json::object());
	for(const auto& [query, says] : queries.items())
		if(const auto asked = askedAt(says, name))
			note("queries." + query, fit.query(*asked, says.value("with", json()), says.value("pull", json())));
	const json topics = document.value("topics", json::object());
	for(const auto& [topic, says] : topics.items())
		if(const auto asked = askedAt(says, name)) note("topics." + topic, fit.topic(*asked));
	for(const RequestUse& use : requestsIn(document)) {
		if(!use.name.starts_with(name + ".")) continue;
		const std::string asked = use.name.substr(name.size() + 1);
		if(asked == "undo") continue; // the connection's own
		const bool reads = !server.spec.contract->command(asked) && server.spec.contract->query(asked);
		note("requests." + asked,
		     reads ? fit.query(asked, use.with.value_or(json()), nullptr) : fit.command(asked, use.with, use.read));
	}
	return misfits;
}

const json* Servers::offers(const Server& server, const std::string& name, const std::string& theirs) {
	return withheld(server, "queries." + name) ? nullptr : server.contract->query(theirs);
}

const std::string* Servers::withheld(const Server& server, const std::string& place) {
	if(server.contract != server.offered) return nullptr;
	const auto found = server.misfits.find(place);
	return found == server.misfits.end() ? nullptr : &found->second;
}

std::optional<std::string> Servers::requestWithheld(const Server& server, const std::string& name, const json& with) {
	if(server.contract != server.offered) return std::nullopt;
	if(const std::string* why = withheld(server, "requests." + name)) return *why;
	const remote::Contract& written = *server.spec.contract;
	const remote::Fit fit(written, *server.offered);
	if(written.command(name)) return fit.command(name, namesOf(with), false);
	return written.query(name) ? fit.query(name, namesOf(with), nullptr) : std::nullopt;
}

json Servers::outdated(const Server& server) {
	if(!server.unread.empty()) return {{"message", server.unread}, {"parts", json::object()}};
	if(server.misfits.empty()) return nullptr;
	const std::string who = server.offered->server().empty() ? "The server" : server.offered->server();
	const std::string then = server.contract == server.offered
	                             ? "They are left out until this app is brought up to date."
	                             : "They go on as before for as long as the server can answer them so.";
	return {{"message", who + " has changed since this app was made. What no longer fits: " + listed(server.misfits) +
	                        ". " + then},
	        {"parts", server.misfits}};
}

} // namespace affresco::format
