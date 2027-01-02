/// @file
/// server::AppServer: what the listener asks of an app's pages, in the words of each.

#include "AppServer.hpp"

#include <affresco/http/Router.hpp>
#include <affresco/http/SocketChannel.hpp>

#include <optional>
#include <string_view>
#include <utility>

namespace affresco::server {

namespace {

/// Where the page's script joins the server.
constexpr const char* livePath = "/live";

/// A request in the pages' words.
/// @param call The request.
/// @return It.
pages::PageRequest requestOf(const http::Call& call) {
	pages::PageRequest request{.method = call.method,
	                           .path = call.path,
	                           .client = {.address = call.client.address, .secure = call.client.secure}};
	for(const auto& [name, value] : call.headers) request.read(name, value);
	if(const auto cookies = call.headers.find("cookie"); cookies != call.headers.end())
		request.cookie = http::cookieNamed(cookies->second, pages::cookieName(call.host, call.client.secure));
	if(call.form) request.token = http::queryField(call.body, "token");
	return request;
}

/// The pages' cookie, for the listener to set.
/// @param value Its value; empty takes it away; nothing: it stays as it is.
/// @param call The request that is answered.
/// @return It, or none.
std::vector<http::Cookie> cookiesOf(const std::optional<std::string>& value, const http::Call& call) {
	if(!value) return {};
	http::Cookie cookie{.name = pages::cookieName(call.host, call.client.secure),
	                    .value = *value,
	                    .sameSite = http::Cookie::SameSite::Strict};
	if(value->empty()) cookie.keep = std::chrono::seconds(0);
	return {std::move(cookie)};
}

/// Answers a request with the pages' answer.
/// @param pages The pages.
/// @param call The request.
/// @return The answer.
http::Answer answerOf(pages::AppPages& pages, const http::Call& call) {
	pages::PageAnswer made = pages.answer(requestOf(call));
	if(!made.body && made.status >= 400) return http::plainAnswer(made.status);
	http::Answer answer{.status = made.status,
	                    .type = std::move(made.type),
	                    .body = std::move(made.body),
	                    .encoding = std::move(made.encoding),
	                    .cache = std::move(made.cache),
	                    .tag = std::move(made.tag),
	                    .policy = std::move(made.policy),
	                    .cookies = cookiesOf(made.cookie, call)};
	for(auto& [name, value] : made.headers)
		answer.headers.push_back({.name = std::move(name), .value = std::move(value)});
	return answer;
}

/// The options of the listener.
/// @param options The server's.
/// @return They.
http::ServerOptions listenerOf(const AppServerOptions& options) {
	http::ServerOptions made{.listen = options.address.listen, .allowRemote = options.address.allowRemote};
	made.entry.url = options.address.url;
	if(!made.entry.url.empty()) // a proxy is in front, and nothing else reaches this
		made.entry.from = options.address.allowRemote ? std::vector<std::string>{"0.0.0.0/0", "::/0"}
		                                              : std::vector<std::string>{"127.0.0.0/8", "::1"};
	made.threads = 8; // most of what they do is wait for the main thread
	made.limits = options.web;
	return made;
}

} // namespace

http::Limits pageLimits() {
	http::Limits limits;
	limits.connections = 1024;
	limits.bodyBytes = std::size_t{8} << 10; // the sign-in form's
	limits.messageBytes = std::size_t{256} << 10;
	limits.queuedBytes = std::size_t{32} << 20;
	return limits;
}

AppServer::AppServer(Executor& loop, Application& application, const AppServerOptions& options)
    : loop_(loop), pages_(loop, application,
	                      {.app = options.app,
	                       .data = options.data,
	                       .openToAll = options.openToAll,
	                       .engine = options.engine,
	                       .people = options.people,
	                       .limits = options.limits,
	                       .page = options.page}) {
	std::vector<std::string> headers(pages::pageHeaders.begin(), pages::pageHeaders.end());
	headers.emplace_back("cookie");
	const http::Handler answer = [this](const http::Call& call) { return answerOf(pages_, call); };
	auto routes = std::make_shared<http::Router>();
	routes->add({.path = "/{path...}", .headers = headers, .engine = true, .handler = answer});
	routes->add({.method = "POST",
	             .path = "/{path...}",
	             .headers = headers,
	             .sameOrigin = true,
	             .engine = true,
	             .handler = answer});
	const auto join = [this](const http::Call& call) {
		pages::PageAdmission let = pages_.admit(requestOf(call));
		if(let.status != 0) return http::Admission{.status = let.status};
		http::Admission admission{.cookies = cookiesOf(let.cookie, call), .messageBytes = let.messageBytes};
		admission.open = http::openChannel(
		    loop_, [this, alive = std::weak_ptr<bool>(alive_), let = std::move(let),
			        client = pages::PageClient{.address = call.client.address, .secure = call.client.secure}](
		               std::unique_ptr<Channel> socket) {
			    if(!alive.expired()) pages_.opened(std::move(socket), let, client);
		    });
		return admission;
	};
	routes->add({.path = livePath, .headers = headers, .sameOrigin = true, .engine = true, .socket = join});
	listener_ = std::make_unique<http::Server>(std::move(routes), listenerOf(options));
}

bool AppServer::drain(std::chrono::milliseconds most) {
	alive_.reset(); // a page that arrives now has nobody to open it
	pages_.close();
	return listener_->drain(most);
}

AppServer::~AppServer() {
	alive_.reset();
	pages_.close(); // a request that waits for the main thread, this one, is answered
	listener_.reset();
}

} // namespace affresco::server
