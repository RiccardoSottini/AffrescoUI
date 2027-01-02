/// @file
/// server: reads the messages of a page.

#include "affresco/pages/PageMessage.hpp"

#include <affresco/core/Json.hpp>

#include <charconv>
#include <cmath>
#include <system_error>

namespace affresco::pages {

namespace {

/// The longest message that isn't an input.
constexpr std::size_t mostBytes = 1024;
/// The longest name of a session, and of a language.
constexpr std::size_t mostName = 64;

/// Reads a whole number that fills a text.
/// @param text The text.
/// @return It.
std::optional<std::uint64_t> number(std::string_view text) {
	std::uint64_t value = 0;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
	if(text.empty() || error != std::errc() || end != text.data() + text.size()) return std::nullopt;
	return value;
}

/// A member that is a number, as a float of a sensible size.
/// @param object The object.
/// @param key The member.
/// @param otherwise What it is when it isn't there, or isn't a number.
/// @return It.
double numberIn(const json& object, const char* key, double otherwise) {
	const auto found = object.find(key);
	if(found == object.end() || !found->is_number()) return otherwise;
	const double value = found->get<double>();
	return std::isfinite(value) && std::abs(value) < 1.0e6 ? value : otherwise;
}

/// A member that counts something.
/// @param object The object.
/// @param key The member.
/// @return It; 0 when it isn't there, or doesn't count.
std::uint64_t countIn(const json& object, const char* key) {
	const auto found = object.find(key);
	return found != object.end() && found->is_number_unsigned() ? found->get<std::uint64_t>() : 0;
}

/// Reads what a page is seen on.
/// @param object What the page said.
/// @return It, bounded.
Display readDisplay(const json& object) {
	const auto on = [&object](const char* key) {
		const auto found = object.find(key);
		return found != object.end() && found->is_boolean() && found->get<bool>();
	};
	return bounded({.width = static_cast<int>(numberIn(object, "width", 0)),
	                .height = static_cast<int>(numberIn(object, "height", 0)),
	                .scale = static_cast<float>(numberIn(object, "scale", 1)),
	                .dark = on("dark"),
	                .touch = on("touch"),
	                .contrast = on("contrast")});
}

/// Reads a hello or a display.
/// @param text Its JSON.
/// @param kind Which.
/// @return The message.
std::optional<PageMessage> readAbout(std::string_view text, PageMessage::Kind kind) {
	const json object = json::parse(text, nullptr, false);
	if(!object.is_object()) return std::nullopt;
	PageMessage message{.kind = kind};
	message.hello.display = readDisplay(object);
	if(kind != PageMessage::Kind::Hello) return message;
	const auto name = [&object](const char* key) {
		const auto found = object.find(key);
		return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
	};
	message.hello.session = name("session");
	message.hello.language = name("language");
	if(message.hello.session.size() > mostName || message.hello.language.size() > mostName) return std::nullopt;
	message.hello.got = countIn(object, "got");
	message.hello.early = countIn(object, "early");
	return message;
}

/// Reads an input.
/// @param text What follows its letter.
/// @return The message.
std::optional<PageMessage> readInput(std::string_view text) {
	const std::size_t space = text.find(' ');
	if(space == std::string_view::npos) return std::nullopt;
	const std::optional<std::uint64_t> count = number(text.substr(0, space));
	if(!count) return std::nullopt;
	std::optional<html::Input> input = html::decodeInput(text.substr(space + 1));
	if(!input) return std::nullopt;
	return PageMessage{.kind = PageMessage::Kind::Input, .hello = {}, .number = *count, .input = *std::move(input)};
}

/// Reads a message that is its letter alone.
/// @param letter Its letter.
/// @return The message.
std::optional<PageMessage> readLetter(char letter) {
	switch(letter) {
	case 'l':
		return PageMessage{.kind = PageMessage::Kind::Lost};
	case 's':
		return PageMessage{.kind = PageMessage::Kind::Switch};
	case 'b':
		return PageMessage{.kind = PageMessage::Kind::Back};
	default:
		return std::nullopt;
	}
}

} // namespace

std::string endMessage(std::string_view why) { return json{{"end", why}}.dump(); }

std::optional<PageMessage> readPageMessage(std::string_view text) {
	if(text.empty()) return std::nullopt;
	const char letter = text.front();
	const std::string_view rest = text.substr(1);
	if(letter == 'i') return readInput(rest);
	if(letter == 'e' && (rest == "+" || rest == "-" || rest.starts_with(':')))
		return PageMessage{
		    .kind = PageMessage::Kind::Engine, .hello = {}, .number = 0, .input = {}, .engine = std::string(text)};
	if(text.size() > mostBytes) return std::nullopt;
	if(letter == 'h') return readAbout(rest, PageMessage::Kind::Hello);
	if(letter == 'd') return readAbout(rest, PageMessage::Kind::Display);
	if(rest.empty()) return readLetter(letter);
	const std::optional<std::uint64_t> count = letter == 'g' ? number(rest) : std::nullopt;
	if(!count) return std::nullopt;
	return PageMessage{.kind = PageMessage::Kind::Got, .hello = {}, .number = *count};
}

} // namespace affresco::pages
