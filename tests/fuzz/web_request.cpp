/// @file
/// Fuzzes what a browser, or anything that says it is one, sends to an app over the web (modules/ui/pages): what
/// it says of itself, its languages, and the messages of a page's script. Its requests are http_request.cpp's.
///
/// The first byte picks what is read. What is kept of a browser is bounded, a language is one there is, and a message
/// that reads is within the bounds a session is laid out in.

#include "../../modules/ui/pages/include/affresco/pages/PageMessage.hpp" // by path: see websocket.cpp
#include "../../modules/ui/pages/include/affresco/pages/PageRequest.hpp"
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

namespace pages = affresco::pages;

/// Reads a text as each of the headers pages read.
/// @param value The text.
void checkHeaders(std::string_view value) {
	pages::PageRequest request;
	for(const std::string_view name : pages::pageHeaders) request.read(name, value);
	if(request.encodings.size() > 8) affresco::fuzz::broken("a bounded number of encodings");
	for(const std::string& encoding : request.encodings)
		if(encoding.empty() || encoding.contains(',')) affresco::fuzz::broken("an encoding is one word");
	if(!pages::cookieName(value, false).starts_with("affresco-")) affresco::fuzz::broken("a cookie's name");
}

/// Reads a text as languages.
/// @param text The text.
void checkLanguages(std::string_view text) {
	const std::vector<std::string> offered{"en", "fr", "pt-BR"};
	const std::string language = pages::languageFor(text, offered);
	if(std::ranges::find(offered, language) == offered.end()) affresco::fuzz::broken("a language there is");
	if(!pages::languageFor(text, {}).empty()) affresco::fuzz::broken("no language where there is none");
}

/// Reads a text as a message of a page.
/// @param text The text.
void checkMessage(std::string_view text) {
	const std::optional<pages::PageMessage> message = pages::readPageMessage(text);
	if(!message) return;
	const pages::Display& display = message->hello.display;
	if(!(display == pages::bounded(display))) affresco::fuzz::broken("a display within its bounds");
	if(message->hello.session.size() > 64 || message->hello.language.size() > 64)
		affresco::fuzz::broken("names within their limits");
	if(message->kind == pages::PageMessage::Kind::Input && message->number == 0)
		affresco::fuzz::broken("inputs count from 1");
}

} // namespace

/// Reads one input.
/// @param data Its bytes. @param size How many.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	if(size == 0) return 0;
	const std::string_view bytes(reinterpret_cast<const char*>(data) + 1, size - 1);
	switch(data[0] % 3) {
	case 0:
		checkHeaders(bytes);
		break;
	case 1:
		checkLanguages(bytes);
		break;
	default:
		checkMessage(bytes);
		break;
	}
	return 0;
}
