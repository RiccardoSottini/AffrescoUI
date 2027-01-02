/// @file
/// The live binding's messages read and written, from a client's side.

#include "affresco/remote/Messages.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace affresco::remote {

namespace {

/// The most operations of one patch.
constexpr std::size_t maxPatch = 100000;
/// The deepest place a patch may name.
constexpr std::ptrdiff_t maxPlace = 64;
/// The most bytes kept of a sentence or a name from a server.
constexpr std::size_t maxTextBytes = 4096;

/// A text of a message. @param message The message. @param key Its member. @return It, or "" if it isn't a text, or is
/// too long to be one.
std::string text(const json& message, const char* key) {
	const auto found = message.find(key);
	if(found == message.end() || !found->is_string()) return {};
	const auto& value = found->get_ref<const std::string&>();
	return value.size() <= maxTextBytes ? value : std::string();
}

/// A whole number of a message. @param message The message. @param key Its member. @return It, or std::nullopt.
std::optional<std::uint64_t> number(const json& message, const char* key) {
	const auto found = message.find(key);
	if(found == message.end() || !found->is_number_unsigned()) return std::nullopt;
	return found->get<std::uint64_t>();
}

/// Takes a member out of a message. @param message The message. @param key The member. @return It, or null.
json take(json& message, const char* key) {
	const auto found = message.find(key);
	return found == message.end() ? json() : std::move(*found);
}

/// Reads a refusal. @param message The message. @return It.
Refusal refusal(json& message) {
	Refusal why{.kind = text(message, "kind"),
	            .message = text(message, "message"),
	            .rule = text(message, "rule"),
	            .at = text(message, "at"),
	            .trace = text(message, "trace"),
	            .instead = take(message, "instead")};
	if(why.kind.empty()) why.kind = "failed";
	if(why.message.empty()) why.message = "The server refused, and didn't say why.";
	return why;
}

/// Reads a welcome. @param message The message. @return It.
Welcome welcome(json& message) {
	Welcome read{.viewer = take(message, "viewer"),
	             .contract = text(message, "contract"),
	             .version = number(message, "version").value_or(0),
	             .session = text(message, "session")};
	if(!read.viewer.is_object()) read.viewer = json::object();
	const json wants = take(message, "wants");
	read.wantsUses = wants.is_array() && std::ranges::find(wants, "uses") != wants.end();
	read.behind = message.value("behind", json()) == true;
	return read;
}

/// Reads a contract, or the notice of one. @param message The message. @return It.
Offer offer(json& message) {
	return {.id = number(message, "id"),
	        .role = text(message, "role"),
	        .commit = text(message, "commit"),
	        .contract = take(message, "contract")};
}

/// Reads a message about a call. @param type Its type. @param message It. @return What it says.
Incoming aboutCall(const std::string& type, json& message) {
	const std::optional<std::uint64_t> id = number(message, "id");
	if(type == "refused") return Refused{.id = id, .refusal = refusal(message)};
	if(!id) return Unknown{};
	const std::uint64_t version = number(message, "version").value_or(0);
	if(type == "result" || type == "done")
		return Result{.id = *id, .version = version, .value = take(message, "value"), .undo = text(message, "undo")};
	if(type == "change") return Changed{.id = *id, .version = version, .patch = take(message, "patch")};
	if(type == "event") return Event{.id = *id, .value = take(message, "value")};
	return Unknown{};
}

} // namespace

json Refusal::toJson() const {
	json written = {{"kind", kind}, {"message", message}};
	for(const auto& [key, value] : {std::pair("rule", &rule), std::pair("at", &at), std::pair("trace", &trace)})
		if(!value->empty()) written[key] = *value;
	if(!instead.is_null()) written["instead"] = instead;
	return written;
}

Incoming readMessage(std::string_view text) {
	if(text.size() > maxMessageBytes) return Unknown{};
	try {
		json message = parseUntrusted(text);
		if(!message.is_object()) return Unknown{};
		const std::string type = remote::text(message, "type");
		if(type == "welcome") return welcome(message);
		if(type == "contract") return offer(message);
		if(type == "moving") return Moving{};
		return aboutCall(type, message);
	} catch(const std::exception&) { // not JSON, or too deep: a server's fault, and nothing to do about it
		return Unknown{};
	}
}

bool applyPatch(json& value, const json& patch) {
	if(!patch.is_array() || patch.size() > maxPatch) return false;
	if(patch.empty()) return true;
	const auto plain = [](const json& operation) {
		if(!operation.is_object()) return false;
		const std::string op = text(operation, "op");
		const auto path = operation.find("path"); // read as it is: text() gives "" for one that is too long
		if(path == operation.end() || !path->is_string()) return false;
		const auto& place = path->get_ref<const std::string&>();
		if(place.size() > maxTextBytes || std::ranges::count(place, '/') > maxPlace) return false;
		return op == "add" || op == "remove" || op == "replace";
	};
	if(!std::ranges::all_of(patch, plain)) return false;
	try {
		json after = value.patch(patch); // a copy: a patch that stops halfway leaves the answer as it was
		if(nestingDepth(after) > maxDocumentNesting) return false; // whatever its places: many patches add up
		value = std::move(after);
		return true;
	} catch(const json::exception&) {
		return false;
	}
}

std::string messageText(const json& message) { return message.dump(-1, ' ', false, json::error_handler_t::replace); }

std::string helloText(const Hello& hello) {
	json message = {{"type", "hello"}, {"protocol", protocol}};
	for(const auto& [key, value] :
	    {std::pair("client", &hello.client), std::pair("contract", &hello.contract), std::pair("uses", &hello.uses),
	     std::pair("device", &hello.device), std::pair("locale", &hello.locale)})
		if(!value->empty()) message[key] = *value;
	if(!hello.way.empty() && !hello.secret.empty()) message[hello.way] = hello.secret;
	return messageText(message);
}

} // namespace affresco::remote
