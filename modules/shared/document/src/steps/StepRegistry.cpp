/// @file
/// format::StepRegistry: groups of steps, and the order the built-in ones are tried in.

#include "StepRegistry.hpp"

#include <stdexcept>
#include <utility>
#include <vector>

namespace affresco::format {

namespace {

/// The built-in steps, kept for those who only ask what one is.
/// @return Them.
const StepRegistry& steps() {
	static const std::shared_ptr<const StepRegistry> shared = builtInSteps();
	return *shared;
}

} // namespace

void StepRegistry::add(StepGroup group) {
	if(!group.run && !group.fromInterface)
		throw std::logic_error("AffrescoUI screen: the step group '" + group.name + "' has no runner");
	for(const StepType& step : group.steps)
		if(find(step.name))
			throw std::logic_error("AffrescoUI screen: the step '" + step.name + "' is registered twice");
	groups_.push_back(std::move(group));
	for(const StepType& step : groups_.back().steps)
		known_.emplace(step.name, Known{.type = &step, .position = known_.size()});
}

std::optional<bool> StepRegistry::run(const Running& step) const {
	for(const StepGroup& group : groups_) {
		if(!group.run) {
			for(const StepType& type : group.steps)
				if(step.step.contains(type.name))
					expect::fail(step.where,
					             "\"" + type.name + "\" needs the interface, which this program doesn't hold");
			continue;
		}
		if(const std::optional<bool> keepGoing = group.run(step)) return keepGoing;
	}
	return std::nullopt;
}

const StepType* StepRegistry::find(std::string_view name) const {
	const auto found = known_.find(name);
	return found == known_.end() ? nullptr : found->second.type;
}

const StepType* StepRegistry::in(const json& step) const {
	if(!step.is_object()) return nullptr;
	const Known* first = nullptr;
	for(auto entry = step.begin(); entry != step.end(); ++entry) {
		const auto found = known_.find(entry.key());
		if(found != known_.end() && (!first || found->second.position < first->position)) first = &found->second;
	}
	return first ? first->type : nullptr;
}

std::shared_ptr<const StepRegistry> builtInSteps() {
	static const std::shared_ptr<const StepRegistry> steps = [] {
		auto registry = std::make_shared<StepRegistry>();
		registerBuiltInSteps(*registry);
		return registry;
	}();
	return steps;
}

// The order steps are tried in: a step with the keys of two groups runs in the first
void registerBuiltInSteps(StepRegistry& registry) {
	registerStateSteps(registry);
	registerFlowSteps(registry);
	registerOutsideSteps(registry);
	registerServiceSteps(registry);
	registerAuthSteps(registry);
	registerAssistantSteps(registry);
	registerInterfaceSteps(registry, {"attach", "pick", "speech", "folder", "file", "export"});
	registerReviewSteps(registry);
	registerRunSteps(registry);
	registerInterfaceSteps(registry, {"navigation", "view", "editor", "keys"});
	registerTimeSteps(registry);
	registerOtherSteps(registry);
	registerInterfaceSteps(registry, {"scene", "image", "audio", "terminal"});
	registerDataSteps(registry);
	registerInterfaceSteps(registry, {"windows", "portal"});
	registerProgramSteps(registry);
}

const StepType* stepNamed(std::string_view name) { return steps().find(name); }

const StepType* stepIn(const json& step) { return steps().in(step); }

bool isControlStep(std::string_view name) {
	const StepType* step = stepNamed(name);
	return step && step->control;
}

bool isRecordStep(std::string_view name) {
	const StepType* step = stepNamed(name);
	return step && step->records;
}

std::span<const std::string_view> recordSteps() {
	static const std::vector<std::string_view> names = [] {
		std::vector<std::string_view> found;
		for(const StepGroup& group : steps().groups())
			for(const StepType& step : group.steps)
				if(step.records) found.emplace_back(step.name);
		return found;
	}();
	return names;
}

} // namespace affresco::format
