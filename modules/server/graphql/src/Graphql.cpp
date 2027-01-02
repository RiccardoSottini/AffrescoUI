/// @file
/// The routes of the GraphQL binding (Graphql.hpp).

#include "affresco/graphql/Graphql.hpp"

#include "Library.hpp"
#include "Subscription.hpp"
#include "Uses.hpp"
#include "Way.hpp"
#include "Wire.hpp"

#include <affresco/api/Reading.hpp>
#include <affresco/core/Sha256.hpp>

#include <algorithm>
#include <chrono>
#include <optional>
#include <utility>

namespace affresco::graphql {

namespace {

using server::RefusalKind;

/// Who asks, and as what.
struct Asker {
	api::Caller caller; ///< Who.
	Reader reader;      ///< Whose schema they have.
};

/// What the routes of one program share. Thread-safe.
class Graph {
public:
	/// Takes them. @param program The program. @param options What the binding was handed.
	Graph(const std::shared_ptr<const server::Program>& program, GraphqlOptions options)
	    : program_(program), way_(std::make_shared<const Way>(options.api)), options_(std::move(options)),
	      library_(program), ledger_(options_.ledger ? options_.ledger : openLedger({})), uses_(ledger_) {
		if(!options_.clock)
			options_.clock = [] {
				const auto now = std::chrono::system_clock::now().time_since_epoch();
				return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
			};
		const json permissions = program->server().options.value("permissions", json::object());
		if(permissions.is_object() && permissions.contains("reviewers") && permissions["reviewers"].is_array())
			for(const json& role : permissions["reviewers"])
				if(role.is_string()) reviewers_.push_back(role.get<std::string>());
	}

	/// The cookies a route reads. @return They.
	[[nodiscard]] std::vector<std::string> cookies() const { return way_->cookies(); }

	/// Answers `POST /graphql` and `GET /graphql`. @param call The request. @return The answer.
	[[nodiscard]] http::Answer answer(const http::Call& call) {
		const auto who = whoAsks(call);
		if(const auto* refusal = std::get_if<server::Refusal>(&who)) return refusedAnswer(*refusal);
		const auto& asker = std::get<Asker>(who);
		const auto accept = call.headers.find("accept");
		const Form form = formOf(accept == call.headers.end() ? std::string_view() : std::string_view(accept->second));
		if(form == Form::None)
			return untriedAnswer(406, {wrong(RefusalKind::Shape,
			                                 "An answer is application/graphql-response+json, or an event "
			                                 "stream: text/event-stream.",
			                                 "Accept")});
		auto read = readRequest(call);
		if(const auto* unread = std::get_if<Unread>(&read)) return untriedAnswer(unread->status, {unread->error});
		auto found = document(asker, std::get<Wanted>(read));
		if(auto* refused = std::get_if<http::Answer>(&found)) return std::move(*refused);
		const auto& prepared = std::get<std::shared_ptr<const Prepared>>(found);
		return tried(call, asker, std::get<Wanted>(read), prepared, form);
	}

	/// Answers `GET /graphql/schema`. @param call The request. @return The answer.
	[[nodiscard]] http::Answer schema(const http::Call& call) const {
		const auto who = whoAsks(call);
		if(const auto* refusal = std::get_if<server::Refusal>(&who)) return refusedAnswer(*refusal);
		http::Answer answer =
		    http::textAnswer(200, "text/plain; charset=utf-8", write(*library_.schema(std::get<Asker>(who).reader)));
		answer.tag = '"' + sha256::hex(*answer.body).substr(0, 16) + '"';
		return answer;
	}

	/// Answers `POST /graphql/operations`. @param call The request. @return The answer.
	[[nodiscard]] http::Answer registers(const http::Call& call) {
		const auto who = way_->whoSent(call);
		if(const auto* refusal = std::get_if<server::Refusal>(&who)) return refusedAnswer(*refusal);
		const server::Viewer& viewer = std::get<api::Caller>(who).viewer;
		if(!viewer.agent.empty() || !viewer.whole || !viewer.hasOneOf(reviewers_))
			return refusedAnswer({.kind = RefusalKind::Rule,
			                      .message = "Operations are registered by those who review this server.",
			                      .at = "",
			                      .rule = "reviewers"});
		const auto read = readRequest(call);
		if(const auto* unread = std::get_if<Unread>(&read)) return untriedAnswer(unread->status, {unread->error});
		const std::string role = http::queryField(call.query, "role").value_or(roleOf(viewer));
		return registers(std::get<Wanted>(read), role, viewer.id);
	}

private:
	/// The role somebody asks as when they don't say. @param viewer Who. @return The first of theirs that the program
	/// has, or "".
	[[nodiscard]] std::string roleOf(const server::Viewer& viewer) const {
		const auto& roles = program_->roles();
		const auto first =
		    std::ranges::find_if(viewer.roles, [&](const std::string& role) { return roles.contains(role); });
		return first == viewer.roles.end() ? std::string() : *first;
	}
	/// Who sent a request, and as what. @param call It. @return They, or why they aren't answered.
	[[nodiscard]] std::variant<Asker, server::Refusal> whoAsks(const http::Call& call) const {
		auto who = way_->whoSent(call);
		if(auto* refusal = std::get_if<server::Refusal>(&who)) return std::move(*refusal);
		auto& caller = std::get<api::Caller>(who);
		const std::string role = http::queryField(call.query, "role").value_or(roleOf(caller.viewer));
		if(!std::ranges::contains(caller.viewer.roles, role) || !program_->roles().contains(role))
			return server::Refusal{
			    .kind = RefusalKind::Missing, .message = "There is no schema for this role.", .at = "role"};
		const bool agent = !caller.viewer.agent.empty();
		return Asker{.caller = std::move(caller), .reader = {.role = role, .agent = agent}};
	}
	/// The document a request asks, if it may. @param asker Who. @param wanted What.
	/// @return It, or the answer that refuses it.
	[[nodiscard]] std::variant<std::shared_ptr<const Prepared>, http::Answer> document(const Asker& asker,
	                                                                                   const Wanted& wanted) {
		std::string text = wanted.text;
		const std::optional<Registered> known = ledger_->find(asker.reader.role, wanted.hash);
		if(known) text = known->text;
		const server::Refusal unknown{
		    .kind = RefusalKind::Missing,
		    .message = "This server answers registered operations only, and this one isn't. Whoever reviews the server "
		               "registers it.",
		    .at = "documentId"};
		if(!known && (text.empty() || (!options_.open && text.size() > Limits::bytes))) return refusedAnswer(unknown);
		// What nobody registered isn't kept read: whoever asks it can't make the server forget what others ask
		auto made = known || options_.open ? library_.document(asker.reader, text, wanted.hash)
		                                   : prepare(text, library_.schema(asker.reader));
		const auto* errors = std::get_if<std::vector<Error>>(&made);
		if(!known && !options_.open) { // what the schema is may always be asked
			const Prepared* prepared = errors ? nullptr : std::get<std::shared_ptr<const Prepared>>(made).get();
			const bool describes =
			    prepared && std::ranges::all_of(prepared->document.operations,
				                                [&](const Operation& one) { return prepared->describes(one); });
			if(!describes) return refusedAnswer(unknown);
		}
		if(errors) return untriedAnswer(statusOf(*errors), *errors);
		return std::get<std::shared_ptr<const Prepared>>(std::move(made));
	}
	/// The status of a document that can't be asked. @param errors What is wrong. @return 400 for one that can't be
	/// read, 422 for one the schema can't answer.
	[[nodiscard]] static int statusOf(const std::vector<Error>& errors) {
		return errors.front().unreadable ? 400 : 422;
	}
	/// Answers a document. @param call The request. @param asker Who. @param wanted What came with it.
	/// @param prepared The document. @param form How the answer is wanted. @return The answer.
	[[nodiscard]] http::Answer tried(const http::Call& call, const Asker& asker, const Wanted& wanted,
	                                 const std::shared_ptr<const Prepared>& prepared, Form form) {
		const Operation* operation = prepared->operation(wanted.operation);
		if(operation && operation->kind == Operation::Kind::Mutation && call.method != "POST") {
			http::Answer answer = untriedAnswer(405, {wrong(RefusalKind::Shape, "A mutation is sent with POST.", "")});
			answer.headers.push_back({.name = "Allow", .value = "POST"});
			return answer;
		}
		Asked asked{.operation = wanted.operation, .variables = wanted.variables, .trace = api::traceOf(call)};
		if(const auto key = call.headers.find("idempotency-key"); key != call.headers.end()) asked.key = key->second;
		std::shared_ptr<Execution> execution;
		try {
			execution = std::make_shared<Execution>(prepared, asked);
		} catch(const Untried& untried) {
			return untriedAnswer(422, {untried.error()});
		}
		uses_.count(prepared->parts, asker.reader.role, asker.caller.viewer.id, options_.clock());
		if(execution->kind() == Operation::Kind::Subscription) {
			if(form == Form::Events || call.wantsEvents) return subscribed(way_, asker.caller, execution);
			return untriedAnswer(406, {wrong(RefusalKind::Shape,
			                                 "A subscription is answered as an event stream: "
			                                 "Accept: text/event-stream.",
			                                 "Accept")});
		}
		if(execution->asks()) {
			const server::Answer done = way_->ask([&](server::Server& server) -> server::Answer {
				execution->ask(server, asker.caller.viewer);
				return server::Result{};
			});
			if(const auto* refusal = std::get_if<server::Refusal>(&done)) return refusedAnswer(*refusal);
		}
		const Response response = execution->answer();
		return form == Form::Events ? toldOnce(response) : answerOf(response, form);
	}
	/// Registers an operation. @param wanted It. @param role The role it is for. @param by Who registers it.
	/// @return The answer.
	[[nodiscard]] http::Answer registers(const Wanted& wanted, const std::string& role, const std::string& by) {
		if(!program_->roles().contains(role))
			return refusedAnswer({.kind = RefusalKind::Missing, .message = "There is no such role.", .at = "role"});
		if(wanted.text.empty())
			return untriedAnswer(422, {wrong(RefusalKind::Shape, "Give the operation's text.", "query")});
		const auto made = library_.document({.role = role}, wanted.text, wanted.hash);
		if(const auto* errors = std::get_if<std::vector<Error>>(&made))
			return untriedAnswer(statusOf(*errors), *errors);
		if(!ledger_->keep({.hash = wanted.hash, .role = role, .text = wanted.text, .by = by, .at = options_.clock()}))
			return refusedAnswer(
			    {.kind = RefusalKind::Limit, .message = "Too many operations are registered.", .at = "query"});
		json operations = json::array();
		for(const Operation& one : std::get<std::shared_ptr<const Prepared>>(made)->document.operations)
			operations.push_back(one.name);
		const json body = {
		    {"documentId", "sha256:" + wanted.hash}, {"role", role}, {"operations", std::move(operations)}};
		return http::textAnswer(200, "application/json", body.dump());
	}

	std::shared_ptr<const server::Program> program_; ///< The program.
	std::shared_ptr<const Way> way_;                 ///< The way to the server.
	GraphqlOptions options_;                         ///< What the binding was handed.
	Library library_;                                ///< The schemas and the documents.
	std::shared_ptr<Ledger> ledger_;                 ///< Registered operations and uses.
	Uses uses_;                                      ///< Counts uses.
	std::vector<std::string> reviewers_;             ///< The roles that may register.
};

} // namespace

void addGraphql(http::Router& router, const std::shared_ptr<const server::Program>& program, GraphqlOptions options) {
	std::string path = options.path;
	if(path.empty()) {
		const json serve = program->server().options.value("serve", json::object());
		path = serve.is_object() ? serve.value("graphql", "/graphql") : "/graphql";
	}
	const std::size_t bodyBytes = program->bounds().bodyKb * 1024;
	const auto graph = std::make_shared<Graph>(program, std::move(options));
	const auto add = [&](const char* method, const std::string& at, http::Handler handler) {
		http::Route route;
		route.method = method;
		route.path = path + at;
		route.headers = {"authorization", "traceparent", "accept", "content-type", "idempotency-key"};
		route.cookies = graph->cookies();
		route.engine = true;
		route.bodyBytes = route.method == "POST" ? bodyBytes : 0;
		route.handler = std::move(handler);
		router.add(std::move(route));
	};
	add("POST", "", [graph](const http::Call& call) { return graph->answer(call); });
	add("GET", "", [graph](const http::Call& call) { return graph->answer(call); });
	add("GET", "/schema", [graph](const http::Call& call) { return graph->schema(call); });
	add("POST", "/operations", [graph](const http::Call& call) { return graph->registers(call); });
}

} // namespace affresco::graphql
