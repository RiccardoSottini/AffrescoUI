/// @file
/// Viewers, refusals and the wire's words for them (Answer.hpp).

#include "affresco/server/Answer.hpp"

#include <algorithm>

namespace affresco::server {

bool Viewer::hasOneOf(const std::vector<std::string>& some) const {
	return std::ranges::any_of(some, [this](const std::string& role) { return std::ranges::contains(roles, role); });
}

json Viewer::toJson() const {
	json value = names.is_object() ? names : json::object();
	value["id"] = id;
	value["roles"] = roles;
	value["way"] = way;
	value["agent"] = agent.empty() ? json() : json(agent);
	return value;
}

std::string_view nameOf(RefusalKind kind) noexcept {
	switch(kind) {
	case RefusalKind::Shape:
		return "shape";
	case RefusalKind::SignIn:
		return "signIn";
	case RefusalKind::Rule:
		return "rule";
	case RefusalKind::Missing:
		return "missing";
	case RefusalKind::Limit:
		return "limit";
	case RefusalKind::Behind:
		return "behind";
	case RefusalKind::Failed:
		break;
	}
	return "failed";
}

std::string_view nameOf(Verb verb) noexcept {
	switch(verb) {
	case Verb::Read:
		return "read";
	case Verb::Watch:
		return "watch";
	case Verb::Run:
		break;
	}
	return "run";
}

json Refusal::toJson() const {
	json value = {{"kind", std::string(nameOf(kind))}};
	if(!rule.empty()) value["rule"] = rule;
	value["message"] = message;
	if(!at.empty()) value["at"] = at;
	if(!instead.is_null()) value["instead"] = instead;
	if(!trace.empty()) value["trace"] = trace;
	return value;
}

} // namespace affresco::server
