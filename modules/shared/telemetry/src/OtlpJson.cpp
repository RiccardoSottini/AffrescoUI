/// @file
/// Telemetry in OTLP's JSON form: field names in lowerCamelCase, ids in hexadecimal, enums as numbers and 64-bit
/// integers as text (the OpenTelemetry protocol's specification, "JSON Protobuf Encoding").

#include "affresco/telemetry/OtlpSink.hpp"

#include <algorithm>
#include <array>

namespace affresco::telemetry {

namespace {

constexpr int cumulative = 2; ///< AGGREGATION_TEMPORALITY_CUMULATIVE.

/// A 64-bit integer. @param value It. @return Its text.
template <typename Integer> std::string whole(Integer value) { return std::to_string(value); }

/// An attribute with a text. @param key Its name. @param value The text. @return A `KeyValue`.
json textAttribute(std::string_view key, std::string_view value) {
	return {{"key", key}, {"value", {{"stringValue", value}}}};
}

/// Adds an attribute with a text, unless it is empty. @param attributes Where. @param key Its name. @param value It.
void addText(json& attributes, std::string_view key, std::string_view value) {
	if(!value.empty()) attributes.push_back(textAttribute(key, value));
}

/// Adds an attribute with a whole number. @param attributes Where. @param key Its name. @param value It.
void addWhole(json& attributes, std::string_view key, std::int64_t value) {
	attributes.push_back({{"key", key}, {"value", {{"intValue", whole(value)}}}});
}

/// Any JSON value. @param value The value: bounded in depth by publicFields(). @return An `AnyValue`.
json anyValue(const json& value) {
	if(value.is_string()) return {{"stringValue", value}};
	if(value.is_boolean()) return {{"boolValue", value}};
	if(value.is_number_integer()) return {{"intValue", value.dump()}};
	if(value.is_number()) return {{"doubleValue", value}};
	if(value.is_null()) return json::object();
	json values = json::array();
	if(value.is_array()) {
		for(const json& item : value) values.push_back(anyValue(item));
		return {{"arrayValue", {{"values", std::move(values)}}}};
	}
	for(const auto& [name, item] : value.items()) values.push_back({{"key", name}, {"value", anyValue(item)}});
	return {{"kvlistValue", {{"values", std::move(values)}}}};
}

/// One resource and one scope with their items. @param server The server's name. @param resource More about it.
/// @param names What the request, the scope and the items are called. @param items The items. @return The request.
json enclosed(const std::string& server, const ResourceNames& resource, const std::array<const char*, 3>& names,
              json items) {
	json attributes = json::array();
	addText(attributes, "service.name", server);
	for(const auto& [name, value] : resource) addText(attributes, name, value);
	json scope = {{"scope", {{"name", "affrescoui"}}}};
	scope[names[2]] = std::move(items);
	json one = {{"resource", {{"attributes", std::move(attributes)}}}};
	one[names[1]] = json::array();
	one[names[1]].push_back(std::move(scope));
	json request = json::object();
	request[names[0]] = json::array();
	request[names[0]].push_back(std::move(one));
	return request;
}

/// OTLP's kind of span. @param kind Ours. @return SERVER, CLIENT, PRODUCER, CONSUMER or INTERNAL.
int spanKind(Kind kind) noexcept {
	if(answersCaller(kind)) return 2;
	switch(kind) {
	case Kind::store:
	case Kind::connection:
	case Kind::model:
		return 3;
	case Kind::queue:
	case Kind::topic:
		return 4;
	case Kind::worker:
		return 5;
	default:
		return 1;
	}
}

/// OTLP's status. @param outcome Ours. @return OK, ERROR, or UNSET: a refusal is the app working.
int statusCode(Outcome outcome) noexcept {
	if(outcome == Outcome::done) return 1;
	return outcome == Outcome::failed || outcome == Outcome::setAside ? 2 : 0;
}

/// What a number of a span is called: OpenTelemetry's name where it has one. @param of What it counts. @return The
/// name.
std::string numberName(Count of) {
	switch(of) {
	case Count::status:
		return "http.response.status_code";
	case Count::messages:
		return "messaging.batch.message_count";
	case Count::entry:
		return "affrescoui.version";
	default:
		return "affrescoui." + std::string(word(of));
	}
}

/// The attributes of a call's own span that its other spans don't have. @param call The call.
/// @param attributes Where they are added.
void addCallAttributes(const CallRecord& call, json& attributes) {
	const Vocabulary& vocabulary = *call.vocabulary;
	addText(attributes, "affrescoui.role", vocabulary.name(call.role));
	addText(attributes, "affrescoui.binding", word(call.binding));
	addText(attributes, "affrescoui.outcome", word(call.spans.front().outcome));
	addText(attributes, "affrescoui.refusal", word(call.refusal));
	addText(attributes, "affrescoui.rule", vocabulary.name(call.refusedBy));
	addText(attributes, "affrescoui.commit", vocabulary.commit());
	const auto journal = std::ranges::find(call.spans, Kind::journal, &SpanRecord::kind);
	if(journal != call.spans.end())
		if(const auto entry = journal->number(Count::entry)) addWhole(attributes, "affrescoui.version", *entry);
	if(call.droppedSpans != 0) addWhole(attributes, "affrescoui.droppedSpans", call.droppedSpans);
}

/// One span. @param call Its call. @param at Its place. @return A `Span`.
json spanJson(const CallRecord& call, std::size_t at) {
	const Vocabulary& vocabulary = *call.vocabulary;
	const SpanRecord& span = call.spans[at];
	const std::string_view name = vocabulary.name(span.definition);
	std::string title(word(span.kind));
	if(!name.empty()) title.append(" ").append(name);

	json attributes = json::array();
	addText(attributes, answersCaller(span.kind) && at == 0 ? "affrescoui.verb" : "affrescoui.kind", word(span.kind));
	addText(attributes, "affrescoui.definition", name);
	if(const Named* const named = vocabulary.named(span.definition))
		addText(attributes, "affrescoui.about", named->sentence);
	if(at == 0) addCallAttributes(call, attributes);
	else {
		addText(attributes, "affrescoui.outcome", word(span.outcome));
		addText(attributes, "affrescoui.commit", vocabulary.commit());
	}
	if(span.kind == Kind::queue) addText(attributes, "messaging.destination.name", name);
	for(const Number& number : span.numbers)
		if(number.of != Count::none) addWhole(attributes, numberName(number.of), number.value);

	const std::int64_t start = call.unixNanos + span.start;
	json made = {{"traceId", call.trace.text()}, {"spanId", call.spanId(at).text()}};
	const SpanId parent = at == 0 ? call.caller : call.spanId(span.parent);
	if(parent) made["parentSpanId"] = parent.text();
	made["name"] = title;
	made["kind"] = spanKind(span.kind);
	made["startTimeUnixNano"] = whole(start);
	made["endTimeUnixNano"] = whole(start + std::max<std::int64_t>(0, span.duration));
	made["attributes"] = std::move(attributes);
	const int status = statusCode(span.outcome);
	made["status"] = status == 0 ? json::object() : json{{"code", status}};
	return made;
}

/// Writes a histogram's values, one bucket to each doubling. @param histogram The histogram.
/// @param point The data point they are written in.
void addHistogram(const Histogram& histogram, json& point) {
	constexpr std::size_t step = Histogram::boundsPerDoubling;
	json counts = json::array();
	json bounds = json::array();
	std::uint64_t held = 0;
	for(std::size_t at = 0; at < Histogram::buckets; ++at) {
		held += histogram.counts()[at];
		const bool bound = at < Histogram::bounds && at % step == 0;
		if(bound) bounds.push_back(Histogram::bound(at));
		if(!bound && at + 1 != Histogram::buckets) continue;
		counts.push_back(whole(held));
		held = 0;
	}
	point["count"] = whole(histogram.count());
	point["sum"] = histogram.sum();
	point["bucketCounts"] = std::move(counts);
	point["explicitBounds"] = std::move(bounds);
	point["min"] = histogram.least();
	point["max"] = histogram.most();
}

/// One series' data point. @param snapshot Its program's measurements. @param from The series. @return It.
json pointJson(const Snapshot& snapshot, const Point& from) {
	json attributes = json::array();
	for(const auto& [name, value] : from.labels) addText(attributes, "affrescoui." + std::string(name), value);
	addText(attributes, "affrescoui.commit", snapshot.commit);
	json point = {{"attributes", std::move(attributes)}};
	const Instrument instrument = info(from.metric).instrument;
	if(instrument != Instrument::gauge) point["startTimeUnixNano"] = whole(snapshot.startNanos);
	point["timeUnixNano"] = whole(snapshot.unixNanos);
	if(instrument == Instrument::histogram) addHistogram(from.histogram.value_or(Histogram()), point);
	else if(from.metric == Metric::modelCost || from.metric == Metric::queueOldest) point["asDouble"] = from.value;
	else point["asInt"] = whole(static_cast<std::int64_t>(from.value));
	return point;
}

/// A level's `SeverityNumber`. @param level The level. @return DEBUG, INFO, WARN or ERROR.
int severity(Level level) noexcept { return 5 + 4 * static_cast<int>(level); }

/// One log line. @param line The line. @return A `LogRecord`.
json lineJson(const LogLine& line) {
	json attributes = json::array();
	addText(attributes, "affrescoui.definition", line.definition);
	addText(attributes, "code.file.path", line.file);
	addText(attributes, "affrescoui.outcome", word(line.outcome));
	addText(attributes, "affrescoui.commit", line.commit);
	if(!line.fields.empty()) attributes.push_back({{"key", "affrescoui.fields"}, {"value", anyValue(line.fields)}});
	json record = {{"timeUnixNano", whole(line.unixNanos)},   {"observedTimeUnixNano", whole(line.unixNanos)},
	               {"severityNumber", severity(line.level)},  {"severityText", word(line.level)},
	               {"body", {{"stringValue", line.message}}}, {"attributes", std::move(attributes)}};
	if(line.trace) record["traceId"] = line.trace.text();
	if(line.trace && line.span) record["spanId"] = line.span.text();
	if(!line.event.empty()) record["eventName"] = "affrescoui." + line.event;
	return record;
}

} // namespace

json otlpTraces(std::span<const CallRecord> calls, const ResourceNames& resource) {
	json spans = json::array();
	for(const CallRecord& call : calls)
		for(std::size_t at = 0; at < call.spans.size(); ++at) spans.push_back(spanJson(call, at));
	const std::string server = calls.empty() ? std::string() : calls.front().vocabulary->server();
	return enclosed(server, resource, {"resourceSpans", "scopeSpans", "spans"}, std::move(spans));
}

json otlpMetrics(const Snapshot& snapshot, const ResourceNames& resource) {
	std::array<json, metrics> points; // by metric: a series' points stand together
	for(const Point& point : snapshot.points)
		points[static_cast<std::size_t>(point.metric)].push_back(pointJson(snapshot, point));
	json all = json::array();
	for(std::size_t at = 0; at < metrics; ++at) {
		if(points[at].is_null()) continue;
		const MetricInfo& what = info(static_cast<Metric>(at));
		json data = {{"dataPoints", std::move(points[at])}};
		if(what.instrument != Instrument::gauge) data["aggregationTemporality"] = cumulative;
		if(what.instrument == Instrument::counter) data["isMonotonic"] = true;
		json metric = {{"name", what.name}, {"description", what.sentence}, {"unit", what.unit}};
		metric[what.instrument == Instrument::counter ? "sum"
		       : what.instrument == Instrument::gauge ? "gauge"
		                                              : "histogram"] = std::move(data);
		all.push_back(std::move(metric));
	}
	return enclosed(snapshot.server, resource, {"resourceMetrics", "scopeMetrics", "metrics"}, std::move(all));
}

json otlpLogs(const std::string& server, std::span<const LogLine> lines, const ResourceNames& resource) {
	json records = json::array();
	for(const LogLine& line : lines) records.push_back(lineJson(line));
	return enclosed(server, resource, {"resourceLogs", "scopeLogs", "logRecords"}, std::move(records));
}

} // namespace affresco::telemetry
