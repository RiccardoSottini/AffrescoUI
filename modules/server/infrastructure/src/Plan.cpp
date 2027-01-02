/// @file
/// Comparing two revisions of an infrastructure (Plan.hpp).

#include "affresco/infrastructure/Plan.hpp"

#include <algorithm>
#include <iterator>
#include <set>

namespace affresco::infrastructure {

namespace {

/// What a revision's provider makes of it. @param revision It. @return The things; none if nothing is made for it.
std::vector<Thing> thingsOf(const Revision& revision) {
	const Adapter* writer = writerFor(revision.infrastructure);
	return writer ? writer->things(revision.infrastructure, revision.program) : std::vector<Thing>{};
}

/// Compares a thing with itself before. @param before It before. @param after It after. @return What happens, or
/// nothing in `differs`.
Step compared(const Thing& before, const Thing& after) {
	Step step{Change::Update, after.address, after.from, after.keepsRecords, {}};
	std::set<std::string> keys;
	for(const Thing* one : {&before, &after})
		for(const auto& [key, value] : one->body.items()) keys.insert(key);
	for(const std::string& key : keys) {
		if(before.body.value(key, json()) == after.body.value(key, json())) continue;
		step.differs.push_back("/" + key);
		if(std::ranges::contains(after.fixed, key)) step.change = Change::Replace;
	}
	return step;
}

/// Every right of every process. @param infrastructure The infrastructure. @return They.
std::set<Right> rightsOf(const Infrastructure& infrastructure) {
	std::set<Right> rights;
	for(const auto& [process, grant] : infrastructure.grants()) {
		for(const auto& [resource, what] : grant.resources)
			for(const std::string& one : what) rights.insert({process, resource, one});
		for(const std::string& secret : grant.secrets) rights.insert({process, "secret " + secret, "use"});
		for(const std::string& operation : grant.operations) rights.insert({process, operation, "call"});
	}
	return rights;
}

/// The promises of the resources. @param infrastructure The infrastructure. @return They, each kept.
std::vector<Promise> promisesOf(const Infrastructure& infrastructure) {
	std::vector<Promise> promises;
	for(const Resource& resource : infrastructure.resources()) {
		const Product* product = productFor(resource.product, adapterFor(infrastructure.provider()));
		for(const char* promise : {"orderBy", "dedupe", "delay", "keep"})
			if(resource.asks.contains(promise))
				promises.push_back({resource.name,
				                    std::string(":") + promise + " " +
				                        (resource.asks[promise].is_string() ? resource.asks[promise].get<std::string>()
				                                                            : resource.asks[promise].dump()),
				                    product ? std::string(product->sentence) : resource.product});
	}
	return promises;
}

/// The outputs whose value would differ: what they are read from is new, or made anew. @param before The revision
/// before, or nullptr. @param after The one after. @param steps What happens. @return Their names.
std::vector<std::string> outputsOf(const Revision* before, const Infrastructure& after,
                                   const std::vector<Step>& steps) {
	std::vector<std::string> changed;
	for(const Output& output : after.outputs()) {
		const auto touched = [&](const Step& step) {
			const bool anew = step.change == Change::Create || step.change == Change::Replace;
			return anew && (step.from == "/entries/" + output.from || step.from == "/resources/" + output.from);
		};
		bool differs = !before || std::ranges::any_of(steps, touched);
		if(before) {
			const auto was = std::ranges::find(before->infrastructure.outputs(), output.name, &Output::name);
			differs = differs || was == before->infrastructure.outputs().end() || was->from != output.from ||
			          was->value != output.value;
		}
		if(differs) changed.push_back(output.name);
	}
	return changed;
}

/// What it costs a month. No adapter knows its provider's prices, so none is guessed. @param after The revision.
/// @return It, in words.
std::string costOf(const Infrastructure& after) {
	const json limit = after.document()["limits"].value("cost", json());
	std::string said = "unknown: this build knows no prices";
	if(!limit.is_null())
		said += "; the limit is " + limit["month"].dump() + " " + limit["currency"].get<std::string>() + " a month";
	return said;
}

/// The mark of a change, as tools of this kind write it. @param change It. @return `+`, `~`, `!`, `=` or `-`.
char markOf(Change change) noexcept {
	switch(change) {
	case Change::Create:
		return '+';
	case Change::Update:
		return '~';
	case Change::Replace:
		return '!';
	case Change::Aside:
		return '=';
	case Change::Destroy:
		return '-';
	}
	return '?';
}

} // namespace

std::string_view nameOf(Change change) noexcept {
	switch(change) {
	case Change::Create:
		return "create";
	case Change::Update:
		return "change";
	case Change::Replace:
		return "replace";
	case Change::Aside:
		return "set aside";
	case Change::Destroy:
		return "destroy";
	}
	return "";
}

Plan planOf(const Revision* before, const Revision& after) {
	Plan plan;
	const std::vector<Thing> were = before ? thingsOf(*before) : std::vector<Thing>{};
	const std::vector<Thing> are = thingsOf(after);
	for(const Thing& thing : are) {
		const auto was = std::ranges::find(were, thing.address, &Thing::address);
		if(was == were.end()) plan.steps.push_back({Change::Create, thing.address, thing.from, thing.keepsRecords, {}});
		else if(Step step = compared(*was, thing); !step.differs.empty()) plan.steps.push_back(std::move(step));
	}
	for(const Thing& thing : were)
		if(!std::ranges::contains(are, thing.address, &Thing::address))
			plan.steps.push_back({thing.keepsRecords ? Change::Aside : Change::Destroy,
			                      thing.address,
			                      thing.from,
			                      thing.keepsRecords,
			                      {}});
	const std::set<Right> had = before ? rightsOf(before->infrastructure) : std::set<Right>{};
	const std::set<Right> has = rightsOf(after.infrastructure);
	std::ranges::set_difference(has, had, std::back_inserter(plan.gained));
	std::ranges::set_difference(had, has, std::back_inserter(plan.lost));
	plan.promises = promisesOf(after.infrastructure);
	plan.outputs = outputsOf(before, after.infrastructure, plan.steps);
	plan.cost = costOf(after.infrastructure);
	return plan;
}

std::map<std::string, std::string> filesOf(const Revision* before, const Revision& after) {
	const Adapter* writer = writerFor(after.infrastructure);
	if(!writer) return {};
	std::vector<std::string> aside;
	if(before && writerFor(before->infrastructure) == writer)
		for(const Step& step : planOf(before, after).steps)
			if(step.change == Change::Aside) aside.push_back(step.address);
	return writer->files(after.infrastructure, after.program, aside);
}

std::size_t Plan::count(Change change) const noexcept {
	return static_cast<std::size_t>(std::ranges::count(steps, change, &Step::change));
}

std::string Plan::text() const {
	std::string text;
	for(const Step& step : steps) {
		text += std::string(1, markOf(step.change)) + " " + std::string(nameOf(step.change)) + " " + step.address +
		        "  for " + step.from;
		for(const std::string& one : step.differs) text += (&one == &step.differs.front() ? ": " : ", ") + one;
		if(step.change == Change::Replace && step.keepsRecords)
			text += "\n    it keeps records, which nothing moves: the provider's tool refuses it until they are";
		text += '\n';
	}
	if(steps.empty()) text += "nothing would be made, changed or taken away\n";
	else
		text += "\n" + std::to_string(count(Change::Create)) + " to create, " + std::to_string(count(Change::Update)) +
		        " to change, " + std::to_string(count(Change::Replace)) + " to replace, " +
		        std::to_string(count(Change::Aside)) + " to set aside, " + std::to_string(count(Change::Destroy)) +
		        " to destroy\n";
	const auto rights = [&](const std::vector<Right>& some, const char* title) {
		if(!some.empty()) text += std::string("\n") + title + "\n";
		for(const Right& one : some) text += "  " + one.process + ": " + one.what + " " + one.on + "\n";
	};
	rights(gained, "Rights gained:");
	rights(lost, "Rights lost:");
	if(!promises.empty()) text += "\nPromises kept:\n";
	for(const Promise& one : promises) text += "  " + one.resource + " " + one.what + ": " + one.product + "\n";
	if(!outputs.empty()) text += "\nOutputs that would differ:\n";
	for(const std::string& one : outputs) text += "  " + one + "\n";
	return text + "\nCost a month: " + cost + "\n";
}

json Plan::toJson() const {
	json plan = {{"steps", json::array()},
	             {"rights", {{"gained", json::array()}, {"lost", json::array()}}},
	             {"promises", json::array()},
	             {"outputs", outputs},
	             {"cost", cost}};
	for(const Step& step : steps)
		plan["steps"].push_back({{"change", nameOf(step.change)},
		                         {"address", step.address},
		                         {"for", step.from},
		                         {"keepsRecords", step.keepsRecords},
		                         {"differs", step.differs}});
	for(const Right& one : gained)
		plan["rights"]["gained"].push_back({{"process", one.process}, {"on", one.on}, {"what", one.what}});
	for(const Right& one : lost)
		plan["rights"]["lost"].push_back({{"process", one.process}, {"on", one.on}, {"what", one.what}});
	for(const Promise& one : promises)
		plan["promises"].push_back({{"resource", one.resource}, {"promise", one.what}, {"keptBy", one.product}});
	return plan;
}

} // namespace affresco::infrastructure
