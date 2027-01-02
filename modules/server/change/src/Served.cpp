/// @file
/// What a change does to what a server offers and does by itself (affresco/change/Impact.hpp).

#include "Reach.hpp"
#include "affresco/change/Impact.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <string_view>
#include <utility>

namespace affresco::change {

namespace {

using server::Definition;
using server::Program;

/// The words a review groups, and the group each is in.
constexpr std::array<std::pair<std::string_view, std::string_view>, 9> groups = {{{"defquery", "queries"},
                                                                                  {"defcommand", "commands"},
                                                                                  {"defroute", "routes"},
                                                                                  {"defmiddleware", "middleware"},
                                                                                  {"defconnection", "connections"},
                                                                                  {"defworker", "work"},
                                                                                  {"defjob", "work"},
                                                                                  {"defworkflow", "work"},
                                                                                  {"deftopic", "work"}}};

/// Lists what differs in the names of a map: arguments, fields. @param before It before. @param after It after.
/// @param what What one is called: `argument`. @param lines Gets the lines.
void compareNames(const json& before, const json& after, const std::string& what, std::vector<std::string>& lines) {
	const json was = before.is_object() ? before : json::object(), is = after.is_object() ? after : json::object();
	const auto says = [&what](const std::string& name, const char* does) {
		return std::string("the ").append(what).append(" '").append(name).append("' ").append(does);
	};
	for(const auto& [name, value] : is.items())
		if(!was.contains(name)) lines.push_back(std::string("a new ").append(what).append(", '").append(name) + "'");
		else if(was[name] != value) lines.push_back(says(name, "changes"));
	for(const auto& [name, value] : was.items())
		if(!is.contains(name)) lines.push_back(says(name, "is removed"));
}

/// How the code of a definition differs, in all it reaches. @param before The code before. @param after The code after.
/// @param name The definition. @return A part of a sentence, or "" if it does the same.
std::string codeChange(const Reach& before, const Reach& after, const std::string& name) {
	const std::string &was = before.text(name), &is = after.text(name);
	if(before.digest(was) == after.digest(is)) return "";
	if(was != is) return "its code changes";
	const std::map<std::string, std::string> old = before.of(was), now = after.of(is);
	std::string used;
	for(const auto& [other, text] : now)
		if(const auto found = old.find(other); found == old.end() || found->second != text)
			used += (used.empty() ? "" : ", ") + other;
	return used.empty() ? "what it uses changes" : "what it uses changes: " + used;
}

/// What differs between two versions of a definition. @param was The old. @param is The new. @param code See
/// codeChange(). @return Lines, each a part of a sentence; none if they are the same.
std::vector<std::string> differences(const Definition& was, const Definition& is, const std::string& code) {
	std::vector<std::string> lines;
	json old = was.options, now = is.options;
	const auto names = [&](const char* key, const std::string& what) {
		compareNames(old.value(key, json()), now.value(key, json()), what, lines);
		old.erase(key);
		now.erase(key);
	};
	names("arguments", "argument");
	names("fields", "field");
	names("operations", "operation");
	for(const auto& [key, value] : now.items())
		if(!old.contains(key)) lines.push_back("it now says :" + key);
		else if(old[key] != value) lines.push_back("its :" + key + " changes");
	for(const auto& [key, value] : old.items())
		if(!now.contains(key)) lines.push_back("it no longer says :" + key);
	if(was.about != is.about) lines.push_back("it now says of itself: " + is.about);
	if(lines.empty() && !code.empty()) lines.push_back(code);
	return lines;
}

/// The kinds of things a body may do that others notice. @param program The program. @param definition The definition.
/// @return They, as sentences' ends.
std::set<std::string> deeds(const Program& program, const Definition& definition) {
	if(!definition.body) return {};
	std::set<std::string> found;
	const server::Effects effects = program.effects(definition);
	for(const std::string& name : effects.writes) found.insert("writes " + name);
	for(const std::string& name : effects.queues) found.insert("sends to " + name);
	for(const std::string& name : effects.topics) found.insert("tells " + name);
	for(const std::string& name : effects.workflows) found.insert("starts " + name);
	for(const std::string& name : effects.operations) found.insert("calls " + name);
	return found;
}

} // namespace

json servedLines(const Program& before, const Program& after) {
	json lines = {{"queries", json::array()},    {"commands", json::array()},    {"routes", json::array()},
	              {"middleware", json::array()}, {"connections", json::array()}, {"work", json::array()}};
	const Reach reachBefore(before.document().value("program", json::object()), before);
	const Reach reachAfter(after.document().value("program", json::object()), after);
	for(const auto& [kind, group] : groups) {
		json& into = lines[std::string(group)];
		for(const Definition* is : after.all(kind)) {
			const Definition* was = before.find(kind, is->name);
			if(!was) {
				into.push_back(is->name + ": new. " + is->about);
				continue;
			}
			const std::string code = codeChange(reachBefore, reachAfter, is->name);
			for(const std::string& line : differences(*was, *is, code)) into.push_back(is->name + ": " + line);
			const std::set<std::string> did = deeds(before, *was);
			for(const std::string& deed : deeds(after, *is))
				if(!did.contains(deed)) into.push_back(is->name + ": it now " + deed);
		}
		for(const Definition* was : before.all(kind))
			if(!after.find(kind, was->name)) into.push_back(was->name + ": gone. " + was->about);
	}
	return lines;
}

} // namespace affresco::change
