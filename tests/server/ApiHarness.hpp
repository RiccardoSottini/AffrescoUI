#pragma once

/// @file
/// The HTTP binding on the example's server, asked without a socket: a request goes through the listener's gate and
/// router as bytes would, and its answer is looked at as the binding made it.

#include "Osteria.hpp"

#include "Gate.hpp"

#include <affresco/api/Api.hpp>
#include <affresco/http/Router.hpp>
#include <affresco/http/Server.hpp>

#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace affresco::server::test {

/// Where a stream's events go in a test.
class HeardStream final : public http::EventStream {
public:
	/// Keeps an event. @param event It. @return Whether the stream goes on.
	bool send(const http::Event& event) override {
		if(over) return false;
		events.push_back(event);
		return true;
	}
	/// Ends it.
	void close() override { over = true; }
	/// Whether it goes on. @return true if so.
	[[nodiscard]] bool open() const override { return !over; }

	std::vector<http::Event> events; ///< What was told.
	bool over = false;               ///< Whether it was ended.
};

/// A stream under way.
struct Listening {
	std::shared_ptr<HeardStream> stream = std::make_shared<HeardStream>(); ///< Its events.
	http::StreamEvents events;                                             ///< What to call when it ends.
};

/// The example's server with its HTTP binding.
struct ApiRoom {
	/// Opens it. @param program The program. @param path Where it is served, or "" for what the program says.
	explicit ApiRoom(const std::shared_ptr<const Program>& program = osteria(), const std::string& path = "")
	    : room(program) {
		api::ApiOptions given = handIn();
		given.path = path;
		addApi(router, program, std::move(given));
	}
	/// What a binding is handed here. @return It.
	api::ApiOptions handIn() {
		api::ApiOptions given;
		given.ask = [this](const std::function<Answer(Server&)>& question) -> Answer {
			if(busy) return Refusal{.kind = RefusalKind::Limit, .message = "Too much waits here."};
			const std::scoped_lock lock(mutex);
			return room.said(question(room.server));
		};
		given.post = [this](const std::function<void(Server&)>& job) {
			const std::scoped_lock lock(mutex);
			job(room.server);
			return true;
		};
		given.signIn = [](const http::Call& call) { return whoIs(call); };
		given.sessionCookie = "sid";
		given.streaming = [this](const std::string& session, std::function<void()> end) -> std::function<void()> {
			ends.emplace_back(session, std::move(end));
			return [this] { ++ended; };
		};
		given.secret = [this](const std::string& name) -> std::optional<std::string> {
			return name == "paymentsKey" ? secret : std::nullopt;
		};
		return given;
	}
	/// Who a request is from: `Authorization: Bearer table-7`, or the session's cookie. @param call It. @return Them.
	static std::variant<api::Caller, Refusal> whoIs(const http::Call& call) {
		const auto header = call.headers.find("authorization");
		const auto cookie = call.cookies.find("sid");
		std::string token = cookie == call.cookies.end() ? "" : cookie->second;
		if(header != call.headers.end()) token = header->second.substr(std::string("Bearer ").size());
		if(token.empty()) return api::Caller{};
		if(token == "table-7") return api::Caller{.viewer = Room::guest(7), .session = "s7"};
		if(token == "table-8") return api::Caller{.viewer = Room::guest(8), .session = "s8"};
		if(token == "kitchen" || token == "owner") return api::Caller{.viewer = Room::staff(token), .session = token};
		return Refusal{.kind = RefusalKind::SignIn, .message = "This sign-in is over."};
	}
	/// Sends a request. @param method Its method. @param target Its path and query. @param headers Its headers, by
	/// lower-case name. @param body Its body. @return The answer.
	http::Answer send(const std::string& method, const std::string& target, std::vector<http::Header> headers = {},
	                  const std::string& body = "") const {
		http::Request request;
		request.method = method;
		const std::size_t mark = target.find('?');
		request.path = target.substr(0, mark);
		if(mark != std::string::npos) request.query = target.substr(mark + 1);
		request.host = "127.0.0.1:7420";
		request.headers = std::move(headers);
		request.body = body;
		http::Router::Match match = router.match(request.method, request.path);
		if(!match.route) return http::plainAnswer(match.allowed.empty() ? 404 : 405);
		const http::Call call = gate.callOf(request, match, {.address = "127.0.0.1", .secure = false});
		http::Answer answer = match.route->handler(call);
		const auto fault = http::answerFault(answer);
		REQUIRE_MESSAGE(!fault, fault.value_or(""));
		return answer;
	}
	/// Reads. @param who Whose token. @param target The path and query. @param headers More headers. @return The
	/// answer.
	http::Answer get(const std::string& who, const std::string& target, std::vector<http::Header> headers = {}) const {
		headers.push_back({.name = "authorization", .value = "Bearer " + who});
		return send("GET", target, std::move(headers));
	}
	/// Runs. @param who Whose token. @param target The path. @param body The arguments. @param key The key.
	/// @return The answer.
	http::Answer post(const std::string& who, const std::string& target, const json& body,
	                  const std::string& key) const {
		return send("POST", target,
		            {{.name = "authorization", .value = "Bearer " + who}, {.name = "idempotency-key", .value = key}},
		            body.dump());
	}
	/// Opens a stream. @param answer The answer that is one. @return It.
	static Listening listen(const http::Answer& answer) {
		REQUIRE(answer.status == 200);
		REQUIRE(static_cast<bool>(answer.stream));
		Listening made;
		made.events = answer.stream(made.stream);
		return made;
	}

	Room room;                                                          ///< The server.
	std::mutex mutex;                                                   ///< One at a time asks it.
	std::optional<std::string> secret = "the provider's key";           ///< The payment provider's, if it is set.
	bool busy = false;                                                  ///< Whether nothing is asked in time.
	std::vector<std::pair<std::string, std::function<void()>>> ends;    ///< What ends each stream, by session.
	int ended = 0;                                                      ///< How many streams said that they ended.
	http::Router router;                                                ///< The routes.
	http::Gate gate{http::ServerOptions{.sessionCookie = "sid"}, 7420}; ///< What a request goes through.
};

/// An answer's body. @param answer It. @return It as JSON.
inline json bodyOf(const http::Answer& answer) {
	REQUIRE(answer.body != nullptr);
	return json::parse(*answer.body);
}

} // namespace affresco::server::test
