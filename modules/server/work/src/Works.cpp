/// @file
/// The turns of work: what is due, whose it is, and what comes of a failure (Works.hpp).

#include "affresco/server/Works.hpp"

#include "Performing.hpp"
#include "Traces.hpp"

#include <affresco/data/Processes.hpp>
#include <affresco/server/Schedule.hpp>

#include <algorithm>
#include <exception>
#include <limits>
#include <ranges>
#include <utility>

namespace affresco::server {

/// What a Works holds.
struct Works::Impl {
	Server& server;                                        ///< The server.
	WorksOptions options;                                  ///< What it was handed.
	std::set<std::pair<std::string, std::string>> stopped; ///< The steps a fault has stopped at.
	std::set<std::string> ran;                             ///< See Works::ran().

	/// The program. @return It.
	[[nodiscard]] const Program& program() const { return server.program(); }
	/// Whether this process runs a worker, a workflow or a job. @param name It. @return true if so.
	[[nodiscard]] bool runs(const std::string& name) const { return !options.only || options.only->contains(name); }
	/// How it takes messages. @return The claim, its times and its holder not set.
	[[nodiscard]] data::Claim claim() const;
	/// Sees to the jobs that are due.
	void fireJobs() const;
	/// Delivers a message, taken. @param message It.
	void deliver(const data::Message& message);
	/// Takes an event to everyone who listens. @param message It.
	void spread(const data::Message& message) const;
	/// Runs the worker or the job a message is for. @param message It. @param definition Which, or nullptr if the
	/// program has it no more.
	void work(const data::Message& message, const Definition* definition);
	/// Goes on with a workflow. @param message It.
	void workflow(const data::Message& message);
	/// Takes a workflow's finished steps back, the last one first. @param message It. @param definition Which.
	void takeBack(const data::Message& message, const Definition& definition);
	/// Tries again later, or gives up. @param message It. @param tried The try that failed. @param most The most tries.
	/// @return Whether it gave up.
	bool failed(const data::Message& message, Performing& tried, std::int64_t most) const;
	/// Gives a message up, and says so. @param message It. @param why Why.
	void giveUp(const data::Message& message, const std::string& why) const;
	/// Says how long the queues are.
	void measure() const;
	/// The worker of a queue or a topic. @param from Which. @return They.
	[[nodiscard]] std::vector<const Definition*> workersOf(const std::string& from) const;
};

std::int64_t waitAfter(std::int64_t tries) noexcept {
	std::int64_t wait = Works::firstWaitMs;
	for(std::int64_t i = 1; i < tries && wait < Works::longestWaitMs; ++i) wait *= 4;
	return std::min(wait, Works::longestWaitMs);
}

data::Claim Works::Impl::claim() const {
	data::Claim claim;
	if(options.workers) claim.kinds = {"queue", "topic", "heard", "workflow"};
	if(options.jobs) claim.kinds.emplace_back("job");
	for(const Definition* resource : program().all("defresource")) // one nobody reads keeps its messages
		if(resource->options.value("is", "") == "queue" &&
		   std::ranges::none_of(workersOf(resource->name), [&](const Definition* one) { return runs(one->name); }))
			claim.except.push_back(resource->name);
	for(const char* kind : {"defworker", "defworkflow", "defjob"}) // other processes do these
		for(const Definition* one : program().all(kind))
			if(!runs(one->name)) claim.except.push_back(one->name);
	return claim;
}

std::vector<const Definition*> Works::Impl::workersOf(const std::string& from) const {
	std::vector<const Definition*> workers = program().all("defworker");
	std::erase_if(workers, [&](const Definition* worker) { return worker->options.value("from", "") != from; });
	return workers;
}

void Works::Impl::fireJobs() const {
	const std::int64_t now = options.clock();
	for(const Definition* job : program().all("defjob")) {
		const std::optional<Schedule> schedule = runs(job->name) ? scheduleOf(*job) : std::nullopt;
		if(!schedule) continue; // another process's, or the check refuses such a program
		const std::int64_t due = dueBefore(*schedule, now);
		const std::optional<std::int64_t> last = data::lastDue(*options.store, job->name);
		if(last && *last >= due) continue;
		data::Message message;
		message.kind = "job";
		message.name = job->name;
		message.id = job->name + "@" + telemetry::timeText(due * 1000000, true);
		message.order = job->name; // one that takes longer than its period isn't run beside itself
		message.body = {{"due", due}};
		message.time = now;
		message.due = now;
		// A job seen for the first time waits for its next due time. After a stop, the latest due time is seen to,
		// late, and those before it aren't.
		data::fire(*options.store, job->name, due, last ? &message : nullptr);
	}
}

void Works::Impl::deliver(const data::Message& message) {
	if(message.kind == "topic") return spread(message);
	if(message.kind == "workflow") return workflow(message);
	if(message.kind == "queue") {
		const std::vector<const Definition*> workers = workersOf(message.name);
		return work(message, workers.empty() ? nullptr : workers.front());
	}
	work(message, program().find(message.kind == "job" ? "defjob" : "defworker", message.name));
}

void Works::Impl::spread(const data::Message& message) const {
	const Program& now = program();
	try {
		for(int times = options.faults.deliverTwice ? 2 : 1; times > 0; --times) {
			if(options.bus) options.bus(eventOf(now, message, options.source));
			else server.tell(message.name, message.body, message.id);
		}
	} catch(const std::exception&) { // the bus: it is told again, for as long as it takes
		data::postpone(*options.store, message, "The bus didn't take it.",
		               options.clock() + waitAfter(message.tries + 1));
		return;
	}
	std::string order;
	for(const Definition* resource : now.all("defresource")) {
		if(resource->options.value("is", "") != "bus" || !message.body.is_object()) continue;
		const auto by = message.body.find(resource->options.value("orderBy", ""));
		if(by != message.body.end()) order = by->dump();
	}
	std::vector<std::string> listeners;
	for(const Definition* worker : workersOf(message.name)) listeners.push_back(worker->name);
	data::fanOut(*options.store, message, listeners, order);
}

void Works::Impl::work(const data::Message& message, const Definition* definition) {
	if(!definition) return giveUp(message, "The program has nothing called " + message.name + " to do it any more.");
	ran.insert(definition->name);
	for(int times = options.faults.deliverTwice ? 2 : 1; times > 0; --times) {
		Performing tried({server, options, message, *definition, stopped});
		if(tried.run()) continue;
		if(!tried.lost()) failed(message, tried, definition->options.value("tries", defaultTries));
		return;
	}
	data::delivered(*options.store, message);
}

bool Works::Impl::failed(const data::Message& message, Performing& tried, std::int64_t most) const {
	const std::int64_t tries = tried.before() + 1;
	if(tries < most) {
		tried.ends(telemetry::Outcome::failed);
		data::postpone(*options.store, message, tried.why(), options.clock() + waitAfter(tries));
		return false;
	}
	tried.ends(message.kind == "workflow" ? telemetry::Outcome::failed : telemetry::Outcome::setAside);
	giveUp(message, tried.why());
	return true;
}

void Works::Impl::giveUp(const data::Message& message, const std::string& why) const {
	if(!data::giveUp(*options.store, message, why) || !options.telemetry) return;
	options.telemetry->say(telemetry::Level::warn, "A message was set aside.",
	                       {{"kind", message.kind}, {"name", message.name}, {"id", message.id}}, program().commit());
}

void Works::Impl::workflow(const data::Message& message) {
	const Definition* definition = program().find("defworkflow", message.name);
	if(!definition) return giveUp(message, "The program has nothing called " + message.name + " to do it any more.");
	const std::vector<std::string> steps = program().steps(*definition);
	for(const data::FinishedStep& step : data::stepsOf(*options.store, message.id))
		if(!std::ranges::contains(steps, step.name))
			return giveUp(message, "Its finished step " + step.name + " isn't in the program any more.");
	ran.insert(definition->name);
	if(!message.back.empty()) return takeBack(message, *definition);
	for(int times = options.faults.deliverTwice ? 2 : 1; times > 0; --times) {
		Performing tried({server, options, message, *definition, stopped});
		if(tried.run()) continue;
		if(tried.lost()) return;
		if(tried.stopped()) { // as if the process had died: the next turn starts it again from the top
			data::putBack(*options.store, message);
			return;
		}
		if(tried.again() && tried.before() + 1 < defaultTries) {
			failed(message, tried, defaultTries);
			return;
		}
		tried.ends(telemetry::Outcome::failed);
		const std::string why =
		    tried.why() + (tried.again() ? " It may have been done all the same: no answer said so." : "");
		if(data::stepsOf(*options.store, message.id).empty()) giveUp(message, why);
		else data::turnBack(*options.store, message, why);
		return;
	}
	data::delivered(*options.store, message);
}

void Works::Impl::takeBack(const data::Message& message, const Definition& definition) {
	const std::vector<data::FinishedStep> steps = data::stepsOf(*options.store, message.id);
	for(const data::FinishedStep& step : std::views::reverse(steps)) {
		for(int times = options.faults.deliverTwice ? 2 : 1; times > 0; --times) {
			Performing tried({server, options, message, definition, stopped});
			if(tried.run(step.name)) continue;
			if(!tried.lost()) failed(message, tried, tried.again() ? defaultTries : 0);
			return;
		}
		if(!data::dropStep(*options.store, message, step.name)) return; // another process has it
	}
	giveUp(message, message.back + " What it had done was taken back.");
}

void Works::Impl::measure() const {
	if(!options.program) return;
	for(const Definition* resource : program().all("defresource")) {
		if(resource->options.value("is", "") != "queue") continue;
		const data::QueueLength length = data::lengthOf(*options.store, resource->name);
		options.program->queued(options.program->vocabulary().find(telemetry::Sort::queue, resource->name),
		                        length.messages,
		                        length.oldest.transform([](std::int64_t oldest) { return oldest * 1000000; }));
	}
}

Works::Works(Server& server, WorksOptions options)
    : impl_(std::make_unique<Impl>(Impl{server, std::move(options), {}, {}})) {
	for(const Definition* resource : server.program().all("defresource"))
		if(resource->options.value("is", "") == "bus" && resource->options.contains("keep"))
			throw ProgramError({{true, ":keep: events aren't kept for listeners that start again later", resource->file,
			                     resource->line, resource->column, resource->name}});
}

Works::~Works() = default;

std::size_t Works::turn(std::size_t most) {
	if(impl_->options.jobs) impl_->fireJobs();
	data::Claim claim = impl_->claim();
	std::size_t taken = 0;
	for(; taken < most; ++taken) {
		claim.now = impl_->options.clock();
		claim.until = claim.now + impl_->options.leaseMs;
		claim.holder = data::holderOf(impl_->options.process, impl_->options.ids());
		const std::optional<data::Message> message = data::take(*impl_->options.store, claim);
		if(!message) break;
		impl_->deliver(*message);
	}
	impl_->measure();
	return taken;
}

std::optional<std::int64_t> Works::nextMessage() const { return data::nextDue(*impl_->options.store, impl_->claim()); }

std::optional<std::int64_t> Works::next() const {
	std::optional<std::int64_t> next = nextMessage();
	if(!impl_->options.jobs) return next;
	for(const Definition* job : impl_->program().all("defjob")) {
		const std::optional<Schedule> schedule = impl_->runs(job->name) ? scheduleOf(*job) : std::nullopt;
		if(!schedule) continue;
		const std::int64_t due = dueAfter(*schedule, impl_->options.clock());
		next = std::min(next.value_or(due), due);
	}
	return next;
}

std::vector<Flight> inFlight(data::Store& store, const Program& program) {
	std::vector<Flight> flights;
	for(const data::Message& message :
	    data::waiting(store, std::numeric_limits<std::int64_t>::max(), data::Limits::queryResults)) {
		if(message.kind != "workflow") continue;
		Flight flight{.id = message.id, .workflow = message.name, .finished = {}, .back = message.back};
		const Definition* definition = program.find("defworkflow", message.name);
		const std::vector<std::string> steps = definition ? program.steps(*definition) : std::vector<std::string>{};
		flight.goesOn = definition != nullptr;
		for(const data::FinishedStep& step : data::stepsOf(store, message.id)) {
			flight.finished.push_back(step.name);
			flight.goesOn = flight.goesOn && std::ranges::contains(steps, step.name);
		}
		flights.push_back(std::move(flight));
	}
	return flights;
}

std::vector<Flight> Works::inFlight(const Program& program) const {
	return server::inFlight(*impl_->options.store, program);
}

bool Works::sendAgain(std::int64_t sequence) {
	data::Store& store = *impl_->options.store;
	for(const data::Message& message : data::setAside(store, data::Limits::queryResults)) {
		if(message.sequence != sequence) continue;
		// What was taken back begins anew: under its old keys, another system would answer as if it still held
		const bool anew =
		    message.kind == "workflow" && !message.back.empty() && data::stepsOf(store, message.id).empty();
		return data::sendAgain(store, sequence, impl_->options.clock(), anew ? impl_->options.ids() : "");
	}
	return false;
}

const std::set<std::string>& Works::ran() const noexcept { return impl_->ran; }

} // namespace affresco::server
