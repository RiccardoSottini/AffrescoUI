/// @file
/// Writes what a server says as answers over HTTP (Writing.hpp).

#include "affresco/api/Writing.hpp"

#include <affresco/core/Sha256.hpp>

#include <utility>

namespace affresco::api {

namespace {

/// A value as text. What isn't UTF-8 in it is written as the replacement character: an answer never throws.
/// @param value It. @return The text.
std::string textOf(const json& value) { return value.dump(-1, ' ', false, json::error_handler_t::replace); }

/// How many characters of a digest or a commit an id holds.
constexpr std::size_t shortened = 8;

} // namespace

int statusOf(const server::Refusal& refusal) noexcept {
	using server::RefusalKind;
	switch(refusal.kind) {
	case RefusalKind::Shape:
		return 422;
	case RefusalKind::SignIn:
		return 401;
	case RefusalKind::Rule:
		return refusal.mustHold ? 409 : 403;
	case RefusalKind::Missing:
		return 404;
	case RefusalKind::Limit:
		return refusal.later ? 429 : 413;
	case RefusalKind::Behind:
		return 409;
	case RefusalKind::Failed:
		break;
	}
	return 500;
}

json problemOf(const server::Refusal& refusal, std::string_view path) {
	const std::string kind(nameOf(refusal.kind));
	json problem = {
	    {"type", std::string(path) + (refusal.rule.empty() ? "/refusals/" + kind : "/rules/" + refusal.rule)},
	    {"title", refusal.message},
	    {"kind", kind}};
	if(!refusal.rule.empty()) problem["rule"] = refusal.rule;
	std::string at = refusal.at;
	if(at.starts_with("with.")) at.erase(0, 5);
	if(at == "key") at = "Idempotency-Key";
	if(!at.empty() && at != "with") problem["at"] = std::move(at);
	if(!refusal.instead.is_null()) problem["instead"] = refusal.instead;
	if(!refusal.trace.empty()) problem["trace"] = refusal.trace;
	return problem;
}

http::Answer refusedAnswer(const server::Refusal& refusal, std::string_view path) {
	const int status = statusOf(refusal);
	http::Answer answer = http::textAnswer(status, "application/problem+json", textOf(problemOf(refusal, path)));
	if(status == 401) answer.headers.push_back({.name = "WWW-Authenticate", .value = "Bearer"});
	return answer;
}

http::Answer readAnswer(const server::Result& result) {
	http::Answer answer =
	    http::textAnswer(200, "application/json", textOf({{"value", result.value}, {"version", result.version}}));
	answer.tag = '"' + std::to_string(result.version) + '-' + sha256::hex(*answer.body).substr(0, shortened * 2) + '"';
	return answer;
}

http::Answer runAnswer(const server::Result& result) {
	json body = {{"value", result.value}, {"version", result.version}};
	if(!result.undo.empty()) body["undo"] = result.undo;
	return http::textAnswer(200, "application/json", textOf(body));
}

std::string eventId(std::uint64_t version, std::string_view commit) {
	std::string id = std::to_string(version);
	if(!commit.empty()) id.append("-").append(commit.substr(0, shortened));
	return id;
}

http::Event firstEvent(const server::Result& result, std::string_view commit) {
	return {.data = textOf(result.value), .id = eventId(result.version, commit), .name = "result"};
}

http::Event changeEvent(const server::Change& change, std::string_view topic, std::string_view commit,
                        std::string_view path) {
	if(change.ended) return {.data = textOf(problemOf(*change.ended, path)), .id = "", .name = "refused"};
	const std::string id = eventId(change.version, commit);
	if(!topic.empty()) return {.data = textOf(change.value), .id = id, .name = std::string(topic)};
	if(change.patch.is_null()) return {.data = textOf(change.value), .id = id, .name = "result"};
	return {.data = textOf(change.patch), .id = id, .name = "change"};
}

} // namespace affresco::api
