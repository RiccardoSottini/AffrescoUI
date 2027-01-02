/// @file
/// Serves a program's own routes (Binding.hpp).

#include "Binding.hpp"
#include "affresco/api/Routes.hpp"
#include "affresco/api/Writing.hpp"

#include <affresco/core/Log.hpp>

#include <stdexcept>
#include <utility>

namespace affresco::api {

namespace {

using server::RefusalKind;

/// One route, held by the listener's.
class OwnRoute {
public:
	/// One. @param binding The binding. @param definition The `defroute`.
	OwnRoute(std::shared_ptr<const Binding> binding, const server::Definition& definition)
	    : binding_(std::move(binding)), name_(definition.name),
	      shape_(shapeOf(binding_->program(), definition, binding_->options().sessionCookie)) {}

	/// It for the listener, without its handler. @return It.
	[[nodiscard]] http::Route route() const {
		http::Route made;
		made.method = shape_.method;
		made.path = shape_.path;
		made.headers = {"traceparent"};
		for(const WireArgument& header : shape_.headers) made.headers.push_back(header.wire);
		for(const WireArgument& cookie : shape_.cookies) made.cookies.push_back(cookie.wire);
		if(shape_.verify) made.headers.push_back(shape_.verify->header);
		made.bodyBytes = shape_.bodyBytes;
		if(!shape_.isPublic) { // the engine reads who is signed in; the body is given nothing of it
			made.engine = true;
			made.headers.emplace_back("authorization");
			for(std::string& cookie : binding_->cookies()) made.cookies.push_back(std::move(cookie));
		}
		return made;
	}

	/// Answers. @param call The request. @return The answer.
	[[nodiscard]] http::Answer answer(const http::Call& call) const {
		if(const auto refusal = unverified(call)) return binding_->refused(*refusal);
		server::Viewer viewer;
		if(!shape_.isPublic) {
			const auto who = binding_->whoSent(call);
			if(const auto* refusal = std::get_if<server::Refusal>(&who)) return binding_->refused(*refusal);
			viewer = std::get<Caller>(who).viewer;
			if(viewer.id.empty())
				return binding_->refused({.kind = RefusalKind::SignIn, .message = "Sign in first.", .at = ""});
			if(!viewer.hasOneOf(shape_.roles)) return binding_->refused(missing());
		}
		Read<json> request = requestOf(call, shape_);
		if(const auto* refusal = std::get_if<server::Refusal>(&request)) return binding_->refused(*refusal);
		const server::Answer said = binding_->ask(
		    [&](server::Server& server) { return run(server, viewer, std::get<json>(request), traceOf(call)); });
		if(const auto* refusal = std::get_if<server::Refusal>(&said)) return binding_->refused(*refusal);
		return written(std::get<server::Result>(said).value);
	}

private:
	/// The refusal for a route that isn't there for whoever asks. @return It.
	static server::Refusal missing() {
		return {.kind = RefusalKind::Missing, .message = "There is nothing here for you.", .at = ""};
	}
	/// Runs the body. @param server The server. @param viewer Who is signed in. @param request What it is given.
	/// @param trace The trace. @return Its value, or the refusal.
	[[nodiscard]] server::Answer run(server::Server& server, const server::Viewer& viewer, const json& request,
	                                 const std::string& trace) const {
		const server::Definition* definition = server.program().find("defroute", name_);
		if(!definition) return missing(); // the program has changed since the request came
		// One that acts as a role is no part of somebody's rights: a grant's :may names commands, never a route
		const server::Viewer now = server.asNow(viewer);
		const bool acts = definition->options.contains("as");
		if(acts && !now.whole) return missing();
		server::WorkCall call;
		call.definition = definition;
		call.arguments.assign(definition->parameters.empty() ? 0 : 1, request);
		call.viewer = acts ? server::Server::acting(*definition, now.agent) : viewer;
		call.trace = trace;
		server::Work nothing;
		return server.perform(call, binding_->options().work ? *binding_->options().work : nothing);
	}
	/// Checks the caller's signature. @param call The request. @return Why it isn't let in, or std::nullopt.
	[[nodiscard]] std::optional<server::Refusal> unverified(const http::Call& call) const {
		if(!shape_.verify) return std::nullopt;
		const auto& secrets = binding_->options().secret;
		const std::optional<std::string> secret = secrets ? secrets(shape_.verify->secret) : std::nullopt;
		if(!secret || secret->empty()) {
			log(LogLevel::Error, "The route \"" + name_ + "\" refuses every call: the secret \"" +
			                         shape_.verify->secret + "\" isn't set.");
			return server::Refusal{
			    .kind = RefusalKind::Failed, .message = "This can't be checked now: try again later.", .at = ""};
		}
		if(isSigned(call, *shape_.verify, *secret)) return std::nullopt;
		return server::Refusal{
		    .kind = RefusalKind::SignIn, .message = "This isn't signed as it should be.", .at = shape_.verify->header};
	}
	/// Writes the body's value as an answer. @param value It. @return The answer.
	[[nodiscard]] http::Answer written(const json& value) const {
		try {
			return answerOf(value, shape_, binding_->options().sessionCookie);
		} catch(const std::exception& error) {
			log(LogLevel::Error, "The route \"" + name_ + "\": " + error.what());
			return binding_->refused(
			    {.kind = RefusalKind::Failed, .message = "Something went wrong here; it isn't your fault.", .at = ""});
		}
	}

	std::shared_ptr<const Binding> binding_; ///< The binding.
	std::string name_;                       ///< The route's name.
	RouteShape shape_;                       ///< What it declares.
};

} // namespace

void addOwnRoutes(http::Router& router, const std::shared_ptr<const Binding>& binding) {
	const std::string& api = binding->options().path;
	for(const server::Definition* definition : binding->program().all("defroute")) {
		auto own = std::make_shared<const OwnRoute>(binding, *definition);
		http::Route route = own->route();
		if(route.path == api || route.path.starts_with(api + "/"))
			throw std::invalid_argument("The route \"" + definition->name + "\" is under " + api +
			                            ", where the queries and the commands are: give it another path.");
		route.handler = [own = std::move(own)](const http::Call& call) { return own->answer(call); };
		router.add(std::move(route));
	}
}

} // namespace affresco::api
