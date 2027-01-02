/// @file
/// Conformance files: read, filled in and compared (Exchange.hpp).

#include "affresco/conform/Exchange.hpp"

#include <algorithm>
#include <utility>

namespace affresco::conform {

namespace {

/// Whether a message says a text. @param message It. @param key Under which name. @return true if so.
bool saysText(const json& message, const char* key) { return message.contains(key) && message[key].is_string(); }

/// Whether what a caller says is a request, asked a number of times that may be. @param message It. @return true if so.
bool isRequest(const json& message) {
	if(!saysText(message, "method") || !saysText(message, "path")) return false;
	if(!message.contains("times")) return true;
	const json& times = message["times"];
	return times.is_number_unsigned() && times > 0 && times <= ExchangeLimits::times;
}

/// What a message is. @param message It. @return Its kind, or std::nullopt.
std::optional<LineKind> kindOf(const json& message) {
	if(!message.is_object()) return std::nullopt;
	if(saysText(message, "note")) return LineKind::Note;
	if(saysText(message, "needs")) return LineKind::Needs;
	if(!saysText(message, "from")) return std::nullopt;
	if(saysText(message, "type")) return LineKind::Live;
	if(message["from"] != "server") return isRequest(message) ? std::optional(LineKind::Request) : std::nullopt;
	if(message.contains("status") && message["status"].is_number_integer()) return LineKind::Answer;
	if(saysText(message, "stream") && saysText(message, "event")) return LineKind::Event;
	return std::nullopt;
}

/// The name in a text that is one: `<order>`. @param text The text. @return `order`, or "".
std::string onlyName(const std::string& text) {
	const bool one = text.size() > 2 && text.front() == '<' && text.back() == '>' &&
	                 std::ranges::count(text, '<') == 1 && std::ranges::count(text, '>') == 1;
	return one ? text.substr(1, text.size() - 2) : "";
}

/// What a value is, in a sentence. @param value It. @return It, cut short.
std::string shown(const json& value) {
	std::string text = value.dump(-1, ' ', false, json::error_handler_t::replace);
	constexpr std::size_t most = 200;
	if(text.size() > most) text = text.substr(0, most) + "...";
	return text;
}

/// What differs at a place. @param at The place. @param must What must be said. @param said What was.
/// @return The sentence.
std::string otherwise(const std::string& at, const json& must, const json& said) {
	return at + ": " + shown(must) + " must be said, and " + shown(said) + " was";
}

/// The place of an object's member. @param at The object's. @param key The member's name. @return It.
std::string memberOf(const std::string& at, const std::string& key) { return at + "." + key; }

/// The place of a list's item. @param at The list's. @param index Which item. @return It.
std::string itemOf(const std::string& at, std::size_t index) { return at + "[" + std::to_string(index) + "]"; }

} // namespace

Exchange readExchange(std::string name, std::string_view text) {
	Exchange made{.name = std::move(name), .about = "", .lines = {}};
	const auto wrong = [&](std::size_t number, const std::string& why) {
		throw DocumentError(made.name + ": line " + std::to_string(number) + ": " + why);
	};
	if(text.size() > ExchangeLimits::bytes) wrong(1, "the file is too large");
	for(std::size_t number = 1; !text.empty(); ++number) {
		if(number > ExchangeLimits::lines) wrong(number, "there are too many lines");
		const std::size_t end = std::min(text.find('\n'), text.size());
		const std::string_view line = text.substr(0, end);
		text.remove_prefix(std::min(end + 1, text.size()));
		if(line.find_first_not_of(" \t\r") == std::string_view::npos) continue;
		json message;
		try {
			message = parseUntrusted(line);
		} catch(const std::exception&) {
			wrong(number, "this isn't JSON");
		}
		const std::optional<LineKind> kind = kindOf(message);
		if(!kind) wrong(number, "this is no message of an exchange");
		if(kind == LineKind::Note && made.about.empty()) made.about = message["note"].get<std::string>();
		made.lines.push_back({.number = number, .kind = kind.value_or(LineKind::Note), .message = std::move(message)});
	}
	return made;
}

json Names::valueOf(const std::string& name) {
	const auto found = values_.find(name);
	if(found != values_.end()) return found->second;
	if(!name.starts_with("new ")) throw DocumentError("nobody has said what <" + name + "> is");
	return values_[name] = fresh_();
}

json Names::filledText(const std::string& text) {
	if(const std::string name = onlyName(text); !name.empty()) return valueOf(name);
	std::string made;
	std::size_t at = 0;
	for(std::size_t open = text.find('<'); open != std::string::npos; open = text.find('<', at)) {
		const std::size_t close = text.find('>', open);
		if(close == std::string::npos) break;
		const json value = valueOf(text.substr(open + 1, close - open - 1));
		made += text.substr(at, open - at) + (value.is_string() ? value.get<std::string>() : value.dump());
		at = close + 1;
	}
	return made + text.substr(at);
}

json Names::filled(const json& message) {
	if(message.is_string()) return filledText(message.get_ref<const std::string&>());
	if(!message.is_structured()) return message;
	json made = message;
	for(json& part : made) part = filled(part);
	return made;
}

std::optional<std::string> Names::differs(const json& expected, const json& said, const std::string& at) {
	if(expected.is_string()) return textDiffers(expected, said, at);
	if(expected.is_object() && said.is_object()) return membersDiffer(expected, said, at);
	if(expected.is_array() && said.is_array() && expected.size() == said.size()) return itemsDiffer(expected, said, at);
	if(expected == said) return std::nullopt;
	return otherwise(at, expected, said);
}

std::optional<std::string> Names::textDiffers(const json& expected, const json& said, const std::string& at) {
	const std::string name = onlyName(expected.get_ref<const std::string&>());
	const auto found = values_.find(name);
	if(!name.empty() && found == values_.end()) {
		if(values_.size() >= ExchangeLimits::names) return at + ": this names too many values";
		values_[name] = said;
		return std::nullopt;
	}
	const json& must = name.empty() ? expected : found->second;
	if(must == said) return std::nullopt;
	return otherwise(at, must, said);
}

std::optional<std::string> Names::membersDiffer(const json& expected, const json& said, const std::string& at) {
	for(const auto& [key, value] : expected.items()) {
		const std::string place = memberOf(at, key);
		if(!said.contains(key))
			return std::string(place).append(": nothing was said, and ").append(shown(value)).append(" must be");
		if(auto what = differs(value, said[key], place)) return what;
	}
	return std::nullopt;
}

std::optional<std::string> Names::itemsDiffer(const json& expected, const json& said, const std::string& at) {
	for(std::size_t i = 0; i < expected.size(); ++i)
		if(auto what = differs(expected[i], said[i], itemOf(at, i))) return what;
	return std::nullopt;
}

} // namespace affresco::conform
