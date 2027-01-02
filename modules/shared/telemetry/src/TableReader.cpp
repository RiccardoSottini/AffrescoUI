/// @file
/// Reading telemetry back from a store's records, which anyone who may write to the store could have changed.

#include "affresco/telemetry/TableSink.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace affresco::telemetry {

namespace {

/// A label of a measurement's record. @param record The record. @param name The label. @return It; empty for none.
std::string label(const json& record, const char* name) {
	const auto labels = record.find("labels");
	if(labels == record.end() || !labels->is_object()) return {};
	const auto found = labels->find(name);
	return found != labels->end() && found->is_string() ? found->get<std::string>() : std::string();
}

/// A number of a record. @param record The record. @param name The field. @return It; 0 for none, or one below 0.
double numberIn(const json& record, const char* name) {
	const auto found = record.find(name);
	return found != record.end() && found->is_number() ? std::max(0.0, found->get<double>()) : 0;
}

/// Text of a record. @param record The record. @param name The field. @return It; empty for none.
std::string textIn(const json& record, const char* name) {
	const auto found = record.find(name);
	return found != record.end() && found->is_string() ? found->get<std::string>() : std::string();
}

/// What a series is about.
struct Subject {
	Kind kind = Kind::run; ///< The kind of span.
	std::string name;      ///< The definition's name, with its owner's.
};

/// What a measurement's record is about, for a metric that rules read. @param metric The metric's name.
/// @param record The record. @return It, or std::nullopt.
std::optional<Subject> subjectOf(std::string_view metric, const json& record) {
	if(metric == info(Metric::calls).name || metric == info(Metric::callDuration).name) {
		const std::optional<Kind> kind = kindOf(label(record, "verb"));
		return kind ? std::optional(Subject{*kind, label(record, "definition")}) : std::nullopt;
	}
	if(metric == info(Metric::connectionCalls).name || metric == info(Metric::connectionDuration).name)
		return Subject{Kind::connection, label(record, "connection") + "." + label(record, "operation")};
	if(metric == info(Metric::workflowSteps).name)
		return Subject{Kind::step, label(record, "workflow") + "." + label(record, "step")};
	return std::nullopt;
}

/// Adds a record's durations to a tally. @param record The record. @param tally The tally.
void addDurations(const json& record, Tally& tally) {
	const auto buckets = record.find("buckets");
	if(buckets == record.end() || !buckets->is_object()) return;
	Histogram read;
	for(const auto& [name, many] : buckets->items()) {
		std::size_t at = Histogram::buckets;
		const std::from_chars_result end = std::from_chars(name.data(), name.data() + name.size(), at);
		if(end.ec == std::errc() && many.is_number_unsigned()) read.addBucket(at, many.get<std::uint64_t>());
	}
	if(read.count() == 0) return;
	read.addExtent(numberIn(record, "sum"), numberIn(record, "least"), numberIn(record, "most"));
	tally.durations.add(read);
}

} // namespace

std::vector<CallText> readCalls(const Table& table, const TableQuery& query) {
	std::vector<CallText> calls;
	for(const json& record : table.read(tracesTable, query))
		if(std::optional<CallText> call = callFrom(record)) calls.push_back(std::move(*call));
	return calls;
}

std::vector<json> readLines(const Table& table, const TableQuery& query) {
	std::vector<json> lines;
	for(const json& record : table.read(logsTable, query)) {
		try {
			lines.push_back(parseUntrusted(textIn(record, "line")));
		} catch(const std::exception&) { // not a line this module wrote
			continue;
		}
	}
	return lines;
}

std::optional<Reading> readMeasure(const Table& table, const Measure& measure, const TableQuery& query,
                                   std::string_view commit) {
	Tally tally;
	for(const json& record : table.read(measurementsTable, query)) {
		if(!record.is_object() || (!commit.empty() && textIn(record, "commit") != commit)) continue;
		const std::optional<Subject> subject = subjectOf(textIn(record, "metric"), record);
		if(!subject || !covers(measure, subject->kind, subject->name)) continue;
		if(record.contains("buckets")) {
			addDurations(record, tally);
			continue;
		}
		const std::optional<Outcome> outcome = outcomeOf(label(record, "outcome"));
		const double many = numberIn(record, "value");
		if(outcome && many < 1e15) tally.count(*outcome, static_cast<std::uint64_t>(std::llround(many)));
	}
	return readFrom(measure, tally);
}

} // namespace affresco::telemetry
