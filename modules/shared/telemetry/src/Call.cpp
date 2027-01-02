/// @file
/// Recording a call as it runs.

#include "affresco/telemetry/Call.hpp"

#include "Recording.hpp"

#include <algorithm>

namespace affresco::telemetry {

std::optional<std::int64_t> SpanRecord::number(Count of) const noexcept {
	for(const Number& number : numbers)
		if(number.of == of) return number.value;
	return std::nullopt;
}

void SpanRecord::set(Count of, std::int64_t value) noexcept {
	for(Number& number : numbers) {
		if(number.of != of && number.of != Count::none) continue;
		number = {of, value};
		return;
	}
}

SpanId CallRecord::spanId(std::size_t at) const noexcept {
	if(at == 0) return firstSpan;
	const std::uint64_t id = mixed(firstSpan.word + at);
	return SpanId{id == 0 ? 1 : id};
}

void OpenSpan::outcome(Outcome outcome) noexcept {
	if(call_ && !call_->finished) call_->record.spans[at_].outcome = outcome;
}

void OpenSpan::number(Count of, std::int64_t value) noexcept {
	if(call_ && !call_->finished) call_->record.spans[at_].set(of, value);
}

void OpenSpan::end() noexcept {
	Recording* const call = std::exchange(call_, nullptr);
	if(!call || call->finished) return;
	SpanRecord& span = call->record.spans[at_];
	span.duration = call->elapsed() - span.start;
	if(call->open == at_) call->open = span.parent;
}

Call::~Call() { finish(Outcome::failed); }

std::uint32_t Call::add(Kind kind, Definition definition) {
	CallRecord& record = recording_->record;
	if(record.spans.size() >= recording_->telemetry->options().spans) {
		++record.droppedSpans;
		return SpanRecord::noParent;
	}
	SpanRecord span;
	span.start = recording_->elapsed();
	span.definition = definition;
	span.parent = recording_->open;
	span.kind = kind;
	record.spans.push_back(span); // the memory was reserved once, for every span a call may have
	return static_cast<std::uint32_t>(record.spans.size() - 1);
}

OpenSpan Call::open(Kind kind, Definition definition) {
	if(!recording_ || recording_->finished) return {};
	const std::uint32_t at = add(kind, definition);
	if(at == SpanRecord::noParent) return {};
	recording_->open = at;
	return {recording_.get(), at};
}

void Call::note(Kind kind, Definition definition, Outcome outcome, std::initializer_list<Number> numbers) {
	if(!recording_ || recording_->finished) return;
	const std::uint32_t at = add(kind, definition);
	if(at == SpanRecord::noParent) return;
	SpanRecord& span = recording_->record.spans[at];
	span.duration = SpanRecord::noDuration;
	span.outcome = outcome;
	for(const Number& number : numbers) span.set(number.of, number.value);
}

void Call::number(Count of, std::int64_t value) noexcept {
	if(recording_ && !recording_->finished) recording_->record.spans.front().set(of, value);
}

void Call::refuse(Refusal refusal, Definition by) noexcept {
	if(!recording_ || recording_->finished) return;
	recording_->record.refusal = refusal;
	recording_->record.refusedBy = by;
}

void Call::log(Level level, std::string_view message, const json& fields, Definition definition) {
	if(!recording_ || recording_->finished) return;
	const Options& options = recording_->telemetry->options();
	if(level < options.least) return;
	CallRecord& record = recording_->record;
	if(recording_->lines.size() >= options.lines) {
		++record.droppedLines;
		return;
	}
	const Vocabulary& vocabulary = *record.vocabulary;
	const Definition written = definition ? definition : record.spans.front().definition;
	LogLine& line = recording_->lines.emplace_back();
	line.unixNanos = record.unixNanos + recording_->elapsed();
	line.level = level;
	line.message = std::string(message.substr(0, Vocabulary::maxSentenceBytes));
	line.definition = std::string(vocabulary.name(written));
	if(const Named* named = vocabulary.named(written)) line.file = named->file;
	line.trace = record.trace;
	line.span = record.firstSpan;
	line.commit = vocabulary.commit();
	line.fields = publicFields(fields, vocabulary, options.lineBytes);
}

std::vector<LogLine> Call::lines() const { return recording_ ? recording_->lines : std::vector<LogLine>(); }

std::optional<TraceContext> Call::context() const noexcept {
	if(!recording_) return std::nullopt;
	const CallRecord& record = recording_->record;
	const std::size_t open = recording_->open == SpanRecord::noParent ? 0 : recording_->open;
	return TraceContext{record.trace, record.spanId(open), record.kept};
}

std::string Call::trace() const { return recording_ ? recording_->record.trace.text() : std::string(); }

void Call::finish(Outcome outcome) noexcept {
	if(!recording_ || recording_->finished) return;
	CallRecord& record = recording_->record;
	const std::int64_t elapsed = recording_->elapsed();
	while(recording_->open != SpanRecord::noParent) { // the call's own span, and any still open inside it
		SpanRecord& span = record.spans[recording_->open];
		span.duration = elapsed - span.start;
		recording_->open = span.parent;
	}
	record.spans.front().outcome = outcome;
	recording_->finished = true;
	recording_->telemetry->end(*recording_);
}

void Call::Return::operator()(Recording* recording) const noexcept { recording->telemetry->recycle(recording); }

} // namespace affresco::telemetry
