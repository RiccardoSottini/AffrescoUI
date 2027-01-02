/// @file
/// One agent's conversation over HTTP (Conversation.hpp).

#include "Conversation.hpp"

#include <affresco/core/Sha256.hpp>

#include <algorithm>
#include <utility>
#include <variant>

namespace affresco::agents {

namespace {

/// An answer that is there. @param text Its JSON. @return It.
http::Answer spoken(std::string text) { return http::textAnswer(200, "application/json", std::move(text)); }

/// An answer to a request that can't be read by the conversation. @param id Its id. @param message Why. @return It.
http::Answer wrong(const json& id, const std::string& message) {
	const json said = {{"jsonrpc", "2.0"},
	                   {"id", id},
	                   {"error", {{"code", static_cast<int>(mcp::ErrorCode::InvalidRequest)}, {"message", message}}}};
	return http::textAnswer(400, "application/json", said.dump(-1, ' ', false, json::error_handler_t::replace));
}

} // namespace

std::optional<Message> readMessage(std::string_view text) {
	json read;
	try {
		read = parseUntrusted(text);
	} catch(const std::exception&) {
		return std::nullopt;
	}
	if(!read.is_object() || read.value("jsonrpc", json()) != "2.0") return std::nullopt;
	Message message;
	if(const auto method = read.find("method"); method != read.end()) {
		if(!method->is_string()) return std::nullopt;
		message.method = method->get<std::string>();
	} else if(!read.contains("result") && !read.contains("error")) {
		return std::nullopt;
	}
	const auto id = read.find("id");
	if(id == read.end() || message.method.empty()) return message; // an answer to the server has an id, and gets none
	constexpr std::size_t longestId = 100;
	const bool isId =
	    id->is_number_integer() || (id->is_string() && id->get_ref<const std::string&>().size() <= longestId);
	if(!isId) return std::nullopt;
	message.id = *id;
	return message;
}

Conversation::Conversation(std::shared_ptr<const Reach> reach, std::shared_ptr<const Offer> offer, Whom whom,
                           std::string session)
    : reach_(std::move(reach)), offer_(std::move(offer)), whom_(std::make_shared<Whom>(std::move(whom))),
      session_(std::move(session)) {}

Conversation::~Conversation() {
	try {
		end();
	} catch(...) { // no memory to say so: its streams stay open until whoever reads them leaves
		over_ = true;
	}
}

void Conversation::begin() {
	const std::weak_ptr<Conversation> here = weak_from_this();
	mcp::Session::Events events;
	events.follows = [here](const std::string& uri, bool follow) {
		if(const auto held = here.lock()) held->follow(uri, follow);
	};
	protocol_ = std::make_unique<mcp::Session>(
	    offer_->server(),
	    [here](std::string_view text, const json& about) {
		    if(const auto held = here.lock()) held->send(text, about);
	    },
	    std::any(whom_), std::move(events));
}

http::Answer Conversation::take(const Message& message, std::string_view text) {
	const std::string key = message.id.is_null() ? "" : message.id.dump(-1, ' ', false, json::error_handler_t::replace);
	{
		const std::scoped_lock lock(mutex_);
		if(over_) return http::plainAnswer(404);
		if(!key.empty() && !exchanges_.try_emplace(key).second)
			return wrong(message.id, "A call with this id is under way.");
	}
	{
		const std::scoped_lock one(reading_);
		whom_->key = sha256::hex(whom_->connection + " " + key);
		(void)protocol_->receive(text);
	}
	if(key.empty()) return http::plainAnswer(202);
	{
		const std::scoped_lock lock(mutex_);
		const auto found = exchanges_.find(key);
		if(found == exchanges_.end()) return http::plainAnswer(404); // it ended meanwhile
		if(found->second.over && found->second.waiting.size() == 1) {
			http::Answer answer = spoken(std::move(found->second.waiting.front()));
			exchanges_.erase(found);
			return answer;
		}
	}
	http::Answer answer;
	answer.type = "text/event-stream";
	answer.stream = [here = weak_from_this(), key = key](const std::shared_ptr<http::EventStream>& stream) {
		if(const auto held = here.lock()) held->attach(key, stream);
		else stream->close();
		return http::StreamEvents{.closed = [here, key = key] {
			const auto held = here.lock();
			if(!held) return;
			const std::scoped_lock lock(held->mutex_);
			held->exchanges_.erase(key); // the call goes on, and its answer is lost: the client may ask again
		}};
	};
	return answer;
}

void Conversation::attach(const std::string& key, const std::shared_ptr<http::EventStream>& stream) {
	while(true) {
		std::deque<std::string> waiting;
		bool over = false;
		{
			const std::scoped_lock lock(mutex_);
			const auto found = exchanges_.find(key);
			if(found == exchanges_.end()) over = true;
			else if(found->second.waiting.empty() && !found->second.over) {
				found->second.stream = stream;
				return;
			} else if(found->second.waiting.empty()) {
				exchanges_.erase(found);
				over = true;
			} else waiting.swap(found->second.waiting);
		}
		for(std::string& text : waiting) (void)stream->send({.data = std::move(text)});
		if(over) return stream->close();
	}
}

void Conversation::send(std::string_view text, const json& about) {
	if(about.is_null()) return tell(text);
	const std::string key = about.dump(-1, ' ', false, json::error_handler_t::replace);
	const bool ends = json::parse(text, nullptr, false).contains("id"); // else it says how far the call got
	std::shared_ptr<http::EventStream> stream;
	{
		const std::scoped_lock lock(mutex_);
		const auto found = exchanges_.find(key);
		if(found == exchanges_.end()) return;
		stream = found->second.stream;
		if(!stream) {
			found->second.waiting.emplace_back(text);
			found->second.over = ends;
			return;
		}
		if(ends) exchanges_.erase(found);
	}
	(void)stream->send({.data = std::string(text)});
	if(ends) stream->close();
}

void Conversation::tell(std::string_view text) {
	std::shared_ptr<http::EventStream> feed;
	{
		const std::scoped_lock lock(mutex_);
		feed = feed_;
		if(!feed) {
			if(std::ranges::contains(waiting_, text)) return; // "a resource changed", said once
			if(waiting_.size() >= mostWaiting) waiting_.pop_front();
			waiting_.emplace_back(text);
			return;
		}
	}
	(void)feed->send({.data = std::string(text)});
}

http::Answer Conversation::listen() {
	http::Answer answer;
	answer.type = "text/event-stream";
	answer.stream = [here = weak_from_this()](const std::shared_ptr<http::EventStream>& stream) {
		const auto held = here.lock();
		std::shared_ptr<http::EventStream> before;
		std::deque<std::string> waiting;
		bool over = !held;
		if(held) {
			const std::scoped_lock lock(held->mutex_);
			over = held->over_;
			before = std::exchange(held->feed_, over ? nullptr : stream);
			waiting.swap(held->waiting_);
		}
		if(before) before->close();
		for(std::string& text : waiting) (void)stream->send({.data = std::move(text)});
		if(over) stream->close();
		return http::StreamEvents{.closed = [here, ended = std::weak_ptr(stream)] {
			const auto open = here.lock();
			if(!open) return;
			const std::scoped_lock lock(open->mutex_);
			if(const auto gone = ended.lock(); !gone || open->feed_ == gone) open->feed_ = nullptr;
		}};
	};
	return answer;
}

bool Conversation::heard() const {
	const std::scoped_lock lock(mutex_);
	return feed_ != nullptr || !exchanges_.empty();
}

void Conversation::follow(const std::string& uri, bool follow) {
	if(!follow) {
		std::uint64_t watch = 0;
		{
			const std::scoped_lock lock(mutex_);
			const auto found = watches_.find(uri);
			if(found == watches_.end()) return;
			watch = found->second;
			watches_.erase(found);
		}
		(void)reach_->options.post([watch](server::Server& server) { server.unwatch(watch); });
		return;
	}
	const std::optional<Address> address = addressOf(*reach_->program(), whom_->viewer.roles, uri);
	if(!address) throw mcp::ProtocolError(mcp::ErrorCode::ResourceNotFound, "There is no such resource.");
	server::Request request;
	request.verb = server::Verb::Watch;
	request.name = address->query;
	request.with = address->with;
	request.binding = "mcp";
	std::uint64_t watch = 0;
	const auto told = [here = weak_from_this(), uri = uri](const server::Change& /*change*/) {
		// If the watch has ended, reading it again says why
		if(const auto held = here.lock())
			(void)held->protocol_->notify("notifications/resources/updated", {{"uri", uri}});
	};
	const server::Answer answer = reach_->options.ask(
	    [&](server::Server& server) { return server.watch(whom_->viewer, request, whom_->connection, told, watch); });
	if(const auto* refusal = std::get_if<server::Refusal>(&answer))
		throw mcp::ProtocolError(mcp::ErrorCode::InvalidRequest, refusal->message);
	const std::scoped_lock lock(mutex_);
	watches_[uri] = watch;
}

void Conversation::end() {
	std::shared_ptr<http::EventStream> feed;
	std::map<std::string, Exchange> exchanges;
	{
		const std::scoped_lock lock(mutex_);
		if(over_) return;
		over_ = true;
		feed = std::move(feed_);
		feed_ = nullptr;
		exchanges.swap(exchanges_);
	}
	if(protocol_) protocol_->close();
	(void)reach_->options.post([connection = whom_->connection](server::Server& server) { server.leave(connection); });
	if(feed) feed->close();
	for(auto& [key, exchange] : exchanges)
		if(exchange.stream) exchange.stream->close();
}

} // namespace affresco::agents
