/// @file
/// Calls to other systems, built from a connection's words and read back (Connections.hpp).

#include "affresco/server/Connections.hpp"

#include <affresco/net/Client.hpp>
#include <affresco/net/PrivateAddress.hpp>
#include <affresco/net/Url.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <functional>
#include <optional>
#include <string_view>

namespace affresco::server {

namespace {

constexpr std::array<std::string_view, 5> verbs = {"get", "post", "put", "patch", "delete"}; ///< Of an operation.
constexpr std::size_t maxUrlBytes = 8192;                                                    ///< Of a whole address.
constexpr int maxReplyDepth = 64;                                                            ///< Of an answer.

/// Builds one call.
class CallBuilder {
public:
	/// Starts. @param operation `payments.charge`, for errors. @param with What the program gives.
	CallBuilder(const std::string& operation, const json& with) : operation_(operation), with_(with) {}

	/// Fails. @param why What is wrong, in words that hold no value.
	[[noreturn]] void fail(const std::string& why) const {
		throw CallFailed("The call to " + operation_ + " can't be made: " + why, false);
	}

	/// A value of the operation with the program's own put in place. @param written As the definition has it: a word
	/// is `{"lisp": "amount"}`. @return It; null for a name the program gave nothing for.
	[[nodiscard]] json filled(const json& written) const {
		if(written.is_object() && written.size() == 1 && written.contains("lisp") && written["lisp"].is_string())
			return valueOf(written["lisp"].get_ref<const std::string&>());
		if(!written.is_structured()) return written;
		json made = written.is_object() ? json::object() : json::array();
		for(const auto& [name, value] : written.items()) {
			json member = filled(value);
			if(written.is_array()) made.push_back(std::move(member));
			else if(!member.is_null()) made[name] = std::move(member); // what isn't given isn't sent
		}
		return made;
	}

	/// A value as text, for a path, a query or a header. @param value It. @param where Where, for errors.
	/// @return It.
	[[nodiscard]] std::string textOf(const json& value, const std::string& where) const {
		if(value.is_string()) return value.get<std::string>();
		if(value.is_number() || value.is_boolean()) return value.dump();
		fail(where + " takes a text or a number");
	}

	/// A path with its names filled in, each one segment that nothing can leave. @param path `/charges/{charge}`.
	/// @return It.
	[[nodiscard]] std::string pathOf(const std::string& path) const {
		std::string made;
		for(std::size_t at = 0; at < path.size();) {
			const std::size_t open = std::min(path.find('{', at), path.size());
			made += path.substr(at, open - at);
			if(open == path.size()) break;
			const std::size_t close = path.find('}', open);
			if(close == std::string::npos) fail("its path has a { and no }");
			const std::string name = path.substr(open + 1, close - open - 1);
			const std::string value = textOf(valueOf(name), "\"" + name + "\" in its path");
			if(value.empty()) fail("\"" + name + "\" in its path is empty");
			if(value == "." || value == "..") fail("\"" + name + "\" in its path would lead elsewhere"); // even encoded
			made += net::encodeSegment(value);
			at = close + 1;
		}
		return made;
	}

	/// A query. @param written `{:from from}`. @return `?from=...`, or "".
	[[nodiscard]] std::string queryOf(const json& written) const {
		const json values = filled(written);
		std::string made;
		if(!values.is_object()) return made;
		for(const auto& [name, value] : values.items())
			made += (made.empty() ? "?" : "&") + net::encodeQueryPart(name) + "=" +
			        net::encodeQueryPart(textOf(value, "\"" + name + "\" in its query"));
		return made;
	}

private:
	/// What the program gave under a name. @param name `amount`, or `ticket.table`. @return It, or null.
	[[nodiscard]] json valueOf(const std::string& name) const {
		const json* value = &with_;
		for(std::size_t from = 0; from <= name.size();) {
			const std::size_t dot = std::min(name.find('.', from), name.size());
			const std::string key = name.substr(from, dot - from);
			if(!value->is_object() || !value->contains(key)) return nullptr;
			value = &(*value)[key];
			from = dot + 1;
		}
		return *value;
	}

	const std::string& operation_; ///< See the constructor.
	const json& with_;             ///< See the constructor.
};

/// Adds the headers of a definition. @param builder The call's. @param written They, or null. @param headers Gets them.
void addHeaders(const CallBuilder& builder, const json& written,
                std::vector<std::pair<std::string, std::string>>& headers) {
	if(!written.is_object()) return;
	const json made = builder.filled(written);
	for(const auto& [name, value] : made.items()) {
		if(isReservedHeader(name)) builder.fail("the header \"" + name + "\" is the engine's");
		headers.emplace_back(name, builder.textOf(value, "the header \"" + name + "\""));
	}
}

/// The verb of an operation. @param builder The call's. @param says The operation. @return `post`.
std::string verbOf(const CallBuilder& builder, const json& says) {
	for(const std::string_view verb : verbs)
		if(says.contains(verb) && says[verb].is_string()) return std::string(verb);
	builder.fail("it says no :get, :post, :put, :patch or :delete");
}

/// Where a call goes. @param builder The call's. @param base The connection's address. @param says The operation.
/// @param verb `post`. @return The whole address.
std::string addressOf(const CallBuilder& builder, std::string base, const json& says, const std::string& verb) {
	while(base.ends_with('/')) base.pop_back();
	std::string made =
	    base + builder.pathOf(says[verb].get<std::string>()) + builder.queryOf(says.value("query", json()));
	const std::optional<net::Url> url = net::parseUrl(made);
	if(!url || made.size() > maxUrlBytes || (url->scheme != "https" && url->scheme != "http"))
		builder.fail("its address isn't one, or is too long");
	return made;
}

/// Adds the header that shows who calls. @param builder The call's. @param auth The connection's `:auth`.
/// @param secret Gives a secret by its name, or nothing. @param headers Gets it.
void addSecret(const CallBuilder& builder, const json& auth,
               const std::function<std::optional<std::string>(const std::string&)>& secret,
               std::vector<std::pair<std::string, std::string>>& headers) {
	const std::string name = auth.value("secret", "");
	const std::optional<std::string> value = secret ? secret(name) : std::nullopt;
	if(!value) builder.fail("nothing gives the secret \"" + name + "\"");
	const std::string header = auth.value("header", "Authorization");
	headers.emplace_back(header, header == "Authorization" ? "Bearer " + *value : *value);
}

} // namespace

bool isReservedHeader(std::string_view name) {
	static constexpr auto reserved = std::to_array<std::string_view>(
	    {"authorization", "cookie", "host", "content-length", "content-type", "transfer-encoding", "connection",
		 "traceparent", "tracestate", "proxy-authorization"});
	std::string lower(name);
	std::ranges::transform(lower, lower.begin(),
	                       [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
	return std::ranges::contains(reserved, std::string_view(lower));
}

Connections::Connections(ConnectionOptions options, Exchange exchange)
    : options_(std::move(options)), exchange_(std::move(exchange)) {}

OutgoingCall Connections::build(const Program& program, const std::string& operation, const json& with,
                                const std::string& traceparent) const {
	const CallBuilder builder(operation, with);
	const std::size_t dot = std::min(operation.find('.'), operation.size());
	OutgoingCall call{.connection = operation.substr(0, dot),
	                  .operation = operation.substr(std::min(dot + 1, operation.size())),
	                  .with = with};
	const Definition* connection = program.find("defconnection", call.connection);
	if(!connection) builder.fail("there is no such connection");
	const json& options = connection->options;
	const json operations = options.value("operations", json::object());
	if(!operations.contains(call.operation)) builder.fail("there is no such operation");
	const json& says = operations[call.operation];

	const std::string verb = verbOf(builder, says);
	call.method = verb;
	std::ranges::transform(call.method, call.method.begin(),
	                       [](unsigned char letter) { return static_cast<char>(std::toupper(letter)); });
	const auto elsewhere = options_.urls.find(call.connection);
	call.url =
	    addressOf(builder, elsewhere == options_.urls.end() ? options.value("url", "") : elsewhere->second, says, verb);
	const std::string host = net::parseUrl(call.url).value_or(net::Url{}).host;
	call.privateAllowed = options_.anyHost || options_.privateHosts.contains(host);
	if(!call.privateAllowed && net::isPrivateHost(host))
		builder.fail("its host is on a private network, which the infrastructure doesn't allow");

	addHeaders(builder, options.value("headers", json()), call.headers);
	addHeaders(builder, says.value("headers", json()), call.headers);
	if(says.contains("body")) {
		call.body = builder.filled(says["body"]).dump(-1, ' ', false, json::error_handler_t::replace);
		call.headers.emplace_back("Content-Type", "application/json");
	}
	if(options.value("trace", false) && !traceparent.empty()) call.headers.emplace_back("traceparent", traceparent);
	if(const json auth = options.value("auth", json()); auth.is_object())
		addSecret(builder, auth, options_.secret, call.headers);
	if(net::checkHeaders(call.headers)) builder.fail("a header holds what a header can't"); // its words might quote it
	call.timeoutMs = timeoutOf(program, operation);
	call.maxBytes = maxAnswerBytes;
	return call;
}

std::int64_t Connections::timeoutOf(const Program& program, const std::string& operation) {
	const Definition* connection = program.find("defconnection", operation.substr(0, operation.find('.')));
	const std::int64_t says = connection ? connection->options.value("timeout", defaultTimeoutMs) : defaultTimeoutMs;
	return std::clamp<std::int64_t>(says, 1, longestTimeoutMs);
}

json Connections::call(const Program& program, const std::string& operation, const json& with,
                       const std::string& traceparent, int& status) const {
	status = 0;
	const OutgoingCall built = build(program, operation, with, traceparent);
	if(!exchange_) throw CallFailed("Nothing here calls other systems: " + operation + " wasn't called.", false);
	const Reply reply = exchange_(built);
	status = reply.status;
	return readReply(operation, reply, built.maxBytes);
}

json readReply(const std::string& operation, const Reply& reply, std::size_t maxBytes) {
	if(reply.status < 200 || reply.status > 299) {
		const bool again = reply.status == 408 || reply.status == 425 || reply.status == 429 || reply.status >= 500;
		throw CallFailed(operation + " answered " + std::to_string(reply.status) + ".", again, reply.status);
	}
	if(reply.body.size() > maxBytes) throw CallFailed(operation + " answered more than is read.", false, reply.status);
	if(reply.body.empty()) return nullptr;
	json value;
	try {
		value = parseUntrusted(reply.body);
	} catch(const std::exception&) { // not JSON: a text, if it is one
		value = json::parse(json(reply.body).dump(-1, ' ', false, json::error_handler_t::replace));
	}
	if(nestingDepth(value) > maxReplyDepth)
		throw CallFailed(operation + " answered something nested too deep.", false, reply.status);
	return value;
}

} // namespace affresco::server
