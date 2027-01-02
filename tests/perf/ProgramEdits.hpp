/// @file
/// The canonical edits of a template written as a program (tests/perf/edits/program), made into the revisions an
/// agent sends: the benchmarks' "revision" workloads apply them, and the Morph proofs (tests/unit/MorphTwins.hpp) too.

#pragma once

#include <affresco/affresco.hpp>

#include <cstddef>
#include <stdexcept>
#include <string>

namespace affresco::bench {

/// A key of a JSON Pointer, escaped.
/// @param key The key.
/// @return It, with "~" and "/" escaped.
inline std::string pointerKey(const std::string& key) {
	std::string escaped;
	for(const char c : key) escaped += c == '~' ? "~0" : c == '/' ? "~1" : std::string(1, c);
	return escaped;
}

/// A definition's text with one change of an edit of tests/perf/edits/program applied: a text found exactly
/// once replaced ("from", "to"), a child added at the end of the node the definition builds ("append"), or the whole
/// text ("text", for a new definition).
/// @param text The definition's text, "" for a new one.
/// @param change The change.
/// @return The new text.
/// @throws std::logic_error If the text to replace isn't there exactly once, or the definition doesn't end its node.
inline std::string changedDefinition(const std::string& text, const json& change) {
	if(change.contains("text")) return change["text"].get<std::string>();
	if(change.contains("append")) {
		const std::size_t end = text.find_last_not_of(" \n");
		if(end == std::string::npos || end < 1U || text.compare(end - 1U, 2U, "))") != 0)
			throw std::logic_error("the definition doesn't end with its node: " + change.dump());
		return text.substr(0, end - 1U) + "\n     " + change["append"].get<std::string>() + text.substr(end - 1U);
	}
	const std::string from = change.at("from").get<std::string>();
	const std::size_t found = text.find(from);
	if(found == std::string::npos || text.find(from, found + 1U) != std::string::npos)
		throw std::logic_error("the text to change isn't in its definition exactly once: " + change.dump());
	return text.substr(0, found) + change.at("to").get<std::string>() + text.substr(found + from.size());
}

/// An edit of a template written as a program, as the revision an agent sends: the new text of each
/// definition it changes, from the template's own texts, so it follows them as they change.
/// @param document The template's document, with its "program".
/// @param edit `{"message", "change": [{"definition": "<file>/<name>", ...}]}` (changedDefinition()).
/// @return The revision: its message and a "set" of the definitions' texts.
inline json programRevision(const json& document, const json& edit) {
	json revision = {{"message", edit.at("message")}, {"set", json::object()}};
	for(const json& change : edit.at("change")) {
		const std::string definition = change.at("definition").get<std::string>();
		const std::size_t slash = definition.rfind('/');
		const std::string file = definition.substr(0, slash), name = definition.substr(slash + 1U);
		const std::string path = "/program/" + pointerKey(file) + "/" + pointerKey(name);
		json& set = revision["set"];
		const json& program = document.at("program");
		const bool written = program.contains(file) && program[file].contains(name);
		if(!written && !change.contains("text"))
			throw std::logic_error("no definition " + definition + " in the template's program");
		const std::string text = set.contains(path) ? set[path].get<std::string>()
		                         : written          ? program[file][name].get<std::string>()
		                                            : std::string();
		set[path] = changedDefinition(text, change);
	}
	return revision;
}

/// The Kanban template renamed, as an agent does it: the definition that holds the logo's text, written again.
/// @param document The template's document (appDocument()).
/// @param run Which name: another each time.
/// @return The revision.
inline json renameLogo(const json& document, int run) {
	json revision = programRevision(
	    document, {{"message", "Rename the logo"},
		           {"change", json::array({{{"definition", "toolbar.lisp/top-bar"},
			                                {"from", "\"  Flow  \""},
			                                {"to", "\"  Flow " + std::to_string(run) + "  \""}}})}});
	revision["author"] = "bench";
	return revision;
}

} // namespace affresco::bench
