/// @file
/// What the clients of an app name of its server (Clients.hpp).

#include "Clients.hpp"

#include "AccessLines.hpp"

#include <affresco/notation/Lexer.hpp>

#include <algorithm>
#include <exception>
#include <optional>
#include <string_view>
#include <utility>

namespace affresco::change {

namespace {

using notation::TokenKind;
using server::Program;

/// The names a client says, and whether it needs each.
using Names = std::map<std::string, bool>;

/// What a client calls the server: its one connection to a server, or the one named as the program.
/// @param client The client. @param program The program. @return The connection's name.
std::string serverOf(const json& client, const Program& program) {
	const json connections = client.value("data", json::object()).value("connections", json::object());
	std::vector<std::string> servers;
	if(connections.is_object())
		for(const auto& [name, connection] : connections.items())
			if(connection.is_object() && connection.contains("server")) servers.push_back(name);
	const std::string& own = program.server().name;
	return servers.size() == 1 ? servers.front() : own;
}

/// Gathers what a client's code names: `shop/placeOrder`, and `(request "shop.placeOrder")`. What a comment or a
/// text says isn't a name. @param code A definition. @param server What the client calls the server.
/// @param names Gets them.
void namesInCode(const std::string& code, const std::string& server, Names& names) {
	try {
		notation::Lexer lexer(code, true);
		bool requests = false;
		for(notation::Token token = lexer.next(); token.kind != TokenKind::End; token = lexer.next()) {
			std::string_view text = token.text;
			char between = '/';
			if(token.kind == TokenKind::String && requests && text.size() > 2) {
				text = text.substr(1, text.size() - 2);
				between = '.';
			} else if(token.kind != TokenKind::Word) text = {};
			requests = token.text == "request";
			if(!text.starts_with(server) || text.size() < server.size() + 2 || text[server.size()] != between) continue;
			text.remove_prefix(server.size() + 1);
			names.try_emplace(std::string(text.substr(0, text.find('.'))), false); // `placeOrder.undo` is placeOrder's
		}
	} catch(const std::exception&) { // code that can't be read is refused elsewhere
		return;
	}
}

/// What a client names of the server. @param client The client. @param program The server's program.
/// @return The names, without the connection's.
Names namesOf(const json& client, const Program& program) {
	Names names;
	if(!client.is_object()) return names;
	const std::string server = serverOf(client, program);
	const json data = client.value("data", json::object());
	for(const char* const section : {"queries", "topics"}) {
		const json declared = data.value(section, json::object());
		if(!declared.is_object()) continue;
		for(const auto& [name, one] : declared.items()) {
			const json from = one.is_object() ? one.value("from", json()) : json();
			if(from.is_string() && from.get_ref<const std::string&>().starts_with(server + "/"))
				names[from.get<std::string>().substr(server.size() + 1)] = true;
		}
	}
	const json files = client.value("program", json::object());
	for(const auto& [file, definitions] : files.items())
		for(const auto& [definition, code] : definitions.items())
			if(code.is_string()) namesInCode(code.get_ref<const std::string&>(), server, names);
	return names;
}

/// Whether some roles are offered something. @param program The program. @param name A query, a command or a topic.
/// @param roles The roles. @return Whether one of them is.
bool offered(const Program& program, const std::string& name, const std::vector<std::string>& roles) {
	if(const server::Query* query = program.query(name); query && program.offers(*query, roles)) return true;
	if(const server::Command* command = program.command(name); command && program.offers(*command, roles)) return true;
	const server::Definition* topic = program.find("deftopic", name);
	if(!topic) return false;
	const std::set<std::string> who = namesIn(topic->options, "who");
	return std::ranges::any_of(roles, [&](const std::string& role) { return who.contains(role); });
}

/// Whom a client is for. @param client Its name. @param program The program. @param audiences See unofferedIn().
/// @return The roles.
std::vector<std::string> audienceOf(const std::string& client, const Program& program, const Audiences& audiences) {
	if(const auto said = audiences.find(client); said != audiences.end()) return said->second;
	if(program.roles().contains(client)) return {client};
	std::vector<std::string> all;
	for(const auto& [role, definition] : program.roles()) all.push_back(role);
	return all;
}

} // namespace

std::string Unoffered::text() const {
	std::string who;
	for(const std::string& role : roles) who += (who.empty() ? "" : " or ") + withArticle(role);
	return "The client " + client + (needed ? " asks for " : " names ") + name + ", which " +
	       (who.empty() ? "nobody" : who) + (who.empty() ? " is offered." : " isn't offered.");
}

std::vector<Unoffered> unofferedIn(const json& before, const Program& old, const json& after, const Program& now,
                                   const Audiences& audiences) {
	std::vector<Unoffered> found;
	const json was = before.value("clients", json::object()), is = after.value("clients", json::object());
	for(const auto& [client, document] : is.items()) {
		const std::vector<std::string> roles = audienceOf(client, now, audiences);
		const Names said = was.contains(client) ? namesOf(was[client], old) : Names{};
		for(const auto& [name, needed] : namesOf(document, now)) {
			if(offered(now, name, roles)) continue;
			const auto known = said.find(name);
			if(known != said.end() && known->second == needed && !offered(old, name, roles))
				continue; // it was so before
			found.push_back({client, serverOf(document, now) + "/" + name, roles, needed});
		}
	}
	return found;
}

} // namespace affresco::change
