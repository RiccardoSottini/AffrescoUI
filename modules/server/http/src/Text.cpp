/// @file
/// The small texts of HTTP, and what a call reads out of a request's.

#include "Text.hpp"

#include "affresco/http/Request.hpp"

#include <affresco/net/WebSocketFrames.hpp> // isUtf8

#include <algorithm>
#include <cstddef>
#include <utility>

namespace affresco::http {

std::string lowered(std::string_view text) {
	std::string out(text);
	std::ranges::transform(out, out.begin(), lower);
	return out;
}

std::string_view trimmed(std::string_view text) {
	const std::size_t start = text.find_first_not_of(" \t");
	if(start == std::string_view::npos) return {};
	return text.substr(start, text.find_last_not_of(" \t") - start + 1);
}

std::string_view takeUntil(std::string_view& text, char separator) {
	const std::size_t at = text.find(separator);
	const std::string_view taken = text.substr(0, at);
	text.remove_prefix(at == std::string_view::npos ? text.size() : at + 1);
	return taken;
}

bool lists(std::string_view list, std::string_view word) {
	while(!list.empty()) {
		std::string_view one = takeUntil(list, ',');
		if(lowered(trimmed(takeUntil(one, ';'))) == word) return true;
	}
	return false;
}

bool isToken(std::string_view text) noexcept {
	return !text.empty() && std::ranges::all_of(text, [](char c) {
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
		       std::string_view("!#$%&'*+-.^_`|~").contains(c);
	});
}

bool isHeaderValue(std::string_view text) noexcept {
	return std::ranges::none_of(text, [](char c) { return isControl(c) && c != '\t'; });
}

int hexDigit(char c) noexcept {
	if(c >= '0' && c <= '9') return c - '0';
	const char small = lower(c);
	return small >= 'a' && small <= 'f' ? small - 'a' + 10 : -1;
}

std::string_view Request::header(std::string_view name) const noexcept {
	std::string_view found;
	for(const Header& one : headers)
		if(one.name == name) found = one.value;
	return found;
}

bool Request::has(std::string_view name) const noexcept {
	return std::ranges::any_of(headers, [name](const Header& one) { return one.name == name; });
}

bool Call::knows(std::string_view tag) const { return matchesTag(knownTags, tag); }

bool matchesTag(std::string_view known, std::string_view tag) {
	const auto strong = [](std::string_view text) {
		return text.starts_with("W/") ? text.substr(2) : text; // a GET compares weakly (RFC 9110, 13.1.2)
	};
	if(tag.empty()) return false;
	if(trimmed(known) == "*") return true;
	while(!known.empty())
		if(strong(trimmed(takeUntil(known, ','))) == strong(tag)) return true;
	return false;
}

std::optional<std::string> percentDecoded(std::string_view text, bool plusIsSpace) {
	std::string out;
	out.reserve(text.size());
	for(std::size_t i = 0; i < text.size(); ++i) {
		if(text[i] == '+' && plusIsSpace) out += ' ';
		else if(text[i] != '%') out += text[i];
		else {
			const int high = i + 2 < text.size() ? hexDigit(text[i + 1]) : -1;
			const int low = high >= 0 ? hexDigit(text[i + 2]) : -1;
			if(low < 0) return std::nullopt;
			out += static_cast<char>(high * 16 + low);
			i += 2;
		}
	}
	return net::isUtf8(out) ? std::optional(std::move(out)) : std::nullopt;
}

std::optional<std::vector<Header>> queryFields(std::string_view text) {
	constexpr std::size_t most = 256;
	std::vector<Header> fields;
	while(!text.empty()) {
		std::string_view one = takeUntil(text, '&');
		if(one.empty()) continue;
		std::optional<std::string> name = percentDecoded(takeUntil(one, '='), true);
		std::optional<std::string> value = percentDecoded(one, true);
		if(!name || !value || fields.size() == most) return std::nullopt;
		fields.push_back({.name = *std::move(name), .value = *std::move(value)});
	}
	return fields;
}

std::optional<std::string> queryField(std::string_view text, std::string_view name) {
	std::optional<std::vector<Header>> fields = queryFields(text);
	if(!fields) return std::nullopt;
	for(Header& field : *fields)
		if(field.name == name) return std::optional(std::move(field.value));
	return std::nullopt;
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

} // namespace affresco::http
