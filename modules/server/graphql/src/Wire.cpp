/// @file
/// GraphQL over HTTP (Wire.hpp).

#include "Wire.hpp"

#include "affresco/graphql/Operations.hpp"

#include <affresco/api/Writing.hpp>
#include <affresco/core/Sha256.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <optional>
#include <utility>

namespace affresco::graphql {

namespace {

using server::RefusalKind;

constexpr std::string_view graphqlType = "application/graphql-response+json; charset=utf-8"; ///< An answer's type.
constexpr std::string_view jsonType = "application/json; charset=utf-8";                     ///< An older caller's.

/// A text without the spaces around it, in lower case. @param text The text. @return It.
std::string plain(std::string_view text) {
	const std::size_t from = text.find_first_not_of(" \t");
	if(from == std::string_view::npos) return {};
	std::string made(text.substr(from, text.find_last_not_of(" \t") - from + 1));
	std::ranges::transform(made, made.begin(),
	                       [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
	return made;
}

/// The part of a text before a character, which the text loses with it. @param text The text. @param mark The
/// character. @return The part; all of it when the character isn't there.
std::string_view cut(std::string_view& text, char mark) {
	const std::size_t at = text.find(mark);
	const std::string_view part = text.substr(0, at);
	text.remove_prefix(at == std::string_view::npos ? text.size() : at + 1);
	return part;
}

/// Whether what a type is wanted with says that it isn't: `q=0`. @param parameters What follows the type.
/// @return true if so.
bool isUnwanted(std::string_view parameters) {
	while(!parameters.empty()) {
		const std::string one = plain(cut(parameters, ';'));
		if(one.starts_with("q=0") && one.find_first_not_of("0.", 2) == std::string::npos) return true;
	}
	return false;
}

/// Whether a request's body is JSON in UTF-8. @param call The request. @return true if so.
bool isJson(const http::Call& call) {
	const auto found = call.headers.find("content-type");
	if(found == call.headers.end()) return false;
	std::string_view rest = found->second;
	if(plain(cut(rest, ';')) != "application/json") return false;
	while(!rest.empty()) {
		const std::string one = plain(cut(rest, ';'));
		if(one.starts_with("charset=") && one != "charset=utf-8" && one != "charset=\"utf-8\"") return false;
	}
	return true;
}

/// Reads a member that is a text, or isn't there. @param from Where. @param name The member. @param to Gets it.
/// @return Whether it is one.
bool readText(const json& from, const char* name, std::string& to) {
	const auto found = from.find(name);
	if(found == from.end() || found->is_null()) return true;
	if(!found->is_string()) return false;
	to = found->get<std::string>();
	return true;
}

/// Reads what a request asks from its members. @param given They. @return It, or why it can't be.
std::variant<Wanted, Unread> readMembers(const json& given) {
	constexpr int malformed = 422;
	Wanted wanted;
	std::string id;
	for(const auto& [name, to] : std::to_array<std::pair<const char*, std::string*>>(
	        {{"query", &wanted.text}, {"documentId", &id}, {"operationName", &wanted.operation}}))
		if(!readText(given, name, *to))
			return Unread{malformed, wrong(RefusalKind::Shape, "\"" + std::string(name) + "\" is a text.", name)};
	for(const auto& [name, to] :
	    std::to_array<std::pair<const char*, json*>>({{"variables", &wanted.variables}, {"extensions", nullptr}})) {
		const auto found = given.find(name);
		if(found == given.end() || found->is_null()) continue;
		if(!found->is_object())
			return Unread{malformed, wrong(RefusalKind::Shape, "\"" + std::string(name) + "\" is an object.", name)};
		if(to) *to = *found;
	}
	if(!id.empty()) {
		const auto named = hashOf(id);
		if(!named)
			return Unread{malformed, wrong(RefusalKind::Shape,
			                               "An operation is named by the SHA-256 of its text: sha256:..., "
			                               "in lower case.",
			                               "documentId")};
		wanted.hash = *named;
	}
	if(wanted.text.empty() && wanted.hash.empty())
		return Unread{malformed, wrong(RefusalKind::Shape,
		                               "Give an operation: \"query\", or the \"documentId\" of one that "
		                               "was registered.",
		                               "query")};
	if(wanted.text.empty()) return wanted;
	std::string hash = sha256::hex(wanted.text);
	if(!wanted.hash.empty() && hash != wanted.hash)
		return Unread{malformed,
		              wrong(RefusalKind::Shape, "The text isn't the one \"documentId\" names.", "documentId")};
	wanted.hash = std::move(hash);
	return wanted;
}

/// Reads an address' fields as the members of a request. @param query They, as sent. @return Them, or why not.
std::variant<json, Unread> membersOf(std::string_view query) {
	const auto fields = http::queryFields(query);
	if(!fields) return Unread{400, wrong(RefusalKind::Shape, "These fields can't be read.", "")};
	json given = json::object();
	for(const http::Header& field : *fields) {
		if(given.contains(field.name))
			return Unread{422, wrong(RefusalKind::Shape, "A field is given twice.", field.name.substr(0, 64))};
		if(field.name != "variables" && field.name != "extensions") {
			given[field.name] = field.value;
			continue;
		}
		if(field.value.empty()) continue;
		try {
			given[field.name] = parseUntrusted(field.value);
		} catch(const std::exception&) {
			return Unread{
			    400, wrong(RefusalKind::Shape, "\"" + field.name + "\" isn't JSON, or nests too deeply.", field.name)};
		}
	}
	return given;
}

/// An answer. @param status Its status. @param type Its type. @param body It. @return It.
http::Answer bodied(int status, std::string_view type, const json& body) {
	return http::textAnswer(status, std::string(type), body.dump(-1, ' ', false, json::error_handler_t::replace));
}

} // namespace

Form formOf(std::string_view accept) {
	if(plain(accept).empty()) return Form::Graphql;
	Form best = Form::None;
	while(!accept.empty()) {
		std::string_view one = cut(accept, ',');
		const std::string type = plain(cut(one, ';'));
		if(isUnwanted(one)) continue;
		Form form = Form::None;
		if(type == "application/graphql-response+json" || type == "application/*" || type == "*/*")
			form = Form::Graphql;
		else if(type == "application/json") form = Form::Json;
		else if(type == "text/event-stream") form = Form::Events;
		best = std::min(best, form);
	}
	return best;
}

Error wrong(server::RefusalKind kind, std::string message, std::string at) {
	Error error{.message = std::move(message)};
	error.refusal.kind = kind;
	error.refusal.at = std::move(at);
	return error;
}

std::variant<Wanted, Unread> readRequest(const http::Call& call) {
	if(call.method != "POST") {
		auto given = membersOf(call.query);
		if(auto* unread = std::get_if<Unread>(&given)) return std::move(*unread);
		return readMembers(std::get<json>(given));
	}
	if(!isJson(call))
		return Unread{415,
		              wrong(RefusalKind::Shape, "A request is JSON: Content-Type: application/json.", "Content-Type")};
	json given;
	try {
		given = parseUntrusted(call.body);
	} catch(const std::exception&) {
		return Unread{400, wrong(RefusalKind::Shape, "The request isn't JSON, or nests too deeply.", "")};
	}
	if(!given.is_object()) return Unread{422, wrong(RefusalKind::Shape, "A request is one JSON object.", "")};
	return readMembers(given);
}

http::Answer answerOf(const Response& response, Form form) {
	const int status = response.errors.empty() ? 200 : 294;
	return bodied(status, form == Form::Json ? jsonType : graphqlType, response.toJson());
}

http::Answer untriedAnswer(int status, const std::vector<Error>& errors) {
	json body = {{"errors", json::array()}};
	for(const Error& error : errors) body["errors"].push_back(error.toJson());
	return bodied(status, graphqlType, body);
}

http::Answer refusedAnswer(const server::Refusal& refusal) {
	const int status = api::statusOf(refusal);
	http::Answer answer = untriedAnswer(status, {Error{.message = refusal.message, .refusal = refusal}});
	if(status == 401) answer.headers.push_back({.name = "WWW-Authenticate", .value = "Bearer"});
	return answer;
}

http::Event nextEvent(const Response& response) {
	return {.data = response.toJson().dump(-1, ' ', false, json::error_handler_t::replace), .name = "next"};
}

http::Event lastEvent() { return {.data = "", .name = "complete"}; }

} // namespace affresco::graphql
