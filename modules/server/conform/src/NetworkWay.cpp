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

Said NetworkWay::ask(const Asked& asked) {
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
	const bool stream = !asked.stream.empty();
	if(stream) request.stream = network::Stream::Events;

	const auto exchanged = std::make_shared<Exchanged>();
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
	exchanged->transfer = network_.start(std::move(request), std::move(handlers));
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

} // namespace affresco::conform
