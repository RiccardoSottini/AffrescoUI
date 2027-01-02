/// @file
/// Reading what a browser says of itself and prefers.

#include "affresco/pages/PageRequest.hpp"

#include <algorithm>

namespace affresco::pages {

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
std::string_view trimmed(std::string_view text) {
	const std::size_t start = text.find_first_not_of(" \t");
	if(start == std::string_view::npos) return {};
	return text.substr(start, text.find_last_not_of(" \t") - start + 1);
}

/// Takes what comes before a separator off a text.
/// @param text The text; loses it, and the separator.
/// @param separator The separator.
/// @return It; the whole text if there is no separator.
std::string_view takeUntil(std::string_view& text, char separator) {
	const std::size_t at = text.find(separator);
	const std::string_view taken = text.substr(0, at);
	text.remove_prefix(at == std::string_view::npos ? text.size() : at + 1);
	return taken;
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

/// How much a language is wanted.
/// @param written Its weight, as sent: "q=0.8", or empty for all.
/// @return From 0 to 1000.
int weightOf(std::string_view written) {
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

void PageRequest::read(std::string_view name, std::string_view value) {
	if(name == "accept-language") languages = value;
	else if(name == "accept-encoding") encodings = readEncodings(value);
	else if(name == "user-agent") agent = value;
	else if(name == "sec-ch-ua-mobile") mobile = value == "?1";
	else if(name == "sec-fetch-site") site = lowered(value);
}

std::string cookieName(std::string_view host, bool secure) {
	if(secure) return "__Host-affresco";
	const std::size_t colon = host.rfind(':');
	return "affresco-" + (colon == std::string_view::npos ? std::string("80") : std::string(host.substr(colon + 1)));
}

PageAnswer statusAnswer(int status) { return {.status = status}; }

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

} // namespace affresco::pages
