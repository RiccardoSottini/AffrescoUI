/// @file
/// How much one run, one viewer and one message may ask for (Runtime.hpp). What a caller may take of the thread that
/// serves everybody, whatever they ask, is the home's to say (Home.cpp).

#include "Runtime.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <utility>

namespace affresco::server {

namespace {

/// Whether a run ends at its time. What the program does by itself (a job, a worker, a workflow) has its own bounds,
/// but a route is called by whoever finds it. @param session The run. @return true if so.
bool isTimed(const Session& session) {
	return session.doing != Doing::Working || (session.call && session.call->definition->kind == "defroute");
}

} // namespace

Server::Impl::Entered::Entered(Impl& impl, Session& session)
    : impl_(impl), before_(impl.session), budget_(impl.interpreter->budget()), until_(impl.until) {
	impl_.session = &session;
	const Bounds& bounds = impl_.program->bounds();
	impl_.interpreter->setBudget({.operations = bounds.operations, .bytes = bounds.bytes});
	impl_.until = impl_.environment.stopwatch && isTimed(session) ? impl_.worked() + bounds.runMs * 1000 : 0;
}

std::int64_t Server::Impl::worked() const {
	return environment.stopwatch() - (environment.waited ? environment.waited() : 0);
}

Server::Impl::Entered::~Entered() {
	impl_.session = before_;
	impl_.interpreter->setBudget(budget_);
	impl_.until = until_;
}

void Server::Impl::checkTime() const {
	if(until != 0 && worked() > until) refuse(RefusalKind::Limit, "This takes more work than one call may.");
}

void Server::Impl::checkPace(const Viewer& viewer) {
	if(!environment.paced) return;
	constexpr std::int64_t minute = 60000;
	const std::int64_t now = environment.clock();
	const auto old = [&](std::deque<std::int64_t>& runs) {
		while(!runs.empty() && runs.front() <= now - minute) runs.pop_front();
		return runs.empty();
	};
	if(paces.size() > 10000) std::erase_if(paces, [&](auto& entry) { return old(entry.second); });
	std::deque<std::int64_t>& runs = paces[viewer.id];
	(void)old(runs);
	if(runs.size() >= program->bounds().runsPerMinute) {
		Refusal refusal{.kind = RefusalKind::Limit, .message = "Too many in a minute: wait a little."};
		refusal.later = true;
		throw Refused(std::move(refusal));
	}
	runs.push_back(now);
}

void Server::Impl::checkPull(const json& pull, const std::string& at) {
	if(!pull.is_array()) return; // pulled() says what is wrong with it
	std::set<std::string> followed;
	for(std::size_t i = 0; i < pull.size(); ++i) {
		if(!pull[i].is_object()) continue;
		const std::string place = at + "[" + std::to_string(i) + "]";
		for(const auto& [name, inner] : pull[i].items()) {
			if(!followed.insert(name).second)
				refuse(RefusalKind::Shape, "\"" + name + "\" is followed already: say all of it there.", place);
			checkPull(inner, place);
		}
	}
}

json Server::Impl::tidyPull(const json& pull) {
	if(!pull.is_array()) return pull;
	std::set<json> names;
	json further = json::object();
	for(const json& one : pull) {
		if(!one.is_object()) names.insert(one);
		else
			for(const auto& [name, inner] : one.items()) further[name] = tidyPull(inner);
	}
	json tidy = json::array();
	for(const json& name : names) tidy.push_back(name);
	tidy.push_back(std::move(further));
	return tidy;
}

} // namespace affresco::server
