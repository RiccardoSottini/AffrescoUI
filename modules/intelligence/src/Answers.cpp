/// @file
/// Reading a model's answer (Answers.hpp).

#include "Answers.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <utility>

namespace affresco::intelligence {

using affresco::json;

std::string cut(std::string text, std::size_t size) {
	if(text.size() <= size) return text;
	return prefixOf(std::move(text), size) + "\n(cut short)";
}

std::string prefixOf(std::string text, std::size_t size) {
	if(text.size() <= size) return text;
	while(size > 0 && (static_cast<unsigned char>(text[size]) & 0xC0) == 0x80) --size;
	text.resize(size);
	return text;
}

std::string withoutThinking(std::string text) {
	for(int blocks = 0; blocks < 8; ++blocks) {
		const std::size_t open = text.find("<think>");
		if(open == std::string::npos) break;
		const std::size_t close = text.find("</think>", open);
		text.erase(open, close == std::string::npos ? std::string::npos : close + 8 - open);
	}
	const std::size_t start = text.find_first_not_of(" \t\r\n");
	return start == std::string::npos ? std::string() : text.substr(start);
}

std::size_t objectEnd(std::string_view text, std::size_t open) {
	int depth = 0;
	bool quoted = false;
	bool escaped = false;
	for(std::size_t at = open; at < text.size(); ++at) {
		const char c = text[at];
		if(quoted) {
			if(escaped) escaped = false;
			else if(c == '\\') escaped = true;
			else if(c == '"') quoted = false;
		} else if(c == '"') {
			quoted = true;
		} else if(c == '{') {
			++depth;
		} else if(c == '}' && --depth == 0) {
			return at;
		}
	}
	return std::string_view::npos;
}

bool protocolAnswer(const json& said) {
	constexpr std::array<const char*, 9> keys{"reply", "revision", "undo",     "read", "find",
	                                          "guide", "plan",     "commands", "run"};
	return std::ranges::any_of(keys, [&said](const char* key) { return said.contains(key); });
}

json firstObject(const std::string& answer) {
	const std::string cleaned = withoutThinking(answer);
	json parsed = parseAnswerJson(cleaned); // whole, as large as the answer is (its own bound)
	if(parsed.is_object()) return parsed;
	const std::string_view text = std::string_view(cleaned).substr(0, maxAnswerScan);
	if(const std::size_t fence = text.find("```"); fence != std::string_view::npos) {
		const std::size_t start = text.find('\n', fence);
		const std::size_t close = start == std::string_view::npos ? start : text.find("```", start);
		if(close != std::string_view::npos) {
			parsed = parseAnswerJson(text.substr(start, close - start));
			if(parsed.is_object()) return parsed;
		}
	}
	std::size_t open = text.find('{');
	for(int tries = 0; open != std::string_view::npos && tries < maxObjectStarts; ++tries) {
		if(const std::size_t close = objectEnd(text, open); close != std::string_view::npos) {
			parsed = parseAnswerJson(text.substr(open, close - open + 1));
			if(parsed.is_object() && protocolAnswer(parsed)) return parsed; // not a part of a broken answer
		}
		open = text.find('{', open + 1);
	}
	return json(json::value_t::discarded);
}

bool refusesTools(const affresco::network::Failure& failure) {
	if(failure.code != "status" || failure.status < 400 || failure.status > 500) return false;
	if(failure.status == 401 || failure.status == 403 || failure.status == 429) return false;
	std::string body = failure.body.substr(0, 4096);
	for(char& c : body) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return body.contains("tool");
}

} // namespace affresco::intelligence
