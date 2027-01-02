/// @file
/// Matching requests to routes.

#include "affresco/http/Router.hpp"

#include "Text.hpp"

#include <algorithm>
#include <array>
#include <set>
#include <stdexcept>
#include <utility>

namespace affresco::http {

namespace {

/// A path's parts: "/a/b" is "a" and "b", and "/" is one that is empty.
/// @param path The path, which starts with "/".
/// @return They.
std::vector<std::string_view> split(std::string_view path) {
	std::vector<std::string_view> parts;
	path.remove_prefix(1);
	for(;;) {
		const std::size_t end = path.find('/');
		parts.push_back(path.substr(0, end));
		if(end == std::string_view::npos) return parts;
		path.remove_prefix(end + 1);
	}
}

/// Whether a text may be a parameter's name.
/// @param text The text.
/// @return true if so.
bool isName(std::string_view text) {
	return !text.empty() && std::ranges::all_of(text, [](char c) {
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
	});
}

/// Refuses a route.
/// @param route The route.
/// @param why Why.
[[noreturn]] void refuse(const Route& route, const std::string& why) {
	throw std::invalid_argument("The route " + route.method + " " + route.path + " " + why);
}

/// Checks what a route says of itself, apart from its path.
/// @param route The route.
/// @throws std::invalid_argument If something of it can't be.
void check(const Route& route) {
	static constexpr auto methods = std::to_array<std::string_view>({"GET", "POST", "PUT", "PATCH", "DELETE"});
	if(std::ranges::find(methods, route.method) == methods.end()) refuse(route, "has a method no route has");
	if(!route.handler && !route.socket) refuse(route, "has nothing that answers it");
	if(route.socket && route.method != "GET") refuse(route, "takes a WebSocket, which is asked for with GET");
	for(const std::string& name : route.headers) {
		if(!isToken(name) || name != lowered(name)) refuse(route, "reads '" + name + "', which isn't a header's name");
		if(!route.engine && reservedHeader(name)) refuse(route, "reads '" + name + "', which only the engine may");
	}
	for(const std::string& name : route.cookies)
		if(!isToken(name)) refuse(route, "reads '" + name + "', which isn't a cookie's name");
}

} // namespace

bool reservedHeader(std::string_view name) noexcept {
	static constexpr auto names = std::to_array<std::string_view>(
	    {"authorization", "connection", "content-length", "cookie", "expect", "forwarded", "host", "keep-alive",
		 "origin", "te", "trailer", "transfer-encoding", "true-client-ip", "upgrade", "via"});
	return std::ranges::find(names, name) != names.end() || name.starts_with("x-forwarded-") ||
	       name.starts_with("x-real-") || name.starts_with("sec-") || name.starts_with("proxy-") ||
	       name.starts_with("access-control-");
}

const char* Router::readPart(std::string_view text, std::set<std::string, std::less<>>& names, Part& part) {
	if(!text.starts_with('{')) {
		const bool plain = std::ranges::all_of(
		    text, [](char c) { return c > 0x20 && c < 0x7F && !std::string_view("{}?#%\\").contains(c); });
		if(!plain || text == "." || text == "..") return "holds a character that a route's path can't";
		part = {.kind = Part::Kind::Written, .text = std::string(text)};
		return nullptr;
	}
	if(!text.ends_with('}')) return "has a parameter that isn't a whole part";
	text = text.substr(1, text.size() - 2);
	const bool rest = text.ends_with("...");
	if(rest) text.remove_suffix(3);
	if(!isName(text) || !names.insert(std::string(text)).second) return "has a parameter without a name of its own";
	part = {.kind = rest ? Part::Kind::Rest : Part::Kind::Any, .text = std::string(text)};
	return nullptr;
}

std::vector<Router::Part> Router::partsOf(const std::string& path) {
	const auto fail = [&path](const char* why) { throw std::invalid_argument("The path '" + path + "' " + why); };
	if(!path.starts_with('/')) fail("doesn't start with '/'");
	std::vector<Part> parts;
	std::set<std::string, std::less<>> names;
	for(const std::string_view text : split(path)) {
		if(!parts.empty() && parts.back().kind == Part::Kind::Rest) fail("goes on after what takes the rest");
		Part part;
		if(const char* const why = readPart(text, names, part)) fail(why);
		parts.push_back(std::move(part));
	}
	return parts;
}

void Router::add(Route route) {
	check(route);
	Entry entry{.route = nullptr, .parts = partsOf(route.path)};
	// Two paths of the same shape differ in their parameters' names only
	const auto shape = [](const Part& part) {
		return std::pair(part.kind,
		                 part.kind == Part::Kind::Written ? std::string_view(part.text) : std::string_view());
	};
	const auto before = [&shape](const Entry& left, const Entry& right) {
		return std::ranges::lexicographical_compare(left.parts, right.parts, {}, shape, shape);
	};
	for(const Entry& other : entries_)
		if(other.route->method == route.method && !before(other, entry) && !before(entry, other))
			refuse(route, "is there twice");
	entry.route = std::make_unique<const Route>(std::move(route));
	const auto at = std::ranges::upper_bound(entries_, entry, before);
	entries_.insert(at, std::move(entry));
}

bool Router::fits(const std::vector<Part>& parts, const std::vector<std::string_view>& sent) {
	const bool rest = parts.back().kind == Part::Kind::Rest;
	if(rest ? sent.size() < parts.size() : sent.size() != parts.size()) return false;
	for(std::size_t i = 0; i < parts.size(); ++i) {
		if(parts[i].kind == Part::Kind::Written && parts[i].text != sent[i]) return false;
		if(parts[i].kind == Part::Kind::Any && sent[i].empty()) return false;
	}
	return true;
}

void Router::readParameters(const std::vector<Part>& parts, const std::vector<std::string_view>& sent, Match& match) {
	for(std::size_t i = 0; i < parts.size(); ++i) {
		if(parts[i].kind == Part::Kind::Written) continue;
		std::string_view text = sent[i];
		if(parts[i].kind == Part::Kind::Rest) { // the parts are views of one path
			const char* const start = text.data();
			text = std::string_view(start, static_cast<std::size_t>(sent.back().data() + sent.back().size() - start));
		}
		std::optional<std::string> value = percentDecoded(text);
		if(!value || std::ranges::any_of(*value, isControl)) match.malformed = true;
		else match.parameters.insert_or_assign(parts[i].text, *std::move(value));
	}
}

Router::Match Router::match(std::string_view method, std::string_view path, bool socket) const {
	Match match;
	if(!path.starts_with('/')) return match;
	if(method == "HEAD") method = "GET";
	const std::vector<std::string_view> sent = split(path);
	std::set<std::string, std::less<>> allowed;
	for(const Entry& entry : entries_) {
		if(!fits(entry.parts, sent)) continue;
		allowed.insert(entry.route->method);
		const bool answers = socket ? static_cast<bool>(entry.route->socket) : static_cast<bool>(entry.route->handler);
		if(match.route != nullptr || entry.route->method != method || !answers) continue;
		match.route = entry.route.get();
		readParameters(entry.parts, sent, match);
	}
	if(!allowed.empty()) allowed.insert("OPTIONS");
	if(allowed.contains("GET")) allowed.insert("HEAD");
	match.allowed.assign(allowed.begin(), allowed.end());
	return match;
}

} // namespace affresco::http
