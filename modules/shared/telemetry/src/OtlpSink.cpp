/// @file
/// Batches of telemetry, sent and tried again.

#include "affresco/telemetry/OtlpSink.hpp"

#include <algorithm>
#include <exception>
#include <utility>

namespace affresco::telemetry {

namespace {

/// Whether a request may be made again. @param status What answered; 0 for nothing. @return true for the statuses the
/// protocol's specification lists.
bool mayRetry(int status) noexcept {
	return status == 0 || status == 408 || status == 429 || status == 502 || status == 503 || status == 504;
}

} // namespace

OtlpSink::OtlpSink(std::string server, Send send, ResourceNames resource, Bounds bounds)
    : server_(std::move(server)), send_(std::move(send)), resource_(std::move(resource)), bounds_(bounds) {
	bounds_.batch = std::max<std::size_t>(1, bounds_.batch);
}

void OtlpSink::record(const CallRecord& call) {
	const std::scoped_lock lock(mutex_);
	if(calls_.size() < bounds_.waiting) calls_.push_back(call);
	else ++counts_.lost;
}

void OtlpSink::line(const LogLine& line) {
	const std::scoped_lock lock(mutex_);
	if(lines_.size() < bounds_.waiting) lines_.push_back(line);
	else ++counts_.lost;
}

void OtlpSink::measured(const Snapshot& snapshot) {
	if(snapshot.points.empty()) return;
	const std::scoped_lock lock(mutex_);
	measurements_.insert_or_assign(snapshot.commit, snapshot);
}

void OtlpSink::add(std::string path, const json& body, std::string series) {
	if(!series.empty()) // counted from the start, so the newer ones say all that the older ones did
		std::erase_if(requests_, [&](const Waiting& waiting) { return waiting.series == series; });
	if(requests_.size() >= bounds_.requests) {
		requests_.pop_front();
		const std::scoped_lock lock(mutex_);
		++counts_.refused;
	}
	requests_.push_back({{std::move(path), oneLineText(body)}, std::move(series), 0});
}

void OtlpSink::prepare() {
	std::vector<CallRecord> calls;
	std::vector<LogLine> lines;
	std::map<std::string, Snapshot> measurements;
	{
		const std::scoped_lock lock(mutex_);
		calls.swap(calls_);
		lines.swap(lines_);
		measurements.swap(measurements_);
	}
	const std::span<const CallRecord> everyCall(calls);
	for(std::size_t at = 0; at < calls.size(); at += bounds_.batch)
		add("/v1/traces", otlpTraces(everyCall.subspan(at, std::min(bounds_.batch, calls.size() - at)), resource_));
	const std::span<const LogLine> everyLine(lines);
	for(std::size_t at = 0; at < lines.size(); at += bounds_.batch)
		add("/v1/logs",
		    otlpLogs(server_, everyLine.subspan(at, std::min(bounds_.batch, lines.size() - at)), resource_));
	for(const auto& [commit, snapshot] : measurements) add("/v1/metrics", otlpMetrics(snapshot, resource_), commit);
}

void OtlpSink::makeFirst(std::int64_t unixNanos) {
	Waiting& waiting = requests_.front();
	Answer answer;
	try {
		answer = send_(waiting.request);
	} catch(const std::exception&) {
		answer = {}; // nothing answered
	}
	++waiting.tries;
	const bool taken = answer.status >= 200 && answer.status < 300;
	const bool busy = mayRetry(answer.status);
	failures_ = busy ? failures_ + 1 : 0;
	if(busy) {
		const std::chrono::seconds longer = bounds_.firstWait * (std::int64_t{1} << std::min(failures_ - 1, 20));
		const auto wait = std::clamp(answer.retryAfter.value_or(longer), std::chrono::seconds(0), bounds_.longestWait);
		resumeNanos_ = unixNanos + std::chrono::nanoseconds(wait).count();
		if(waiting.tries < bounds_.tries) return;
	}
	requests_.pop_front();
	const std::scoped_lock lock(mutex_);
	++(taken ? counts_.sent : counts_.refused);
}

void OtlpSink::flush(std::int64_t unixNanos) {
	const std::scoped_lock one(flushing_);
	prepare();
	if(unixNanos < resumeNanos_) return;
	bool taking = true; // until the collector can't take one
	while(taking && !requests_.empty()) {
		makeFirst(unixNanos);
		taking = failures_ == 0;
	}
}

OtlpSink::Counts OtlpSink::counts() const {
	const std::scoped_lock lock(mutex_);
	return counts_;
}

} // namespace affresco::telemetry
