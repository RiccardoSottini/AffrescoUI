/// @file
/// The live binding of a served program, and the parts a server has (Serving.hpp).

#include "Parts.hpp"

#include <affresco/contract/Contract.hpp>
#include <affresco/live/Binding.hpp>

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace affresco::serving {

namespace {

/// The contracts of the program that runs, made once for each role however many clients ask: a job of the home's only.
struct Contracts {
	std::string commit;               ///< The program's.
	std::map<std::string, json> made; ///< By role.
};

/// Which of their roles a client asks the contract of. @param asked The message. @param program The program.
/// @param viewer Who asks. @return It, or "" if there is none for them.
std::string roleAsked(const json& asked, const server::Program& program, const server::Viewer& viewer) {
	const json role = asked.value("role", json());
	if(viewer.part || (!role.is_null() && !role.is_string())) return {}; // who holds a part of a role isn't given it
	for(const std::string& one : viewer.roles)
		if((role.is_null() || role == one) && program.roles().contains(one)) return one;
	return {};
}

/// Answers `contract`: what the program that runs offers a role of whoever asks. @return The verb.
live::Verb givesContract() {
	return [kept = std::make_shared<Contracts>()](server::Server& server, const server::Viewer& viewer,
	                                              const live::Other& asked, const live::Reply& reply) {
		const server::Program& program = server.program();
		const std::string role = roleAsked(asked.message, program, server.asNow(viewer));
		if(role.empty())
			return reply({{"type", "refused"},
			              {"id", asked.id},
			              {"kind", "missing"},
			              {"message", "There is no such contract for you."},
			              {"at", "role"}});
		if(kept->commit != program.commit()) *kept = {.commit = program.commit(), .made = {}};
		const auto [contract, added] = kept->made.try_emplace(role);
		if(added) contract->second = contract::toJson(contract::contractOf(program, role));
		reply({{"type", "contract"},
		       {"id", asked.id},
		       {"role", role},
		       {"commit", program.commit()},
		       {"contract", contract->second}});
	};
}

/// See liveBinding().
class LivePart final : public Part {
public:
	void join(Running& running) override {
		const std::string path = pathOf(running.infrastructure, *running.program, "live");
		if(path.empty()) return;
		live::Options options;
		options.path = path;
		options.messageKb = running.program->bounds().bodyKb;
		options.versions = running.links.versions;
		options.knowsUses = running.links.knowsUses;
		options.takesUses = running.links.takesUses;
		binding_.emplace(running.home, running.signIn, std::move(options));
		binding_->on("contract", givesContract());
		for(const auto& [verb, does] : running.links.verbs) binding_->on(verb, does);
		binding_->add(running.routes);
		running.links.tell = [this](const Written& written) { binding_->tell(written); };
		running.bindings["live"] = path;
	}
	void routes(const std::shared_ptr<const server::Program>& /*program*/, http::Router& routes) override {
		if(binding_) binding_->add(routes);
	}
	void resume(const std::shared_ptr<const server::Program>& /*program*/) override {
		if(binding_) binding_->look();
	}
	void stopping() override {
		if(binding_) binding_->moving();
	}

private:
	std::optional<live::Binding> binding_; ///< Once joined, if it is served.
};

} // namespace

bool answers(const Infrastructure& infrastructure, const std::string& name) {
	return !infrastructure.provided || infrastructure.provided->process.bindings.contains(name);
}

std::string pathOf(const Infrastructure& infrastructure, const server::Program& program, const std::string& name) {
	if(!answers(infrastructure, name)) return "";
	return program.server().options.value("serve", json::object()).value(name, "");
}

std::unique_ptr<Part> liveBinding() { return std::make_unique<LivePart>(); }

std::vector<std::unique_ptr<Part>> usualParts() {
	std::vector<std::unique_ptr<Part>> parts;
	parts.push_back(spacesBeside()); // it has a verb for the bindings
	parts.push_back(asking());
	parts.push_back(liveBinding());
	parts.push_back(httpBinding());
	parts.push_back(agentsBinding());
	parts.push_back(work());
	parts.push_back(objectives());
	return parts;
}

} // namespace affresco::serving
