/// @file
/// The live binding of a served program, and the parts a server has (Serving.hpp).

#include "Parts.hpp"

#include <affresco/live/Binding.hpp>

#include <optional>
#include <utility>

namespace affresco::serving {

namespace {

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
