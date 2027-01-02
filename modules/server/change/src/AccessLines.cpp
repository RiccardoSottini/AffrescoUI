/// @file
/// What decides who may do what besides the rules, compared (AccessLines.hpp).

#include "AccessLines.hpp"

#include <algorithm>
#include <set>

namespace affresco::change {

namespace {

using server::Definition;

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
	const std::set<std::string> old = namesIn(versions.before.server().options, "origins");
	const std::set<std::string> now = namesIn(versions.after.server().options, "origins");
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

/// Compares one route that was there. @param versions The two. @param was It before. @param route It after.
/// @param more See compareDoors().
void compareRoute(const Versions& versions, const Definition& was, const Definition& route, const More& more) {
	const std::string as = route.options.value("as", "");
	const std::string runs = as.empty() ? "" : ", which runs as " + withArticle(as);
	const auto differs = [&](const char* key) {
		return was.options.value(key, json()) != route.options.value(key, json());
	};
	const bool opened = route.options.value("public", false) && !was.options.value("public", false);
	const bool others = !opened && (differs("for") || differs("verify"));
	if(opened) more("Anyone may now call the route " + route.name + runs + ".", as.empty());
	if(others) more("Who may call the route " + route.name + " is decided in another way.", false);
	if(differs("as")) more("The route " + route.name + " now runs as " + withArticle(as) + ".", false);
	if(opened || others || differs("as") || as.empty()) return;
	if(doneBy(versions.before, versions.reachBefore, was) != doneBy(versions.after, versions.reachAfter, route))
		more("The route " + route.name + runs + ", does something else.", false);
}

/// Compares the routes, which run as a role whoever calls them. @param versions The two. @param more See
/// compareDoors(). @param less See there.
void compareRoutes(const Versions& versions, const More& more, const Less& less) {
	for(const Definition* route : versions.after.all("defroute")) {
		if(const Definition* was = versions.before.find("defroute", route->name)) {
			compareRoute(versions, *was, *route, more);
			continue;
		}
		const std::string as = route->options.value("as", "");
		const bool anyone = route->options.value("public", false);
		const std::string runs = as.empty() ? "" : ", which runs as " + withArticle(as);
		std::string who = anyone ? "Anyone" : "A caller who is signed in or known by a signature";
		who.append(" may now call the route ").append(route->name).append(runs).append(".");
		more(who, as.empty()); // what it does as that role isn't judged
	}
	for(const Definition* route : versions.before.all("defroute"))
		if(!versions.after.find("defroute", route->name)) less("The route " + route->name + " is gone.");
}

/// Compares who hears of what happens. @param versions The two. @param more See compareDoors(). @param less See there.
void compareTopics(const Versions& versions, const More& more, const Less& less) {
	for(const Definition* topic : versions.after.all("deftopic")) {
		const Definition* was = versions.before.find("deftopic", topic->name);
		const std::set<std::string> old = was ? namesIn(was->options, "who") : std::set<std::string>{};
		const std::set<std::string> now = namesIn(topic->options, "who");
		for(const std::string& role : now)
			if(!old.contains(role)) more(someone(role) + " may now hear " + topic->name + ".", true);
		for(const std::string& role : old)
			if(!now.contains(role)) less(withArticle(role) + " no longer hears " + topic->name + ".");
		if(!was) continue;
		const json when = was->options.value("when", json());
		if(!when.is_null() && !versions.same(topic->name))
			more("Who hears " + topic->name + " is decided in another way.", false);
		const json& fields = topic->options.value("fields", json::object());
		for(const auto& [field, type] : fields.items())
			if(!was->options.value("fields", json::object()).contains(field))
				more("Those who hear " + topic->name + " are now told its " + field + ".", true);
	}
}

} // namespace

std::set<std::string> namesIn(const json& options, const char* key) {
	std::set<std::string> names;
	const json list = options.value(key, json());
	if(list.is_string()) names.insert(list.get<std::string>());
	if(list.is_array())
		for(const json& one : list)
			if(one.is_string()) names.insert(one.get<std::string>());
	return names;
}

std::string doneBy(const server::Program& program, const Reach& reach, const Definition& definition) {
	std::string all = reach.text(definition.name);
	if(const std::size_t about = all.find('"' + definition.about + '"'); about != std::string::npos)
		all.erase(about, definition.about.size() + 2);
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

std::string listed(const std::vector<std::string>& names) {
	std::string text;
	for(std::size_t i = 0; i < names.size(); ++i)
		text += (i == 0 ? "" : i + 1 == names.size() ? " and " : ", ") + names[i];
	return text;
}

std::string withArticle(const std::string& word) {
	return (word.empty() || !std::string_view("aeiou").contains(word.front()) ? "a " : "an ") + word;
}

std::string someone(const std::string& word) {
	std::string who = withArticle(word);
	who.front() = 'A';
	return who;
}

void compareDoors(const Versions& versions, const More& more, const Less& less) {
	compareSignIn(versions, more, less);
	compareRoles(versions, more, less);
	compareChecks(versions, more, less);
	compareRoutes(versions, more, less);
	compareTopics(versions, more, less);
}

} // namespace affresco::change
