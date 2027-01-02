/// @file
/// Conformance files: read, filled in and compared (Exchange.hpp).

#include "affresco/conform/Exchange.hpp"

#include <algorithm>
#include <utility>

namespace affresco::conform {

namespace {

/// What a message is. @param message It. @return Its kind, or std::nullopt.
std::optional<LineKind> kindOf(const json& message) {
	if(!message.is_object()) return std::nullopt;
	const auto text = [&](const char* key) { return message.contains(key) && message[key].is_string(); };
	if(text("note")) return LineKind::Note;
	if(text("needs")) return LineKind::Needs;
	if(!text("from")) return std::nullopt;
	if(text("type")) return LineKind::Live;
	if(message["from"] != "server") {
		if(!text("method") || !text("path")) return std::nullopt;
		if(!message.contains("times")) return LineKind::Request;
		const json& times = message["times"];
		const bool some = times.is_number_unsigned() && times > 0 && times <= ExchangeLimits::times;
		return some ? std::optional(LineKind::Request) : std::nullopt;
	}
	if(message.contains("status") && message["status"].is_number_integer()) return LineKind::Answer;
	if(text("stream") && text("event")) return LineKind::Event;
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
	if(expected.is_string()) {
		const std::string name = onlyName(expected.get_ref<const std::string&>());
		const auto found = values_.find(name);
		if(!name.empty() && found == values_.end()) {
			if(values_.size() >= ExchangeLimits::names) return at + ": this names too many values";
			values_[name] = said;
			return std::nullopt;
		}
		const json& must = name.empty() ? expected : found->second;
		if(must == said) return std::nullopt;
		return at + ": " + shown(must) + " must be said, and " + shown(said) + " was";
	}
	if(expected.is_object() && said.is_object()) {
		for(const auto& [key, value] : expected.items()) {
			if(!said.contains(key)) return at + "." + key + ": nothing was said, and " + shown(value) + " must be";
			if(auto what = differs(value, said[key], at + "." + key)) return what;
		}
		return std::nullopt;
	}
	if(expected.is_array() && said.is_array() && expected.size() == said.size()) {
		for(std::size_t i = 0; i < expected.size(); ++i)
			if(auto what = differs(expected[i], said[i], at + "[" + std::to_string(i) + "]")) return what;
		return std::nullopt;
	}
	if(expected == said) return std::nullopt;
	return at + ": " + shown(expected) + " must be said, and " + shown(said) + " was";
}

} // namespace affresco::conform
