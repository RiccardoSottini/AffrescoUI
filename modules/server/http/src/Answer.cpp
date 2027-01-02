/// @file
/// Writing answers, cookies and events.

#include "affresco/http/Answer.hpp"

#include "Text.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>

namespace affresco::http {

namespace {

/// Whether a name of an answer's header is the engine's to write.
/// @param name The name, in lower case.
/// @return true if so.
bool isEngines(std::string_view name) {
	static constexpr auto names = std::to_array<std::string_view>({"cache-control",
	                                                               "connection",
	                                                               "content-encoding",
	                                                               "content-length",
	                                                               "content-security-policy",
	                                                               "content-type",
	                                                               "cross-origin-opener-policy",
	                                                               "cross-origin-resource-policy",
	                                                               "date",
	                                                               "etag",
	                                                               "keep-alive",
	                                                               "referrer-policy",
	                                                               "server",
	                                                               "set-cookie",
	                                                               "strict-transport-security",
	                                                               "trailer",
	                                                               "transfer-encoding",
	                                                               "upgrade",
	                                                               "x-content-type-options",
	                                                               "x-frame-options"});
	return std::ranges::find(names, name) != names.end() || name.starts_with("access-control-") ||
	       name.starts_with("sec-") || name.starts_with("proxy-");
}

/// Whether a text may be a cookie's value (RFC 6265).
/// @param text The text.
/// @return true if so.
bool isCookieValue(std::string_view text) {
	return std::ranges::all_of(text,
	                           [](char c) { return c > 0x20 && c < 0x7F && !std::string_view("\",;\\").contains(c); });
}

} // namespace

Answer textAnswer(int status, std::string type, std::string body) {
	return {.status = status, .type = std::move(type), .body = std::make_shared<const std::string>(std::move(body))};
}

Answer laterAnswer(int status) {
	Answer answer = plainAnswer(status);
	answer.headers.push_back({.name = "Retry-After", .value = "1"});
	return answer;
}

Answer plainAnswer(int status) {
	return textAnswer(status, "text/plain; charset=utf-8", std::string(reasonPhrase(status)) + "\n");
}

std::optional<std::string> answerFault(const Answer& answer) {
	if(answer.status < 200 || answer.status > 599) return "its status isn't one of an answer";
	for(const std::string* const text : {&answer.type, &answer.encoding, &answer.cache, &answer.tag, &answer.policy})
		if(!isHeaderValue(*text)) return "a value of its headers holds a line break or a control character";
	if(!answer.tag.empty() && !answer.tag.ends_with('"')) return "its tag has no quotes";
	for(const Header& header : answer.headers) {
		if(!isToken(header.name)) return "a header's name isn't one";
		if(isEngines(lowered(header.name))) return "the header " + header.name + " is the engine's to write";
		if(!isHeaderValue(header.value))
			return "the header " + header.name + " holds a line break or a control character";
	}
	for(const Cookie& cookie : answer.cookies)
		if(!cookieText(cookie, true)) return "a cookie's name or value isn't one";
	return std::nullopt;
}

std::string answerHead(const Answer& answer, const Sending& sending) {
	std::string head = "HTTP/1.1 " + std::to_string(answer.status) + " ";
	head += reasonPhrase(answer.status);
	head += "\r\nX-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\nX-Frame-Options: DENY\r\n"
	        "Cross-Origin-Resource-Policy: same-origin\r\nCross-Origin-Opener-Policy: same-origin";
	const auto add = [&head](std::string_view name, std::string_view value) {
		head += "\r\n";
		head += name;
		head += ": ";
		head += value;
	};
	add("Cache-Control", answer.cache);
	add("Content-Security-Policy",
	    answer.policy.empty() ? std::string_view("default-src 'none'; frame-ancestors 'none'") : answer.policy);
	for(const Header& header : answer.headers) add(header.name, header.value);
	for(const Header& header : sending.cross) add(header.name, header.value);
	for(const Cookie& cookie : answer.cookies)
		if(const auto text = cookieText(cookie, sending.secure)) add("Set-Cookie", *text);
	if(!answer.type.empty()) add("Content-Type", answer.type);
	if(!answer.encoding.empty()) add("Content-Encoding", answer.encoding);
	if(!answer.tag.empty()) add("ETag", answer.tag);
	if(!answer.stream && answer.status != 304 && answer.status != 204)
		add("Content-Length", std::to_string(answer.body ? answer.body->size() : 0));
	add("Connection", sending.keepAlive ? "keep-alive" : "close");
	return head + "\r\n\r\n";
}

std::optional<std::string> cookieText(const Cookie& cookie, bool secure) {
	if(!isToken(cookie.name) || !isCookieValue(cookie.value)) return std::nullopt;
	std::string text = cookie.name + "=" + cookie.value + "; Path=/; HttpOnly; SameSite=";
	text += cookie.sameSite == Cookie::SameSite::Strict ? "Strict" : "Lax";
	if(secure) text += "; Secure";
	if(cookie.keep) text += "; Max-Age=" + std::to_string(std::max<long long>(cookie.keep->count(), 0));
	return text;
}

std::string eventText(const Event& event) {
	constexpr std::string_view breaks("\r\n\0", 3);
	if(event.id.find_first_of(breaks) != std::string::npos || event.name.find_first_of(breaks) != std::string::npos)
		return {};
	std::string text;
	if(!event.name.empty()) text += "event: " + event.name + "\n";
	if(!event.id.empty()) text += "id: " + event.id + "\n";
	std::string_view rest = event.data;
	for(bool more = true; more;) { // "\r\n", "\n" and "\r" all end a line of a stream, so none stays in one
		const std::size_t end = rest.find_first_of("\r\n");
		text += "data: ";
		text += rest.substr(0, end);
		text += '\n';
		more = end != std::string_view::npos;
		if(more) rest.remove_prefix(end + (rest.substr(end).starts_with("\r\n") ? 2 : 1));
	}
	return text + "\n";
}

std::string_view reasonPhrase(int status) noexcept {
	static constexpr auto phrases =
	    std::to_array<std::pair<int, std::string_view>>({{101, "Switching Protocols"},
		                                                 {200, "OK"},
		                                                 {201, "Created"},
		                                                 {202, "Accepted"},
		                                                 {204, "No Content"},
		                                                 {294, "Partial Success"}, // GraphQL over HTTP's own
		                                                 {301, "Moved Permanently"},
		                                                 {302, "Found"},
		                                                 {303, "See Other"},
		                                                 {304, "Not Modified"},
		                                                 {307, "Temporary Redirect"},
		                                                 {308, "Permanent Redirect"},
		                                                 {400, "Bad Request"},
		                                                 {401, "Unauthorized"},
		                                                 {403, "Forbidden"},
		                                                 {404, "Not Found"},
		                                                 {405, "Method Not Allowed"},
		                                                 {406, "Not Acceptable"},
		                                                 {408, "Request Timeout"},
		                                                 {409, "Conflict"},
		                                                 {410, "Gone"},
		                                                 {412, "Precondition Failed"},
		                                                 {413, "Content Too Large"},
		                                                 {414, "URI Too Long"},
		                                                 {415, "Unsupported Media Type"},
		                                                 {417, "Expectation Failed"},
		                                                 {422, "Unprocessable Content"},
		                                                 {426, "Upgrade Required"},
		                                                 {429, "Too Many Requests"},
		                                                 {431, "Request Header Fields Too Large"},
		                                                 {500, "Internal Server Error"},
		                                                 {501, "Not Implemented"},
		                                                 {502, "Bad Gateway"},
		                                                 {503, "Service Unavailable"},
		                                                 {504, "Gateway Timeout"},
		                                                 {505, "HTTP Version Not Supported"}});
	for(const auto& [known, words] : phrases)
		if(known == status) return words;
	return "Error";
}

} // namespace affresco::http
