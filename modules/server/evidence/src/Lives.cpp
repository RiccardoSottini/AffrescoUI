/// @file
/// The life of a record as a diagram (Walk.hpp).

#include "Walk.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <string>

namespace affresco::evidence {

namespace {

/// Whether a value can be a state's name in a diagram as it is. @param value It. @return true if so.
bool plain(const std::string& value) {
	return !value.empty() && value != "state" && value != "note" && value != "end" &&
	       std::ranges::all_of(value, [](char c) {
		       return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
	       });
}

/// A value between a diagram's quotes. @param value It. @return It, with no quote of its own.
std::string quoted(std::string value) {
	std::ranges::replace(value, '"', '\'');
	std::ranges::replace(value, '\n', ' ');
	return value;
}

/// Joins names. @param names They. @return `a, b`.
std::string joined(const std::set<std::string>& names) {
	std::string all;
	for(const std::string& name : names) all += (all.empty() ? "" : ", ") + name;
	return all;
}

} // namespace

void Life::add(const Life& other) {
	for(const auto& [ends, commands] : other.to) to[ends].insert(commands.begin(), commands.end());
	tried.insert(other.tried.begin(), other.tried.end());
	for(const auto& [where, rules] : other.refused) refused[where].insert(rules.begin(), rules.end());
}

std::string Life::mermaid() const {
	std::map<std::string, std::string> states; // what each value is called
	const auto called = [&](const std::string& value) -> const std::string& {
		return states.try_emplace(value, plain(value) ? value : "s" + std::to_string(states.size() + 1)).first->second;
	};
	std::string arrows;
	std::set<std::string> last;
	for(const auto& [ends, commands] : to) {
		if(!ends.second.empty()) last.insert(ends.second);
		arrows += "    " + (ends.first.empty() ? "[*]" : called(ends.first)) + " --> " +
		          (ends.second.empty() ? "[*]" : called(ends.second)) + ": " + joined(commands) + "\n";
	}
	for(const auto& [ends, commands] : to) last.erase(ends.first);
	std::erase_if(last, [&](const std::string& value) { return !tried.contains(value); }); // nothing is known of it
	for(const std::string& value : last) arrows += "    " + called(value) + " --> [*]\n";
	std::map<std::string, std::string> notes;
	for(const auto& [where, rules] : refused)
		notes[where.first] += "        " + where.second + " is refused by " + joined(rules) + "\n";
	for(const auto& [value, note] : notes)
		arrows += "    note right of " + called(value) + "\n" + note + "    end note\n";
	std::string named;
	for(const auto& [value, name] : states)
		if(value != name) named += "    state \"" + quoted(value) + "\" as " + name + "\n";
	return "stateDiagram-v2\n" + named + arrows;
}

} // namespace affresco::evidence
