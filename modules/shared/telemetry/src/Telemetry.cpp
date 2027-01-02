/// @file
/// Watching calls: their memory, their ends, and the programs that serve them.

#include "affresco/telemetry/Telemetry.hpp"

#include "Meter.hpp"
#include "Recording.hpp"

#include <algorithm>
#include <array>
#include <ranges>

namespace affresco::telemetry {

namespace {

/// Whether a call that ended so is kept whatever was chosen. @param outcome The outcome. @return true if so.
bool alwaysKept(Outcome outcome) noexcept { return outcome == Outcome::failed || outcome == Outcome::setAside; }

/// Whether a drawn number falls in a share. @param drawn 64 bits, evenly spread. @param share From 0 to 1.
/// @return true if so.
bool within(std::uint64_t drawn, double share) noexcept { return static_cast<double>(drawn >> 11u) * 0x1p-53 < share; }

} // namespace

Program::Program(std::shared_ptr<const Vocabulary> vocabulary, const Clock& clock)
    : vocabulary_(std::move(vocabulary)), clock_(clock),
      meter_(std::make_unique<Meter>(vocabulary_, clock.unixNanos())) {}

Program::~Program() = default;

void Program::watching(Definition query, std::uint64_t watching) {
	const std::scoped_lock lock(mutex_);
	meter_->watching(query, watching);
}

void Program::queued(Definition queue, std::uint64_t waiting, std::optional<std::int64_t> oldestNanos) {
	const std::int64_t now = clock_.unixNanos();
	const std::scoped_lock lock(mutex_);
	meter_->queued(queue, waiting, oldestNanos, now);
}

void Program::retire() {
	const std::scoped_lock lock(mutex_);
	retired_ = true;
}

Telemetry::Telemetry(Options options, Clock clock, Ids ids)
    : options_(options), clock_(std::move(clock)), ids_(std::move(ids)) {
	options_.spans = std::max<std::size_t>(1, options_.spans);
	spare_.reserve(maxSpare);
}

Telemetry::~Telemetry() = default;

void Telemetry::add(std::shared_ptr<Sink> sink) { sinks_.push_back(std::move(sink)); }

std::shared_ptr<Program> Telemetry::serve(std::shared_ptr<const Vocabulary> vocabulary) {
	const std::size_t series = seriesOf(*vocabulary).total;
	if(series > maxSeries)
		throw DocumentError("telemetry: the program's measurements would make " + std::to_string(series) +
		                    " series, over the limit of " + std::to_string(maxSeries));
	auto program = std::make_shared<Program>(std::move(vocabulary), clock_);
	const std::scoped_lock lock(mutex_);
	programs_.push_back(program);
	return program;
}

std::unique_ptr<Recording> Telemetry::memory() {
	{
		const std::scoped_lock lock(mutex_);
		if(!spare_.empty()) {
			std::unique_ptr<Recording> used = std::move(spare_.back());
			spare_.pop_back();
			return used;
		}
		++made_;
	}
	auto made = std::make_unique<Recording>();
	made->telemetry = this;
	made->record.spans.reserve(options_.spans);
	return made;
}

Call Telemetry::begin(const std::shared_ptr<Program>& program, const CallStart& start) {
	std::unique_ptr<Recording> recording = memory();
	recording->program = program;
	recording->lines.clear();
	recording->preview = start.preview;
	recording->finished = false;
	recording->open = 0;

	CallRecord& record = recording->record;
	record.vocabulary = program->vocabulary_;
	record.trace = start.caller ? start.caller->trace : TraceId{{ids_(), ids_()}};
	if(!record.trace) record.trace.words[1] = 1;
	record.caller = start.caller ? start.caller->span : SpanId();
	record.firstSpan = SpanId{std::max<std::uint64_t>(1, ids_())};
	record.role = start.role;
	record.binding = start.binding;
	record.refusal = Refusal::none;
	record.refusedBy = {};
	record.droppedSpans = record.droppedLines = 0;
	// Chosen by a number of our own: from the trace's id, a caller could make the server keep every trace of theirs
	record.kept = start.ours && start.caller ? start.caller->sampled : within(ids_(), options_.sample);

	SpanRecord span;
	span.kind = start.kind;
	span.definition = start.definition;
	record.spans.clear();
	record.spans.push_back(span);
	{
		const std::scoped_lock lock(program->mutex_);
		++program->running_;
	}
	record.unixNanos = clock_.unixNanos();
	recording->steadyNanos = clock_.steadyNanos();
	return Call(recording.release());
}

template <typename Do> void Telemetry::eachSink(const Do& act) noexcept {
	for(const std::shared_ptr<Sink>& sink : sinks_) {
		try {
			act(*sink);
		} catch(...) { // whatever a sink throws, the call goes on
			const std::scoped_lock lock(mutex_);
			++losses_.sinks;
		}
	}
}

void Telemetry::end(Recording& recording) noexcept {
	const CallRecord& record = recording.record;
	const SpanRecord& call = record.spans.front();
	{
		const std::scoped_lock lock(recording.program->mutex_);
		if(!recording.preview) recording.program->meter_->count(record, record.unixNanos + call.duration);
		--recording.program->running_;
	}
	if(record.droppedSpans != 0 || record.droppedLines != 0) {
		const std::scoped_lock lock(mutex_);
		losses_.spans += record.droppedSpans;
		losses_.lines += record.droppedLines;
	}
	if(recording.preview) return;
	for(LogLine& line : recording.lines) {
		line.outcome = call.outcome;
		eachSink([&line](Sink& sink) { sink.line(line); });
	}
	if(record.kept || alwaysKept(call.outcome)) eachSink([&record](Sink& sink) { sink.record(record); });
}

void Telemetry::recycle(Recording* recording) noexcept {
	std::unique_ptr<Recording> used(recording);
	used->program.reset();
	used->record.vocabulary.reset();
	try {
		const std::scoped_lock lock(mutex_);
		if(spare_.size() < maxSpare) spare_.push_back(std::move(used));
	} catch(...) {
		return;
	} // the memory goes instead
}

void Telemetry::say(Level level, std::string_view message, json fields, std::string commit) {
	if(level < options_.least) return;
	LogLine line;
	line.unixNanos = clock_.unixNanos();
	line.level = level;
	line.message = std::string(message.substr(0, Vocabulary::maxSentenceBytes));
	line.commit = std::move(commit);
	line.fields = std::move(fields);
	eachSink([&line](Sink& sink) { sink.line(line); });
}

void Telemetry::mark(Change change, std::string commit) {
	/// What a change is called, and its sentence.
	struct Said {
		std::string_view event, sentence; ///< Both, for one Change.
	};
	static constexpr std::array<Said, 4> said = {{{"revision", "A revision landed."},
	                                              {"rolloutStep", "A rollout went a step on."},
	                                              {"revert", "A change was taken back."},
	                                              {"infrastructure", "The infrastructure changed."}}};
	const Said& what = said[static_cast<std::size_t>(change) % said.size()];
	LogLine line;
	line.unixNanos = clock_.unixNanos();
	line.message = std::string(what.sentence);
	line.event = std::string(what.event);
	line.commit = std::move(commit);
	eachSink([&line](Sink& sink) { sink.line(line); });
}

std::optional<Reading> Telemetry::read(const Measure& measure, std::chrono::seconds over) const {
	const std::int64_t now = clock_.unixNanos();
	const std::int64_t reach =
	    std::chrono::nanoseconds(std::clamp<std::chrono::seconds>(over, {}, longestStretch)).count();
	Tally tally;
	const std::scoped_lock lock(mutex_);
	std::size_t served = 0; // how many are served, from the last one back
	for(const std::shared_ptr<Program>& program : programs_ | std::views::reverse) {
		const std::scoped_lock its(program->mutex_);
		if(!program->retired_) ++served;
		const bool wanted =
		    measure.side == Side::every || (!program->retired_ && served == (measure.side == Side::fresh ? 1u : 2u));
		if(wanted) program->meter_->read(measure, now, reach, tally);
	}
	if(measure.side == Side::every)
		for(const auto& [what, stretches] : past_)
			if(covers(measure, what.first, what.second)) stretches->read(now, reach, tally);
	return readFrom(measure, tally);
}

std::optional<std::pair<std::uint64_t, std::optional<std::int64_t>>> Telemetry::queue(std::string_view name) const {
	std::optional<std::pair<std::uint64_t, std::optional<std::int64_t>>> last;
	std::int64_t said = 0;
	const std::scoped_lock lock(mutex_);
	for(const std::shared_ptr<Program>& program : programs_) {
		const std::scoped_lock its(program->mutex_);
		const Meter::QueueState* const state = program->meter_->queue(name);
		if(!state || state->saidNanos < said) continue;
		said = state->saidNanos;
		last.emplace(state->waiting, state->oldestNanos);
	}
	return last;
}

std::optional<Reading> Telemetry::waiting(std::string_view queue) const {
	const auto state = this->queue(queue);
	if(!state) return std::nullopt;
	return Reading{static_cast<double>(state->first), Unit::count, 1};
}

std::optional<Reading> Telemetry::oldest(std::string_view queue) const {
	const auto state = this->queue(queue);
	if(!state) return std::nullopt;
	const std::int64_t waited = state->second ? clock_.unixNanos() - *state->second : 0;
	return Reading{std::max(0.0, static_cast<double>(waited) / 1e6), Unit::milliseconds, 1};
}

std::vector<Snapshot> Telemetry::snapshots() const {
	const std::int64_t now = clock_.unixNanos();
	std::vector<Snapshot> all;
	const std::scoped_lock lock(mutex_);
	for(const std::shared_ptr<Program>& program : programs_) {
		const std::scoped_lock its(program->mutex_);
		all.push_back(program->meter_->snapshot(now));
	}
	return all;
}

std::vector<Snapshot> Telemetry::settle(std::int64_t unixNanos) {
	std::vector<Snapshot> all;
	const std::scoped_lock lock(mutex_);
	std::erase_if(programs_, [&](const std::shared_ptr<Program>& program) {
		const std::scoped_lock its(program->mutex_);
		all.push_back(program->meter_->snapshot(unixNanos));
		if(!program->retired_ || program->running_ != 0) return false;
		program->meter_->eachStretch([this](Kind kind, std::string_view name, const Stretches& stretches) {
			const std::pair key(kind, std::string(name));
			auto found = past_.find(key);
			if(found == past_.end() && past_.size() < maxPast)
				found = past_.emplace(key, std::make_unique<Stretches>()).first;
			if(found != past_.end()) found->second->add(stretches);
		});
		return true;
	});
	return all;
}

void Telemetry::flush() {
	const std::int64_t now = clock_.unixNanos();
	const std::vector<Snapshot> all = settle(now);
	eachSink([&](Sink& sink) {
		for(const Snapshot& snapshot : all) sink.measured(snapshot);
		sink.flush(now);
	});
}

Losses Telemetry::losses() const {
	const std::scoped_lock lock(mutex_);
	return losses_;
}

std::size_t Telemetry::recordingsMade() const {
	const std::scoped_lock lock(mutex_);
	return made_;
}

} // namespace affresco::telemetry
