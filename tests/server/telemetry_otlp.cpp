/// @file
/// OTLP: every message against the fields of the protocol's own definitions, and sending, waiting and giving up.

#include "TelemetryHelpers.hpp"

#include <doctest/doctest.h>

#include <affresco/core/Json.hpp>
#include <affresco/telemetry/OtlpSink.hpp>

#include <algorithm>
#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using namespace telemetry_test;
using affresco::json;

namespace {

/// The messages used, from opentelemetry-proto 1.x (trace, metrics, logs, common, resource): each field's name in JSON,
/// and its type: a message, `*` before a repeated one, or how the JSON form writes a scalar. @return Them.
const std::map<std::string, std::map<std::string, std::string>>& messages() {
	static const std::map<std::string, std::map<std::string, std::string>> all = {
	    {"TraceRequest", {{"resourceSpans", "*ResourceSpans"}}},
	    {"ResourceSpans", {{"resource", "Resource"}, {"scopeSpans", "*ScopeSpans"}}},
	    {"ScopeSpans", {{"scope", "Scope"}, {"spans", "*Span"}}},
	    {"Span",
		 {{"traceId", "hex32"},
		  {"spanId", "hex16"},
		  {"parentSpanId", "hex16"},
		  {"name", "string"},
		  {"kind", "enum"},
		  {"startTimeUnixNano", "int64"},
		  {"endTimeUnixNano", "int64"},
		  {"attributes", "*KeyValue"},
		  {"status", "Status"}}},
	    {"Status", {{"code", "enum"}, {"message", "string"}}},
	    {"MetricsRequest", {{"resourceMetrics", "*ResourceMetrics"}}},
	    {"ResourceMetrics", {{"resource", "Resource"}, {"scopeMetrics", "*ScopeMetrics"}}},
	    {"ScopeMetrics", {{"scope", "Scope"}, {"metrics", "*Metric"}}},
	    {"Metric",
		 {{"name", "string"},
		  {"description", "string"},
		  {"unit", "string"},
		  {"gauge", "Gauge"},
		  {"sum", "Sum"},
		  {"histogram", "Histogram"}}},
	    {"Gauge", {{"dataPoints", "*NumberDataPoint"}}},
	    {"Sum", {{"dataPoints", "*NumberDataPoint"}, {"aggregationTemporality", "enum"}, {"isMonotonic", "bool"}}},
	    {"Histogram", {{"dataPoints", "*HistogramDataPoint"}, {"aggregationTemporality", "enum"}}},
	    {"NumberDataPoint",
		 {{"attributes", "*KeyValue"},
		  {"startTimeUnixNano", "int64"},
		  {"timeUnixNano", "int64"},
		  {"asDouble", "double"},
		  {"asInt", "int64"}}},
	    {"HistogramDataPoint",
		 {{"attributes", "*KeyValue"},
		  {"startTimeUnixNano", "int64"},
		  {"timeUnixNano", "int64"},
		  {"count", "int64"},
		  {"sum", "double"},
		  {"bucketCounts", "*int64"},
		  {"explicitBounds", "*double"},
		  {"min", "double"},
		  {"max", "double"}}},
	    {"LogsRequest", {{"resourceLogs", "*ResourceLogs"}}},
	    {"ResourceLogs", {{"resource", "Resource"}, {"scopeLogs", "*ScopeLogs"}}},
	    {"ScopeLogs", {{"scope", "Scope"}, {"logRecords", "*LogRecord"}}},
	    {"LogRecord",
		 {{"timeUnixNano", "int64"},
		  {"observedTimeUnixNano", "int64"},
		  {"severityNumber", "enum"},
		  {"severityText", "string"},
		  {"body", "AnyValue"},
		  {"attributes", "*KeyValue"},
		  {"traceId", "hex32"},
		  {"spanId", "hex16"},
		  {"eventName", "string"}}},
	    {"Resource", {{"attributes", "*KeyValue"}}},
	    {"Scope", {{"name", "string"}, {"version", "string"}}},
	    {"KeyValue", {{"key", "string"}, {"value", "AnyValue"}}},
	    {"AnyValue",
		 {{"stringValue", "string"},
		  {"boolValue", "bool"},
		  {"intValue", "int64"},
		  {"doubleValue", "double"},
		  {"arrayValue", "ArrayValue"},
		  {"kvlistValue", "KeyValueList"}}},
	    {"ArrayValue", {{"values", "*AnyValue"}}},
	    {"KeyValueList", {{"values", "*KeyValue"}}}};
	return all;
}

/// Whether a scalar is written as the JSON form asks. @param value It. @param type Its type. @return true if so.
bool isScalar(const json& value, std::string_view type) {
	if(type == "string") return value.is_string();
	if(type == "bool") return value.is_boolean();
	if(type == "double") return value.is_number();
	if(type == "enum") return value.is_number_integer();
	if(!value.is_string()) return false;
	const auto& text = value.get_ref<const std::string&>();
	const std::string_view digits = type == "int64" ? "0123456789-" : "0123456789abcdef";
	const bool right = type == "int64" || text.size() == (type == "hex32" ? 32u : 16u);
	return right && !text.empty() && text.find_first_not_of(digits) == std::string::npos;
}

/// Checks a message against its definition. @param value The message. @param type Its name, or a scalar's type.
/// @param where Its place. @return What is wrong first; empty for nothing.
std::string wrongIn(const json& value, const std::string& type, const std::string& where) {
	if(type.front() == '*') {
		if(!value.is_array()) return where + " isn't a list";
		for(const json& item : value)
			if(const std::string wrong = wrongIn(item, type.substr(1), where + "[]"); !wrong.empty()) return wrong;
		return {};
	}
	const auto message = messages().find(type);
	if(message == messages().end()) return isScalar(value, type) ? std::string() : where + " isn't a " + type;
	if(!value.is_object()) return where + " isn't an object";
	for(const auto& [name, field] : value.items()) {
		const auto known = message->second.find(name);
		if(known == message->second.end()) return std::string(type).append(" has no ").append(name);
		const std::string wrong = wrongIn(field, known->second, std::string(where).append(".").append(name));
		if(!wrong.empty()) return wrong;
	}
	return {};
}

/// A sink that keeps the requests it would make.
struct Collector {
	std::vector<OtlpSink::Request> requests; ///< Those made.
	OtlpSink::Answer answer{200, {}};        ///< What it answers.
	std::shared_ptr<OtlpSink> sink;          ///< The sink.

	/// Listens to a server. @param bench The server. @param bounds The sink's bounds.
	explicit Collector(Bench& bench, OtlpSink::Bounds bounds = {})
	    : sink(std::make_shared<OtlpSink>(
	          "osteria",
	          [this](const OtlpSink::Request& request) {
		          requests.push_back(request);
		          return answer;
	          },
	          ResourceNames{{"deployment.environment.name", "test"}}, bounds)) {
		bench.telemetry.add(sink);
	}
	/// How many requests were made to a path. @param path It. @return The number.
	[[nodiscard]] std::ptrdiff_t made(std::string_view path) const {
		return std::ranges::count(requests, path, &OtlpSink::Request::path);
	}
	/// The last body sent to a path. @param path It. @return It.
	[[nodiscard]] json last(std::string_view path) const {
		const auto found = std::ranges::find(requests.rbegin(), requests.rend(), path, &OtlpSink::Request::path);
		return found == requests.rend() ? json() : json::parse(found->body);
	}
};

} // namespace

TEST_CASE("telemetry: OTLP requests have the shapes the protocol defines") {
	Bench bench;
	const Collector collector(bench);
	placeOneOrder(bench);
	Call call = bench.order(bench.program);
	call.log(Level::warn, "Everything at once.",
	         {{"text", "a"}, {"whole", 7}, {"part", 0.5}, {"yes", true}, {"none", nullptr}, {"list", {1, "b"}}});
	call.finish(Outcome::failed);
	bench.telemetry.mark(Change::revision, "9f2c41d0");
	bench.program->queued(bench.the(Sort::queue, "tickets"), 1, bench.unix);
	bench.telemetry.flush();
	CHECK(wrongIn(collector.last("/v1/traces"), "TraceRequest", "traces").empty());
	CHECK(wrongIn(collector.last("/v1/metrics"), "MetricsRequest", "metrics").empty());
	CHECK(wrongIn(collector.last("/v1/logs"), "LogsRequest", "logs").empty());
	CHECK(collector.sink->counts().sent == 3);

	const json measured = collector.last("/v1/metrics")["resourceMetrics"][0]["scopeMetrics"][0]["metrics"];
	for(const json& metric : measured) {
		if(!metric.contains("histogram")) continue;
		CHECK(metric["histogram"]["aggregationTemporality"] == 2);
		for(const json& point : metric["histogram"]["dataPoints"]) {
			CHECK(point["bucketCounts"].size() == point["explicitBounds"].size() + 1);
			long all = 0;
			for(const json& count : point["bucketCounts"]) all += std::stol(count.get<std::string>());
			CHECK(std::to_string(all) == point["count"].get<std::string>());
		}
	}
	const json lines = collector.last("/v1/logs")["resourceLogs"][0]["scopeLogs"][0]["logRecords"];
	CHECK(lines[0]["severityNumber"] == 13);
	CHECK(lines[1]["eventName"] == "affrescoui.revision");
}

TEST_CASE("telemetry: a call's span is the one the RFC shows") {
	Bench bench;
	placeOneOrder(bench);
	const Collector collector(bench);
	placeOneOrder(bench);
	bench.telemetry.flush();
	const json spans = collector.last("/v1/traces")["resourceSpans"][0]["scopeSpans"][0]["spans"];
	json span = spans[0];
	const std::string own = span["spanId"];
	CHECK(spans[1]["parentSpanId"] == own);
	CHECK(spans[11]["name"] == "worker printTicket");
	CHECK(spans[11]["parentSpanId"] == own); // the message carried the open span's id
	span.erase("spanId");
	span.erase("startTimeUnixNano");
	span.erase("endTimeUnixNano");
	CHECK(span == json::parse(R"({"traceId":"7c1e4a52d0f84b6e9a3310c5e2b7f4a1","parentSpanId":"00f067aa0ba902b7",
		"name":"run placeOrder","kind":2,
		"attributes":[{"key":"affrescoui.verb","value":{"stringValue":"run"}},
			{"key":"affrescoui.definition","value":{"stringValue":"placeOrder"}},
			{"key":"affrescoui.about","value":{"stringValue":"Adds dishes to the table's open order and sends them to the kitchen."}},
			{"key":"affrescoui.role","value":{"stringValue":"guest"}},
			{"key":"affrescoui.binding","value":{"stringValue":"live"}},
			{"key":"affrescoui.outcome","value":{"stringValue":"done"}},
			{"key":"affrescoui.commit","value":{"stringValue":"9f2c41d0"}},
			{"key":"affrescoui.version","value":{"intValue":"4813"}}],
		"status":{"code":1}})"));
}

TEST_CASE("telemetry: a collector that can't take a request is asked again later, a limited number of times") {
	Bench bench;
	OtlpSink::Bounds bounds;
	bounds.tries = 3;
	Collector collector(bench, bounds);
	collector.answer = {503, {}};
	bench.run(bench.program, 1);
	bench.telemetry.flush();
	CHECK(collector.requests.size() == 1); // the measurements wait too: it is busy
	bench.telemetry.flush();
	CHECK(collector.requests.size() == 1); // not before a second has passed
	bench.pass(second);
	bench.telemetry.flush();
	CHECK(collector.made("/v1/traces") == 2);
	bench.pass(2 * second);
	collector.answer = {429, std::chrono::seconds(30)};
	bench.telemetry.flush(); // the third and last
	CHECK(collector.made("/v1/traces") == 3);
	CHECK(collector.sink->counts().refused == 1);
	bench.pass(29 * second);
	bench.telemetry.flush();
	CHECK(collector.requests.size() == 3); // it asked for thirty seconds
	bench.pass(second);
	collector.answer = {200, {}};
	bench.telemetry.flush();
	CHECK(collector.made("/v1/metrics") == 1);
	CHECK(collector.sink->counts().sent == 1);

	collector.answer = {400, {}}; // it will never take it
	bench.run(bench.program, 1);
	bench.telemetry.flush();
	bench.pass(600 * second);
	collector.requests.clear();
	collector.answer = {200, {}};
	bench.telemetry.flush();
	CHECK(collector.made("/v1/traces") == 0);
}

TEST_CASE("telemetry: what waits for a collector is bounded") {
	Bench bench;
	OtlpSink::Bounds bounds;
	bounds.waiting = 10;
	bounds.batch = 4;
	bounds.requests = 2;
	Collector collector(bench, bounds);
	collector.answer = {0, {}}; // nothing answers
	for(int i = 0; i < 25; ++i) bench.run(bench.program, 1);
	bench.telemetry.flush();
	CHECK(collector.sink->counts().lost == 15);
	CHECK(collector.sink->counts().refused == 2); // of three batches and the measurements, two are kept
	collector.answer = {200, {}};
	bench.pass(2 * second);
	bench.telemetry.flush();
	CHECK(collector.sink->counts().sent == 2);
}
