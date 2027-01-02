/// @file
/// What a client uses, listed and hashed.

#include "affresco/remote/Uses.hpp"

#include "affresco/core/Sha256.hpp"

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

std::string Uses::hash() const { return sha256::Hasher().update(toJson().dump()).hex().substr(0, 16); }

} // namespace affresco::remote
