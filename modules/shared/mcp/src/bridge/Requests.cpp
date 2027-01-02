/// @file
/// The requests people make from the app, kept until they are answered (Requests.hpp).

#include "bridge/Requests.hpp"

#include "bridge/PointedAt.hpp"
#include "bridge/Text.hpp"

#include <algorithm>
#include <functional>
#include <utility>

namespace affresco::mcp {

namespace {

constexpr std::size_t maxAttachments = 32; ///< The attachments a request keeps.

/// Keeps a request's attachments as the host sent them (metadata, never bytes), each with only the members an
/// attachment has, so a request can't smuggle anything else to the agent.
/// @param given The message's `attachments`.
/// @return They, a list.
json attachmentsOf(const json& given) {
	json kept = json::array();
	if(!given.is_array()) return kept;
	for(std::size_t i = 0; i < std::min(given.size(), maxAttachments); ++i) {
		if(!member(given[i], "id").is_string()) continue;
		json attachment = json::object();
		for(const char* key : {"id", "name", "type", "size", "duration", "width", "height"})
			if(const json& value = member(given[i], key); value.is_string() || value.is_number() || value.is_boolean())
				attachment[key] = value;
		kept.push_back(std::move(attachment));
	}
	return kept;
}

/// Writes a member that says something, or what stands for it.
/// @param message The message.
/// @param key The member.
/// @param otherwise What stands for one that says nothing.
/// @return It.
std::string either(const json& message, const char* key, std::string otherwise) {
	const json& value = member(message, key);
	return truthy(value) ? plain(value) : std::move(otherwise);
}

} // namespace

json requestOf(const json& message, std::uint64_t unnamed) {
	// Only the screen itself says "screen": the host drops the field from what its peers relay
	const bool app = member(message, "source") == "screen";
	json request = {{"request_id", either(message, "id", "r" + std::to_string(unnamed))},
	                {"from", either(message, "from", "unknown")},
	                {"text", message.contains("text") ? plain(message["text"]) : ""},
	                {"origin", app ? "app" : "studio"}};
	if(const json& options = member(message, "options"); options.is_object()) request["options"] = options;
	if(json attachments = attachmentsOf(member(message, "attachments")); !attachments.empty())
		request["attachments"] = std::move(attachments);
	if(json picks = app ? pointedAt(member(message, "picks")) : json(); !picks.empty())
		request["picks"] = std::move(picks);
	if(member(message, "kind") == "repair") { // a change set whose template changed: answered with answer_repair
		request["kind"] = "repair";
		request["repair"] = member(message, "repair");
	}
	return request;
}

json channelEvent(const json& request) {
	json meta = {{"request_id", request["request_id"]}, {"sender", request["from"]}, {"origin", request["origin"]}};
	const json& options = member(request, "options");
	if(const json& model = member(options, "model"); model.is_string()) meta["model"] = model;
	if(const std::string view = textMember(options, "view"); view == "simple" || view == "advanced")
		meta["view"] = view;
	std::string content = textMember(request, "text");
	if(const json& picks = member(request, "picks"); !picks.empty()) {
		meta["picks"] = asciiJson(picks);
		content += '\n';
		for(const std::string& line : pickLines(picks)) content += "\n" + line;
	}
	if(const json& attachments = member(request, "attachments"); !attachments.empty()) {
		meta["attachments"] = asciiJson(attachments);
		std::string list;
		for(const json& item : attachments)
			list += (list.empty() ? "" : "; ") + plain(member(item, "name")) + " (" + plain(member(item, "type")) +
			        ", " + plain(member(item, "size")) + " bytes, attachment " + plain(member(item, "id")) + ")";
		content += "\n\nAttached: " + list;
	}
	return {{"content", std::move(content)}, {"meta", std::move(meta)}};
}

json Requests::add(const json& message) {
	const std::scoped_lock lock(mutex_);
	json request = requestOf(message, unnamed_ + 1);
	if(!truthy(member(message, "id"))) ++unnamed_;
	std::string id = request["request_id"].get<std::string>();
	if(const auto same = std::ranges::find(kept_, id, &Kept::id); same != kept_.end()) {
		same->request = request;
	} else {
		if(kept_.size() == maxRequests) kept_.erase(kept_.begin());
		kept_.push_back({.id = std::move(id), .request = request, .given = false});
	}
	changed_.notify_all();
	return request;
}

std::optional<json> Requests::next(std::chrono::milliseconds longest, const std::function<bool()>& stopped) {
	std::unique_lock lock(mutex_);
	auto found = kept_.end();
	changed_.wait_for(lock, longest, [&] {
		found = std::ranges::find(kept_, false, &Kept::given);
		return found != kept_.end() || stopped();
	});
	// Not given out to a call nobody waits for any more: the next one gets it
	if(found == kept_.end() || stopped()) return std::nullopt;
	found->given = true;
	return found->request;
}

void Requests::wake() {
	const std::scoped_lock lock(mutex_);
	changed_.notify_all();
}

void Requests::forget(const std::string& id) {
	const std::scoped_lock lock(mutex_);
	std::erase_if(kept_, [&id](const Kept& kept) { return kept.id == id; });
}

bool Requests::fromApp(const std::string& id) const {
	const std::scoped_lock lock(mutex_);
	const auto found = std::ranges::find(kept_, id, &Kept::id);
	return found != kept_.end() && found->request["origin"] == "app";
}

} // namespace affresco::mcp
