/// @file
/// What decides who may do what besides the rules, compared (AccessLines.hpp).

#include "AccessLines.hpp"

#include <algorithm>
#include <set>

namespace affresco::change {

namespace {

using server::Definition;

/// A list of names in a definition's keys. @param definition It. @param key The key. @return They.
std::set<std::string> namesIn(const Definition& definition, const char* key) {
	std::set<std::string> names;
	const json list = definition.options.value(key, json());
	if(list.is_string()) names.insert(list.get<std::string>());
	if(list.is_array())
		for(const json& one : list)
			if(one.is_string()) names.insert(one.get<std::string>());
	return names;
}

/// Compares how people sign in, and which sites may ask. @param versions The two. @param more See compareDoors().
/// @param less See there.
void compareSignIn(const Versions& versions, const More& more, const Less& less) {
	const json was = versions.before.server().options.value("signIn", json::object());
	const json is = versions.after.server().options.value("signIn", json::object());
	for(const auto& [way, gives] : is.items())
		if(!was.contains(way)) more("There is a new way to sign in: " + way + ".", true);
		else if(was[way] != gives) more("Signing in with a " + way + " gives something else than before.", false);
	for(const auto& [way, gives] : was.items())
		if(!is.contains(way)) less("Nobody signs in with a " + way + " any more.");
	const std::set<std::string> old = namesIn(versions.before.server(), "origins");
	const std::set<std::string> now = namesIn(versions.after.server(), "origins");
	for(const std::string& origin : now)
		if(!old.contains(origin)) more("Pages of " + origin + " may now call the server.", true);
	for(const std::string& origin : old)
		if(!now.contains(origin)) less("Pages of " + origin + " may no longer call the server.");
}

/// Compares what makes someone a role. @param versions The two. @param more See compareDoors(). @param less See there.
void compareRoles(const Versions& versions, const More& more, const Less& less) {
	for(const auto& [name, role] : versions.after.roles())
		if(versions.before.roles().contains(name) && !versions.same(name))
			more("Who is " + withArticle(name) + " is decided in another way.", false);
	for(const auto& [name, role] : versions.before.roles())
		if(!versions.after.roles().contains(name)) less("Nobody is " + withArticle(name) + " any more.");
}

/// The checks that stand before calls, by name. @param program The program. @return They.
std::map<std::string, const server::Middleware*> checksOf(const server::Program& program) {
	std::map<std::string, const server::Middleware*> checks;
	for(const server::Middleware& check : program.middleware()) checks.emplace(check.name, &check);
	return checks;
}

/// Whether a check stands before less than another. @param was The old. @param is The new. @return Whether.
bool narrower(const server::Middleware& was, const server::Middleware& is) {
	const auto less = [](const std::set<std::string>& old, const std::set<std::string>& now) {
		return !now.empty() && (old.empty() || !std::ranges::includes(now, old)); // none named: all of them
	};
	return less(was.verbs, is.verbs) || less(was.roles, is.roles) || less(was.only, is.only);
}

/// Compares the checks before a call: taking one out lets through what it refused.
/// @param versions The two. @param more See compareDoors(). @param less See there.
void compareChecks(const Versions& versions, const More& more, const Less& less) {
	const auto old = checksOf(versions.before);
	const auto now = checksOf(versions.after);
	for(const auto& [name, check] : old) {
		const auto is = now.find(name);
		if(is == now.end()) more("The check " + name + " no longer stands before any call.", true);
		else if(narrower(*check, *is->second)) more("The check " + name + " stands before less than it did.", true);
		else if(!versions.same(name)) more("The check " + name + " decides in another way.", false);
	}
	for(const auto& [name, check] : now)
		if(!old.contains(name)) less("A new check, " + name + ", can refuse calls.");
}

/// What a route gives whoever calls it, besides what its role's rules decide: its own code and that of the functions it
/// calls, and which queries it asks. What a query of a model finds is for the rules to say. @param program The program.
/// @param reach Of its code. @param route The route. @return It, written.
std::string givenBy(const server::Program& program, const Reach& reach, const std::string& route) {
	std::string all = reach.text(route);
	for(const auto& [name, text] : reach.of(all)) {
		const auto query = program.queries().find(name);
		if(query == program.queries().end() || query->second.body)
			all.append("\n").append(name).append("\n").append(text);
		else
			all.append("\n")
			    .append(name)
			    .append(" of ")
			    .append(query->second.from)
			    .append(query->second.options.value("pull", json()).dump());
	}
	return all;
}

/// Compares the routes, which run as a role whoever calls them. @param versions The two. @param more See
/// compareDoors(). @param less See there.
void compareRoutes(const Versions& versions, const More& more, const Less& less) {
	for(const Definition* route : versions.after.all("defroute")) {
		const std::string as = route->options.value("as", "");
		const bool anyone = route->options.value("public", false);
		const std::string runs = as.empty() ? "" : ", which runs as " + withArticle(as);
		const std::string who = anyone ? "Anyone" : "A caller who is signed in or known by a signature";
		const Definition* was = versions.before.find("defroute", route->name);
		if(!was) {
			more(std::string(who).append(" may now call the route ").append(route->name).append(runs) + ".", true);
			continue;
		}
		const auto differs = [&](const char* key) {
			return was->options.value(key, json()) != route->options.value(key, json());
		};
		if(anyone && !was->options.value("public", false))
			more("Anyone may now call the route " + route->name + runs + ".", true);
		else if(differs("as")) more("The route " + route->name + " now runs as " + withArticle(as) + ".", true);
		else if(differs("for") || differs("verify"))
			more("Who may call the route " + route->name + " is decided in another way.", false);
		else if(!as.empty() && givenBy(versions.before, versions.reachBefore, route->name) !=
		                           givenBy(versions.after, versions.reachAfter, route->name))
			more("The route " + route->name + runs + ", does something else.", false);
	}
	for(const Definition* route : versions.before.all("defroute"))
		if(!versions.after.find("defroute", route->name)) less("The route " + route->name + " is gone.");
}

/// Compares who hears of what happens. @param versions The two. @param more See compareDoors(). @param less See there.
void compareTopics(const Versions& versions, const More& more, const Less& less) {
	for(const Definition* topic : versions.after.all("deftopic")) {
		const Definition* was = versions.before.find("deftopic", topic->name);
		const std::set<std::string> old = was ? namesIn(*was, "who") : std::set<std::string>{};
		const std::set<std::string> now = namesIn(*topic, "who");
		bool wider = false;
		for(const std::string& role : now)
			if(!old.contains(role)) {
				wider = true;
				std::string who = withArticle(role);
				who.front() = 'A';
				more(who + " may now hear " + topic->name + ".", true);
			}
		for(const std::string& role : old)
			if(!now.contains(role)) less(withArticle(role) + " no longer hears " + topic->name + ".");
		if(!was || wider) continue;
		const json when = was->options.value("when", json());
		if(!when.is_null() && !versions.same(topic->name))
			more("Who hears " + topic->name + " is decided in another way.", false);
		const json& fields = topic->options.value("fields", json::object());
		for(const auto& [field, type] : fields.items())
			if(!was->options.value("fields", json::object()).contains(field))
				more("Those who hear " + topic->name + " are now told its " + field + ".", true);
	}
}

/// What a connection says under a key. @param connection The connection. @param key The key. @return Its text, empty
/// without one.
std::string saidBy(const Definition& connection, const char* key) {
	const json value = connection.options.value(key, json());
	return value.is_string() ? value.get<std::string>() : value.is_null() ? std::string() : value.dump();
}

/// What a connection's calls carry to be let in. @param connection The connection. @return It, empty for nothing.
std::string carriedBy(const Definition& connection) {
	const json auth = connection.options.value("auth", json());
	const json name = auth.is_object() ? auth.value("secret", json()) : json();
	return name.is_string() ? "the secret " + name.get<std::string>() : saidBy(connection, "auth");
}

/// Compares a system the server called already. @param versions The two. @param was The connection before. @param now
/// The connection after. @param more See compareDoors().
void compareConnection(const Versions& versions, const Definition& was, const Definition& now, const More& more) {
	const std::string with = carriedBy(now);
	const std::string url = saidBy(now, "url");
	const bool moved = url != saidBy(was, "url");
	if(moved)
		more("What is sent to " + now.name + " now goes to " + url + (with.empty() ? "." : ", with " + with + "."),
		     true);
	if(with != carriedBy(was) && !with.empty()) more("The calls to " + now.name + " now carry " + with + ".", true);
	else if(!moved && !versions.same(now.name))
		more("What is sent to " + now.name + " is decided in another way.", false);
}

/// Compares the systems the server calls: whoever answers at an address is told what is sent there, with the secret it
/// is sent with. @param versions The two. @param more See compareDoors(). @param less See there.
void compareConnections(const Versions& versions, const More& more, const Less& less) {
	for(const Definition* connection : versions.after.all("defconnection")) {
		if(const Definition* was = versions.before.find("defconnection", connection->name)) {
			compareConnection(versions, *was, *connection, more);
			continue;
		}
		const std::string with = carriedBy(*connection);
		more("The server may now call " + saidBy(*connection, "url") + " (" + connection->name + ")" +
		         (with.empty() ? "." : ", with " + with + "."),
		     true);
	}
	for(const Definition* connection : versions.before.all("defconnection"))
		if(!versions.after.find("defconnection", connection->name))
			less("The server no longer calls " + connection->name + ".");
}

} // namespace

std::string listed(const std::vector<std::string>& names) {
	std::string text;
	for(std::size_t i = 0; i < names.size(); ++i)
		text += (i == 0 ? "" : i + 1 == names.size() ? " and " : ", ") + names[i];
	return text;
}

std::string withArticle(const std::string& word) {
	return (word.empty() || !std::string_view("aeiou").contains(word.front()) ? "a " : "an ") + word;
}

void compareDoors(const Versions& versions, const More& more, const Less& less) {
	compareSignIn(versions, more, less);
	compareRoles(versions, more, less);
	compareChecks(versions, more, less);
	compareRoutes(versions, more, less);
	compareTopics(versions, more, less);
	compareConnections(versions, more, less);
}

} // namespace affresco::change
