/// @file
/// Fuzzes the listener's request reader and what follows it (modules/server/http): the bytes anyone who reaches the
/// server sends, cut into pieces at any place, then the routes, the query, the cookies and the tags of what was read.
///
/// The first byte says how long the pieces are; the rest is the bytes. The same bytes fed whole give the same
/// requests and the same refusal: where they are cut never changes what is read. A request that is taken is within
/// the limits, and none of its values holds a line break, so that nothing in it can pass for a line of its own.

#include "../../modules/server/http/include/affresco/http/RequestReader.hpp" // by path: see websocket.cpp
#include "../../modules/server/http/include/affresco/http/Router.hpp"
#include "Fuzz.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace {

namespace http = affresco::http;
using State = http::RequestReader::State; ///< How far a request is.

/// Small limits, so that inputs reach them.
constexpr http::RequestLimits limits{.targetBytes = 64, .headBytes = 512, .headers = 12};
/// The longest body.
constexpr std::size_t longestBody = 48;

/// Whether a value could end its line.
/// @param value The value.
/// @return true if so.
bool breaks(std::string_view value) {
	return value.find_first_of(std::string_view("\r\n\0", 3)) != std::string_view::npos;
}

/// The routes requests are matched with.
/// @return They.
const http::Router& routes() {
	static const http::Router made = [] {
		http::Router router;
		const auto answer = [](const http::Call&) { return http::plainAnswer(200); };
		router.add({.path = "/", .handler = answer});
		router.add({.path = "/a/{b}", .handler = answer});
		router.add({.path = "/a/b", .handler = answer});
		router.add({.path = "/a/{b}/c", .handler = answer});
		router.add({.path = "/{rest...}", .handler = answer});
		return router;
	}();
	return made;
}

/// Checks that what was taken of a request is within the limits, and each value in its line.
/// @param request The request.
void checkBounds(const http::Request& request) {
	if(request.path.empty() || request.path.front() != '/' || request.path.contains('?') ||
	   request.path.size() + request.query.size() > limits.targetBytes)
		affresco::fuzz::broken("a path within its limit, without its query");
	if(request.body.size() > longestBody || request.headers.size() > limits.headers)
		affresco::fuzz::broken("a body and headers within their limits");
	if(request.host.empty()) affresco::fuzz::broken("a request names its host");
	for(const http::Header& header : request.headers)
		if(header.name.empty() || breaks(header.name) || breaks(header.value))
			affresco::fuzz::broken("a header is one line");
}

/// Checks a request that was taken, and what follows its reader.
/// @param request The request.
void check(const http::Request& request) {
	checkBounds(request);
	if(request.has("content-length") && request.has("transfer-encoding"))
		affresco::fuzz::broken("a body has one length");
	const http::Router::Match match = routes().match(request.method, request.path);
	const bool reads = request.method == "GET" || request.method == "HEAD";
	if(reads != (match.route != nullptr)) affresco::fuzz::broken("every path is read, and nothing else done to it");
	static_cast<void>(http::queryFields(request.query));
	static_cast<void>(http::matchesTag(request.header("if-none-match"), "\"a\""));
	if(const std::string cookie = http::cookieNamed(request.header("cookie"), "a"); cookie.contains(';'))
		affresco::fuzz::broken("a cookie's value is one value");
}

/// Reads bytes as a connection's.
/// @param bytes The bytes.
/// @param piece How many come at once.
/// @return Every request, and the refusal if there was one, as a text to compare.
std::string read(std::string_view bytes, std::size_t piece) {
	http::RequestReader reader(limits);
	std::string said;
	for(std::size_t offset = 0; offset < bytes.size(); offset += piece) {
		reader.feed(bytes.substr(offset, piece));
		for(bool more = true; more;) {
			if(reader.state() == State::Asked) reader.takeBody(longestBody);
			more = reader.state() == State::Whole;
			if(!more) break;
			const http::Request request = reader.take();
			check(request);
			said += request.method + ' ' + request.path + '?' + request.query + ' ' + request.host + '\n';
			for(const http::Header& header : request.headers) said += header.name + ':' + header.value + '\n';
			said += request.body + '\n';
		}
	}
	if(reader.state() != State::Refused) return said;
	if(reader.status() < 400 || reader.status() > 599) affresco::fuzz::broken("a refusal has a refusal's status");
	return said + std::to_string(reader.status());
}

} // namespace

/// libFuzzer's entry point.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	if(size == 0) return 0;
	const auto bytes = affresco::fuzz::text(data + 1, size - 1);
	const std::size_t piece = 1 + (data[0] % 32);
	if(read(bytes, piece) != read(bytes, std::max<std::size_t>(bytes.size(), 1)))
		affresco::fuzz::broken("the bytes fed whole give the same requests as fed in pieces");
	return 0;
}
