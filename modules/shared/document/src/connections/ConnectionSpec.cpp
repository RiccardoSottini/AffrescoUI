/// @file
/// The "connections" section read and checked (ConnectionSpec.hpp).

#include "ConnectionSpec.hpp"
#include "ConnectionAuth.hpp"
#include "SectionRegistry.hpp"
#include "ServerSpec.hpp"
#include "NodeKeys.hpp"

#include <string>
#include <vector>
#include <utility>
#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <string_view>

namespace affresco::format {

namespace {

/// Whether two header names are the same, ignoring case.
/// @param a One.
/// @param b The other.
/// @return Whether they are.
bool sameName(std::string_view a, std::string_view b) {
	return std::ranges::equal(a, b, [](char x, char y) {
		return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
	});
}

/// Fails unless a key is one of the allowed ones.
/// @param key The key.
/// @param allowed The keys allowed.
/// @param at Its place.
template <std::size_t N>
void knownKey(const std::string& key, const std::array<std::string_view, N>& allowed, const std::string& at) {
	if(std::ranges::find(allowed, key) != allowed.end()) return;
	std::string list;
	for(const std::string_view name : allowed) list += (list.empty() ? "" : ", ") + std::string(name);
	expect::fail(at + "." + key, "unknown property (expected " + list + ")");
}

/// Fails unless a name can be used after a "." in a step: not empty, no "." or ":", at most 64 bytes.
/// @param name The name.
/// @param at Its place.
void checkName(const std::string& name, const std::string& at) {
	if(name.empty() || name.size() > 64 || name.contains('.') || name.contains(':') || name.contains("{{"))
		expect::fail(at, R"(a name of 1 to 64 characters, with no ".", ":" or {{ }})");
}

/// Reads a whole number in a range.
/// @param value The value.
/// @param low The smallest.
/// @param high The largest.
/// @param at Its place.
/// @return The number.
int bounded(const json& value, int low, int high, const std::string& at) {
	if(!value.is_number_integer() || value.get<long long>() < low || value.get<long long>() > high)
		expect::fail(at, std::format("a whole number from {} to {}", low, high));
	return value.get<int>();
}

/// Fails unless a header's name is an HTTP token of at most 64 bytes, and not one only sign-in or the client
/// sets.
/// @param name The name.
/// @param place Its place.
void checkHeaderName(const std::string& name, const std::string& place) {
	static constexpr std::array<std::string_view, 6> forbidden = {
	    "Authorization", "Cookie", "Host", "Content-Length", "Transfer-Encoding", "Proxy-Authorization"};
	const bool token = !name.empty() && name.size() <= 64 && std::ranges::all_of(name, [](char c) {
		return std::isalnum(static_cast<unsigned char>(c)) || std::string_view("!#$%&'*+-.^_`|~").contains(c);
	});
	if(!token) expect::fail(place, "a header name is letters, digits and - (at most 64)");
	for(const std::string_view banned : forbidden)
		if(sameName(name, banned))
			expect::fail(place,
			             "the header " + std::string(banned) + " can't be declared (sign-in or the client sets it)");
}

/// Reads a header's value: literal text of at most 4096 bytes, with no control bytes but tabs.
/// @param text The value.
/// @param place Its place.
/// @return It.
std::string headerValue(const json& text, const std::string& place) {
	std::string content = expect::string(text, place);
	const bool control = std::ranges::any_of(content, [](char c) {
		const auto byte = static_cast<unsigned char>(c);
		return (byte < 0x20 && c != '\t') || byte == 0x7f;
	});
	if(content.size() > 4096 || content.contains("{{") || control)
		expect::fail(place, "a header's value is literal text on one line, at most 4096 bytes");
	return content;
}

/// Reads literal headers: names that are HTTP tokens, values with no control bytes but tabs (a line break or a
/// NUL would split or cut the request), and none a credential or one the client sets.
/// @param value name -> text.
/// @param at Its place.
/// @return The headers.
network::Headers readHeaders(const json& value, const std::string& at) {
	network::Headers headers;
	for(const auto& [name, text] : expect::object(value, at).items()) {
		const std::string place = concatenate(at, ".", name);
		checkHeaderName(name, place);
		headers.emplace_back(name, headerValue(text, place));
	}
	return headers;
}

/// Reads an operation's `mock`: `{status, body}`.
/// @param value The value.
/// @param at Its place.
/// @return It.
json readMock(const json& value, const std::string& at) {
	for(const auto& [key, item] : expect::object(value, at).items())
		knownKey(key, std::array<std::string_view, 2>{"status", "body"}, at);
	return {{"status", value.contains("status") ? bounded(value["status"], 100, 599, at + ".status") : 200},
	        {"body", value.value("body", json())}};
}

/// Reads an operation's path: "/" first, `{name}` placeholders, no query or fragment (those come from `query`).
/// @param value The value.
/// @param at Its place.
/// @return The path.
std::string readPath(const json& value, const std::string& at) {
	const std::string path = expect::string(value, at);
	if(!path.starts_with('/') || path.contains("{{") || path.find_first_of("?# \r\n") != std::string::npos)
		expect::fail(at, R"(a path starts with "/", with {name} for a value: "/projects/{id}" (no ?, # or spaces))");
	for(std::size_t open = path.find('{'); open != std::string::npos; open = path.find('{', open + 1)) {
		const std::size_t close = path.find('}', open);
		const std::string_view name = std::string_view(path).substr(open + 1, close - open - 1);
		if(close == std::string::npos || name.empty() ||
		   !std::ranges::all_of(name, [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }))
			expect::fail(at, "a placeholder is {name}, letters, digits and _");
	}
	return path;
}

/// Reads an operation's method: GET when it has none.
/// @param definition The operation's definition.
/// @param at The operation's place.
/// @return The method.
std::string readMethod(const json& definition, const std::string& at) {
	const std::string method =
	    definition.contains("method") ? expect::string(definition["method"], at + ".method") : "GET";
	if(!std::ranges::contains(std::array<std::string_view, 6>{"GET", "HEAD", "POST", "PUT", "PATCH", "DELETE"}, method))
		expect::fail(at + ".method", "GET, HEAD, POST, PUT, PATCH or DELETE");
	return method;
}

/// Reads what an operation does and how it answers: its `effect` (by default, read for GET and HEAD) and its
/// `stream`.
/// @param definition The operation's definition.
/// @param operation The operation, its method read, which receives them.
/// @param at The operation's place.
void readEffect(const json& definition, Operation& operation, const std::string& at) {
	const bool reads = operation.method == "GET" || operation.method == "HEAD";
	operation.effect = reads ? services::Effect::Read : services::Effect::Write;
	if(definition.contains("effect")) {
		const std::string effect = expect::string(definition["effect"], at + ".effect");
		if(effect != "read" && effect != "write") expect::fail(at + ".effect", R"("read" or "write")");
		operation.effect = effect == "read" ? services::Effect::Read : services::Effect::Write;
	}
	if(definition.contains("stream")) {
		const std::string stream = expect::string(definition["stream"], at + ".stream");
		if(stream != "events" && stream != "lines") expect::fail(at + ".stream", R"("events" or "lines")");
		operation.stream = stream == "events" ? network::Stream::Events : network::Stream::Lines;
	}
}

/// Reads an operation's `result`: where in the body its value is.
/// @param value The value.
/// @param at Its place.
/// @return The JSON Pointer.
json::json_pointer readResult(const json& value, const std::string& at) {
	try {
		return json::json_pointer(expect::string(value, at));
	} catch(const json::exception&) {
		expect::fail(at, "a JSON Pointer into the body: \"/data\"");
	}
}

/// Reads one HTTP operation.
/// @param definition Its definition.
/// @param at Its place.
/// @return It.
Operation readOperation(const json& definition, const std::string& at) {
	static constexpr std::array<std::string_view, 11> keys = {
	    "method", "path", "query", "body", "form", "headers", "effect", "stream", "result", "timeout", "mock"};
	expect::object(definition, at);
	Operation operation;
	for(const auto& [key, item] : definition.items()) knownKey(key, keys, at);
	if(!definition.contains("path")) expect::fail(at, "an operation needs a \"path\"");
	operation.path = readPath(definition["path"], at + ".path");
	operation.method = readMethod(definition, at);
	if(definition.contains("query")) operation.query = expect::object(definition["query"], at + ".query");
	operation.value = definition.value("body", json());
	operation.form = definition.contains("form") && expect::boolean(definition["form"], at + ".form");
	if(operation.form && !operation.value.is_object()) expect::fail(at + ".form", "a form body is an object");
	if(definition.contains("headers")) operation.headers = readHeaders(definition["headers"], at + ".headers");
	readEffect(definition, operation, at);
	if(definition.contains("result")) operation.result = readResult(definition["result"], at + ".result");
	if(definition.contains("timeout"))
		operation.timeout = bounded(definition["timeout"], 1, maxConnectionTimeout, at + ".timeout");
	if(definition.contains("mock")) operation.mock = readMock(definition["mock"], at + ".mock");
	return operation;
}

/// Reads a connection's operations or messages.
/// @param definition The connection's definition.
/// @param connection The connection, which receives them.
/// @param at Its place.
void readOperations(const json& definition, ConnectionSpec& connection, const std::string& at) {
	const char* key = connection.socket ? "messages" : "operations";
	if(definition.contains(connection.socket ? "operations" : "messages"))
		expect::fail(at, connection.socket ? R"(a WebSocket (ws://, wss://) has "messages", not "operations")"
		                                   : "\"messages\" are for a WebSocket (ws://, wss://)");
	if(!definition.contains(key)) return;
	const json& list = expect::object(definition[key], at + "." + key);
	if(list.size() > maxOperations) expect::fail(at + "." + key, "at most 256");
	for(const auto& [name, item] : list.items()) {
		const std::string place = std::format("{}.{}.{}", at, key, name);
		checkName(name, place);
		Operation operation;
		if(connection.socket) {
			operation.message = true;
			operation.effect = services::Effect::Write;
			operation.value = item;
		} else {
			operation = readOperation(item, place);
		}
		operation.name = name;
		connection.operations.emplace(name, std::move(operation));
	}
}

/// Reads a connection's URL: literal, http(s) or ws(s), with no query, fragment or user name.
/// @param value The value.
/// @param connection The connection, which receives it.
/// @param at Its place.
void readUrl(const json& value, ConnectionSpec& connection, const std::string& at) {
	connection.url = expect::string(value, at);
	const std::string& url = connection.url;
	const bool web = url.starts_with("https://") || url.starts_with("http://");
	connection.socket = url.starts_with("wss://") || url.starts_with("ws://");
	if(!web && !connection.socket)
		expect::fail(at, "an https:// or wss:// URL (http:// and ws:// reach only this machine)");
	if(url.size() > 2048 || url.contains("{{") || url.find_first_of("?#@ \r\n") != std::string::npos)
		expect::fail(at, "a literal URL with no query, fragment, user name or spaces, at most 2048 bytes");
	while(connection.url.ends_with('/')) connection.url.pop_back(); // the paths start with "/"
}

/// Reads a connection's `auth`: how it signs in, or the name of the connection whose sign-in it shares.
/// @param value The value.
/// @param connection The connection, which receives its provider.
/// @param at Its place.
void readAuth(const json& value, ConnectionSpec& connection, const std::string& at) {
	if(!value.is_object() && !value.is_string())
		expect::fail(at, "how to sign in, or the name of the connection whose sign-in it shares");
	if(value.is_object()) connection.provider = readProvider(value, at);
}

/// Reads a connection's `retry`: `{times, after}`.
/// @param value The value.
/// @param connection The connection, which receives it.
/// @param at Its place.
void readRetry(const json& value, ConnectionSpec& connection, const std::string& at) {
	const json& retry = expect::object(value, at);
	for(const auto& [key, item] : retry.items()) knownKey(key, std::array<std::string_view, 2>{"times", "after"}, at);
	connection.retries = retry.contains("times") ? bounded(retry["times"], 0, maxRetries, at + ".times") : 1;
	if(retry.contains("after")) connection.retryAfter = bounded(retry["after"], 1, 60000, at + ".after");
}

/// Reads a WebSocket's `reconnect`: true, false, or `{after}`.
/// @param value The value.
/// @param connection The connection, its URL read, which receives it.
/// @param at Its place.
void readReconnect(const json& value, ConnectionSpec& connection, const std::string& at) {
	if(!connection.socket) expect::fail(at, "only a WebSocket (ws://, wss://) reconnects");
	if(value.is_boolean()) connection.reconnect = value.get<bool>() ? defaultReconnect : 0;
	else if(value.is_object() && value.size() == 1 && value.contains("after"))
		connection.reconnect = bounded(value["after"], 100, 3600000, at + ".after");
	else expect::fail(at, "true, or { \"after\": milliseconds }");
}

/// Reads one connection.
/// @param definition Its definition.
/// @param name Its name.
/// @param at Its place.
/// @return It.
ConnectionSpec readConnection(const json& definition, const std::string& name, const std::string& at) {
	static constexpr std::array<std::string_view, 9> keys = {"url",        "auth",     "headers",   "timeout", "retry",
	                                                         "operations", "messages", "reconnect", "note"};
	expect::object(definition, at);
	if(definition.contains("server")) return readServerConnection(definition, name, at); // a contract, not operations
	for(const auto& [key, item] : definition.items()) knownKey(key, keys, at);
	ConnectionSpec connection;
	connection.name = name;
	if(!definition.contains("url")) expect::fail(at, "a connection needs a \"url\"");
	readUrl(definition["url"], connection, at + ".url");
	if(definition.contains("auth")) readAuth(definition["auth"], connection, at + ".auth");
	if(definition.contains("headers")) connection.headers = readHeaders(definition["headers"], at + ".headers");
	if(definition.contains("timeout"))
		connection.timeout = bounded(definition["timeout"], 1, maxConnectionTimeout, at + ".timeout");
	if(definition.contains("retry")) readRetry(definition["retry"], connection, at + ".retry");
	if(definition.contains("reconnect")) readReconnect(definition["reconnect"], connection, at + ".reconnect");
	readOperations(definition, connection, at);
	return connection;
}

/// The section's check: parseConnections(), the result dropped.
/// @param value The section.
/// @param name "connections".
void checkConnections(const json& value, const std::string& name) { static_cast<void>(parseConnections(value, name)); }

} // namespace

namespace {

/// The names an address may read: what its path fills in, and every word of its query's expressions.
/// @param path The path.
/// @param query The query, or null.
/// @return They, and maybe others.
std::vector<std::string> addressNames(const std::string& path, const json& query) {
	std::vector<std::string> names;
	for(std::size_t open = path.find('{'); open != std::string::npos; open = path.find('{', open + 1))
		names.push_back(path.substr(open + 1, path.find('}', open) - open - 1));
	std::string word;
	for(const char c : query.is_null() ? std::string() : query.dump() + " ") {
		if(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-') word += c;
		else if(!word.empty()) names.push_back(std::exchange(word, {}));
	}
	return names;
}

} // namespace

services::MethodSpec Operation::spec() const {
	services::MethodSpec out;
	out.name = name;
	out.effect = effect;
	out.streams = stream != network::Stream::None;
	if(!about.empty() || path.empty()) out.about = message ? "a WebSocket message" : about; // a server's sentence
	else out.about = method + " " + path;
	out.names = addressNames(path, query);
	return out;
}

ConnectionMap parseConnections(const json& section, const std::string& at) {
	ConnectionMap connections;
	if(section.is_null()) return connections;
	if(expect::object(section, at).size() > maxConnections) expect::fail(at, "at most 64 connections");
	for(const auto& [name, definition] : section.items()) {
		const std::string place = std::format("{}.{}", at, name);
		checkName(name, place);
		connections.emplace(name, readConnection(definition, name, place));
	}
	linkSignIns(connections, section, at);
	return connections;
}

SectionType connectionsSection() { return {.name = "connections", .validate = checkConnections, .capability = true}; }

} // namespace affresco::format
