/// @file
/// The way to a server at an address (NetworkWay.hpp).

#include "affresco/conform/NetworkWay.hpp"

#include <stdexcept>
#include <utility>

namespace affresco::conform {

namespace {

/// A body, read. @param text It. @return Its JSON, or the text if it isn't any.
json bodyOf(const std::string& text) {
	if(text.empty()) return nullptr;
	try {
		return parseUntrusted(text);
	} catch(const std::exception&) {
		return text;
	}
}

} // namespace

NetworkWay::NetworkWay(network::Network& network, Turn turn, NetworkWayOptions options)
    : network_(network), turn_(std::move(turn)), options_(std::move(options)) {}

bool NetworkWay::until(const std::function<bool()>& so, std::chrono::milliseconds most) const {
	const auto end = std::chrono::steady_clock::now() + most;
	while(!so()) {
		const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(end - std::chrono::steady_clock::now());
		if(left.count() <= 0) return false;
		turn_(left);
	}
	return true;
}

network::Request NetworkWay::requestOf(const Asked& asked) const {
	network::Request request;
	request.method = asked.method;
	request.url = options_.address + asked.path;
	request.timeout = options_.patience;
	for(const auto& [name, value] : asked.headers) request.headers.emplace_back(name, value);
	if(asked.who != "nobody") request.headers.emplace_back("authorization", "Bearer " + options_.tokens.at(asked.who));
	if(asked.body) {
		request.headers.emplace_back("content-type", "application/json");
		request.body = asked.body->dump();
	}
	if(!asked.stream.empty()) request.stream = network::Stream::Events;
	return request;
}

network::Handlers NetworkWay::handlersFor(const std::shared_ptr<Exchanged>& exchanged) {
	const std::weak_ptr<Exchanged> held = exchanged; // the transfer is in it, and its handlers in the transfer
	network::Handlers handlers;
	handlers.done = [held](network::Response response) {
		const auto to = held.lock();
		if(!to) return;
		Said said{.status = response.status, .headers = {}, .hasHeaders = true, .body = bodyOf(response.body)};
		for(auto& [name, value] : response.headers) said.headers[name] = std::move(value);
		to->said = std::move(said);
	};
	handlers.failed = [held](const network::Failure& failure) {
		const auto to = held.lock();
		if(!to) return;
		if(failure.code == "status")
			to->said = Said{.status = failure.status, .headers = {}, .hasHeaders = false, .body = bodyOf(failure.body)};
		else to->failure = failure.code + ": " + failure.message;
	};
	handlers.event = [held](const network::StreamEvent& event) {
		if(const auto to = held.lock())
			to->events.push_back({.event = event.type, .id = event.id, .data = bodyOf(event.data)});
	};
	return handlers;
}

Said NetworkWay::ask(const Asked& asked) {
	const bool stream = !asked.stream.empty();
	const auto exchanged = std::make_shared<Exchanged>();
	exchanged->transfer = network_.start(requestOf(asked), handlersFor(exchanged));
	const bool answered =
	    until([&] { return exchanged->said || !exchanged->failure.empty() || !exchanged->events.empty(); },
		      stream ? options_.quiet : options_.patience);
	if(!exchanged->failure.empty()) throw std::runtime_error("there was no answer: " + exchanged->failure);
	if(!stream && !answered) throw std::runtime_error("there was no answer in time");
	if(exchanged->said) return *exchanged->said;
	streams_[asked.stream] = exchanged;
	return {.status = 200, .headers = {}, .hasHeaders = false, .body = nullptr};
}

std::optional<Told> NetworkWay::next(const std::string& stream) {
	const auto found = streams_.find(stream);
	if(found == streams_.end()) return std::nullopt;
	Exchanged& exchanged = *found->second;
	(void)until([&] { return !exchanged.events.empty() || exchanged.said || !exchanged.failure.empty(); },
	            options_.patience);
	if(exchanged.events.empty()) return std::nullopt;
	Told told = std::move(exchanged.events.front());
	exchanged.events.pop_front();
	return told;
}

bool NetworkWay::live() {
	if(!path_) {
		const Said said = ask({.who = "nobody", .method = "GET", .path = "/.well-known/affrescoui"});
		const json bindings = said.body.is_object() ? said.body.value("bindings", json::object()) : json::object();
		const json path = bindings.is_object() ? bindings.value("live", json()) : json();
		// a path, never another server's address
		const bool one = path.is_string() && path.get_ref<const std::string&>().starts_with('/');
		path_ = one ? path.get<std::string>() : std::string();
	}
	return !path_->empty();
}

void NetworkWay::say(const std::string& who, const json& message) {
	json said = message;
	if(message.value("type", json()) == "hello") {
		if(!live()) throw std::runtime_error("the server has no live binding");
		const bool signs = message.contains("code") || message.contains("token") || message.contains("session");
		if(!signs && who != "nobody") said["token"] = options_.tokens.at(who);
		const auto made = std::make_shared<Connected>();
		const std::weak_ptr<Connected> held = made; // the socket is in it, and its handlers in the socket
		network::SocketHandlers handlers;
		handlers.message = [held](const std::string& text) {
			if(const auto to = held.lock()) to->heard.push_back(bodyOf(text));
		};
		handlers.closed = [held](const std::optional<network::Failure>&) {
			if(const auto to = held.lock()) to->over = true;
		};
		connections_[who] = made; // http://… and https://… are ws://… and wss://… here
		made->socket =
		    network_.connect("ws" + options_.address.substr(4) + path_.value_or(""), {}, std::move(handlers));
	}
	const auto found = connections_.find(who);
	if(found == connections_.end()) throw std::runtime_error(who + " hasn't said hello");
	if(!found->second->socket->send(said.dump())) throw std::runtime_error("the connection of " + who + " has ended");
}

std::optional<json> NetworkWay::hear(const std::string& who) {
	const auto found = connections_.find(who);
	if(found == connections_.end()) return std::nullopt;
	Connected& connected = *found->second;
	(void)until([&] { return !connected.heard.empty() || connected.over; }, options_.patience);
	if(connected.heard.empty()) return std::nullopt;
	json heard = std::move(connected.heard.front());
	connected.heard.pop_front();
	return heard;
}

} // namespace affresco::conform
