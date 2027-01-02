/// @file
/// Server's loop: from a request to its answer.

#include "Loop.hpp"

#include <affresco/core/Log.hpp>

#include <algorithm>
#include <exception>
#include <utility>

namespace affresco::http {

namespace {

/// An answer that asks to come back.
/// @param status The HTTP status.
/// @return It.
Answer laterAnswer(int status) {
	Answer answer = plainAnswer(status);
	answer.headers.push_back({.name = "Retry-After", .value = "1"});
	return answer;
}

/// Whether a path is one of the health checks', which a balancer asks for by the process's address.
/// @param path The path.
/// @return true if so.
bool isHealth(std::string_view path) { return path == "/healthz" || path == "/livez" || path == "/readyz"; }

} // namespace

Server::Loop::Step Server::Loop::readRequest(Connection& connection) {
	const RequestReader& reader = *connection.reader;
	switch(reader.state()) {
	case RequestReader::State::Head:
		if(reader.begun() && !std::exchange(connection.begun, true)) waitAtMost(connection, options_.limits.headTime);
		return Step::Wait;
	case RequestReader::State::Asked:
		return asked(connection);
	case RequestReader::State::Body:
		return Step::Wait;
	case RequestReader::State::Whole:
		return dispatch(connection);
	case RequestReader::State::Refused:
		break;
	}
	if(!connection.exchange) connection.exchange = std::make_shared<Exchange>();
	connection.exchange->keepAlive = false;
	respond(connection, plainAnswer(reader.status()));
	return Step::Again;
}

Server::Loop::Step Server::Loop::asked(Connection& connection) {
	RequestReader& reader = *connection.reader;
	const Request& request = reader.request();
	connection.begun = true;
	connection.exchange = std::make_shared<Exchange>();
	Exchange& exchange = *connection.exchange;
	exchange.client = gate_.clientOf(connection.address, request);
	exchange.head = request.method == "HEAD";
	exchange.knownTags = request.header("if-none-match");
	exchange.keepAlive = request.keepAlive && ++connection.served < options_.limits.requestsOnOne;
	const net::Admission admission = rate_.admit(exchange.client.address);
	if(admission == net::Admission::Dropped) return Step::Drop;
	std::optional<Answer> answer =
	    admission == net::Admission::Refused ? std::optional(laterAnswer(429)) : decide(request, exchange);
	if(answer) {
		// The next request can only be found once this one's body was read, and nobody reads it
		if(reader.takeBody(0) == RequestReader::State::Whole) static_cast<void>(reader.take());
		else exchange.keepAlive = false;
		respond(connection, *answer);
		return Step::Again;
	}
	const std::size_t most = exchange.match.route->bodyBytes;
	const bool waits = reader.waitsToSend();
	reader.takeBody(most > 0 ? most : options_.limits.bodyBytes);
	if(reader.state() == RequestReader::State::Body) {
		waitAtMost(connection, options_.limits.bodyTime);
		if(waits) push(connection, {.own = "HTTP/1.1 100 Continue\r\n\r\n", .shared = nullptr});
	}
	return Step::Again;
}

std::optional<Answer> Server::Loop::decide(const Request& request, Exchange& exchange) {
	const bool reads = request.method == "GET" || request.method == "HEAD";
	if(reads && isHealth(request.path)) {
		if(request.path != "/readyz") return plainAnswer(200);
		exchange.match.route = &ready_;
		return std::nullopt;
	}
	if(!gate_.isHost(request.host)) return plainAnswer(403);
	exchange.cross = gate_.crossHeaders(request);
	{
		const std::scoped_lock lock(routesMutex_);
		exchange.routes = routes_;
	}
	if(request.method == "OPTIONS") return gate_.options(request, *exchange.routes, exchange.cross);
	const bool socket = !request.webSocketKey.empty();
	exchange.match = exchange.routes->match(request.method, request.path, socket);
	const Router::Match& match = exchange.match;
	if(match.allowed.empty()) return plainAnswer(404);
	if(match.route == nullptr) {
		if(socket) return plainAnswer(404);
		if(std::ranges::find(match.allowed, request.method) != match.allowed.end()) { // only WebSockets are taken there
			exchange.cross.push_back({.name = "Upgrade", .value = "websocket"});
			return plainAnswer(426);
		}
		Answer answer = plainAnswer(405);
		std::string methods;
		for(const std::string& method : match.allowed) methods += (methods.empty() ? "" : ", ") + method;
		answer.headers.push_back({.name = "Allow", .value = std::move(methods)});
		return answer;
	}
	if(match.malformed) return plainAnswer(400);
	if(!gate_.admits(request, *match.route)) return plainAnswer(403);
	return std::nullopt;
}

Server::Loop::Step Server::Loop::dispatch(Connection& connection) {
	RequestReader& reader = *connection.reader;
	std::shared_ptr<Exchange> exchange = connection.exchange;
	std::string key = reader.request().webSocketKey;
	// The bytes after a request for a WebSocket are its first frames: they stay in the reader until it is one
	Request request = key.empty() ? reader.take() : reader.request();
	if(waiting_ >= options_.limits.requestsWaiting) {
		if(!key.empty()) exchange->keepAlive = false;
		respond(connection, laterAnswer(503));
		return Step::Again;
	}
	exchange->protocols = request.header("sec-websocket-protocol");
	Call call = gate_.callOf(request, exchange->match, exchange->client);
	connection.phase = Phase::Handling;
	connection.deadline = Clock::time_point::max();
	++waiting_;
	pool_.post(
	    [this, id = connection.id, exchange = std::move(exchange), key = std::move(key), call = std::move(call)] {
		    --waiting_;
		    if(key.empty())
			    mailbox_->post([this, id, answer = answerOf(*exchange, call)] {
				    Connection* const answered = find(id);
				    if(answered == nullptr) return;
				    respond(*answered, answer);
				    pump(*answered);
			    });
		    else
			    // NOLINTNEXTLINE(readability-redundant-lambda-parameter-list): `] mutable` without () is C++23
			    mailbox_->post([this, id, key, admission = admissionOf(*exchange, call)]() mutable {
				    Connection* const admitted = find(id);
				    if(admitted == nullptr) return;
				    openSocket(*admitted, std::move(admission), key);
				    pump(*admitted);
			    });
	    });
	return Step::Wait;
}

Answer Server::Loop::answerOf(const Exchange& exchange, const Call& call) const {
	const Route& route = *exchange.match.route;
	try {
		Answer answer = route.handler(call);
		std::optional<std::string> fault = answerFault(answer);
		if(!fault) fault = gate_.cookieFault(answer.cookies, route);
		if(!fault) return answer;
		log(LogLevel::Error, "http: the answer of " + route.method + " " + route.path + " isn't sent: " + *fault);
	} catch(const std::exception& error) {
		log(LogLevel::Error, "http: " + route.method + " " + route.path + " failed: " + error.what());
	} catch(...) { // whatever a handler throws, its caller gets an answer
		log(LogLevel::Error, "http: " + route.method + " " + route.path + " failed");
	}
	return plainAnswer(500);
}

Admission Server::Loop::admissionOf(const Exchange& exchange, const Call& call) const {
	const Route& route = *exchange.match.route;
	try {
		Admission admission = route.socket(call);
		if(admission.status != 0) return admission;
		std::optional<std::string> fault = answerFault({.status = 200, .cookies = admission.cookies});
		if(!fault) fault = gate_.cookieFault(admission.cookies, route);
		if(!fault && !admission.open) fault = "nothing serves it";
		if(!fault) return admission;
		log(LogLevel::Error, "http: the WebSocket of " + route.path + " isn't opened: " + *fault);
	} catch(const std::exception& error) {
		log(LogLevel::Error, "http: the WebSocket of " + route.path + " failed: " + error.what());
	} catch(...) { // as above
		log(LogLevel::Error, "http: the WebSocket of " + route.path + " failed");
	}
	return {.status = 500};
}

void Server::Loop::respond(Connection& connection, const Answer& answer) {
	Exchange& exchange = *connection.exchange;
	const bool known = answer.status == 200 && matchesTag(exchange.knownTags, answer.tag);
	const bool stream = answer.stream && !known;
	exchange.keepAlive = exchange.keepAlive && !draining_ && (!stream || exchange.head);
	const Sending sending{
	    .keepAlive = exchange.keepAlive, .secure = exchange.client.secure, .cross = std::move(exchange.cross)};
	connection.phase = Phase::Answering;
	connection.deadline = Clock::time_point::max();
	if(!known && !stream) {
		push(connection, {.own = answerHead(answer, sending), .shared = nullptr});
		const bool hasBody = answer.body && !exchange.head && answer.status != 204 && answer.status != 304;
		if(hasBody) push(connection, {.own = {}, .shared = answer.body});
		return;
	}
	Answer other = answer;
	if(known) other.status = 304;
	else other.type = "text/event-stream";
	push(connection, {.own = answerHead(other, sending), .shared = nullptr});
	if(stream && !exchange.head) openStream(connection, answer.stream);
}

} // namespace affresco::http
