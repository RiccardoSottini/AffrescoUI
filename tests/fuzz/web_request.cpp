/// @file
/// Fuzzes what a browser, or anything that says it is one, sends to the server of an app over the web (apps/server): a
/// request's head, its cookies, its languages, the sign-in form, and the messages of a page's script.
///
/// The first byte picks what is read. A request that is taken names a plain path within the limits, an answer's head
/// can't be broken by what was asked, and a message that reads is within the bounds a session is laid out in.

#include "../../apps/server/HttpRequest.hpp" // by path: clang-tidy reads this without include folders
#include "../../apps/server/PageMessage.hpp"
#include "Fuzz.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace server = affresco::server;

/// Reads a connection's first bytes as a request.
/// @param bytes The bytes.
void checkRequest(std::string_view bytes) {
	const std::optional<std::size_t> end = server::requestHeadEnd(bytes);
	if(end && *end > bytes.size()) affresco::fuzz::broken("a head ends within what was sent");
	const server::HttpRequest request = server::parseRequest(bytes.substr(0, end.value_or(bytes.size())));
	if(request.status != 0) {
		if(request.status < 400 || request.status > 599) affresco::fuzz::broken("a refusal has a refusal's status");
		return;
	}
	constexpr std::array methods{std::string_view("GET"), std::string_view("HEAD"), std::string_view("POST")};
	if(std::ranges::find(methods, request.method) == methods.end()) affresco::fuzz::broken("a known method");
	if(!request.path.starts_with('/') || request.path.find_first_of("? \r\n") != std::string::npos)
		affresco::fuzz::broken("a path is one word without its query");
	if(request.bodyBytes > server::maxRequestBodyBytes) affresco::fuzz::broken("a body within its limit");
	if(request.upgrade && request.webSocketKey.empty()) affresco::fuzz::broken("a WebSocket has its key");
	const std::string cookie = server::cookieNamed(request.cookies, "affresco-7420");
	if(cookie.find_first_of(";\r\n") != std::string::npos) affresco::fuzz::broken("a cookie's value is one value");
}

/// Reads a text as languages.
/// @param text The text.
void checkLanguages(std::string_view text) {
	const std::vector<std::string> offered{"en", "fr", "pt-BR"};
	const std::string language = server::languageFor(text, offered);
	if(std::ranges::find(offered, language) == offered.end()) affresco::fuzz::broken("a language there is");
	if(!server::languageFor(text, {}).empty()) affresco::fuzz::broken("no language where there is none");
}

/// Reads a text as a message of a page.
/// @param text The text.
void checkMessage(std::string_view text) {
	const std::optional<server::PageMessage> message = server::readPageMessage(text);
	if(!message) return;
	const server::Display& display = message->hello.display;
	if(!(display == server::bounded(display))) affresco::fuzz::broken("a display within its bounds");
	if(message->hello.session.size() > 64 || message->hello.language.size() > 64)
		affresco::fuzz::broken("names within their limits");
	if(message->kind == server::PageMessage::Kind::Input && message->number == 0)
		affresco::fuzz::broken("inputs count from 1");
}

} // namespace

/// Reads one input.
/// @param data Its bytes. @param size How many.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	if(size == 0) return 0;
	const std::string_view bytes(reinterpret_cast<const char*>(data) + 1, size - 1);
	switch(data[0] % 4) {
	case 0:
		checkRequest(bytes);
		break;
	case 1:
		checkLanguages(bytes);
		break;
	case 2:
		static_cast<void>(server::formField(bytes, "token"));
		break;
	default:
		checkMessage(bytes);
		break;
	}
	return 0;
}
