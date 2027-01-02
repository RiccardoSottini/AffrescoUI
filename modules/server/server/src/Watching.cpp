/// @file
/// Watches: which of them a write can change, what is told, and the topics (Runtime.hpp).

#include "Runtime.hpp"

#include <algorithm>
#include <utility>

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
	const auto gives = [&](const std::string& model) { // whether its records say who has a role
		return std::ranges::any_of(program->roles(), [&](const auto& role) { return role.second.from == model; });
	};
	const bool roles = written ? std::ranges::any_of(*written, [&](const auto& one) { return gives(one.first.first); })
	                           : std::ranges::any_of(*models, gives);
	if(roles || grantsMoved()) endGrants(roles);
	for(auto& [key, group] : groups) {
		const bool may =
		    written ? touches(group.looks, *written) : std::ranges::any_of(group.looks, [&](const Look& look) {
			    return std::ranges::contains(*models, look.model);
		    });
		if(may) group.due = true;
	}
	(void)tellDue();
}

bool Server::Impl::tellDue() {
	constexpr std::int64_t turn = 50'000; // microseconds: all there is to tell, of most servers
	const std::int64_t end = later && environment.stopwatch ? environment.stopwatch() + turn : 0;
	std::vector<std::string> keys;
	for(const auto& [key, group] : groups)
		if(group.due) keys.push_back(key);
	for(std::size_t i = 0; i < keys.size(); ++i) {
		if(groups.contains(keys[i])) (void)askAgain(keys[i]);
		if(end != 0 && i + 1 < keys.size() && environment.stopwatch() > end) return true;
	}
	return false;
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
	group.due = false;
	Session run = begun(group.viewer, "");
	if(run.ended) // whoever it was asked as is gone: it is asked as one of those who watch still
		for(const auto& [id, watch] : watches) {
			if(watch.group != key) continue;
			run = begun(watch.viewer, "");
			if(run.ended) continue;
			group.viewer = watch.viewer;
			break;
		}
	run.knows = group.request.knows;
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

bool Server::Impl::hears(const Viewer& viewer, const std::string& topic) {
	const Definition* definition = program->find("deftopic", topic);
	if(!definition) return false;
	const Session who = begun(viewer, "");
	return !who.ended && who.allows("read") &&
	       who.viewer.hasOneOf(definition->options["who"].get<std::vector<std::string>>());
}

bool Server::Impl::grantsMoved() const {
	return environment.grants &&
	       (environment.grants->endings() != endings || (nextEnd != 0 && nextEnd <= environment.clock()));
}

void Server::Impl::endGrants(bool roles) {
	if(!environment.grants) return;
	endings = environment.grants->endings();
	nextEnd = 0;
	std::vector<std::function<void(const Change&)>> told;
	std::erase_if(watches, [&](const auto& entry) {
		const Watch& watch = entry.second;
		if(watch.viewer.grant.empty()) return false;
		const auto standing = environment.grants->standing(watch.viewer.grant, environment.clock());
		const auto gives = [&] {
			const std::vector<std::string>& now = rolesNow(watch.viewer);
			return std::ranges::all_of(watch.viewer.roles,
			                           [&](const std::string& role) { return std::ranges::contains(now, role); });
		};
		if(standing && standing->fits(*program) && (!roles || gives())) {
			if(standing->until != 0) nextEnd = nextEnd == 0 ? standing->until : std::min(nextEnd, standing->until);
			return false;
		}
		told.push_back(watch.told);
		const auto group = groups.find(watch.group);
		countWatches(group == groups.end() ? watch.topic : group->second.request.name, -1);
		if(group != groups.end() && --group->second.watches == 0) groups.erase(group);
		return true;
	});
	Change change;
	change.number = ++lastChange;
	change.version = records().version();
	change.ended = Refusal{.kind = RefusalKind::SignIn, .message = "What let you in has ended."};
	for(const auto& tell : told) tell(change);
}

void Server::Impl::checkWatched(const Viewer& viewer) const {
	constexpr std::size_t connections = 4; // so many, each watching all it may, and no two the same
	const auto theirs =
	    std::ranges::count_if(groups, [&](const auto& group) { return group.second.viewer.id == viewer.id; });
	if(static_cast<std::size_t>(theirs) >= connections * program->bounds().watches)
		refuse(RefusalKind::Limit, "You watch as many different things as you may.");
}

void Server::Impl::joinGroup(const Request& request, const Viewer& viewer, Watch& watch, Result& result) {
	Session& run = *session;
	json names = json::object(); // viewers alike in all the program reads of them are given the same answer
	for(const std::string& name : program->viewerNames()) names[name] = run.viewerJson.value(name, json());
	// It is read whole, or by a server whose program isn't seen here
	if(names.contains("*") || environment.outside) names = run.viewerJson;
	std::vector<std::string> roles = run.viewer.roles;
	std::ranges::sort(roles);
	json same = {request.name,
	             request.node,
	             request.with,
	             tidyPull(request.pull),
	             roles,
	             names,
	             run.viewer.agent.empty(),
	             request.knows ? json(*request.knows) : json()}; // what a caller holds decides what it is given
	if(run.standing) same.push_back(run.standing->narrows());
	for(const Holder& holder : run.holders) same.push_back(holder.roles);
	watch.group = same.dump();
	auto group = groups.find(watch.group);
	if(group != groups.end() && group->second.due) { // the answer kept is from before a write
		(void)askAgain(watch.group);
		group = groups.find(watch.group);
	}
	if(group == groups.end()) checkWatched(viewer);
	// A middleware may answer otherwise from one moment to the next, so it is asked each time
	if(group == groups.end() || !program->middleware().empty()) {
		Request asked = request;
		asked.verb = Verb::Watch;
		result.value = read(asked);
		if(group == groups.end())
			groups.emplace(watch.group, Group{viewer, std::move(asked), result.value, std::move(run.looks), 0});
	} else {
		result.value = group->second.value;
	}
	++groups.at(watch.group).watches;
	if(request.since == result.version) {
		result.value = nullptr;
		result.again = true;
	}
}

Answer Server::watch(const Viewer& viewer, const Request& request, const std::string& connection,
                     std::function<void(const Change&)> told, std::uint64_t& id) {
	Impl& impl = *impl_;
	if(impl.environment.beside && Beside::names(request.name))
		return impl.environment.beside->watch(*this, viewer, request, connection, std::move(told), id);
	const lisp::Interpreter::Transient region(*impl.interpreter);
	Session run = impl.begun(viewer, request.trace);
	run.binding = request.binding;
	run.knows = request.knows;
	const Impl::Entered entered(impl, run);
	return impl.answered(run, "watch " + request.name, "", [&] {
		impl.checkCall(viewer, request);
		if(!run.allows("read")) refuseMissing("query");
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
			impl.joinGroup(request, viewer, watch, result);
		}
		if(run.standing && run.standing->until != 0)
			impl.nextEnd = impl.nextEnd == 0 ? run.standing->until : std::min(impl.nextEnd, run.standing->until);
		id = ++impl.lastWatch;
		impl.watches.emplace(id, std::move(watch));
		impl.countWatches(request.name, 1);
		return result;
	});
}

void Server::unwatch(std::uint64_t id) {
	const auto found = impl_->watches.find(id);
	if(found == impl_->watches.end()) {
		if(impl_->environment.beside) impl_->environment.beside->unwatch(id);
		return;
	}
	const auto group = impl_->groups.find(found->second.group);
	impl_->countWatches(group == impl_->groups.end() ? found->second.topic : group->second.request.name, -1);
	if(group != impl_->groups.end() && --group->second.watches == 0) impl_->groups.erase(group);
	impl_->watches.erase(found);
}

void Server::endGrants() {
	if(!impl_->grantsMoved()) return;
	const lisp::Interpreter::Transient region(*impl_->interpreter);
	impl_->endGrants(false);
	if(impl_->environment.beside) impl_->environment.beside->moved(*this);
}

void Server::tellLater() noexcept { impl_->later = true; }

bool Server::tellMore() {
	const lisp::Interpreter::Transient region(*impl_->interpreter);
	return impl_->tellDue();
}

void Server::leave(const std::string& connection) {
	std::vector<std::uint64_t> ids;
	for(const auto& [id, watch] : impl_->watches)
		if(watch.connection == connection) ids.push_back(id);
	for(const std::uint64_t id : ids) unwatch(id);
	if(impl_->environment.beside) impl_->environment.beside->leave(connection);
}

void Server::wrote(const std::vector<std::string>& models) {
	const lisp::Interpreter::Transient region(*impl_->interpreter);
	impl_->rolesKnown.clear(); // what was written may be who has which role
	impl_->endGrants(true);
	impl_->tellWatches(nullptr, &models);
	if(impl_->environment.beside) impl_->environment.beside->moved(*this);
}

void Server::wroteRecords(const std::vector<WrittenElsewhere>& records) {
	const lisp::Interpreter::Transient region(*impl_->interpreter);
	std::map<RecordName, Written> written;
	for(const WrittenElsewhere& one : records) // several writes of one record: from before the first to after the last
		written.try_emplace({one.model, one.id}, Written{.was = one.was, .it = nullptr}).first->second.it = one.it;
	impl_->rolesKnown.clear(); // what was written may be who has which role
	impl_->endGrants(true);
	impl_->tellWatches(&written, nullptr);
	if(impl_->environment.beside) impl_->environment.beside->moved(*this);
}

std::optional<Refusal> Server::publish(const std::string& topic, json event) {
	const Impl& impl = *impl_;
	const Definition* definition = impl.program->find("deftopic", topic);
	if(!definition) return Refusal{.kind = RefusalKind::Failed, .message = "There is no topic \"" + topic + "\"."};
	if(std::optional<Refusal> wrong = checkShape(impl.program->typed(*definition, "fields"), event, topic))
		return wrong;
	data::Message message;
	message.kind = "topic";
	message.name = topic;
	message.id = impl.environment.ids();
	message.body = std::move(event);
	message.time = impl.environment.clock();
	message.due = message.time;
	Records& store = impl.records();
	store.begin();
	try {
		(void)store.commit({.command = topic, .commit = impl.program->commit()}, {message});
	} catch(...) {
		store.rollback();
		throw;
	}
	if(impl.environment.observer) impl.environment.observer->queued();
	return std::nullopt;
}

void Server::tell(const std::string& topic, const json& event, const std::string& id) {
	Impl& impl = *impl_;
	const lisp::Interpreter::Transient region(*impl.interpreter);
	if(impl.grantsMoved()) impl.endGrants(false);
	Change change;
	change.number = ++impl.lastChange;
	change.version = impl.records().version();
	change.value = event;
	for(const auto& [number, watch] : impl.watches)
		if(watch.topic == topic && impl.isFor(watch.viewer, topic, event)) watch.told(change);
	if(impl.environment.beside) impl.environment.beside->told(*this, topic, event, id);
}

bool Server::Impl::isFor(const Viewer& viewer, const std::string& topic, const json& event) {
	const Condition* when = program->topicWhen(topic);
	Session run = begun(viewer, "");
	run.facts = {{"it", event}};
	const Entered entered(*this, run);
	Facts facts;
	facts.it = &event;
	facts.run = [&](const Expression& code) {
		const json value = this->run(code.function, {});
		return !value.is_null() && value != false;
	};
	const auto passes = [&](const json& who) {
		facts.viewer = &who;
		return !when || holds(*when, facts).value_or(false);
	};
	const Answer heard = answered(run, "tell " + topic, "", [&] {
		const bool all = passes(run.viewerJson) &&
		                 std::ranges::all_of(run.holders, [&](const Holder& one) { return passes(one.viewer); });
		return Result{.value = all};
	});
	const auto* result = std::get_if<Result>(&heard);
	return result && result->value == true;
}

bool Server::hears(const Viewer& viewer, const std::string& topic, const json& event) {
	const lisp::Interpreter::Transient region(*impl_->interpreter);
	return impl_->hears(viewer, topic) && impl_->isFor(viewer, topic, event);
}

} // namespace affresco::server
