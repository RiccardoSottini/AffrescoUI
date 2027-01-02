/// @file
/// A program's own route, read and answered (Routes.hpp).

#include "affresco/api/Routes.hpp"

#include <affresco/core/Json.hpp>
#include <affresco/core/Sha256.hpp>
#include <affresco/http/Router.hpp>
#include <affresco/server/Server.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <set>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace affresco::api {

namespace {

/// A text in lower case. @param text The text. @return It.
std::string lower(std::string text) {
	for(char& c : text)
		if(c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
	return text;
}

/// The names in a path's braces. @param path `/orders/{order}/{file...}`. @return `order`, `file`.
std::set<std::string> namesIn(const std::string& path) {
	std::set<std::string> names;
	for(std::size_t at = path.find('{'); at != std::string::npos; at = path.find('{', at + 1)) {
		std::string name = path.substr(at + 1, path.find('}', at) - at - 1);
		if(name.ends_with("...")) name.resize(name.size() - 3);
		names.insert(std::move(name));
	}
	return names;
}

/// Reads one route's declaration.
class ShapeReader {
public:
	/// Starts. @param program The program. @param route The route. @param sessionCookie The session's cookie.
	ShapeReader(const server::Program& program, const server::Definition& route, const std::string& sessionCookie)
	    : program_(program), route_(route), session_(sessionCookie) {}
	/// Reads it. @return It.
	RouteShape read() {
		const json& options = route_.options;
		for(const char* method : {"get", "post", "put", "patch", "delete"}) {
			if(!options.contains(method)) continue;
			for(const char* c = method; *c != '\0'; ++c) shape_.method += static_cast<char>(*c - 'a' + 'A');
			shape_.path = options[method].get<std::string>();
		}
		shape_.isPublic = options.value("public", false);
		shape_.roles = options.value("for", std::vector<std::string>());
		readPath();
		shape_.inQuery = server::Program::typed(route_, "query");
		shape_.headers = wired("headers");
		shape_.cookies = wired("cookies");
		shape_.hasBody = options.contains("body");
		shape_.body = server::Program::typed(route_, "body");
		shape_.bodyBytes = options.value("maxKb", program_.bounds().bodyKb) * 1024;
		if(options.contains("cache")) shape_.cache = options["cache"].get<std::size_t>();
		if(options.contains("verify")) readVerify(options["verify"]);
		return std::move(shape_);
	}

private:
	/// Refuses the route. @param why What is wrong.
	[[noreturn]] void wrong(const std::string& why) const {
		throw std::invalid_argument("The route \"" + route_.name + "\" " + why + ".");
	}
	/// Reads the path's parameters.
	void readPath() {
		shape_.inPath = server::Program::typed(route_, "path");
		std::set<std::string> typed;
		for(const server::Argument& argument : shape_.inPath) typed.insert(argument.name);
		if(typed != namesIn(shape_.path)) wrong("has a path and a :path that name different things");
	}
	/// Reads the headers or the cookies. @param key Which. @return They.
	[[nodiscard]] std::vector<WireArgument> wired(const char* key) const {
		const bool header = std::string_view(key) == "headers";
		std::vector<WireArgument> made;
		for(server::Argument& argument : server::Program::typed(route_, key)) {
			const json& said = route_.options[key][argument.name];
			std::string wire = said.is_object() ? said.value("name", argument.name) : argument.name;
			if(header) wire = lower(std::move(wire));
			if(header ? http::reservedHeader(wire) : wire == session_)
				wrong("reads \"" + wire + "\", which is the engine's");
			made.push_back({.wire = std::move(wire), .argument = std::move(argument)});
		}
		return made;
	}
	/// Reads how its caller is checked. @param said The `:verify`.
	void readVerify(const json& said) {
		const std::string kind = said.is_object() ? said.value("type", "") : "";
		if(kind != "signature")
			wrong("is verified with \"" + kind +
			      R"(", which isn't known: (signature :header "X-Signature" :secret name))");
		Verification verify{.header = lower(said.value("header", "")), .secret = said.value("secret", "")};
		if(verify.header.empty() || http::reservedHeader(verify.header))
			wrong("says no header that holds its signature");
		if(!program_.find("defsecret", verify.secret)) wrong("is signed with a secret that no defsecret names");
		if(shape_.method == "GET" || shape_.method == "DELETE")
			wrong("is verified by the signature of a body, and has none");
		shape_.verify = std::move(verify);
	}

	const server::Program& program_;  ///< The program.
	const server::Definition& route_; ///< The route.
	const std::string& session_;      ///< The session's cookie.
	RouteShape shape_;                ///< What was read.
};

/// Leaves out what a type doesn't name, at every level. @param type The type. @param value The value.
void prune(const data::Field& type, json& value) {
	if(type.type == data::FieldType::Object && value.is_object()) {
		std::vector<std::string> others;
		for(auto& [name, inner] : value.items()) {
			const auto field = type.fields.find(name);
			if(field == type.fields.end()) others.push_back(name);
			else prune(field->second, inner);
		}
		for(const std::string& name : others) value.erase(name);
	}
	if(type.of && value.is_structured())
		for(json& inner : value) prune(*type.of, inner);
}

/// Checks values against their types. @param arguments The types. @param values The values. @param at Their place.
/// @return They, with the defaults; or the refusal.
Read<json> checked(const std::vector<server::Argument>& arguments, json values, const std::string& at) {
	if(auto refusal = server::Server::checkShape(arguments, values, at)) return std::move(*refusal);
	return values;
}

/// Reads what texts say, by their types. @param given The texts by name. @param arguments The types and the names.
/// @param at Their place. @return The values, or the refusal.
Read<json> readTexts(const std::map<std::string, std::string, std::less<>>& given,
                     const std::vector<WireArgument>& arguments, const std::string& at) {
	json values = json::object();
	std::vector<server::Argument> types;
	for(const WireArgument& one : arguments) {
		types.push_back(one.argument);
		const auto text = given.find(one.wire);
		if(text == given.end()) continue;
		Read<json> value = readValue(one.argument.type, text->second, at + "." + one.argument.name);
		if(auto* refusal = std::get_if<server::Refusal>(&value)) return std::move(*refusal);
		values[one.argument.name] = std::get<json>(std::move(value));
	}
	return checked(types, std::move(values), at);
}

/// Reads a route's body. @param call The request. @param shape The route. @return Its fields, or the refusal.
Read<json> readBody(const http::Call& call, const RouteShape& shape) {
	if(call.form) {
		Read<json> fields = readFields(call.body, shape.body, "body", false);
		if(auto* read = std::get_if<json>(&fields)) return checked(shape.body, std::move(*read), "body");
		return fields;
	}
	json body = json::object();
	try {
		if(!call.body.empty()) body = parseUntrusted(call.body);
	} catch(const std::exception&) {
		return server::Refusal{
		    .kind = server::RefusalKind::Shape, .message = "The body isn't JSON, or nests too deeply.", .at = "body"};
	}
	data::Field whole;
	whole.type = data::FieldType::Object;
	for(const server::Argument& argument : shape.body) whole.fields.emplace(argument.name, argument.type);
	prune(whole, body);
	return checked(shape.body, std::move(body), "body");
}

/// A route's value isn't an answer. @param why What is wrong with it.
[[noreturn]] void notAnAnswer(const std::string& why) { throw DocumentError("A route's answer " + why + "."); }

/// A constant as a header or a cookie holds it. @param value It. @param of What it is of. @return The text.
std::string wordOf(const json& value, const std::string& of) {
	if(value.is_string()) return value.get<std::string>();
	if(value.is_number() || value.is_boolean()) return value.dump();
	notAnAnswer("gives \"" + of + "\" a value that isn't a text or a number");
}

/// Writes an answer's cookies. @param cookies `{:seen {:value "1" :keep "30d"}}`. @param session The session's.
/// @param answer Gets them.
void addCookies(const json& cookies, const std::string& session, http::Answer& answer) {
	if(!cookies.is_object()) notAnAnswer("has :cookies that aren't a map");
	for(const auto& [name, said] : cookies.items()) {
		if(name == session && !session.empty()) notAnAnswer("sets the session's cookie");
		http::Cookie cookie;
		cookie.name = name;
		const bool whole = said.is_object();
		cookie.value = wordOf(whole ? said.value("value", json("")) : said, name);
		if(whole && said.contains("keep")) {
			cookie.keep = said["keep"].is_string() ? keepOf(said["keep"].get_ref<const std::string&>()) : std::nullopt;
			if(!cookie.keep) notAnAnswer("keeps the cookie \"" + name + R"(" for no time: "30d", "12h", "15m")");
		}
		answer.cookies.push_back(std::move(cookie));
	}
}

} // namespace

RouteShape shapeOf(const server::Program& program, const server::Definition& route, const std::string& sessionCookie) {
	return ShapeReader(program, route, sessionCookie).read();
}

bool isSigned(const http::Call& call, const Verification& verify, std::string_view secret) {
	const auto header = call.headers.find(verify.header);
	if(header == call.headers.end() || secret.empty()) return false;
	std::string said = lower(header->second);
	if(said.starts_with("sha256=")) said.erase(0, 7);
	return sha256::sameSecret(sha256::keyedHex(secret, call.body), said);
}

Read<json> requestOf(const http::Call& call, const RouteShape& shape) {
	json request = {{"method", call.method}};
	const auto put = [&request](const char* key, Read<json> values) -> std::optional<server::Refusal> {
		if(auto* refusal = std::get_if<server::Refusal>(&values)) return std::move(*refusal);
		request[key] = std::get<json>(std::move(values));
		return std::nullopt;
	};
	std::vector<WireArgument> inPath;
	inPath.reserve(shape.inPath.size());
	for(const server::Argument& argument : shape.inPath)
		inPath.push_back({.wire = argument.name, .argument = argument});
	if(auto refusal = put("path", readTexts(call.parameters, inPath, "path"))) return std::move(*refusal);
	Read<json> query = readFields(call.query, shape.inQuery, "query", false);
	if(auto* read = std::get_if<json>(&query)) query = checked(shape.inQuery, std::move(*read), "query");
	if(auto refusal = put("query", std::move(query))) return std::move(*refusal);
	if(auto refusal = put("headers", readTexts(call.headers, shape.headers, "headers"))) return std::move(*refusal);
	if(auto refusal = put("cookies", readTexts(call.cookies, shape.cookies, "cookies"))) return std::move(*refusal);
	if(!shape.hasBody) return request;
	if(auto refusal = put("body", readBody(call, shape))) return std::move(*refusal);
	return request;
}

namespace {

/// Checks that what a route gave is an answer: a map of the four things one has. @param value It.
/// @throws DocumentError If it isn't.
void checkAnswer(const json& value) {
	static constexpr auto keys = std::to_array<std::string_view>({"status", "body", "headers", "cookies"});
	if(!value.is_object()) notAnAnswer("is a map: {:status 200 :body ...}");
	for(const auto& [key, part] : value.items())
		if(!std::ranges::contains(keys, key))
			notAnAnswer("has no \"" + key + "\": it is :status, :body, :headers and :cookies");
}

/// Writes an answer's status and its body. @param value What the route gave. @param answer Gets them.
void addBody(const json& value, http::Answer& answer) {
	const json body = value.value("body", json());
	const json status = value.value("status", json(body.is_null() ? 204 : 200));
	if(!status.is_number_integer() || status < 200 || status > 599) notAnAnswer("has a :status that isn't one");
	answer.status = status.get<int>();
	if(body.is_null()) return;
	answer.type = body.is_string() ? "text/plain; charset=utf-8" : "application/json";
	answer.body = std::make_shared<const std::string>(
	    body.is_string() ? body.get<std::string>() : body.dump(-1, ' ', false, json::error_handler_t::replace));
}

/// Writes an answer's headers; its type is one of them. @param value What the route gave. @param answer Gets them.
void addHeaders(const json& value, http::Answer& answer) {
	const json headers = value.value("headers", json::object());
	if(!headers.is_object()) notAnAnswer("has :headers that aren't a map");
	for(const auto& [name, said] : headers.items()) {
		if(lower(name) == "content-type") answer.type = wordOf(said, name);
		else answer.headers.push_back({.name = name, .value = wordOf(said, name)});
	}
}

} // namespace

http::Answer answerOf(const json& value, const RouteShape& shape, const std::string& sessionCookie) {
	if(value.is_null()) return {.status = 204};
	checkAnswer(value);
	http::Answer answer;
	addBody(value, answer);
	addHeaders(value, answer);
	addCookies(value.value("cookies", json::object()), sessionCookie, answer);
	if(shape.cache && shape.method == "GET" && answer.status == 200)
		answer.cache = (shape.isPublic ? "public, max-age=" : "private, max-age=") + std::to_string(*shape.cache);
	if(const auto fault = http::answerFault(answer)) notAnAnswer("can't be sent: " + *fault);
	return answer;
}

std::optional<std::chrono::seconds> keepOf(std::string_view text) {
	static constexpr std::int64_t most = std::int64_t{400} * 86400; // what browsers keep a cookie for
	std::int64_t count = 0;
	const std::string whole(text);
	const char* const end = whole.data() + whole.size();
	const auto read = std::from_chars(whole.data(), end, count);
	if(read.ec != std::errc() || read.ptr + 1 != end || count < 0 || count > most) return std::nullopt;
	const std::int64_t unit = *read.ptr == 'd'   ? 86400
	                          : *read.ptr == 'h' ? 3600
	                          : *read.ptr == 'm' ? 60
	                          : *read.ptr == 's' ? 1
	                                             : 0;
	if(unit == 0) return std::nullopt;
	return std::chrono::seconds(std::min(count * unit, most));
}

} // namespace affresco::api
