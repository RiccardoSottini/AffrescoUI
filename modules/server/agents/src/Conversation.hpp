#pragma once

/// @file
/// One agent's conversation over HTTP: which answer each message of the server's goes out with.

#include "Offer.hpp"

#include <affresco/http/Answer.hpp>
#include <affresco/mcp/Server.hpp>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>

namespace affresco::agents {

/// One message as it came, before a conversation reads it.
struct Message {
	json id = nullptr;    ///< Its id as JSON-RPC has it; null: nobody waits for an answer.
	std::string method{}; ///< Its method; "" for an answer to the server.
};
/// Reads one. @param text It, from anyone. @return It; std::nullopt if it isn't one JSON-RPC object.
[[nodiscard]] std::optional<Message> readMessage(std::string_view text);

/// A conversation. Safe to use from any thread. Held by shared_ptr.
class Conversation : public std::enable_shared_from_this<Conversation> {
public:
	static constexpr std::size_t mostWaiting = 32; ///< What the server says while nobody listens; the oldest is lost.

	/// Opens one. @param reach The way to the server. @param offer What it offers. @param whom Who it is with.
	/// @param session What their sign-in is.
	Conversation(std::shared_ptr<const Reach> reach, std::shared_ptr<const Offer> offer, Whom whom,
	             std::string session);
	/// Ends it.
	~Conversation();
	Conversation(const Conversation&) = delete;
	Conversation& operator=(const Conversation&) = delete;
	Conversation(Conversation&&) = delete;
	Conversation& operator=(Conversation&&) = delete;
	/// Begins: before the first message.
	void begin();

	/// Reads a message, and answers it. @param message It, as readMessage() read it. @param text Its text.
	/// @return The answer: a body if it is there already, else an event stream that ends with it.
	[[nodiscard]] http::Answer take(const Message& message, std::string_view text);
	/// What the server says of its own accord, as an event stream; it takes the place of the one before. @return It.
	[[nodiscard]] http::Answer listen();
	/// Ends it: its calls are cancelled, its watches are over, its streams close.
	void end();

	/// What the sign-in is. @return It.
	[[nodiscard]] const std::string& session() const noexcept { return session_; }
	/// Who it is with. @return They.
	[[nodiscard]] const server::Viewer& viewer() const noexcept { return whom_->viewer; }
	/// Whether somebody listens. @return Whether they do.
	[[nodiscard]] bool heard() const;
	/// What it offers. @return It.
	[[nodiscard]] const std::shared_ptr<const Offer>& offer() const noexcept { return offer_; }

	std::int64_t used = 0;            ///< When it was last used: whoever holds it guards it.
	std::uint64_t turn = 0;           ///< Which use that was, of all conversations': guarded so too.
	std::function<void()> ended = {}; ///< What to call once it has ended: guarded so too.

private:
	/// The messages about one request, until its answer.
	struct Exchange {
		std::deque<std::string> waiting;           ///< Those not sent yet.
		std::shared_ptr<http::EventStream> stream; ///< Where they go, once there is one.
		bool over = false;                         ///< The answer is among them.
	};

	/// Sends a message of the server's. @param text It. @param about The request it belongs to, or null.
	void send(std::string_view text, const json& about);
	/// Sends one that belongs to no request. @param text It.
	void tell(std::string_view text);
	/// Gives a request's messages a stream. @param key The request. @param stream It.
	void attach(const std::string& key, const std::shared_ptr<http::EventStream>& stream);
	/// Begins to follow a resource, or stops. @param uri Its address. @param follow Which of the two.
	/// @throws mcp::ProtocolError If the server refuses.
	void follow(const std::string& uri, bool follow);

	std::shared_ptr<const Reach> reach_;           ///< The way to the server.
	std::shared_ptr<const Offer> offer_;           ///< See offer().
	std::shared_ptr<Whom> whom_;                   ///< Who it is with: `key` while a message is read.
	std::string session_;                          ///< See session().
	std::mutex reading_;                           ///< One message is read at a time.
	mutable std::mutex mutex_;                     ///< Guards the next five.
	std::map<std::string, Exchange> exchanges_;    ///< The requests not answered yet, by id.
	std::shared_ptr<http::EventStream> feed_;      ///< Where the rest goes, or null.
	std::deque<std::string> waiting_;              ///< What waits for a feed.
	std::map<std::string, std::uint64_t> watches_; ///< The resources followed, and their watches.
	bool over_ = false;                            ///< It has ended.
	std::unique_ptr<mcp::Session> protocol_;       ///< What reads the messages.
};

} // namespace affresco::agents
