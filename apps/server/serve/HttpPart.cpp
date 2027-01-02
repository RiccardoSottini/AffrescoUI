/// @file
/// The bindings of a served program over HTTP (Serving.hpp): modules/server/api and modules/server/graphql, joined to
/// the server's home and its sign-in.

#include "Parts.hpp"

#include <affresco/api/Api.hpp>
#include <affresco/graphql/Graphql.hpp>
#include <affresco/graphql/Operations.hpp>
#include <affresco/signin/Routes.hpp>

#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

namespace affresco::serving {

namespace {

/// The event streams that end with who asked for them: their session, their token, or the role it gave.
class Streams {
public:
	/// Holds none yet. @param signIn Who is who.
	explicit Streams(std::shared_ptr<signin::SignIn> signIn) : signIn_(std::move(signIn)) {}

	/// Someone signed in, who may ask for a stream next. @param who Them. @return Their name for begin().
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

/// Finds out who sent a request. @param home Where the server is. @param signIn Who is who. @param call The request.
/// @return Them; nobody if it shows nothing.
std::variant<api::Caller, server::Refusal> callerOf(server::Home& home, signin::SignIn& signIn,
                                                    const http::Call& call) {
	const signin::Proof proof = signin::proofOf(call);
	if(proof.secret.empty()) return api::Caller{};
	api::Caller caller;
	const server::Answer answer = home.ask([&](server::Server& server) -> server::Answer {
		auto entered = signIn.enter(server, proof, call.client.address);
		if(auto* refusal = std::get_if<server::Refusal>(&entered)) return std::move(*refusal);
		const auto& who = std::get<signin::SignedIn>(entered);
		caller = {.viewer = who.viewer, .session = Streams::nameOf(who)};
		return server::Result{};
	});
	if(const auto* refusal = std::get_if<server::Refusal>(&answer)) return *refusal;
	return caller;
}

/// See httpBinding().
class HttpPart final : public Part {
public:
	void join(Running& running) override {
		const std::string path = pathOf(*running.program, "http");
		const std::string graph = pathOf(*running.program, "graphql");
		const bool routes = !path.empty() || !running.program->all("defroute").empty();
		if(!routes && graph.empty()) return;
		const auto streams = std::make_shared<Streams>(running.signIn);
		server::Home& home = running.home;
		running.signIn->whenEnded([&home, streams] {
			(void)home.post(
			    [streams](server::Server& server) { streams->look(server); }); // or tend() does, in a second
		});
		home.everyMoment([streams](server::Server& server) { streams->tend(server); });
		api::ApiOptions options;
		options.ask = [&home](std::function<server::Answer(server::Server&)> question) {
			return home.ask(std::move(question));
		};
		options.post = [&home](std::function<void(server::Server&)> job) { return home.post(std::move(job)); };
		options.signIn = [&home, signIn = running.signIn](const http::Call& call) {
			return callerOf(home, *signIn, call);
		};
		options.sessionCookie = std::string(signin::sessionCookie);
		options.streaming = [streams](const std::string& name, std::function<void()> end) {
			return streams->begin(name, std::move(end));
		};
		options.secret = running.infrastructure.secret;
		if(!graph.empty()) {
			graphql::GraphqlOptions asked{.api = options, .open = running.infrastructure.openGraphql};
			asked.ledger = graphql::openLedger(running.infrastructure.store);
			asked.clock = running.clock;
			graphql::addGraphql(running.routes, running.program, std::move(asked));
			running.bindings["graphql"] = graph;
		}
		if(!routes) return;
		api::addApi(running.routes, running.program, std::move(options));
		if(!path.empty()) running.bindings["http"] = path;
	}
};

} // namespace

std::unique_ptr<Part> httpBinding() { return std::make_unique<HttpPart>(); }

} // namespace affresco::serving
