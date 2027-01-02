/// @file
/// What a client uses, listed and hashed.

#include "affresco/remote/Uses.hpp"

#include "affresco/core/Sha256.hpp"

#include <algorithm>

namespace affresco::remote {

namespace {

/// Adds the fields of a pull. @param pull It. @param before The names that lead there, each with its ".".
/// @param fields Receives them.
void collect(const json& pull, const std::string& before, std::set<std::string>& fields) {
	if(!pull.is_array()) return;
	for(const json& part : pull) {
		if(part.is_string()) fields.insert(before + part.get<std::string>());
		if(!part.is_object()) continue;
		for(const auto& [name, inner] : part.items()) collect(inner, before + name + ".", fields);
	}
}

} // namespace

void Uses::read(const std::string& name, const json& pull) {
	const auto [query, added] = queries.try_emplace(name);
	if(!added && query->second.empty()) return; // all of it is asked for already
	if(pull.is_null()) query->second.clear();
	else collect(pull, "", query->second);
}

json Uses::toJson() const {
	json read = json::object();
	for(const auto& [name, fields] : queries) read[name] = fields;
	return {{"commands", commands}, {"queries", std::move(read)}, {"topics", topics}};
}

Uses Uses::fromJson(const json& list) {
	std::size_t count = 0;
	const auto name = [&](const std::string& said) {
		if(said.empty() || said.size() > nameBytes || ++count > mostNames)
			throw DocumentError("A list of uses has " + std::to_string(mostNames) + " names at most, each of 1 to " +
			                    std::to_string(nameBytes) + " bytes.");
		return said;
	};
	const auto names = [&](const json& said) {
		if(!said.is_array() || !std::ranges::all_of(said, [](const json& one) { return one.is_string(); }))
			throw DocumentError("The names of a list of uses are texts, in a list.");
		std::set<std::string> read;
		for(const json& one : said) read.insert(name(one.get_ref<const std::string&>()));
		return read;
	};
	const auto has = [&](const char* part) { return list.is_object() && list.contains(part); };
	if(!has("commands") || !has("queries") || !has("topics") || list.size() != 3 || !list["queries"].is_object())
		throw DocumentError(R"(A list of uses is {"commands": [...], "queries": {"name": [...]}, "topics": [...]}.)");
	Uses read;
	read.commands = names(list["commands"]);
	read.topics = names(list["topics"]);
	for(const auto& [query, fields] : list["queries"].items()) read.queries[name(query)] = names(fields);
	return read;
}

std::string Uses::hash() const { return sha256::Hasher().update(toJson().dump()).hex().substr(0, 16); }

} // namespace affresco::remote
