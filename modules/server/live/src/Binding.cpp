/// @file
/// The live binding joined to the listener's sockets (Binding.hpp).

#include "Hub.hpp"

#include <affresco/signin/Routes.hpp>

#include <utility>

namespace affresco::live {

namespace {

/// A message that arrived, on one of the listener's threads: read here, answered on the server's.
/// @param hub The connections. @param from Whose it is. @param text It.
void arrived(const std::shared_ptr<Hub>& hub, const std::shared_ptr<Connection>& from, const std::string& text) {
	Incoming message = readMessage(text);
	std::optional<std::uint64_t> id;
	std::visit(
	    [&](const auto& asked) {
		    if constexpr(requires { asked.id; }) id = asked.id;
	    },
	    message);
	const auto busy = [&](const char* why) {
		server::Refusal refusal{.kind = server::RefusalKind::Limit, .message = why};
		refusal.later = true;
		(void)from->socket->send(refusedText(id, refusal));
	};
	if(++from->underWay > hub->options.underWay) {
		--from->underWay;
		return busy("Too many calls wait for their answers.");
	}
	if(from->underWay == 1) from->line = from->caller; // alone: nothing of it waits in the line it was in
	const bool left = hub->home.post(
	    [hub, from, message = std::move(message)](server::Server& server) {
		    if(!from->closed) hub->take(server, from, message);
		    --from->underWay;
	    },
	    from->line);
	if(left) return;
	--from->underWay;
	busy("The server is busy: try again in a moment.");
}

/// A socket that opened. @param hub The connections. @param made What is known of it. @param socket It.
/// @return What is told of it.
http::SocketEvents opened(const std::shared_ptr<Hub>& hub, const std::shared_ptr<Connection>& made,
                          std::shared_ptr<http::Socket> socket) {
	made->socket = std::move(socket);
	made->opened = std::chrono::steady_clock::now();
	made->key = "live-" + std::to_string(++hub->opened);
	++hub->open;
	const bool known =
	    hub->home.post([hub, made](server::Server&) { hub->connections.emplace(made->key, made); }, made->line);
	if(!known) {
		--hub->open;
		made->socket->close(1013, "the server is busy");
		return {};
	}
	return {.message = [hub, made](const std::string& text) { arrived(hub, made, text); },
	        .closed =
	            [hub, made] {
		            made->closed = true; // if the job can't be left, tend() finds it
		            (void)hub->home.post([hub, made](server::Server& server) { hub->leave(server, made); }, made->line);
	            }};
}

} // namespace

Binding::Binding(server::Home& home, std::shared_ptr<signin::SignIn> signIn, Options options)
    : hub_(std::make_shared<Hub>(home, std::move(signIn), std::move(options))) {
	const std::weak_ptr<Hub> weak = hub_;
	home.everyMoment([weak](server::Server& server) {
		if(const auto hub = weak.lock()) hub->tend(server);
	});
	hub_->signIn->whenEnded([weak] {
		const auto hub = weak.lock();
		if(hub) (void)hub->home.post([hub](server::Server& server) { hub->checkAll(server); });
	});
}

Binding::~Binding() = default;

void Binding::on(const std::string& verb, Verb does) { hub_->verbs.insert_or_assign(verb, std::move(does)); }

void Binding::add(http::Router& router) {
	router.add({.path = hub_->options.path,
	            .headers = {"origin"},
	            .cookies = {std::string(signin::sessionCookie)},
	            .engine = true,
	            .socket = [hub = hub_](const http::Call& call) {
		            const auto made = std::make_shared<Connection>();
		            made->address = call.client.address;
		            made->line = made->caller = "at " + made->address;
		            made->page = call.headers.contains("origin");
		            const auto cookie = call.cookies.find(signin::sessionCookie);
		            if(cookie != call.cookies.end()) made->cookie = cookie->second;
		            http::Admission admission;
		            admission.messageBytes = hub->options.messageKb * 1024 + 1024; // the arguments, and what names them
		            admission.open = [hub, made](std::shared_ptr<http::Socket> socket) {
			            return opened(hub, made, std::move(socket));
		            };
		            return admission;
	            }});
}

void Binding::tell(
    const std::function<std::optional<json>(const server::Viewer& viewer, const std::string& client)>& written) {
	for(const auto& [key, one] : hub_->connections) {
		if(!one->who || one->closed) continue;
		if(const std::optional<json> message = written(one->who->viewer, one->client))
			hub_->home.say(
			    [socket = one->socket, text = message->dump(-1, ' ', false, json::error_handler_t::replace)] {
				    (void)socket->send(text);
			    });
	}
}

void Binding::look() {
	(void)hub_->home.post([hub = hub_](server::Server& server) { hub->checkAll(server); });
}

void Binding::moving() {
	(void)hub_->home.post([hub = hub_](server::Server&) {
		for(const auto& [key, one] : hub->connections)
			hub->home.say([socket = one->socket] { (void)socket->send(movingText()); });
	});
}

std::size_t Binding::connections() const { return hub_->open; }

} // namespace affresco::live
