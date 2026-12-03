#pragma once

/// @file
/// @brief The corpus the rules' proofs run on: every example in both notations and every screen file the repository
/// ships, each with seeded mutations that bring findings, and seeded revisions of each (checker_corpus.cpp,
/// rules_fast.cpp).

#include <affresco/Screen.hpp>
#include <affresco/core/Portable.hpp>
#include <affresco/format/Rules.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace affresco::test::corpus {

/// @brief A document of the corpus, with the live state it runs with.
struct Document {
	std::string name; ///< Where it comes from: "flow/json", "tests/render/screens/lists.screen.json".
	json document;    ///< The document as the rules judge it (a program's, built), with the state as its "state".
};

/// @brief A document changed one way, named for the line that records it.
struct Variant {
	std::string name; ///< What changed: "action deleted".
	json document;    ///< The changed document.
};

/// @brief The repository's folder.
/// @return It.
inline std::filesystem::path repository() { return std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY).parent_path(); }

/// @brief A stable number from a text (FNV-1a), so a seed is the same on every platform.
/// @param text The text.
/// @return The number.
inline std::uint64_t seedOf(const std::string& text) {
	std::uint64_t hash = 14695981039346656037ULL;
	for(const char c : text) hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ULL;
	return hash;
}

/// @brief Loads an example's app the way the launcher does, with its state, built when it has a program.
/// @param file Its app.json or app.lisp.
/// @return The document, or std::nullopt if it doesn't load here.
inline std::optional<json> exampleDocument(const std::filesystem::path& file) {
	try {
		const Screen screen = Screen::fromApp(file, {}, Screen::History::InMemory);
		json document = json::parse(screen.documentJson());
		if(const std::optional<json> built = format::Rules().built(document)) document = *built;
		document["state"] = json::parse(screen.stateJson());
		return document;
	} catch(const std::exception&) {
		return std::nullopt;
	}
}

/// @brief A sample of the corpus for the tests that judge each document many times, in verify mode or under a
/// sanitizer: one document in eight by default, all of them with AFFRESCOUI_FULL_CORPUS=1 (checker_corpus.cpp reads
/// every document against its golden file, except under a sanitizer).
/// @param documents The corpus.
/// @param every One document in how many.
/// @return The documents sampled.
inline std::vector<Document> sampled(std::vector<Document> documents, std::size_t every = 8) {
	if(environmentVariable("AFFRESCOUI_FULL_CORPUS") == "1") return documents;
	std::vector<Document> sample;
	for(std::size_t at = 0; at < documents.size(); at += every) sample.push_back(std::move(documents[at]));
	return sample;
}

/// @brief The corpus: every example in both notations, then every screen file under examples/ and tests/, by name.
/// @return The documents.
inline std::vector<Document> documents() {
	std::vector<Document> found;
	const std::filesystem::path root = repository();
	std::vector<std::string> apps;
	for(const auto& entry : std::filesystem::directory_iterator(root / "examples"))
		if(entry.is_directory()) apps.push_back(entry.path().filename().string());
	std::ranges::sort(apps);
	for(const std::string& app : apps)
		for(const auto& [notation, file] : {std::pair{"json", "app.json"}, std::pair{"lisp", "app.lisp"}})
			if(const auto path = root / "examples" / app / notation / file; std::filesystem::exists(path))
				if(std::optional<json> document = exampleDocument(path))
					found.push_back({app + "/" + notation, *std::move(document)});
	std::vector<std::string> screens;
	for(const char* folder : {"examples", "tests"})
		for(const auto& entry : std::filesystem::recursive_directory_iterator(root / folder))
			if(entry.is_regular_file() && entry.path().string().ends_with(".screen.json"))
				screens.push_back(std::filesystem::relative(entry.path(), root).generic_string());
	std::ranges::sort(screens);
	for(const std::string& screen : screens) {
		std::ifstream in(root / screen);
		json document = json::parse(in, nullptr, false);
		if(document.is_object()) found.push_back({screen, std::move(document)});
	}
	return found;
}

/// @brief Calls a function on every string of a value, in document order, until it returns true.
/// @param value The value.
/// @param change Gets each string; returns true when it changed it (the walk stops).
/// @return true if one was changed.
inline bool changeFirstString(json& value, const std::function<bool(std::string&)>& change) {
	if(value.is_string()) return change(value.get_ref<std::string&>());
	if(value.is_object() || value.is_array())
		for(auto& item : value)
			if(changeFirstString(item, change)) return true;
	return false;
}

/// @brief A name of an object's members chosen by a seed.
/// @param object The object.
/// @param seed The seed.
/// @return The name, or std::nullopt if it has none.
inline std::optional<std::string> memberChosen(const json& object, std::uint64_t seed) {
	if(!object.is_object() || object.empty()) return std::nullopt;
	auto it = object.begin();
	std::advance(it, static_cast<std::ptrdiff_t>(seed % object.size()));
	return it.key();
}

/// @brief The first node with an id under a node, in document order.
/// @param node The node.
/// @return It, or nullptr.
inline json* firstIdentified(json& node) {
	if(!node.is_object()) return nullptr;
	if(node.contains("id") && node["id"].is_string()) return &node;
	if(node.contains("children") && node["children"].is_array())
		for(json& child : node["children"])
			if(json* found = firstIdentified(child)) return found;
	return nullptr;
}

/// @brief The seeded mutations of a document that bring findings: a state key read renamed, an action, a component and
/// a style deleted, a duplicate id, an unknown step, an expression broken.
/// @param document The corpus document.
/// @return The mutations it has a place for.
inline std::vector<Variant> mutations(const Document& document) {
	std::vector<Variant> found;
	const std::uint64_t seed = seedOf(document.name);
	const json& source = document.document;
	if(json changed = source; changeFirstString(changed, [](std::string& text) {
		   const std::size_t at = text.find("{{state.");
		   if(at == std::string::npos) return false;
		   text.insert(at + 8, "renamed_");
		   return true;
	   }))
		found.push_back({"a state key read renamed", std::move(changed)});
	for(const char* section : {"actions", "components", "styles"})
		if(const auto name = memberChosen(source.value(section, json()), seed)) {
			json changed = source;
			changed[section].erase(*name);
			found.push_back({std::string(section) + "." + *name + " deleted", std::move(changed)});
		}
	if(source.contains("root")) {
		json changed = source;
		if(const json* node = firstIdentified(changed["root"])) {
			json copy = *node;
			copy.erase("children");
			json& children = changed["root"]["children"];
			if(changed["root"].is_object() && (children.is_array() || children.is_null())) {
				children.push_back(std::move(copy));
				found.push_back({"a duplicate id", std::move(changed)});
			}
		}
	}
	if(const auto name = memberChosen(source.value("actions", json()), seed);
	   name && source["actions"][*name].is_array()) {
		json changed = source;
		changed["actions"][*name].push_back({{"frobnicate", true}});
		found.push_back({"an unknown step in actions." + *name, std::move(changed)});
	}
	if(json changed = source; changeFirstString(changed, [](std::string& text) {
		   const std::size_t at = text.find("{{");
		   if(at == std::string::npos) return false;
		   text.insert(at + 2, "(");
		   return true;
	   }))
		found.push_back({"an expression broken", std::move(changed)});
	return found;
}

/// @brief The seeded revisions of a document: state keys set to a value of the same shape, of another shape and a new
/// one; a label's text; an action added, removed and changed; a control step added under "state" and in an action; a
/// section that fails validation; and each mutation.
/// @param document The corpus document.
/// @return The documents after each revision.
inline std::vector<Variant> revisions(const Document& document) {
	std::vector<Variant> found;
	const json& source = document.document;
	const json state = source.value("state", json::object());
	for(auto it = state.begin(); it != state.end(); ++it) { // the first key of one plain value: the same shape
		json value = *it;
		if(value.is_string()) value = value.get<std::string>() + " edited";
		else if(value.is_number()) value = value.get<double>() + 1;
		else if(value.is_boolean()) value = !value.get<bool>();
		else continue;
		json changed = source;
		changed["state"][it.key()] = std::move(value);
		found.push_back({"state." + it.key() + " set, the same shape", std::move(changed)});
		break;
	}
	if(const auto key = memberChosen(state, seedOf(document.name))) {
		json changed = source;
		changed["state"][*key] = json::array({json::object({{"other", 1}})});
		found.push_back({"state." + *key + " set, another shape", std::move(changed)});
	}
	{
		json changed = source;
		changed["state"]["corpusNew"] = 1;
		found.push_back({"a new state key", std::move(changed)});
	}
	{
		json changed = source;
		changed["state"]["corpusDialog"] = {{"image", "save"}};
		found.push_back({"an image dialog under state", std::move(changed)});
	}
	if(json changed = source; changed.contains("root") && changeFirstString(changed["root"], [](std::string& text) {
		                          if(text.contains("{{") || text.empty() || text.contains('#')) return false;
		                          text += " edited";
		                          return true;
	                          }))
		found.push_back({"a label's text", std::move(changed)});
	if(const auto name = memberChosen(source.value("actions", json()), 0)) {
		json added = source;
		added["actions"]["corpusCopy"] = source["actions"][*name];
		found.push_back({"an action added", std::move(added)});
		json removed = source;
		removed["actions"].erase(*name);
		found.push_back({"an action removed", std::move(removed)});
		if(source["actions"][*name].is_array() && source["actions"][*name].size() > 1) {
			json changed = source;
			changed["actions"][*name].erase(changed["actions"][*name].size() - 1);
			found.push_back({"an action changed", std::move(changed)});
		}
		json control = source;
		control["actions"]["corpusControl"] = json::array({{{"accept", true}}});
		found.push_back({"a control step added to an action", std::move(control)});
	}
	{
		json changed = source;
		changed["version"] = 2;
		found.push_back({"a section that fails validation", std::move(changed)});
	}
	for(Variant& mutation : mutations(document)) found.push_back(std::move(mutation));
	return found;
}

/// @brief Runs a judge and says what happened.
/// @param judge The judge.
/// @return "passes", or what it threw.
inline std::string outcomeOf(const std::function<void()>& judge) {
	try {
		judge();
		return "passes";
	} catch(const std::exception& error) {
		return std::string("throws: ") + error.what();
	}
}

} // namespace affresco::test::corpus
