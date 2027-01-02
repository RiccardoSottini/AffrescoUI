/// @file
/// Who may ask what.

#include "Gate.hpp"

#include "Text.hpp"

#include <affresco/net/AddressRate.hpp> // countedAddress
#include <affresco/net/Url.hpp>

#include <algorithm>
#include <charconv>
#include <stdexcept>
#include <system_error>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#endif

namespace affresco::http {

namespace {

/// Reads an address.
/// @param text The address.
/// @param bytes Receives it; an IPv4 one as IPv6 ("::ffff:10.0.0.1").
/// @return How many bits it has (32 or 128), or 0 if it isn't one.
unsigned readAddress(const std::string& text, std::array<std::uint8_t, 16>& bytes) {
	bytes = {};
	if(inet_pton(AF_INET6, text.c_str(), bytes.data()) == 1) return 128;
	if(inet_pton(AF_INET, text.c_str(), &bytes[12]) != 1) return 0;
	bytes[10] = bytes[11] = 0xFF;
	return 32;
}

/// The address in an entry of X-Forwarded-For, which some proxies write with its port.
/// @param written The entry.
/// @return It; empty if there is none.
std::string forwardedAddress(std::string_view written) {
	std::array<std::uint8_t, 16> bytes{};
	std::string text(trimmed(written));
	if(text.starts_with('[')) text = text.substr(1, text.find(']') - 1);
	else if(std::ranges::count(text, ':') == 1) text = text.substr(0, text.find(':'));
	return readAddress(text, bytes) == 0 ? std::string() : text;
}

/// Checks the address of a website.
/// @param url The address.
/// @return It in lower case, as a browser says it in Origin.
/// @throws std::runtime_error If it isn't "https://host" (or "http://" on the loopback), with nothing after.
std::string siteOf(const std::string& url) {
	const auto parsed = net::parseUrl(url);
	const std::size_t start = url.find("://");
	if(!parsed || start == std::string::npos ||
	   !(parsed->scheme == "https" || (parsed->scheme == "http" && net::isLoopback(parsed->host))) ||
	   url.find_first_of("/?#@", start + 3) != std::string::npos)
		throw std::runtime_error("'" + url + "' isn't the address of a site, as https://app.example.com");
	return lowered(url);
}

/// Whether a method only reads.
/// @param method The method.
/// @return true if so.
bool isSafe(std::string_view method) noexcept { return method == "GET" || method == "HEAD" || method == "OPTIONS"; }

/// Words separated by commas.
/// @param words They.
/// @return The list.
std::string listed(const std::vector<std::string>& words) {
	std::string list;
	for(const std::string& word : words) {
		if(!list.empty()) list += ", ";
		list += word;
	}
	return list;
}

} // namespace

std::optional<Network> Network::read(std::string_view text) {
	const bool hasBits = text.contains('/');
	const std::string_view address = takeUntil(text, '/');
	Network network;
	const unsigned most = readAddress(std::string(address), network.bytes_);
	unsigned bits = most;
	if(hasBits) {
		const auto [stopped, error] = std::from_chars(text.data(), text.data() + text.size(), bits);
		if(error != std::errc{} || stopped != text.data() + text.size()) return std::nullopt;
	}
	if(most == 0 || bits > most) return std::nullopt;
	network.bits_ = bits + (128 - most);
	return network;
}

bool Network::has(const std::string& address) const {
	std::array<std::uint8_t, 16> bytes{};
	if(readAddress(address, bytes) == 0) return false;
	for(unsigned bit = 0; bit < bits_; bit += 8) {
		const unsigned left = std::min(bits_ - bit, 8U);
		const auto mask = static_cast<std::uint8_t>(0xFFU << (8U - left));
		if(((bytes[bit / 8] ^ bytes_[bit / 8]) & mask) != 0) return false;
	}
	return true;
}

Gate::Gate(const ServerOptions& options, std::uint16_t port)
    : url_(options.entry.url.empty() ? "http://127.0.0.1:" + std::to_string(port) : siteOf(options.entry.url)),
      secure_(url_.starts_with("https:")), hops_(std::max<std::size_t>(options.entry.hops, 1)),
      session_(options.sessionCookie) {
	if(options.entry.url.empty())
		for(const std::string_view own : {"127.0.0.1", "localhost", "[::1]"})
			hosts_.push_back(std::string(own) + ":" + std::to_string(port));
	else hosts_.push_back(url_.substr(url_.find("://") + 3));
	for(const std::string& host : options.hosts) hosts_.push_back(lowered(host));
	const std::string scheme = secure_ ? "https://" : "http://";
	own_.reserve(hosts_.size());
	for(const std::string& host : hosts_) own_.push_back(scheme + host);
	origins_.reserve(options.origins.size());
	for(const std::string& origin : options.origins) origins_.push_back(siteOf(origin));
	for(const std::string& from : options.entry.from) {
		const auto network = Network::read(from);
		if(!network) throw std::runtime_error("'" + from + "' isn't an address, or a network as 10.0.0.0/8");
		entry_.push_back(*network);
	}
}

bool Gate::isHost(std::string_view host) const { return std::ranges::find(hosts_, host) != hosts_.end(); }

bool Gate::isEntry(const std::string& address) const {
	return std::ranges::any_of(entry_, [&address](const Network& network) { return network.has(address); });
}

Client Gate::clientOf(const std::string& address, const Request& request) const {
	Client client{.address = net::countedAddress(address), .secure = secure_};
	if(!isEntry(address)) return client;
	std::string chain; // the header may come in several lines: they are one list
	for(const Header& header : request.headers)
		if(header.name == "x-forwarded-for") chain += "," + header.value;
	std::string_view rest = chain;
	for(std::size_t hop = 1; hop < hops_ && !rest.empty(); ++hop)
		rest = rest.substr(0, std::min(rest.rfind(','), rest.size()));
	const std::string_view last = rest.substr(rest.rfind(',') + 1); // npos + 1 is 0
	if(const std::string said = forwardedAddress(last); !said.empty()) client.address = net::countedAddress(said);
	return client;
}

Gate::Origin Gate::originOf(const Request& request) const {
	if(!request.has("origin")) return Origin::None;
	const std::string_view origin = request.header("origin");
	if(std::ranges::find(own_, origin) != own_.end()) return Origin::Own;
	return std::ranges::find(origins_, origin) != origins_.end() ? Origin::Listed : Origin::Other;
}

bool Gate::admits(const Request& request, const Route& route) const {
	if(isSafe(request.method) && request.webSocketKey.empty()) return true;
	const Origin origin = originOf(request);
	if(origin == Origin::Own) return true;
	if(route.sameOrigin || origin == Origin::Other) return false;
	// A page of another website never acts as whoever is signed in; a program that has the cookie is no browser
	return origin == Origin::Listed || session_.empty() || cookieNamed(request.header("cookie"), session_).empty();
}

std::vector<Header> Gate::crossHeaders(const Request& request) const {
	if(origins_.empty()) return {};
	std::vector<Header> headers{{.name = "Vary", .value = "Origin"}};
	if(originOf(request) != Origin::Listed) return headers;
	headers.push_back({.name = "Access-Control-Allow-Origin", .value = std::string(request.header("origin"))});
	headers.push_back({.name = "Access-Control-Expose-Headers", .value = "ETag, Retry-After"});
	return headers;
}

Answer Gate::options(const Request& request, const Router& routes, std::vector<Header>& cross) const {
	const std::string_view wanted = request.header("access-control-request-method");
	const Router::Match match = routes.match(wanted.empty() ? "GET" : wanted, request.path);
	if(match.allowed.empty()) return plainAnswer(404);
	Answer answer{.status = 204};
	answer.headers.push_back({.name = "Allow", .value = listed(match.allowed)});
	if(wanted.empty() || match.route == nullptr || originOf(request) != Origin::Listed) return answer;
	std::vector<std::string> readable = match.route->headers;
	readable.insert(readable.end(), {"content-type", "last-event-id"});
	cross.push_back({.name = "Access-Control-Allow-Methods", .value = listed(match.allowed)});
	cross.push_back({.name = "Access-Control-Allow-Headers", .value = listed(readable)});
	cross.push_back({.name = "Access-Control-Max-Age", .value = "600"});
	return answer;
}

Call Gate::callOf(Request& request, Router::Match& match, Client client) const {
	const Route& route = *match.route;
	const Origin origin = originOf(request);
	Call call{.method = request.method,
	          .path = request.path,
	          .host = request.host,
	          .parameters = std::move(match.parameters),
	          .query = request.query,
	          .body = std::move(request.body),
	          .form = lowered(request.header("content-type")).starts_with("application/x-www-form-urlencoded"),
	          .wantsEvents = lists(request.header("accept"), "text/event-stream"),
	          .lastEvent = std::string(request.header("last-event-id")),
	          .knownTags = std::string(request.header("if-none-match")),
	          .crossOrigin = origin == Origin::Listed || origin == Origin::Other,
	          .client = std::move(client)};
	for(const std::string& name : route.headers)
		if(request.has(name)) call.headers.insert_or_assign(name, std::string(request.header(name)));
	for(const std::string& name : route.cookies) {
		if(name == session_ && (call.crossOrigin || !route.engine)) continue;
		if(std::string value = cookieNamed(request.header("cookie"), name); !value.empty())
			call.cookies.insert_or_assign(name, std::move(value));
	}
	return call;
}

std::optional<std::string> Gate::cookieFault(const std::vector<Cookie>& cookies, const Route& route) const {
	const auto isSession = [this](const Cookie& cookie) { return cookie.name == session_; };
	if(!session_.empty() && !route.engine && std::ranges::any_of(cookies, isSession))
		return "it sets the session's cookie";
	return std::nullopt;
}

} // namespace affresco::http
