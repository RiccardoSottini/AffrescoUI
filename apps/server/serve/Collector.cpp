/// @file
/// Sending telemetry to a collector (Collector.hpp).

#include "Collector.hpp"

#include <affresco/net/Url.hpp>
#include <affresco/server/Exchanges.hpp>

#include <cstddef>
#include <optional>
#include <utility>

namespace affresco::serving {

namespace {

constexpr std::int64_t sendingMs = 3000;                     ///< How long a request may take.
constexpr std::size_t mostAnswered = std::size_t{64} << 10U; ///< The largest answer read, of which nothing is used.

} // namespace

bool mayCollect(std::string_view address) {
	const std::optional<net::Url> url = net::parseUrl(address);
	return url && (url->scheme == "https" || (url->scheme == "http" && net::isLoopback(url->host)));
}

std::shared_ptr<telemetry::OtlpSink> openCollector(const std::string& address, const std::string& server) {
	std::string base = address;
	while(base.ends_with('/')) base.pop_back();
	server::NetworkOptions options;
	if(const std::optional<net::Url> url = net::parseUrl(address)) options.privateHosts.insert(url->host);
	auto send = [base = std::move(base), exchange = server::networkExchange(options)](
	                const telemetry::OtlpSink::Request& request) -> telemetry::OtlpSink::Answer {
		server::OutgoingCall call;
		call.connection = "telemetry";
		call.operation = "send";
		call.method = "POST";
		call.url = base + request.path;
		call.headers.emplace_back("Content-Type", "application/json");
		call.body = request.body;
		call.timeoutMs = sendingMs;
		call.maxBytes = mostAnswered;
		call.privateAllowed = true; // the infrastructure names it
		try {
			return {.status = exchange(call).status, .retryAfter = std::nullopt};
		} catch(const server::CallFailed& failed) { // it is tried again later
			return {.status = failed.status(), .retryAfter = std::nullopt};
		}
	};
	return std::make_shared<telemetry::OtlpSink>(server, std::move(send));
}

} // namespace affresco::serving
