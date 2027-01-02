#pragma once

/// @file
/// How a change's messages are answered.

#include <affresco/core/Json.hpp>
#include <affresco/server/Answer.hpp>

#include <string>
#include <utility>

namespace affresco::change {

/// A refusal, as an answer. @param id The message's id. @param kind Why. @param message A sentence.
/// @param instead What to do instead, or null. @return It.
inline json refused(const json& id, server::RefusalKind kind, std::string message, json instead = nullptr) {
	json answer = {{"type", "refused"}, {"id", id}};
	server::Refusal refusal;
	refusal.kind = kind;
	refusal.message = std::move(message);
	refusal.instead = std::move(instead);
	answer.update(refusal.toJson());
	return answer;
}

/// A refusal in the words version control has for it. @param id The message's id. @param why Its words. @return It.
inline json refusedAs(const json& id, std::string why) {
	const bool denied = why.contains("permission denied");
	if(const std::string_view mark = "AffrescoUI screen: "; why.starts_with(mark)) why.erase(0, mark.size());
	return refused(id, denied ? server::RefusalKind::Rule : server::RefusalKind::Shape, std::move(why));
}

/// What to send to be shown a proposal again. @param proposal `p_32`. @return The message.
inline json lookAgain(const std::string& proposal) { return {{"type", "review"}, {"proposal", proposal}}; }

} // namespace affresco::change
