/// @file
/// The series of one program: which there are, counting calls into them, and giving them out.

#include "Meter.hpp"

#include <algorithm>
#include <string_view>
#include <utility>

namespace affresco::telemetry {

namespace {

/// How a call may end, before the rules and middleware that may refuse it: done, failed, then each refusal but `none`
/// (`rule` for one that isn't named).
constexpr std::size_t plainEndings = 8;
constexpr std::size_t unnamedRule =
    1 + static_cast<std::size_t>(Refusal::rule); ///< The ending of a refusal by no name.

/// Whether calls of this kind are counted by role and binding. @param kind The kind. @return true if so.
bool isCall(Kind kind) noexcept { return answersCaller(kind) || kind == Kind::job; }

/// The outcomes a worker's, a step's or a connection's series are split by. @param kind The kind. @return Them.
std::vector<Outcome> endingsOf(Kind kind) {
	if(kind == Kind::step) return {Outcome::done, Outcome::failed, Outcome::takenBack};
	if(kind == Kind::connection) return {Outcome::done, Outcome::failed, Outcome::refused, Outcome::missing};
	return {};
}

/// The bindings a call may arrive on. @param vocabulary The program. @param kind Its kind. @return Them.
std::vector<Binding> bindingsOf(const Vocabulary& vocabulary, Kind kind) {
	std::vector<Binding> all{Binding::inside};
	if(kind != Kind::job) all.insert(all.end(), vocabulary.served().begin(), vocabulary.served().end());
	return all;
}

/// How many series the endings of a call make. @param vocabulary The program. @param kind Its kind.
/// @param definition Its definition. @return The number.
std::size_t callSeries(const Vocabulary& vocabulary, Kind kind, Definition definition) {
	const std::size_t roles = kind == Kind::job ? 1 : vocabulary.roles().size() + 1;
	return roles * bindingsOf(vocabulary, kind).size() * (plainEndings + vocabulary.refusers(definition).size());
}

/// Milliseconds from nanoseconds. @param nanos Nanoseconds. @return Milliseconds.
double milliseconds(std::int64_t nanos) noexcept { return static_cast<double>(nanos) / 1e6; }

/// Adds to a histogram that is made when it is first needed. @param histogram Where. @param value The value.
void addTo(std::unique_ptr<Histogram>& histogram, double value) {
	if(!histogram) histogram = std::make_unique<Histogram>();
	histogram->add(value);
}

/// Makes a series' point. @param metric What is measured. @param labels Its labels. @param value Its value.
/// @return The point.
Point pointOf(Metric metric, std::vector<std::pair<std::string_view, std::string>> labels, double value) {
	Point point;
	point.metric = metric;
	point.labels = std::move(labels);
	point.value = value;
	return point;
}

/// Splits a connection's operation, or a workflow's step, from its owner. @param vocabulary The program.
/// @param definition The definition. @param owner What the owner's label is called. @param own What its own is.
/// @return Both labels.
std::vector<std::pair<std::string_view, std::string>> owned(const Vocabulary& vocabulary, Definition definition,
                                                            std::string_view owner, std::string_view own) {
	const Named* const named = vocabulary.named(definition);
	if(!named) return {};
	return {{owner, named->owner}, {own, named->name}};
}

} // namespace

std::vector<Kind> measuredAs(Sort sort) {
	switch(sort) {
	case Sort::query:
		return {Kind::read, Kind::watch};
	case Sort::topic:
		return {Kind::watch};
	case Sort::command:
		return {Kind::run};
	case Sort::route:
		return {Kind::route};
	case Sort::job:
		return {Kind::job};
	case Sort::worker:
		return {Kind::worker};
	case Sort::step:
		return {Kind::step};
	case Sort::connection:
		return {Kind::connection};
	case Sort::model:
		return {Kind::model};
	case Sort::middleware:
	case Sort::rule:
	case Sort::store:
	case Sort::queue:
	case Sort::function:
		break;
	}
	return {};
}

SeriesCount seriesOf(const Vocabulary& vocabulary) {
	std::array<std::size_t, metrics> counts{};
	const auto add = [&counts](Metric metric, std::size_t many) { counts[static_cast<std::size_t>(metric)] += many; };
	const auto addCall = [&](Kind kind, Definition definition) {
		add(Metric::calls, callSeries(vocabulary, kind, definition));
		add(Metric::callDuration, 1);
		if(kind == Kind::watch) {
			add(Metric::watches, 1);
			add(Metric::watchPatch, 1);
		}
	};
	for(const Kind kind : {Kind::ask, Kind::propose, Kind::decide}) addCall(kind, {});
	for(const Definition definition : vocabulary.definitions()) {
		const Sort sort = vocabulary.named(definition)->sort;
		for(const Kind kind : measuredAs(sort)) {
			if(isCall(kind)) addCall(kind, definition);
			if(kind == Kind::worker) {
				add(Metric::callDuration, 1);
				add(Metric::workerTries, 1);
				add(Metric::workerSetAside, 1);
			}
			if(kind == Kind::step) add(Metric::workflowSteps, endingsOf(kind).size());
			if(kind == Kind::connection) {
				add(Metric::connectionCalls, endingsOf(kind).size());
				add(Metric::connectionDuration, 1);
			}
			if(kind == Kind::model) {
				add(Metric::modelTokens, vocabulary.roles().size() + 1);
				add(Metric::modelCost, vocabulary.roles().size() + 1);
			}
		}
		if(sort == Sort::queue) {
			add(Metric::queueWaiting, 1);
			add(Metric::queueOldest, 1);
		}
	}
	SeriesCount series;
	for(std::size_t at = 0; at < metrics; ++at) {
		if(counts[at] == 0) continue;
		series.metrics.emplace_back(static_cast<Metric>(at), counts[at]);
		series.total += counts[at];
	}
	return series;
}

Meter::Meter(std::shared_ptr<const Vocabulary> vocabulary, std::int64_t startNanos)
    : vocabulary_(std::move(vocabulary)), startNanos_(startNanos) {
	const auto add = [this](Kind kind, Definition definition) {
		Entry& entry = entries_.emplace_back();
		entry.kind = kind;
		entry.definition = definition;
	};
	for(const Kind kind : {Kind::ask, Kind::propose, Kind::decide}) add(kind, {});
	for(const Definition definition : vocabulary_->definitions()) {
		const Sort sort = vocabulary_->named(definition)->sort;
		for(const Kind kind : measuredAs(sort)) add(kind, definition);
		if(sort == Sort::queue) queues_.push_back({definition, 0, std::nullopt, 0});
	}
	// In the order find() searches: a definition's kinds together
	std::ranges::sort(entries_, {}, [](const Entry& entry) { return std::pair(entry.definition, entry.kind); });
}

Meter::Entry* Meter::find(Kind kind, Definition definition) {
	const auto found = std::ranges::lower_bound(entries_, std::pair(definition, kind), {}, [](const Entry& entry) {
		return std::pair(entry.definition, entry.kind);
	});
	if(found == entries_.end() || found->kind != kind || found->definition != definition) return nullptr;
	return &*found;
}

std::size_t Meter::endingOf(const Entry& entry, const CallRecord& record, Outcome outcome) const {
	std::size_t ending = 0;
	const std::vector<Definition>& refusers = vocabulary_->refusers(entry.definition);
	if(outcome == Outcome::failed) ending = 1;
	else if(outcome == Outcome::refused) {
		ending = record.refusal == Refusal::none ? unnamedRule : 1 + static_cast<std::size_t>(record.refusal);
		const auto by = std::ranges::find(refusers, record.refusedBy);
		if(ending == unnamedRule && by != refusers.end())
			ending = plainEndings + static_cast<std::size_t>(by - refusers.begin());
	}
	// As bindingsOf() lists them, without making the list: the server's own way, then those it answers on
	const std::vector<Binding>& served = vocabulary_->served();
	const std::size_t ways = entry.kind == Kind::job ? 1 : served.size() + 1;
	const auto binding = std::ranges::find(served, record.binding);
	const bool known = binding != served.end() && entry.kind != Kind::job;
	const std::size_t way = known ? static_cast<std::size_t>(binding - served.begin()) + 1 : 0;
	const std::size_t role = entry.kind == Kind::job ? 0 : std::min(record.role.place(), vocabulary_->roles().size());
	return (role * ways + way) * (plainEndings + refusers.size()) + ending;
}

void Meter::count(const CallRecord& record, std::int64_t unixNanos) {
	for(std::size_t at = 0; at < record.spans.size(); ++at) count(record, at, unixNanos);
}

void Meter::count(const CallRecord& record, std::size_t at, std::int64_t unixNanos) {
	const SpanRecord& span = record.spans[at];
	Entry* const entry = find(span.kind, span.definition);
	if(!entry) return;
	if(span.kind == Kind::watch && at != 0) { // watchers told of a write
		addTo(entry->patches, static_cast<double>(span.number(Count::bytes).value_or(0)));
		return;
	}
	const double took = milliseconds(std::max<std::int64_t>(0, span.duration));
	if(isCall(span.kind)) {
		if(at != 0) return; // only a call itself is counted as one
		if(entry->ended.empty()) entry->ended.resize(callSeries(*vocabulary_, entry->kind, entry->definition));
		++entry->ended[endingOf(*entry, record, span.outcome)];
	} else {
		if(entry->ended.empty()) entry->ended.resize(outcomes);
		++entry->ended[static_cast<std::size_t>(span.outcome)];
	}
	if(span.kind == Kind::model) {
		entry->tokens.resize(vocabulary_->roles().size() + 1);
		entry->costMicros.resize(vocabulary_->roles().size() + 1);
		const std::size_t role = std::min(record.role.place(), vocabulary_->roles().size());
		const auto spent = [&span](Count of) {
			return static_cast<std::uint64_t>(std::max<std::int64_t>(0, span.number(of).value_or(0)));
		};
		entry->tokens[role] += spent(Count::tokens);
		entry->costMicros[role] += spent(Count::costMicros);
	}
	addTo(entry->durations, took);
	if(!entry->stretches) entry->stretches = std::make_unique<Stretches>();
	entry->stretches->add(unixNanos, span.outcome, took);
}

void Meter::watching(Definition query, std::uint64_t watching) {
	if(Entry* const entry = find(Kind::watch, query)) entry->watching = watching;
}

void Meter::queued(Definition queue, std::uint64_t waiting, std::optional<std::int64_t> oldestNanos,
                   std::int64_t unixNanos) {
	const auto found = std::ranges::find(queues_, queue, &QueueState::queue);
	if(found != queues_.end()) *found = {queue, waiting, waiting == 0 ? std::nullopt : oldestNanos, unixNanos};
}

const Meter::QueueState* Meter::queue(std::string_view name) const {
	const auto found = std::ranges::find_if(queues_, [&](const QueueState& state) {
		return state.saidNanos != 0 && vocabulary_->name(state.queue) == name;
	});
	return found == queues_.end() ? nullptr : &*found;
}

void Meter::read(const Measure& measure, std::int64_t unixNanos, std::int64_t over, Tally& into) const {
	eachStretch([&](Kind kind, std::string_view name, const Stretches& stretches) {
		if(covers(measure, kind, name)) stretches.read(unixNanos, over, into);
	});
}

Snapshot Meter::snapshot(std::int64_t unixNanos) const {
	Snapshot snapshot;
	snapshot.server = vocabulary_->server();
	snapshot.commit = vocabulary_->commit();
	snapshot.startNanos = startNanos_;
	snapshot.unixNanos = unixNanos;
	for(const Entry& entry : entries_) addPoints(entry, snapshot);
	for(const QueueState& state : queues_) {
		if(state.saidNanos == 0) continue;
		const std::vector<std::pair<std::string_view, std::string>> labels = {
		    {"queue", std::string(vocabulary_->name(state.queue))}};
		const double waited = state.oldestNanos ? static_cast<double>(unixNanos - *state.oldestNanos) / 1e9 : 0;
		snapshot.points.push_back(pointOf(Metric::queueWaiting, labels, static_cast<double>(state.waiting)));
		snapshot.points.push_back(pointOf(Metric::queueOldest, labels, std::max(0.0, waited)));
	}
	return snapshot;
}

void Meter::addPoints(const Entry& entry, Snapshot& snapshot) const {
	const std::string name(vocabulary_->name(entry.definition));
	if(!entry.ended.empty() && isCall(entry.kind)) addCalls(entry, snapshot);
	if(!entry.ended.empty() && !isCall(entry.kind)) addWork(entry, snapshot);
	if(entry.durations && entry.kind != Kind::step && entry.kind != Kind::model) {
		const bool connection = entry.kind == Kind::connection;
		Point point = pointOf(connection ? Metric::connectionDuration : Metric::callDuration, {}, 0);
		if(connection) point.labels = owned(*vocabulary_, entry.definition, "connection", "operation");
		else {
			point.labels.emplace_back("verb", word(entry.kind));
			if(entry.definition) point.labels.emplace_back("definition", name);
		}
		point.histogram = *entry.durations;
		snapshot.points.push_back(std::move(point));
	}
	if(entry.kind != Kind::watch) return;
	if(entry.watching != 0 || entry.durations)
		snapshot.points.push_back(pointOf(Metric::watches, {{"query", name}}, static_cast<double>(entry.watching)));
	if(entry.patches) {
		snapshot.points.push_back(pointOf(Metric::watchPatch, {{"query", name}}, 0));
		snapshot.points.back().histogram = *entry.patches;
	}
}

void Meter::addCalls(const Entry& entry, Snapshot& snapshot) const {
	const std::vector<Binding> arriving = bindingsOf(*vocabulary_, entry.kind);
	const std::vector<Definition>& refusers = vocabulary_->refusers(entry.definition);
	const std::size_t endings = plainEndings + refusers.size();
	for(std::size_t at = 0; at < entry.ended.size(); ++at) {
		if(entry.ended[at] == 0) continue;
		const std::size_t ending = at % endings;
		const std::size_t way = at / endings % arriving.size();
		const std::size_t role = at / endings / arriving.size();
		Point point =
		    pointOf(Metric::calls, {{"verb", std::string(word(entry.kind))}}, static_cast<double>(entry.ended[at]));
		if(entry.definition) point.labels.emplace_back("definition", vocabulary_->name(entry.definition));
		if(role != 0) point.labels.emplace_back("role", vocabulary_->roles()[role - 1]);
		point.labels.emplace_back("binding", word(arriving[way]));
		point.labels.emplace_back("outcome", ending == 0 ? "done" : ending == 1 ? "failed" : "refused");
		if(ending > 1) {
			const Refusal why = ending < plainEndings ? static_cast<Refusal>(ending - 1) : Refusal::rule;
			point.labels.emplace_back("kind", word(why));
		}
		if(ending >= plainEndings)
			point.labels.emplace_back("rule", vocabulary_->name(refusers[ending - plainEndings]));
		snapshot.points.push_back(std::move(point));
	}
}

void Meter::addWork(const Entry& entry, Snapshot& snapshot) const {
	const std::string name(vocabulary_->name(entry.definition));
	const auto ended = [&entry](Outcome outcome) {
		return static_cast<double>(entry.ended[static_cast<std::size_t>(outcome)]);
	};
	if(entry.kind == Kind::worker) {
		double tries = 0;
		for(const std::uint64_t many : entry.ended) tries += static_cast<double>(many);
		snapshot.points.push_back(pointOf(Metric::workerTries, {{"worker", name}}, tries));
		if(ended(Outcome::setAside) > 0)
			snapshot.points.push_back(pointOf(Metric::workerSetAside, {{"worker", name}}, ended(Outcome::setAside)));
	}
	for(const Outcome outcome : endingsOf(entry.kind)) {
		if(ended(outcome) <= 0) continue;
		const bool step = entry.kind == Kind::step;
		auto labels = step ? owned(*vocabulary_, entry.definition, "workflow", "step")
		                   : owned(*vocabulary_, entry.definition, "connection", "operation");
		labels.emplace_back("outcome", word(outcome));
		snapshot.points.push_back(
		    pointOf(step ? Metric::workflowSteps : Metric::connectionCalls, std::move(labels), ended(outcome)));
	}
	for(std::size_t role = 0; role < entry.tokens.size(); ++role) {
		if(entry.tokens[role] == 0 && entry.costMicros[role] == 0) continue;
		std::vector<std::pair<std::string_view, std::string>> labels = {{"resource", name}};
		if(role != 0) labels.emplace_back("role", vocabulary_->roles()[role - 1]);
		snapshot.points.push_back(pointOf(Metric::modelTokens, labels, static_cast<double>(entry.tokens[role])));
		snapshot.points.push_back(
		    pointOf(Metric::modelCost, std::move(labels), static_cast<double>(entry.costMicros[role]) / 1e6));
	}
}

} // namespace affresco::telemetry
