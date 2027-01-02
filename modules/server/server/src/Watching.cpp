/// @file
/// Watches: which of them a write can change, what is told, and the topics (Runtime.hpp).

#include "Runtime.hpp"

#include <algorithm>

namespace affresco::server {

namespace {

/// Whether writes can change what a watch looked at. @param looks What it looked at. @param written The writes.
/// @return false only if they surely can't.
bool touches(const std::vector<Look>& looks, const std::map<RecordName, Written>& written) {
	return std::ranges::any_of(looks, [&](const Look& look) {
		if(!look.id.empty()) return written.contains({look.model, look.id});
		return std::ranges::any_of(written, [&](const auto& change) {
			if(change.first.first != look.model) return false;
			const auto may = [&](const json& record) { return !record.is_null() && mayMatch(look.where, record); };
			return may(change.second.was) || may(change.second.it);
		});
	});
}

} // namespace

void Server::Impl::tellWatches(const std::map<RecordName, Written>* written, const std::vector<std::string>* models) {
	std::vector<std::string> keys;
	for(const auto& [key, group] : groups) {
		const bool may =
		    written ? touches(group.looks, *written) : std::ranges::any_of(group.looks, [&](const Look& look) {
			    return std::ranges::contains(*models, look.model);
		    });
		if(may) keys.push_back(key);
	}
	for(const std::string& key : keys) (void)askAgain(key);
}

void Server::Impl::endGroup(const std::string& key, const Refusal& why) {
	std::vector<std::function<void(const Change&)>> told;
	std::erase_if(watches, [&](const auto& entry) {
		if(entry.second.group != key) return false;
		told.push_back(entry.second.told);
		return true;
	});
	if(const auto group = groups.find(key); group != groups.end()) {
		countWatches(group->second.request.name, -static_cast<int>(told.size()));
		groups.erase(group);
	}
	Change change;
	change.number = ++lastChange;
	change.version = records().version();
	change.ended = why;
	for(const auto& tell : told) tell(change);
}

bool Server::Impl::askAgain(const std::string& key) {
	Group& group = groups.at(key);
	Session run = sessionFor(group.viewer, "");
	const Entered entered(*this, run);
	const Answer answer = answered(run, "watch " + group.request.name, "", [&] {
		Result result;
		result.version = records().version();
		result.value = read(group.request);
		group.looks = std::move(run.looks);
		run.said = tellGroup(key, group, result);
		return result;
	});
	if(const auto* refusal = std::get_if<Refusal>(&answer)) {
		Refusal why = *refusal;
		if(why.kind == RefusalKind::Missing) {
			why.kind = RefusalKind::Behind;
			why.message = "The server has changed: ask again.";
		}
		endGroup(key, why);
		return false;
	}
	return true;
}

json Server::Impl::tellGroup(const std::string& key, Group& group, const Result& result) {
	Change change;
	change.number = ++lastChange;
	change.version = result.version;
	change.patch = json::diff(group.value, result.value);
	if(change.patch.empty()) return json::object();
	group.value = result.value;
	for(const auto& [id, watch] : watches)
		if(watch.group == key) watch.told(change);
	if(!environment.observer) return json::object();
	return {{"watchers", group.watches}, {"bytes", change.patch.dump().size()}};
}

void Server::Impl::endTopics() {
	std::vector<std::function<void(const Change&)>> told;
	std::erase_if(watches, [&](const auto& entry) {
		if(entry.second.topic.empty() || hears(entry.second.viewer, entry.second.topic)) return false;
		told.push_back(entry.second.told);
		countWatches(entry.second.topic, -1);
		return true;
	});
	Change change;
	change.number = ++lastChange;
	change.version = records().version();
	change.ended = Refusal{.kind = RefusalKind::Behind, .message = "The server has changed: ask again."};
	for(const auto& tell : told) tell(change);
}

bool Server::Impl::hears(const Viewer& viewer, const std::string& topic) const {
	const Definition* definition = program->find("deftopic", topic);
	return definition && viewer.hasOneOf(definition->options["who"].get<std::vector<std::string>>());
}

Answer Server::watch(const Viewer& viewer, const Request& request, const std::string& connection,
                     std::function<void(const Change&)> told, std::uint64_t& id) {
	Impl& impl = *impl_;
	const lisp::Interpreter::Transient region(*impl.interpreter);
	Session run = impl.sessionFor(viewer, request.trace);
	run.binding = request.binding;
	const Impl::Entered entered(impl, run);
	return impl.answered(run, "watch " + request.name, "", [&] {
		impl.checkCall(viewer, request);
		const auto held = std::ranges::count_if(
		    impl.watches, [&](const auto& entry) { return entry.second.connection == connection; });
		if(static_cast<std::size_t>(held) >= impl.program->bounds().watches)
			refuse(RefusalKind::Limit, "This connection watches as much as it may.");
		Result result;
		result.version = impl.records().version();
		Watch watch{connection, "", "", viewer, std::move(told)};
		if(impl.program->find("deftopic", request.name)) {
			if(!impl.hears(viewer, request.name)) refuseMissing("query");
			watch.topic = request.name;
		} else {
			json names = json::object(); // viewers alike in all the program reads of them are given the same answer
			for(const std::string& name : impl.program->viewerNames()) names[name] = run.viewerJson.value(name, json());
			if(names.contains("*")) names = run.viewerJson; // it is read whole
			std::vector<std::string> roles = viewer.roles;
			std::ranges::sort(roles);
			watch.group =
			    json{request.name, request.node, request.with, request.pull, roles, names, viewer.agent.empty()}.dump();
			const auto group = impl.groups.find(watch.group);
			// A middleware may answer otherwise from one moment to the next, so it is asked each time
			if(group == impl.groups.end() || !impl.program->middleware().empty()) {
				Request asked = request;
				asked.verb = Verb::Watch;
				result.value = impl.read(asked);
				if(group == impl.groups.end())
					impl.groups.emplace(watch.group,
					                    Group{viewer, std::move(asked), result.value, std::move(run.looks), 0});
			} else {
				result.value = group->second.value;
			}
			++impl.groups.at(watch.group).watches;
			if(request.since == result.version) {
				result.value = nullptr;
				result.again = true;
			}
		}
		id = ++impl.lastWatch;
		impl.watches.emplace(id, std::move(watch));
		impl.countWatches(request.name, 1);
		return result;
	});
}

void Server::unwatch(std::uint64_t id) {
	const auto found = impl_->watches.find(id);
	if(found == impl_->watches.end()) return;
	const auto group = impl_->groups.find(found->second.group);
	impl_->countWatches(group == impl_->groups.end() ? found->second.topic : group->second.request.name, -1);
	if(group != impl_->groups.end() && --group->second.watches == 0) impl_->groups.erase(group);
	impl_->watches.erase(found);
}

void Server::leave(const std::string& connection) {
	std::vector<std::uint64_t> ids;
	for(const auto& [id, watch] : impl_->watches)
		if(watch.connection == connection) ids.push_back(id);
	for(const std::uint64_t id : ids) unwatch(id);
}

void Server::wrote(const std::vector<std::string>& models) {
	const lisp::Interpreter::Transient region(*impl_->interpreter);
	impl_->tellWatches(nullptr, &models);
}

void Server::tell(const std::string& topic, const json& event) {
	Impl& impl = *impl_;
	const lisp::Interpreter::Transient region(*impl.interpreter);
	const Condition* when = impl.program->topicWhen(topic);
	Change change;
	change.number = ++impl.lastChange;
	change.version = impl.records().version();
	change.value = event;
	for(const auto& [id, watch] : impl.watches) {
		if(watch.topic != topic) continue;
		Session run = impl.sessionFor(watch.viewer, "");
		run.facts = {{"it", event}};
		const Impl::Entered entered(impl, run);
		Facts facts;
		facts.it = &event;
		facts.viewer = &run.viewerJson;
		facts.run = [&](const Expression& code) {
			const json value = impl.run(code.function, {});
			return !value.is_null() && value != false;
		};
		const Answer heard = impl.answered(
		    run, "tell " + topic, "", [&] { return Result{.value = !when || holds(*when, facts).value_or(false)}; });
		const auto* result = std::get_if<Result>(&heard);
		if(result && result->value == true) watch.told(change);
	}
}

} // namespace affresco::server
