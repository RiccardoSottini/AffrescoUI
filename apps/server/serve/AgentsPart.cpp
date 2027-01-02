/// @file
/// The MCP binding of a served program (Serving.hpp): modules/server/agents, joined to the server's home, its sign-in,
/// and what takes words and proposals.

#include "Parts.hpp"
#include "Standing.hpp"

#include <affresco/agents/Agents.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace affresco::serving {

namespace {

/// A verb of the links, for the binding: called on the home's thread, wherever it is asked. @param running What is
/// there.
/// @param name The verb. @return It, or nothing if nobody takes it.
agents::Verb verbOf(Running& running, const std::string& name) {
	const auto found = running.links.verbs.find(name);
	if(found == running.links.verbs.end()) return {};
	return [&home = running.home, verb = found->second, name = name](const server::Viewer& viewer, const json& message,
	                                                                 const std::function<void(const json&)>& reply) {
		const bool left = home.post(
		    [verb = verb, name = name, viewer = viewer, message = message, reply = reply](server::Server& server) {
			    verb(server, viewer, live::Other{.id = 0, .verb = name, .message = message}, reply);
		    });
		if(!left)
			reply({{"type", "refused"}, {"kind", "limit"}, {"message", "The server is busy: ask again in a moment."}});
	};
}

/// See agentsBinding().
class AgentsPart final : public Part {
public:
	AgentsPart() = default;
	~AgentsPart() override { stopping(); }
	AgentsPart(const AgentsPart&) = delete;
	AgentsPart& operator=(const AgentsPart&) = delete;
	AgentsPart(AgentsPart&&) = delete;
	AgentsPart& operator=(AgentsPart&&) = delete;
	void join(Running& running) override {
		where_ = &running.infrastructure;
		const std::string path = pathOf(*where_, *running.program, "mcp");
		if(path.empty()) return;
		const auto standing = std::make_shared<Standing>(running.signIn);
		server::Home& home = running.home;
		running.signIn->whenEnded(
		    [&home, standing] { (void)home.post([standing](server::Server& server) { standing->look(server); }); });
		agents_ = std::make_shared<agents::Agents>(running.program, optionsOf(running, standing));
		home.everyMoment([standing, agents = agents_](server::Server& server) {
			standing->tend(server);
			agents->tidy();
		});
		look_ = [&home, standing] { (void)home.post([standing](server::Server& server) { standing->look(server); }); };
		routes(running.program, running.routes);
		running.bindings["mcp"] = path;
	}
	void routes(const std::shared_ptr<const server::Program>& program, http::Router& routes) override {
		if(!agents_) return;
		const std::string path = pathOf(*where_, *program, "mcp");
		if(!path.empty()) agents::addTo(routes, path, agents_, program->bounds().bodyKb * 1024);
	}
	void resume(const std::shared_ptr<const server::Program>& program) override {
		if(!agents_) return;
		agents_->use(program);
		look_(); // whoever lost a role goes
	}
	void stopping() final {
		if(agents_) agents_->stop();
	}

private:
	/// What the binding is handed. @param running What is there. @param standing Ends a conversation with its sign-in.
	/// @return It.
	static agents::AgentsOptions optionsOf(Running& running, const std::shared_ptr<Standing>& standing) {
		server::Home& home = running.home;
		agents::AgentsOptions options;
		options.ask = [&home](std::function<server::Answer(server::Server&)> question) {
			return home.ask(std::move(question));
		};
		options.post = [&home](std::function<void(server::Server&)> job) { return home.post(std::move(job)); };
		options.signIn = [&home, signIn = running.signIn, links = &running.links](
		                     const http::Call& call) -> std::variant<agents::Caller, server::Refusal> {
			auto who = callerOf(home, *signIn, *links, call);
			if(auto* refusal = std::get_if<server::Refusal>(&who)) return std::move(*refusal);
			auto& caller = std::get<api::Caller>(who);
			return agents::Caller{.viewer = std::move(caller.viewer), .session = std::move(caller.session)};
		};
		options.begins = [standing](const std::string& session, std::function<void()> end) {
			return standing->begin(session, std::move(end));
		};
		options.asked = verbOf(running, "ask");
		if(running.infrastructure.mayChange()) options.proposed = verbOf(running, "propose");
		if(running.links.programAt)
			options.programAt = [&home, links = &running.links](const std::string& commit) {
				std::optional<json> program;
				(void)home.ask([&](server::Server& /*server*/) -> server::Answer {
					program = links->programAt(commit);
					return server::Result{};
				});
				return program;
			};
		options.trace = tracesOf(running);
		options.used = [&home, links = &running.links](const server::Viewer& viewer, const std::string& item) {
			(void)home.post([links, viewer = viewer, item = item](server::Server& /*server*/) {
				if(links->used) links->used(viewer, item);
			});
		};
		options.clock = running.clock;
		options.limits.messageBytes = running.program->bounds().bodyKb * 1024;
		return options;
	}

	std::shared_ptr<agents::Agents> agents_; ///< The conversations, or null.
	const Infrastructure* where_ = nullptr;  ///< Where it runs.
	std::function<void()> look_;             ///< Ends those whose sign-in no longer stands.
};

} // namespace

std::unique_ptr<Part> agentsBinding() { return std::make_unique<AgentsPart>(); }

} // namespace affresco::serving
