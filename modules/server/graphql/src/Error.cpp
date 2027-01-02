/// @file
/// Errors as a GraphQL answer says them (Error.hpp).

#include "affresco/graphql/Error.hpp"

#include <utility>

namespace affresco::graphql {

json Error::toJson() const {
	json made = {{"message", message}};
	for(const Location& at : locations) made["locations"].push_back({{"line", at.line}, {"column", at.column}});
	if(!path.is_null()) made["path"] = path;
	json why = refusal.toJson();
	why.erase("message");
	made["extensions"] = std::move(why);
	return made;
}

Error errorOf(const server::Refusal& refusal, Location at, const std::string& key, bool input) {
	Error made{.message = refusal.message, .locations = {at}, .path = json::array({key}), .refusal = refusal};
	std::string& place = made.refusal.at;
	if(place.starts_with("with")) place = input ? "input" + place.substr(4) : place.substr(place.size() > 4 ? 5 : 4);
	return made;
}

} // namespace affresco::graphql
