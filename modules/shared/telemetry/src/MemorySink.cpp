/// @file
/// Keeping telemetry in memory.

#include "affresco/telemetry/MemorySink.hpp"

#include <algorithm>
#include <utility>

namespace affresco::telemetry {

void MemorySink::record(const CallRecord& call) {
	CallText text = textOf(call);
	const std::scoped_lock lock(mutex_);
	calls_.push_back(std::move(text));
	if(calls_.size() > limit_) calls_.pop_front();
}

void MemorySink::line(const LogLine& line) {
	const std::scoped_lock lock(mutex_);
	lines_.push_back(line);
	if(lines_.size() > limit_) lines_.pop_front();
}

void MemorySink::measured(const Snapshot& snapshot) {
	const std::scoped_lock lock(mutex_);
	const auto same = std::ranges::find(measurements_, snapshot.commit, &Snapshot::commit);
	if(same != measurements_.end()) *same = snapshot;
	else measurements_.push_back(snapshot);
	if(measurements_.size() > limit_) measurements_.erase(measurements_.begin());
}

std::vector<CallText> MemorySink::calls() const {
	const std::scoped_lock lock(mutex_);
	return {calls_.begin(), calls_.end()};
}

std::vector<CallText> MemorySink::trace(std::string_view trace) const {
	const std::scoped_lock lock(mutex_);
	std::vector<CallText> found;
	std::ranges::copy_if(calls_, std::back_inserter(found), [&](const CallText& call) { return call.trace == trace; });
	return found;
}

std::vector<LogLine> MemorySink::lines() const {
	const std::scoped_lock lock(mutex_);
	return {lines_.begin(), lines_.end()};
}

std::vector<Snapshot> MemorySink::measurements() const {
	const std::scoped_lock lock(mutex_);
	return measurements_;
}

std::size_t MemorySink::ran(Kind kind, std::string_view name) const {
	const std::scoped_lock lock(mutex_);
	std::size_t times = 0;
	for(const CallText& call : calls_)
		times += static_cast<std::size_t>(std::ranges::count_if(
		    call.spans, [&](const SpanText& span) { return span.kind == kind && span.name == name; }));
	return times;
}

void MemorySink::clear() {
	const std::scoped_lock lock(mutex_);
	calls_.clear();
	lines_.clear();
	measurements_.clear();
}

} // namespace affresco::telemetry
