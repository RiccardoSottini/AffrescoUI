/// @file
/// A caller's messages, read (Messages.hpp).

#include "affresco/live/Messages.hpp"

#include <affresco/telemetry/TraceContext.hpp>

#include <algorithm>
#include <array>
#include <exception>
#include <stdexcept>
#include <utility>

namespace affresco::live {

namespace {

using server::RefusalKind;

/// Why a message can't be read, on its way out of the reader.
class Unreadable : public std::exception {
public:
	/// Made of the place and the sentence. @param message The sentence. @param at The place, or "".
	explicit Unreadable(std::string message, std::string at = "") : message_(std::move(message)), at_(std::move(at)) {}
	/// It as an answer. @return The refusal.
	[[nodiscard]] server::Refusal refusal() const {
		return {.kind = RefusalKind::Shape, .message = message_, .at = at_};
	}

private:
	std::string message_; ///< The sentence.
	std::string at_;      ///< The place.
};

/// One message's members, each taken once, so that one nobody reads is noticed.
class Members {
public:
	/// Takes a message. @param message An object.
	explicit Members(json message) : message_(std::move(message)) {}

	/// Takes a text. @param name Its name. @param required Whether it must be there. @return It, or "".
	std::string text(const std::string& name, bool required = false) {
		const json value = take(name);
		if(value.is_null() && !required) return {};
		if(!value.is_string()) throw Unreadable("\"" + name + "\" is a text.", name);
		auto text = value.get<std::string>();
		if(text.size() > maxTextBytes) throw Unreadable("\"" + name + "\" is too long.", name);
		if(required && text.empty()) throw Unreadable("\"" + name + "\" is empty.", name);
		return text;
	}
	/// Takes a whole number. @param name Its name. @return It, or std::nullopt if it isn't there.
	std::optional<std::uint64_t> number(const std::string& name) {
		const json value = take(name);
		if(value.is_null()) return std::nullopt;
		if(!value.is_number_unsigned() || value.get<std::uint64_t>() > maxNumber)
			throw Unreadable("\"" + name + "\" is a whole number, from 0.", name);
		return value.get<std::uint64_t>();
	}
	/// Takes any value. @param name Its name. @return It, or null.
	json take(const std::string& name) {
		const auto found = message_.find(name);
		if(found == message_.end()) return nullptr;
		json value = std::move(*found);
		message_.erase(found);
		return value;
	}
	/// Refuses what nobody took: a member misspelt is said, never ignored.
	void end() const {
		if(!message_.empty()) {
			const std::string name = message_.begin().key().substr(0, maxTextBytes);
			throw Unreadable("There is no \"" + name + "\" here.", name);
		}
	}
	/// All of it that is left. @return It.
	[[nodiscard]] const json& rest() const noexcept { return message_; }

private:
	static constexpr std::uint64_t maxNumber = (std::uint64_t{1} << 53U) - 1; ///< What every language reads exactly.
	json message_;                                                            ///< What is left.
};

/// Takes a trace. It is a label: one that isn't a trace's place starts a trace of the server's own.
/// @param members The message. @return It, or "".
std::string trace(Members& members) {
	const json value = members.take("trace");
	if(!value.is_string()) return {};
	const auto text = value.get<std::string>();
	return telemetry::parseTraceparent(text) ? text : std::string();
}

/// Reads a hello. @param members The message. @return It.
Hello hello(Members& members) {
	Hello said;
	const std::optional<std::uint64_t> version = members.number("protocol");
	if(!version || *version == 0 || *version > 1000) throw Unreadable("\"protocol\" is 1.", "protocol");
	said.protocol = static_cast<int>(*version);
	said.client = members.text("client");
	said.contract = members.text("contract");
	said.uses = members.text("uses");
	said.device = members.text("device");
	said.locale = members.text("locale");
	said.code = members.text("code");
	said.token = members.text("token");
	said.session = members.text("session");
	if(int{!said.code.empty()} + int{!said.token.empty()} + int{!said.session.empty()} > 1)
		throw Unreadable("Sign in one way: a code, a token or a session.");
	return said; // what a later version adds beside these is passed over: a client never fails to connect for it
}

/// Reads a call. @param members The message. @param type `read`, `watch` or `run`. @param id Its number. @return It.
Call call(Members& members, const std::string& type, std::uint64_t id) {
	Call made;
	made.id = id;
	server::Request& request = made.request;
	request.verb = type == "read" ? server::Verb::Read : type == "watch" ? server::Verb::Watch : server::Verb::Run;
	if(type == "run") {
		request.name = members.text("command", true);
		request.key = members.text("key", true);
	} else {
		request.name = members.text("query");
		if(type == "read") request.node = members.text("node");
		if(type == "watch") {
			const std::string topic = members.text("topic");
			made.topic = !topic.empty();
			if(made.topic && !request.name.empty()) throw Unreadable("Watch a query or a topic, not both.", "topic");
			if(made.topic) request.name = topic;
			request.since = members.number("since");
		}
		if(request.name.empty() == request.node.empty())
			throw Unreadable(type == "read" ? R"(Read a "query" or a "node".)" : R"(Watch a "query" or a "topic".)");
		request.pull = members.take("pull");
	}
	if(json with = members.take("with"); !with.is_null()) request.with = std::move(with);
	request.trace = trace(members);
	members.end();
	return made;
}

/// Whether a verb is one that a package may add. @param type The message's type. @return true if so.
bool isAdded(const std::string& type) {
	static constexpr std::array<std::string_view, 6> added = {"ask",    "propose", "review",
	                                                          "decide", "space",   "contract"};
	return std::ranges::find(added, type) != added.end();
}

/// Reads what a message asks, once its type is known. @param type Its type. @param id Its number, if there is one.
/// @param members The rest. @return It.
Incoming read(const std::string& type, std::optional<std::uint64_t> id, Members& members) {
	if(type == "hello") return hello(members);
	if(type == "signOut") return SignOut{};
	if(type == "uses") {
		Used used{.id = id, .hash = members.text("hash", true), .uses = members.take("uses")};
		members.end();
		return used;
	}
	if(!id) throw Unreadable("\"id\" is the number you give it.", "id");
	if(type == "read" || type == "watch" || type == "run") return call(members, type, *id);
	if(type == "undo") {
		Undo undo{
		    .id = *id, .token = members.text("undo", true), .key = members.text("key", true), .trace = trace(members)};
		members.end();
		return undo;
	}
	if(type == "unwatch") {
		members.end();
		return Unwatch{*id};
	}
	if(isAdded(type)) return Other{.id = *id, .verb = type, .message = members.rest()};
	throw Unreadable("There is no such verb.", "type");
}

} // namespace

Incoming readMessage(std::string_view text) {
	std::optional<std::uint64_t> id;
	try {
		json message = parseUntrusted(text);
		if(!message.is_object()) throw Unreadable("A message is one JSON object.");
		Members members(std::move(message));
		id = members.number("id");
		const std::string type = members.text("type", true);
		return read(type, id, members);
	} catch(const Unreadable& error) {
		return Fault{.id = id, .refusal = error.refusal()};
	} catch(const std::exception&) { // the parser's own words may quote the message
		return Fault{.id = id, .refusal = {.kind = RefusalKind::Shape, .message = "A message is one JSON object."}};
	}
}

} // namespace affresco::live
