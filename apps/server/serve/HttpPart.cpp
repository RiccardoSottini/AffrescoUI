/// @file
/// The bindings of a served program over HTTP (Serving.hpp): modules/server/api and modules/server/graphql, joined to
/// the server's home and its sign-in.

#include "Parts.hpp"
#include "Standing.hpp"

#include <affresco/api/Api.hpp>
#include <affresco/graphql/Graphql.hpp>
#include <affresco/graphql/Operations.hpp>
#include <affresco/signin/Routes.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

namespace affresco::serving {

namespace {

/// What a request asks for, as a contract names it. @param call The request. @return `queries.menu`, or "".
std::string itemOf(const http::Call& call) {
	const auto name = call.parameters.find("name");
	if(name == call.parameters.end()) return "";
	return (call.method == "POST" ? "commands." : "queries.") + name->second;
}

/// See httpBinding().
class HttpPart final : public Part {
public:
	void join(Running& running) override {
		const auto streams = std::make_shared<Standing>(running.signIn);
		server::Home& home = running.home;
		running.signIn->whenEnded([&home, streams] {
			(void)home.post(
			    [streams](server::Server& server) { streams->look(server); }); // or tend() does, in a second
		});
		home.everyMoment([streams](server::Server& server) { streams->tend(server); });
		options_ = [&home, streams, signIn = running.signIn, secret = running.infrastructure.secret,
		            links = &running.links] {
			api::ApiOptions options;
			options.ask = [&home](std::function<server::Answer(server::Server&)> question) {
				return home.ask(std::move(question));
			};
			options.post = [&home](std::function<void(server::Server&)> job) { return home.post(std::move(job)); };
			options.signIn = [&home, signIn, links](const http::Call& call) {
				return callerOf(home, *signIn, *links, call);
			};
			options.sessionCookie = std::string(signin::sessionCookie);
			options.streaming = [streams](const std::string& name, std::function<void()> end) {
				return streams->begin(name, std::move(end));
			};
			options.secret = secret;
			options.takesAsks = links->verbs.contains("ask");
			return options;
		};
		where_ = &running.infrastructure;
		openGraphql_ = running.infrastructure.openGraphql;
		clock_ = running.clock;
		if(!pathOf(running.infrastructure, *running.program, "graphql").empty())
			operations_ = graphql::openLedger(running.infrastructure.store);
		look_ = [&home, streams] { (void)home.post([streams](server::Server& server) { streams->look(server); }); };
		routes(running.program, running.routes);
		if(const std::string path = pathOf(running.infrastructure, *running.program, "http"); !path.empty())
			running.bindings["http"] = path;
		if(const std::string path = pathOf(running.infrastructure, *running.program, "graphql"); !path.empty())
			running.bindings["graphql"] = path;
	}
	void routes(const std::shared_ptr<const server::Program>& program, http::Router& routes) override {
		if(!options_) return;
		if(!pathOf(*where_, *program, "graphql").empty()) {
			graphql::GraphqlOptions asked{
			    .api = options_(), .ledger = operations_, .open = openGraphql_, .clock = clock_};
			graphql::addGraphql(routes, program, std::move(asked));
		}
		if(!pathOf(*where_, *program, "http").empty() ||
		   (answers(*where_, "http") && !program->all("defroute").empty()))
			api::addApi(routes, program, options_());
	}
	void resume(const std::shared_ptr<const server::Program>& /*program*/) override {
		if(look_) look_(); // whoever lost a role hears no more
	}

private:
	std::function<api::ApiOptions()> options_;    ///< What each program's binding is handed, once joined.
	std::shared_ptr<graphql::Ledger> operations_; ///< The GraphQL operations registered, from one program to the next.
	const Infrastructure* where_ = nullptr;       ///< Where it runs.
	bool openGraphql_ = false;                    ///< Whether a GraphQL operation nobody registered is answered.
	std::function<std::int64_t()> clock_;         ///< The time.
	std::function<void()> look_;                  ///< Ends the streams of those whose sign-in no longer stands.
};

} // namespace

std::variant<api::Caller, server::Refusal> callerOf(server::Home& home, signin::SignIn& signIn, const Links& links,
                                                    const http::Call& call) {
	const signin::Proof proof = signin::proofOf(call);
	if(proof.secret.empty()) return api::Caller{};
	api::Caller caller;
	const server::Answer answer = home.ask([&](server::Server& server) -> server::Answer {
		auto entered = signIn.enter(server, proof, call.client.address);
		if(auto* refusal = std::get_if<server::Refusal>(&entered)) return std::move(*refusal);
		const auto& who = std::get<signin::SignedIn>(entered);
		caller = {.viewer = who.viewer, .session = Standing::nameOf(who)};
		if(const std::string item = itemOf(call); links.used && !item.empty()) links.used(who.viewer, item);
		return server::Result{};
	});
	if(const auto* refusal = std::get_if<server::Refusal>(&answer)) return *refusal;
	return caller;
}

std::unique_ptr<Part> httpBinding() { return std::make_unique<HttpPart>(); }

} // namespace affresco::serving
