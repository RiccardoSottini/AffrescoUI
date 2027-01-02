/// @file
/// A served app asked in words (Serving.hpp): modules/server/ask, joined to the server's home, its bindings and what
/// takes its proposals.

#include "Parts.hpp"

#include <affresco/api/Writing.hpp>
#include <affresco/ask/Asking.hpp>
#include <affresco/signin/Routes.hpp>

#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace affresco::serving {

namespace {

constexpr int mostWaiting =
    2; ///< The listener's threads that may wait for an answer at once: the others go on serving.
constexpr std::chrono::seconds longest{60}; ///< How long a change may take to be judged.

/// What the asking's threads need of the server, which the home's thread gives.
struct Reach {
	server::Home& home;                           ///< The server's thread.
	const Links& links;                           ///< What takes proposals.
	std::mutex mutex{};                           ///< Guards served.
	std::shared_ptr<telemetry::Program> served{}; ///< The program as telemetry serves it.
};

/// Offers a change through the verb `propose`, and waits for what it says. @param reach The server.
/// @param viewer Whose it is: an agent. @param revision It. @return The verb's answer.
json proposed(const std::shared_ptr<Reach>& reach, const server::Viewer& viewer, const json& revision) {
	const auto answer = std::make_shared<std::promise<json>>();
	const auto once = std::make_shared<std::once_flag>();
	std::future<json> said = answer->get_future();
	const bool left =
	    reach->home.post([reach = reach, viewer = viewer, revision = revision, answer, once](server::Server& server) {
		    const json message = {{"message", revision["message"]}, {"revision", {{"set", revision["set"]}}}};
		    const live::Other asked{.id = 0, .verb = "propose", .message = message};
		    reach->links.verbs.at("propose")(server, viewer, asked, [answer, once](const json& message) {
			    std::call_once(*once, [&] { answer->set_value(message); });
		    });
	    });
	if(left && said.wait_for(longest) == std::future_status::ready) return said.get();
	return {{"type", "refused"}, {"kind", "limit"}, {"message", "The server is busy."}};
}

/// An answer as a message of the live binding. @param id The caller's number. @param said The answer. @return It.
json messageOf(std::uint64_t id, const ask::Answered& said) {
	const auto* refusal = std::get_if<server::Refusal>(&said);
	json message = {{"type", refusal ? "refused" : "answer"}, {"id", id}};
	message.update(refusal ? refusal->toJson() : std::get<json>(said));
	return message;
}

/// `POST /api/ask`. It waits, or answers as an event stream when that is what is asked for.
class OverHttp {
public:
	/// It. @param asking Who answers. @param caller Says who sent a request. @param path Where the binding is.
	OverHttp(std::shared_ptr<ask::Asking> asking,
	         std::function<std::variant<api::Caller, server::Refusal>(const http::Call&)> caller, std::string path)
	    : asking_(std::move(asking)), caller_(std::move(caller)), path_(std::move(path)) {}

	/// Answers a request. @param call It. @return The answer.
	http::Answer operator()(const http::Call& call) const {
		const auto who = caller_(call);
		if(const auto* refusal = std::get_if<server::Refusal>(&who)) return refused(*refusal);
		const server::Viewer& viewer = std::get<api::Caller>(who).viewer;
		if(viewer.id.empty()) return refused({.kind = server::RefusalKind::SignIn, .message = "Sign in first."});
		json message;
		try {
			message = parseUntrusted(call.body);
		} catch(const std::exception&) {
			return refused({.kind = server::RefusalKind::Shape, .message = "The body is a JSON object."});
		}
		const auto question = ask::readQuestion(message);
		if(const auto* refusal = std::get_if<server::Refusal>(&question)) return refused(*refusal);
		const auto& asked = std::get<ask::Question>(question);
		return call.wantsEvents ? told(viewer, asked) : waited(viewer, asked);
	}

private:
	/// A refusal's answer. @param refusal It. @return The problem.
	[[nodiscard]] http::Answer refused(const server::Refusal& refusal) const {
		return api::refusedAnswer(refusal, path_);
	}
	/// Answers as an event stream of one event: `answer`, or `refused` with the problem. @param viewer Who asks.
	/// @param question What. @return The stream.
	[[nodiscard]] http::Answer told(const server::Viewer& viewer, const ask::Question& question) const {
		http::Answer answer;
		answer.type = "text/event-stream";
		answer.stream = [asking = asking_, viewer = viewer, question = question,
		                 path = path_](std::shared_ptr<http::EventStream> stream) {
			asking->ask(viewer, question, "http", [stream = std::move(stream), path](const ask::Answered& said) {
				const auto* refusal = std::get_if<server::Refusal>(&said);
				const json data = refusal ? api::problemOf(*refusal, path) : std::get<json>(said);
				(void)stream->send({.data = data.dump(-1, ' ', false, json::error_handler_t::replace),
				                    .name = refusal ? "refused" : "answer"});
				stream->close();
			});
			return http::StreamEvents{};
		};
		return answer;
	}
	/// Waits for the answer, on the listener's thread. @param viewer Who asks. @param question What. @return It.
	[[nodiscard]] http::Answer waited(const server::Viewer& viewer, const ask::Question& question) const {
		if(waiting_->fetch_add(1) >= mostWaiting) {
			waiting_->fetch_sub(1);
			server::Refusal busy{.kind = server::RefusalKind::Limit,
			                     .message =
			                         "Too many are asking now: try again in a moment, or ask for an event stream."};
			busy.later = true;
			return refused(busy);
		}
		const auto answer = std::make_shared<std::promise<ask::Answered>>();
		asking_->ask(viewer, question, "http", [answer](ask::Answered said) { answer->set_value(std::move(said)); });
		const ask::Answered said = answer->get_future().get(); // it always comes: Asking says one thing for each
		waiting_->fetch_sub(1);
		if(const auto* refusal = std::get_if<server::Refusal>(&said)) return refused(*refusal);
		return http::textAnswer(200, "application/json",
		                        std::get<json>(said).dump(-1, ' ', false, json::error_handler_t::replace));
	}

	std::shared_ptr<ask::Asking> asking_;                                                 ///< Who answers.
	std::function<std::variant<api::Caller, server::Refusal>(const http::Call&)> caller_; ///< Says who sent a request.
	std::string path_;                                                                    ///< Where the binding is.
	std::shared_ptr<std::atomic<int>> waiting_ = std::make_shared<std::atomic<int>>(0);   ///< How many wait().
};

/// See asking().
class AskingPart final : public Part {
public:
	void join(Running& running) override {
		const std::optional<ask::Terms> terms = ask::termsOf(*running.program);
		if(!terms) return;
		model_ = modelOf(running.infrastructure, *running.program);
		if(!model_) {
			running.telemetry.say(telemetry::Level::warn,
			                      "Nobody answers what people ask: the resource \"" + terms->resource +
			                          "\" gives no address. (model :url \"http://127.0.0.1:11434\") names one on this "
			                          "machine.",
			                      json::object(), running.program->commit());
			return;
		}
		where_ = &running.infrastructure;
		reach_ = std::make_shared<Reach>(running.home, running.links);
		watched_ = &running.watched;
		reach_->served = running.watched.served();
		asking_ = std::make_shared<ask::Asking>(running.program, optionsOf(running));
		caller_ = [&home = running.home, signIn = running.signIn, links = &running.links](const http::Call& call) {
			return callerOf(home, *signIn, *links, call);
		};
		running.links.verbs["ask"] = [asking = asking_](server::Server& /*server*/, const server::Viewer& viewer,
		                                                const live::Other& asked, const live::Reply& reply) {
			const auto question = ask::readQuestion(asked.message);
			if(const auto* refusal = std::get_if<server::Refusal>(&question))
				return reply(messageOf(asked.id, *refusal));
			asking->ask(viewer, std::get<ask::Question>(question), "live",
			            [reply, id = asked.id](const ask::Answered& said) { reply(messageOf(id, said)); });
		};
		routes(running.program, running.routes);
	}
	void routes(const std::shared_ptr<const server::Program>& program, http::Router& routes) override {
		if(!asking_) return;
		const std::string path = pathOf(*where_, *program, "http");
		if(path.empty()) return;
		http::Route route;
		route.method = "POST";
		route.path = path + "/ask";
		route.headers = {"authorization", "traceparent"};
		route.cookies = {std::string(signin::sessionCookie)};
		route.engine = true;
		route.handler = OverHttp(asking_, caller_, path);
		routes.add(std::move(route));
	}
	void resume(const std::shared_ptr<const server::Program>& program) override {
		if(!asking_) return;
		asking_->use(program);
		const std::scoped_lock lock(reach_->mutex);
		reach_->served = watched_->served();
	}
	void stopping() override {
		if(asking_) asking_->stop();
	}

private:
	/// What the asking is handed. @param running What is there. @return It.
	[[nodiscard]] ask::AskingOptions optionsOf(Running& running) const {
		ask::AskingOptions options;
		options.model = model_;
		options.price = running.infrastructure.modelPrice;
		options.ledger = ask::openLedger(running.infrastructure.store);
		running.links.own["asks"] = [ledger = options.ledger](const server::Program& /*program*/, const json& arguments,
		                                                      const server::Viewer& /*viewer*/) {
			json rows = json::array();
			for(const ask::Asked& asked :
			    ledger->all("", arguments.value("wanted", false), arguments.value("limit", std::size_t{50}))) {
				json row = asked.toJson();
				row["id"] = std::to_string(asked.number);
				rows.push_back(std::move(row));
			}
			return rows;
		};
		options.server = [reach = reach_](std::function<server::Answer(server::Server&)> question) {
			return reach->home.ask(std::move(question));
		};
		options.clock = running.clock;
		if(running.links.verbs.contains("propose") && running.infrastructure.mayChange())
			options.propose = [reach = reach_](const server::Viewer& viewer, const json& revision) {
				return proposed(reach, viewer, revision);
			};
		if(running.links.programAt)
			options.programAt = [reach = reach_](const std::string& commit) {
				std::optional<json> program;
				(void)reach->home.ask([&](server::Server& /*server*/) -> server::Answer {
					program = reach->links.programAt(commit);
					return server::Result{};
				});
				return program;
			};
		options.trace = tracesOf(running);
		options.telemetry = &running.telemetry;
		options.served = [reach = reach_] {
			const std::scoped_lock lock(reach->mutex);
			return reach->served;
		};
		return options;
	}

	std::shared_ptr<Reach> reach_;                                                        ///< The way to the server.
	std::shared_ptr<ask::Model> model_;                                                   ///< Who answers.
	const Infrastructure* where_ = nullptr;                                               ///< Where it runs.
	const server::Watched* watched_ = nullptr;                                            ///< Its calls, watched.
	std::shared_ptr<ask::Asking> asking_;                                                 ///< Who answers, or null.
	std::function<std::variant<api::Caller, server::Refusal>(const http::Call&)> caller_; ///< Says who sent a request.
};

} // namespace

std::function<std::optional<std::string>(const std::string&)> tracesOf(const Running& running) {
	return [table = running.table](const std::string& trace) {
		const std::vector<telemetry::CallText> calls = telemetry::readCalls(*table, {.trace = trace});
		return calls.empty() ? std::nullopt : std::optional(telemetry::traceText(calls));
	};
}

std::unique_ptr<Part> asking() { return std::make_unique<AskingPart>(); }

} // namespace affresco::serving
