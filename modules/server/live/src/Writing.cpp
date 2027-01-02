/// @file
/// What the server says, written (Messages.hpp).

#include "affresco/live/Messages.hpp"

#include <utility>

namespace affresco::live {

namespace {

/// JSON as it is sent: one line, and a text that isn't UTF-8 written with a mark in its place.
/// @param value It. @return The text.
std::string line(const json& value) { return value.dump(-1, ' ', false, json::error_handler_t::replace); }

/// The start of a message about one of the caller's numbers. @param type Its type. @param id The number. @return It.
std::string head(std::string_view type, std::uint64_t id) {
	return std::string(R"({"type":")") + std::string(type) + R"(","id":)" + std::to_string(id);
}

} // namespace

std::string welcomeText(const Welcome& welcome) {
	json viewer = {{"id", welcome.viewer->id}, {"roles", welcome.viewer->roles}};
	for(const auto& [name, value] : welcome.viewer->names.items())
		if(!viewer.contains(name)) viewer[name] = value;
	json message = {{"type", "welcome"},
	                {"viewer", std::move(viewer)},
	                {"contract", welcome.contract},
	                {"version", welcome.version}};
	if(!welcome.session.empty()) {
		message["session"] = welcome.session;
		message["until"] = welcome.until;
	}
	if(welcome.behind) message["behind"] = true;
	if(welcome.wantsUses) message["wants"] = json::array({"uses"});
	return line(message);
}

std::string answerText(std::uint64_t id, server::Verb verb, const server::Answer& answer) {
	if(const auto* refusal = std::get_if<server::Refusal>(&answer)) return refusedText(id, *refusal);
	const auto& result = std::get<server::Result>(answer);
	json message = {{"type", verb == server::Verb::Run ? "done" : "result"},
	                {"id", id},
	                {"version", result.version},
	                {"value", result.value}};
	if(!result.undo.empty()) message["undo"] = result.undo;
	return line(message);
}

std::string watchText(std::uint64_t id, const server::Result& result) {
	if(result.again) return changeText(id, sharedText(result.version, "patch", json::array()));
	return answerText(id, server::Verb::Watch, result);
}

std::string refusedText(std::optional<std::uint64_t> id, const server::Refusal& refusal) {
	json message = {{"type", "refused"}};
	if(id) message["id"] = *id;
	message.update(refusal.toJson());
	return line(message);
}

std::string sharedText(std::uint64_t version, std::string_view key, const json& value) {
	return R"(,"version":)" + std::to_string(version) + ",\"" + std::string(key) + "\":" + line(value) + "}";
}

std::string changeText(std::uint64_t id, std::string_view shared) { return head("change", id).append(shared); }

std::string eventText(std::uint64_t id, std::string_view topic, std::string_view shared) {
	return head("event", id).append(R"(,"topic":)").append(line(json(topic))).append(shared);
}

std::string_view movingText() { return R"({"type":"moving","message":"The server is stopping: connect again."})"; }

} // namespace affresco::live
