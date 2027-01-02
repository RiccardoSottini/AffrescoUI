/// @file
/// The metrics' names, and reading a measurement as a rule names it.

#include "affresco/telemetry/Measurements.hpp"

#include <algorithm>
#include <array>

namespace affresco::telemetry {

namespace {

/// The metrics, in Metric's order.
constexpr std::array<MetricInfo, metrics> infos = {{
    {"affrescoui.calls", "{call}", "How many were asked, done, refused and failed.", Instrument::counter},
    {"affrescoui.call.duration", "ms", "How long they took.", Instrument::histogram},
    {"affrescoui.watches", "{watch}", "How many are watching.", Instrument::gauge},
    {"affrescoui.watch.patch", "By", "How large the patches sent to watchers are.", Instrument::histogram},
    {"affrescoui.queue.waiting", "{message}", "How many messages wait.", Instrument::gauge},
    {"affrescoui.queue.oldest", "s", "How long the oldest message has waited.", Instrument::gauge},
    {"affrescoui.worker.tries", "{try}", "How many times messages were tried.", Instrument::counter},
    {"affrescoui.worker.setAside", "{message}", "How many messages were given up on.", Instrument::counter},
    {"affrescoui.workflow.steps", "{step}", "Steps done, failed and taken back.", Instrument::counter},
    {"affrescoui.connection.calls", "{call}", "What other systems answered.", Instrument::counter},
    {"affrescoui.connection.duration", "ms", "How fast other systems answered.", Instrument::histogram},
    {"affrescoui.model.tokens", "{token}", "Tokens that models read and wrote.", Instrument::counter},
    {"affrescoui.model.cost", "{cost}", "What asking models cost, in the budget's currency.", Instrument::counter},
}};

/// A verb a measurement may name for all of its calls. @param text The word. @return The verb, or std::nullopt.
std::optional<Kind> verb(std::string_view text) noexcept {
	const std::optional<Kind> kind = kindOf(text);
	return kind && answersCaller(*kind) ? kind : std::nullopt;
}

/// Takes the part of a name up to the next dot. @param text The name; left with what follows. @return The part.
std::string_view part(std::string_view& text) {
	const std::size_t dot = text.find('.');
	const std::string_view first = text.substr(0, dot);
	text = dot == std::string_view::npos ? std::string_view() : text.substr(dot + 1);
	return first;
}

/// Reads what a measurement reads. @param text For example "p95". @param measure Filled in. @return Whether it is one.
bool readStatistic(std::string_view text, Measure& measure) noexcept {
	constexpr std::array<std::pair<std::string_view, double>, 3> shares = {
	    {{"p50", 0.5}, {"p95", 0.95}, {"p99", 0.99}}};
	constexpr std::array<std::pair<std::string_view, Statistic>, 4> words = {{{"calls", Statistic::calls},
	                                                                          {"done", Statistic::done},
	                                                                          {"refused", Statistic::refused},
	                                                                          {"failed", Statistic::failed}}};
	for(const auto& [name, share] : shares)
		if(name == text) {
			measure.statistic = Statistic::quantile;
			measure.share = share;
			return true;
		}
	for(const auto& [name, statistic] : words)
		if(name == text) {
			measure.statistic = statistic;
			return true;
		}
	return false;
}

/// A share of a tally. @param many How many of them. @param all Of how many. @return The reading, or std::nullopt.
std::optional<Reading> shareOf(std::uint64_t many, std::uint64_t all) noexcept {
	if(all == 0) return std::nullopt;
	return Reading{static_cast<double>(many) / static_cast<double>(all), Unit::share, all};
}

} // namespace

const MetricInfo& info(Metric metric) noexcept { return infos[static_cast<std::size_t>(metric) % metrics]; }

Measure parseMeasure(std::string_view text) {
	Measure measure;
	std::string_view rest = text;
	std::string_view first = part(rest);
	if(first == "new" || first == "old") {
		measure.side = first == "new" ? Side::fresh : Side::before;
		first = part(rest);
	}
	if(!readStatistic(first, measure))
		throw DocumentError("telemetry: \"" + std::string(text.substr(0, Vocabulary::maxNameBytes)) +
		                    "\" is not a measurement: p50, p95, p99, calls, done, refused or failed, then a dot and a "
		                    "verb or a definition, with new or old before it in a rollout");
	measure.name = std::string(rest);
	return measure;
}

void checkMeasure(const Measure& measure, const Vocabulary& vocabulary) {
	if(measure.name.empty() || verb(measure.name)) return;
	constexpr std::array sorts = {Sort::query, Sort::command, Sort::topic,      Sort::route, Sort::worker,
	                              Sort::job,   Sort::step,    Sort::connection, Sort::model};
	const bool known =
	    std::ranges::any_of(sorts, [&](Sort sort) { return vocabulary.find(sort, measure.name) != Definition(); });
	if(!known) throw DocumentError("telemetry: nothing called \"" + measure.name + "\" is measured");
}

bool covers(const Measure& measure, Kind kind, std::string_view name) noexcept {
	if(measure.name.empty()) return answersCaller(kind);
	if(const std::optional<Kind> all = verb(measure.name)) return kind == *all;
	return name == measure.name;
}

void Tally::add(const Tally& other) noexcept {
	done += other.done;
	refused += other.refused;
	failed += other.failed;
	durations.add(other.durations);
}

void Tally::count(Outcome outcome, std::uint64_t many) noexcept {
	if(outcome == Outcome::refused || outcome == Outcome::missing) refused += many;
	else if(outcome == Outcome::failed || outcome == Outcome::setAside) failed += many;
	else done += many;
}

std::optional<Reading> readFrom(const Measure& measure, const Tally& tally) {
	const std::uint64_t all = tally.done + tally.refused + tally.failed;
	switch(measure.statistic) {
	case Statistic::calls:
		return Reading{static_cast<double>(all), Unit::count, all};
	case Statistic::done:
		return shareOf(tally.done, all);
	case Statistic::refused:
		return shareOf(tally.refused, all);
	case Statistic::failed:
		return shareOf(tally.failed, all);
	case Statistic::quantile:
		break;
	}
	const std::optional<double> value = tally.durations.quantile(measure.share);
	if(!value) return std::nullopt;
	return Reading{*value, Unit::milliseconds, tally.durations.count()};
}

} // namespace affresco::telemetry
