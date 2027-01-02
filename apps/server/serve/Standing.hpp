#pragma once

/// @file
/// What lasts only as long as a sign-in stands: the event streams and the conversations of a served program's callers.

#include <affresco/core/Json.hpp>
#include <affresco/server/Server.hpp>
#include <affresco/signin/SignIn.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace affresco::serving {

/// The streams and the conversations that end with whoever they are for: with their session, their token, or the role
/// it gave.
class Standing {
public:
	/// Holds none yet. @param signIn Who is who.
	explicit Standing(std::shared_ptr<signin::SignIn> signIn) : signIn_(std::move(signIn)) {}

	/// Someone signed in, who may begin a stream next. @param who Them. @return Their name for begin().
	static std::string nameOf(const signin::SignedIn& who) {
		return json({{"id", who.viewer.id},
		             {"way", who.viewer.way},
		             {"roles", who.viewer.roles},
		             {"grant", who.grant},
		             {"place", who.place}})
		    .dump(-1, ' ', false, json::error_handler_t::replace);
	}
	/// A stream begins. @param name What nameOf() said of whoever asked. @param end Ends it.
	/// @return What to call once it has ended.
	std::function<void()> begin(const std::string& name, std::function<void()> end) {
		const json said = json::parse(name);
		Stream stream{.end = std::move(end)};
		stream.who.viewer.id = said["id"];
		stream.who.viewer.way = said["way"];
		stream.who.viewer.roles = said["roles"].get<std::vector<std::string>>();
		stream.who.grant = said["grant"];
		stream.who.place = said["place"];
		const std::scoped_lock lock(mutex_);
		const std::uint64_t number = ++last_;
		streams_.emplace(number, std::move(stream));
		return [this, number] {
			const std::scoped_lock held(mutex_);
			streams_.erase(number);
		};
	}
	/// Ends those whose sign-in no longer stands: from a job of the home. @param server The server.
	void look(server::Server& server) {
		std::vector<std::function<void()>> over;
		{
			const std::scoped_lock lock(mutex_);
			for(auto& [number, stream] : streams_)
				if(!signIn_->stands(server, stream.who)) over.push_back(stream.end);
		}
		for(const auto& end : over) end(); // it may call what begin() returned
	}
	/// Looks when a session ended somewhere, and every minute. Called each second or so. @param server The server.
	void tend(server::Server& server) {
		constexpr int minute = 60;
		const std::int64_t endings = signIn_->endings();
		if(endings == endings_ && ++turns_ < minute) return;
		endings_ = endings;
		turns_ = 0;
		look(server);
	}

private:
	/// One.
	struct Stream {
		signin::SignedIn who{};    ///< Who asked for it.
		std::function<void()> end; ///< Ends it.
	};
	std::shared_ptr<signin::SignIn> signIn_;  ///< See the constructor.
	std::mutex mutex_;                        ///< Guards the next two.
	std::map<std::uint64_t, Stream> streams_; ///< Those under way.
	std::uint64_t last_ = 0;                  ///< The last one's number.
	std::int64_t endings_ = 0;                ///< See tend(): the home's thread only.
	int turns_ = 0;                           ///< Since the last look: the home's thread only.
};

} // namespace affresco::serving
