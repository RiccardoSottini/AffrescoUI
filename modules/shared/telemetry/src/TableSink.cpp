/// @file
/// Writing telemetry as a store's records.

#include "affresco/telemetry/TableSink.hpp"

#include <algorithm>
#include <utility>

namespace affresco::telemetry {

namespace {

constexpr std::int64_t forgetEvery = 60'000'000'000; ///< Old records go once a minute at most, in nanoseconds.
constexpr std::int64_t milli = 1'000'000;            ///< A millisecond, in nanoseconds.

/// How much a call matters. @param outcome How it ended. @return It.
constexpr Importance importanceOf(Outcome outcome) noexcept {
	if(outcome == Outcome::failed || outcome == Outcome::setAside) return Importance::failed;
	return outcome == Outcome::refused || outcome == Outcome::missing ? Importance::refused : Importance::ordinary;
}
/// How much a line matters. @param level Its level. @return It.
constexpr Importance importanceOf(Level level) noexcept {
	if(level == Level::error) return Importance::failed;
	return level == Level::warn ? Importance::refused : Importance::ordinary;
}

/// A field of a model. @param type Its type. @return Its definition.
json field(std::string_view type) { return {{"type", type}}; }

/// The fields every table's records have, and more. @param more The more. @return Them all.
json fields(const json& more) {
	json all = {{"at", {{"type", "dateTime"}, {"required", true}}}, {"commit", field("string")}};
	all.update(more);
	return {{"fields", std::move(all)}};
}

/// A series' key. @param snapshot Its program's measurements. @param point Its point. @return The key.
std::string keyOf(const Snapshot& snapshot, const Point& point) {
	std::string key = snapshot.commit;
	key += '\n';
	key += info(point.metric).name;
	for(const auto& [name, value] : point.labels) key.append("\n").append(name).append("=").append(value);
	return key;
}

/// A series' values. @param point The series. @return Its histogram; an empty one for a counter or a gauge.
Histogram valuesOf(const Point& point) { return point.histogram.value_or(Histogram()); }

/// What a series moved by, as a record. @param point It now. @param before It as last written; nullptr for never.
/// @return The record without its time and commit; null when it hasn't moved.
json movedBy(const Point& point, const Point* before) {
	const Instrument instrument = info(point.metric).instrument;
	json record = {{"metric", info(point.metric).name}};
	for(const auto& [name, value] : point.labels) record["labels"][std::string(name)] = value;
	if(instrument == Instrument::histogram) {
		const Histogram moved = valuesOf(point).since(before ? valuesOf(*before) : Histogram());
		if(moved.count() == 0) return {};
		record["value"] = moved.count();
		record["sum"] = moved.sum();
		record["least"] = moved.least();
		record["most"] = moved.most();
		for(std::size_t at = 0; at < Histogram::buckets; ++at)
			if(moved.counts()[at] != 0) record["buckets"][std::to_string(at)] = moved.counts()[at];
		return record;
	}
	const double moved = instrument == Instrument::counter && before ? point.value - before->value : point.value;
	if(before && point.value == before->value) return {};
	record["value"] = moved;
	return record;
}

} // namespace

Importance importanceOf(const json& record) {
	if(const auto outcome = record.find("outcome"); outcome != record.end() && outcome->is_string())
		return importanceOf(outcomeOf(outcome->get_ref<const std::string&>()).value_or(Outcome::none));
	const auto level = record.find("level");
	if(level == record.end() || !level->is_string()) return Importance::ordinary;
	const std::string& word = level->get_ref<const std::string&>();
	for(const Level one : {Level::warn, Level::error})
		if(word == telemetry::word(one)) return importanceOf(one);
	return Importance::ordinary;
}

json tableModels() {
	const json text = field("string");
	const json whole = field("integer");
	const json number = field("number");
	const json numbers = {{"type", "map"}, {"of", whole}};
	const json span = {{"type", "object"},
	                   {"fields",
	                    {{"kind", text},
	                     {"name", text},
	                     {"sentence", text},
	                     {"outcome", text},
	                     {"startNanos", whole},
	                     {"nanos", whole},
	                     {"parent", whole},
	                     {"numbers", numbers}}}};
	return {{tracesTable, fields({{"atNanos", whole},
	                              {"trace", text},
	                              {"span", text},
	                              {"caller", text},
	                              {"kind", text},
	                              {"definition", text},
	                              {"role", text},
	                              {"binding", text},
	                              {"outcome", text},
	                              {"refusal", text},
	                              {"rule", text},
	                              {"milliseconds", number},
	                              {"droppedSpans", whole},
	                              {"spans", {{"type", "list"}, {"of", span}}}})},
	        {measurementsTable, fields({{"metric", text},
	                                    {"labels", {{"type", "map"}, {"of", text}}},
	                                    {"value", number},
	                                    {"sum", number},
	                                    {"least", number},
	                                    {"most", number},
	                                    {"buckets", numbers}})},
	        {logsTable, fields({{"trace", text}, {"level", text}, {"line", text}})}};
}

TableSink::TableSink(std::shared_ptr<Table> table, Bounds bounds) : table_(std::move(table)), bounds_(bounds) {}

void TableSink::record(const CallRecord& call) {
	const Importance importance = importanceOf(call.spans.empty() ? Outcome::none : call.spans.front().outcome);
	const std::scoped_lock lock(mutex_);
	if(!keeps(callsNow_, call.unixNanos, importance)) return;
	if(calls_.size() < bounds_.waiting) calls_.push_back(call);
	else ++lost_;
}

void TableSink::line(const LogLine& line) {
	const std::scoped_lock lock(mutex_);
	if(!keeps(linesNow_, line.unixNanos, importanceOf(line.level))) return;
	if(lines_.size() < bounds_.waiting) lines_.push_back(line);
	else ++lost_;
}

bool TableSink::keeps(Second& second, std::int64_t unixNanos, Importance importance) {
	constexpr std::int64_t nanos = 1'000'000'000;
	if(unixNanos / nanos > second.at) second = {.at = unixNanos / nanos, .came = {}};
	const std::size_t came = ++second.came.at(static_cast<std::size_t>(importance));
	if(came <= bounds_.whole || (came - bounds_.whole) % std::max<std::size_t>(bounds_.beyond, 1) == 0) return true;
	++thinned_;
	return false;
}

void TableSink::measured(const Snapshot& snapshot) {
	const std::scoped_lock lock(mutex_);
	for(const Point& point : snapshot.points) {
		const std::string key = keyOf(snapshot, point);
		const auto before = last_.find(key);
		json moved = movedBy(point, before == last_.end() ? nullptr : &before->second);
		if(moved.is_null()) continue;
		moved["at"] = snapshot.unixNanos / milli;
		moved["commit"] = snapshot.commit;
		last_.insert_or_assign(key, point);
		if(measurements_.size() < bounds_.waiting) measurements_.push_back(std::move(moved));
		else ++lost_;
	}
}

void TableSink::wait(std::vector<json>& waiting, json record) {
	if(waiting.size() < bounds_.waiting) {
		waiting.push_back(std::move(record));
		return;
	}
	const std::scoped_lock lock(mutex_);
	++lost_;
}

void TableSink::write(std::string_view collection, std::vector<json>& waiting) {
	if(waiting.empty()) return;
	table_->append(collection, waiting);
	waiting.clear();
	table_->keepWithin(collection, bounds_.records, bounds_.bytes);
}

void TableSink::flush(std::int64_t unixNanos) {
	const std::scoped_lock one(flushing_);
	std::deque<CallRecord> calls;
	std::deque<LogLine> lines;
	std::vector<json> measurements;
	{
		const std::scoped_lock lock(mutex_);
		calls.swap(calls_);
		lines.swap(lines_);
		measurements.swap(measurements_);
	}
	for(const CallRecord& call : calls) wait(callRecords_, toJson(textOf(call)));
	for(const LogLine& line : lines) {
		json record = {{"at", line.unixNanos / milli}, {"commit", line.commit}, {"level", word(line.level)}};
		if(line.trace) record["trace"] = line.trace.text();
		record["line"] = oneLineText(toJson(line)); // its fields have whatever types the program gave them
		wait(lineRecords_, std::move(record));
	}
	for(json& record : measurements) wait(measuredRecords_, std::move(record));
	write(tracesTable, callRecords_);
	write(logsTable, lineRecords_);
	write(measurementsTable, measuredRecords_);
	if(unixNanos - forgotNanos_ < forgetEvery) return;
	for(const std::string_view table : {tracesTable, logsTable, measurementsTable})
		table_->forget(table, (unixNanos - bounds_.keepNanos) / milli);
	forgotNanos_ = unixNanos;
}

std::uint64_t TableSink::thinned() const {
	const std::scoped_lock lock(mutex_);
	return thinned_;
}

std::uint64_t TableSink::lost() const {
	const std::scoped_lock lock(mutex_);
	return lost_;
}

} // namespace affresco::telemetry
