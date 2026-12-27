/// @file
/// Requests to a served app's web server: reading their heads, and writing the answers'.

#include "HttpRequest.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <functional>
#include <set>
#include <system_error>

namespace affresco::server {

namespace {

/// A letter in lower case.
/// @param c The character.
/// @return It.
char lower(char c) noexcept { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

/// A text in lower case.
/// @param text The text.
/// @return It.
std::string lowered(std::string_view text) {
	std::string out(text);
	std::ranges::transform(out, out.begin(), lower);
	return out;
}

/// A text without the spaces and tabs around it.
/// @param text The text.
/// @return It.
std::string_view trimmed(std::string_view text) noexcept {
	const std::size_t start = text.find_first_not_of(" \t");
	if(start == std::string_view::npos) return {};
	return text.substr(start, text.find_last_not_of(" \t") - start + 1);
}

/// Takes what comes before a separator off a text.
/// @param text The text; loses it, and the separator.
/// @param separator The separator.
/// @return It; the whole text if there is no separator.
std::string_view takeUntil(std::string_view& text, char separator) noexcept {
	const std::size_t at = text.find(separator);
	const std::string_view taken = text.substr(0, at);
	text.remove_prefix(at == std::string_view::npos ? text.size() : at + 1);
	return taken;
}

/// Whether a list of words separated by commas has one, in any case.
/// @param list The list.
/// @param word The word, in lower case.
/// @return true if so.
bool lists(std::string_view list, std::string_view word) {
	while(!list.empty())
		if(lowered(trimmed(takeUntil(list, ','))) == word) return true;
	return false;
}

/// Whether a character may be in a header's name (RFC 9110's token).
/// @param c The character.
/// @return true if so.
bool isNameCharacter(char c) noexcept {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
	       std::string_view("!#$%&'*+-.^_`|~").contains(c);
}

/// Whether a character is a control character.
/// @param c The character.
/// @return true if so.
bool isControl(char c) noexcept { return static_cast<unsigned char>(c) < 0x20 || c == 0x7F; }

/// Reads the request line.
/// @param line The line.
/// @param request Receives what it says.
/// @return The status of the refusal, or 0.
int readRequestLine(std::string_view line, HttpRequest& request) {
	constexpr std::size_t longestTarget = 2048;
	const std::string_view method = takeUntil(line, ' ');
	const std::string_view target = takeUntil(line, ' ');
	if(line != "HTTP/1.1") return line == "HTTP/1.0" ? 505 : 400;
	if(target.empty() || target.front() != '/' || target.size() > longestTarget) return 400;
	if(std::ranges::any_of(target, [](char c) { return isControl(c) || static_cast<unsigned char>(c) > 0x7F; }))
		return 400;
	if(method != "GET" && method != "HEAD" && method != "POST") return 405;
	request.method = method;
	std::string_view rest = target;
	request.path = takeUntil(rest, '?');
	request.query = rest;
	return 0;
}

/// Reads Content-Length.
/// @param value Its value.
/// @param request Receives it.
/// @return The status of the refusal, or 0.
int readLength(std::string_view value, HttpRequest& request) {
	std::size_t length = 0;
	const char* const end = value.data() + value.size();
	const auto [stopped, error] = std::from_chars(value.data(), end, length);
	if(value.empty() || error != std::errc{} || stopped != end) return 400;
	if(length > maxRequestBodyBytes) return 413;
	request.bodyBytes = length;
	return 0;
}

/// Reads the encodings a browser takes.
/// @param value Accept-Encoding's.
/// @return They, without those it refuses ("br;q=0").
std::vector<std::string> readEncodings(std::string_view value) {
	constexpr std::size_t most = 8;
	std::vector<std::string> taken;
	while(!value.empty() && taken.size() < most) {
		std::string_view one = takeUntil(value, ',');
		std::string name = lowered(trimmed(takeUntil(one, ';')));
		const std::string weight = lowered(trimmed(one));
		if(weight != "q=0" && weight != "q=0.0" && !name.empty()) taken.push_back(std::move(name));
	}
	return taken;
}

/// Reads the headers about what the browser is and prefers.
/// @param name A header's name, in lower case.
/// @param value Its value.
/// @param request Receives it.
/// @return Whether it was one of them.
bool readPreference(std::string_view name, std::string_view value, HttpRequest& request) {
	if(name == "accept-language") request.languages = value;
	else if(name == "accept-encoding") request.encodings = readEncodings(value);
	else if(name == "user-agent") request.agent = value;
	else if(name == "sec-ch-prefers-color-scheme") request.dark = lowered(value).contains("dark");
	else if(name == "sec-ch-ua-mobile") request.mobile = value == "?1";
	else if(name == "sec-fetch-site") request.site = lowered(value);
	else return false;
	return true;
}

/// Reads one header.
/// @param name Its name, in lower case.
/// @param value Its value.
/// @param request Receives it.
/// @return The status of the refusal, or 0.
int readHeader(std::string_view name, std::string_view value, HttpRequest& request) {
	if(readPreference(name, value, request)) return 0;
	if(name == "content-length") return readLength(value, request);
	if(name == "transfer-encoding" || name == "expect") return 501;
	if(name == "host") request.host = lowered(value);
	else if(name == "cookie") request.cookies = value;
	else if(name == "if-none-match") request.knownTag = value;
	else if(name == "sec-websocket-key") request.webSocketKey = value;
	else if(name == "x-forwarded-for") request.forwardedFor = trimmed(value.substr(value.find_last_of(',') + 1));
	else if(name == "content-type") request.form = lowered(value).starts_with("application/x-www-form-urlencoded");
	else if(name == "origin") {
		request.origin = value;
		request.hasOrigin = true;
	} else if(name == "connection") {
		request.keepAlive = !lists(value, "close");
		request.upgrade = lists(value, "upgrade");
	}
	return 0;
}

/// Whether a header that is sent twice makes a request ambiguous.
/// @param name Its name, in lower case.
/// @return true if so.
bool mustBeAlone(std::string_view name) {
	static constexpr auto names = std::to_array<std::string_view>(
	    {"host", "origin", "cookie", "content-length", "content-type", "connection", "sec-websocket-key"});
	return std::ranges::find(names, name) != names.end();
}

/// Whether a request's head asks for a WebSocket as RFC 6455 says.
struct Upgrading {
	bool socket = false;  ///< Upgrade: websocket.
	bool version = false; ///< Sec-WebSocket-Version: 13.
};

/// Reads a header's line.
/// @param line The line.
/// @param met The names met so far.
/// @param upgrading Receives what it says of an upgrade.
/// @param request Receives what it says.
/// @return The status of the refusal, or 0.
int readHeaderLine(std::string_view line, std::set<std::string, std::less<>>& met, Upgrading& upgrading,
                   HttpRequest& request) {
	if(!line.contains(':')) return 400;
	const std::string_view written = takeUntil(line, ':');
	const std::string_view value = trimmed(line);
	if(written.empty() || !std::ranges::all_of(written, isNameCharacter)) return 400;
	if(std::ranges::any_of(value, [](char c) { return isControl(c) && c != '\t'; })) return 400;
	const std::string name = lowered(written);
	if(!met.insert(name).second && mustBeAlone(name)) return 400;
	upgrading.socket = upgrading.socket || (name == "upgrade" && lowered(value) == "websocket");
	upgrading.version = upgrading.version || (name == "sec-websocket-version" && value == "13");
	return readHeader(name, value, request);
}

/// The reason phrase of a status.
/// @param status The status.
/// @return It.
std::string_view phrase(int status) noexcept {
	static constexpr auto phrases =
	    std::to_array<std::pair<int, std::string_view>>({{200, "OK"},
		                                                 {303, "See Other"},
		                                                 {304, "Not Modified"},
		                                                 {400, "Bad Request"},
		                                                 {401, "Unauthorized"},
		                                                 {403, "Forbidden"},
		                                                 {404, "Not Found"},
		                                                 {405, "Method Not Allowed"},
		                                                 {408, "Request Timeout"},
		                                                 {413, "Content Too Large"},
		                                                 {429, "Too Many Requests"},
		                                                 {431, "Request Header Fields Too Large"},
		                                                 {500, "Internal Server Error"},
		                                                 {501, "Not Implemented"},
		                                                 {503, "Service Unavailable"},
		                                                 {505, "HTTP Version Not Supported"}});
	for(const auto& [known, words] : phrases)
		if(known == status) return words;
	return "Error";
}

/// A hexadecimal digit's value.
/// @param c The digit.
/// @return It, or -1.
int digitOf(char c) noexcept {
	if(c >= '0' && c <= '9') return c - '0';
	const char small = lower(c);
	return small >= 'a' && small <= 'f' ? small - 'a' + 10 : -1;
}

/// Decodes a form's name or value.
/// @param text The text.
/// @return It decoded, or nothing if an escape is malformed.
std::optional<std::string> decoded(std::string_view text) {
	std::string out;
	for(std::size_t i = 0; i < text.size(); ++i) {
		if(text[i] == '+') out += ' ';
		else if(text[i] != '%') out += text[i];
		else {
			const int high = i + 2 < text.size() ? digitOf(text[i + 1]) : -1;
			const int low = high >= 0 ? digitOf(text[i + 2]) : -1;
			if(low < 0) return std::nullopt;
			out += static_cast<char>(high * 16 + low);
			i += 2;
		}
	}
	return out;
}

/// How much a language is wanted.
/// @param written Its weight, as sent: "q=0.8", or empty for all.
/// @return From 0 to 1000.
int weightOf(std::string_view written) noexcept {
	if(!written.starts_with("q=0")) return 1000;
	int weight = 0, place = 100;
	for(const char c : written.substr(std::min<std::size_t>(written.size(), 4))) {
		if(c < '0' || c > '9' || place == 0) break;
		weight += (c - '0') * place;
		place /= 10;
	}
	return weight;
}

/// The languages a browser prefers, most wanted first.
/// @param accepted The Accept-Language header.
/// @return Their tags in lower case, at most 16.
std::vector<std::string> preferred(std::string_view accepted) {
	constexpr std::size_t most = 16;
	std::vector<std::pair<int, std::string>> weighed;
	while(!accepted.empty() && weighed.size() < most) {
		std::string_view one = takeUntil(accepted, ',');
		std::string tag = lowered(trimmed(takeUntil(one, ';')));
		const int weight = weightOf(trimmed(one));
		if(!tag.empty() && weight > 0) weighed.emplace_back(weight, std::move(tag));
	}
	std::ranges::stable_sort(weighed, std::ranges::greater{}, &std::pair<int, std::string>::first);
	std::vector<std::string> tags;
	tags.reserve(weighed.size());
	for(auto& [weight, tag] : weighed) tags.push_back(std::move(tag));
	return tags;
}

/// The language of a tag, without its region: "pt" of "pt-BR".
/// @param tag The tag.
/// @return It, in lower case.
std::string languageOf(std::string_view tag) { return lowered(tag.substr(0, tag.find_first_of("-_"))); }

} // namespace

std::optional<std::size_t> requestHeadEnd(std::string_view bytes) noexcept {
	const std::size_t end = bytes.find("\r\n\r\n");
	return end == std::string_view::npos ? std::nullopt : std::optional(end + 4);
}

HttpRequest parseRequest(std::string_view head) {
	HttpRequest request;
	const auto refuse = [&request](int status) {
		request.status = status;
		request.keepAlive = request.upgrade = false;
		return request;
	};
	if(head.size() > maxRequestHeadBytes) return refuse(431);
	if(!head.ends_with("\r\n\r\n")) return refuse(400);
	head.remove_suffix(2); // every line now ends in its own line break
	std::set<std::string, std::less<>> met;
	Upgrading upgrading;
	for(std::size_t line = 0; !head.empty(); ++line) {
		if(line > maxRequestHeaders) return refuse(431);
		const std::size_t end = head.find("\r\n");
		const std::string_view text = head.substr(0, end);
		head.remove_prefix(end + 2);
		if(const int status =
		       line == 0 ? readRequestLine(text, request) : readHeaderLine(text, met, upgrading, request))
			return refuse(status);
	}
	if(request.host.empty() || (request.bodyBytes > 0 && request.method != "POST")) return refuse(400);
	constexpr std::size_t keyLength = 24; // 16 bytes in base64
	request.upgrade = request.upgrade && upgrading.socket && upgrading.version && request.method == "GET" &&
	                  request.webSocketKey.size() == keyLength;
	return request;
}

std::string cookieNamed(std::string_view cookies, std::string_view name) {
	std::string found;
	bool met = false;
	while(!cookies.empty()) {
		std::string_view one = trimmed(takeUntil(cookies, ';'));
		if(takeUntil(one, '=') != name) continue;
		if(met) return {};
		met = true;
		found = one;
	}
	return found;
}

std::optional<std::string> formField(std::string_view body, std::string_view name) {
	while(!body.empty()) {
		std::string_view one = takeUntil(body, '&');
		if(decoded(takeUntil(one, '=')) == name) return decoded(one);
	}
	return std::nullopt;
}

std::string languageFor(std::string_view accepted, const std::vector<std::string>& offered) {
	if(offered.empty()) return {};
	for(const std::string& wanted : preferred(accepted)) {
		for(const std::string& tag : offered)
			if(lowered(tag) == wanted) return tag;
		for(const std::string& tag : offered)
			if(languageOf(tag) == languageOf(wanted)) return tag;
	}
	return offered.front();
}

std::string answerHead(const HttpAnswer& answer, bool keepAlive) {
	std::string head = "HTTP/1.1 " + std::to_string(answer.status) + " ";
	head += phrase(answer.status);
	head += "\r\nX-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\nX-Frame-Options: DENY\r\n"
	        "Cross-Origin-Resource-Policy: same-origin\r\nCross-Origin-Opener-Policy: same-origin\r\nCache-Control: ";
	head += answer.cache;
	const auto add = [&head](std::string_view name, std::string_view value) {
		head += "\r\n";
		head += name;
		head += ": ";
		head += value;
	};
	bool policy = false;
	for(const auto& [name, value] : answer.headers) {
		add(name, value);
		policy = policy || name == "Content-Security-Policy";
	}
	if(!policy) add("Content-Security-Policy", "default-src 'none'; frame-ancestors 'none'");
	if(!answer.type.empty()) add("Content-Type", answer.type);
	if(!answer.encoding.empty()) add("Content-Encoding", answer.encoding);
	if(!answer.tag.empty()) add("ETag", answer.tag);
	if(answer.status != 304) add("Content-Length", std::to_string(answer.body ? answer.body->size() : 0));
	add("Connection", keepAlive ? "keep-alive" : "close");
	return head + "\r\n\r\n";
}

HttpAnswer plainAnswer(int status) {
	return {.status = status,
	        .type = "text/plain; charset=utf-8",
	        .body = std::make_shared<const std::string>(std::string(phrase(status)) + "\n")};
}

} // namespace affresco::server
