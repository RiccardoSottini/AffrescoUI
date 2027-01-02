/// @file
/// The runtime's spans as telemetry's (Watched.hpp).

#include "affresco/server/Watched.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <set>
#include <string_view>
#include <utility>

namespace affresco::server {

using telemetry::Kind;
using telemetry::Sort;

namespace {

/// What the runtime calls something, and what telemetry does.
struct Word {
	std::string_view name; ///< `run` of `run placeOrder`.
	Kind kind;             ///< Of its span.
	Sort sort;             ///< Of its definition.
};
/// The words a span's name begins with.
constexpr std::array<Word, 12> words = {{{"run", Kind::run, Sort::command},
                                         {"undo", Kind::run, Sort::command},
                                         {"read", Kind::read, Sort::query},
                                         {"watch", Kind::watch, Sort::query},
                                         {"route", Kind::route, Sort::route},
                                         {"job", Kind::job, Sort::job},
                                         {"worker", Kind::worker, Sort::worker},
                                         {"middleware", Kind::middleware, Sort::middleware},
                                         {"rule", Kind::rule, Sort::rule},
                                         {"store", Kind::store, Sort::store},
                                         {"queue", Kind::queue, Sort::queue},
                                         {"topic", Kind::topic, Sort::topic}}};

/// Why a call was refused, as telemetry says it. @param kind `shape`. @return It.
telemetry::Refusal refusalOf(std::string_view kind) {
	using telemetry::Refusal;
	for(const Refusal refusal :
	    {Refusal::shape, Refusal::signIn, Refusal::rule, Refusal::missing, Refusal::limit, Refusal::behind})
		if(telemetry::word(refusal) == kind) return refusal;
	return Refusal::none;
}

/// How a span ended. @param span It. @param kind What it is of. @return The outcome.
telemetry::Outcome outcomeOf(const Span& span, Kind kind) {
	using telemetry::Outcome;
	const auto refusal = span.attributes.find("kind");
	if(refusal == span.attributes.end()) return kind == Kind::middleware ? Outcome::passed : Outcome::done;
	return *refusal == "failed" ? Outcome::failed : Outcome::refused;
}

/// Whether the server asks itself again what somebody watches of its own (Program::ownQueries): each call would make
/// another, and the newest traces would be of nothing else. @param span The call. @return Whether it does.
bool looksAtItself(const Span& span) {
	constexpr std::string_view watches = "watch ";
	return span.binding.empty() && span.name.starts_with(watches) &&
	       Program::ownQueries().contains(std::string_view(span.name).substr(watches.size()));
}

} // namespace

/// The call, or a span inside it.
struct Watched::Open {
	bool call = false;          ///< It is the call.
	Kind kind = Kind::run;      ///< What it is of.
	telemetry::OpenSpan span{}; ///< The span; of nothing for the call.
};

Watched::Watched(telemetry::Telemetry& telemetry) : telemetry_(telemetry) {}

Watched::~Watched() {
	while(!open_.empty()) open_.pop_back(); // the inner ones first
	if(served_ && own_) served_->retire();
}

void Watched::serve(const Program& program) {
	auto vocabulary = vocabularyOf(program);
	const std::shared_ptr<telemetry::Program> before = std::exchange(served_, telemetry_.serve(vocabulary));
	vocabulary_ = std::move(vocabulary);
	if(before && own_) before->retire();
	own_ = true;
}

void Watched::serve(const Program& program, std::shared_ptr<telemetry::Program> served) {
	vocabulary_ = vocabularyOf(program);
	if(served_ && own_) served_->retire();
	served_ = std::move(served);
	own_ = false;
}

telemetry::Definition Watched::find(const std::string& what, Kind& kind) const {
	const std::size_t space = what.find(' ');
	const std::string_view word = std::string_view(what).substr(0, space);
	const std::string_view name =
	    space == std::string::npos ? std::string_view() : std::string_view(what).substr(space + 1);
	// NOLINTNEXTLINE(readability-qualified-auto): an iterator, which only some libraries make a pointer
	const auto known = std::ranges::find(words, word, &Word::name);
	if(known == words.end()) {
		kind = word == "journal" ? Kind::journal : Kind::step;
		return {};
	}
	kind = known->kind;
	telemetry::Definition found = vocabulary_->find(known->sort, name);
	if(!found && word == "watch") found = vocabulary_->find(Sort::topic, name);
	return found;
}

std::string Watched::began(const Span& span) {
	if(!served_) return {};
	Kind kind = Kind::run;
	const telemetry::Definition definition = find(span.name, kind);
	if(!call_ && (!open_.empty() || looksAtItself(span))) {
		open_.push_back({.kind = kind}); // told of by nobody, and so is what is inside it
		return {};
	}
	if(call_) {
		// What telemetry has no word for (an event weighed for one watcher) is left out, with nothing lost
		const bool known = static_cast<bool>(definition) || kind != Kind::step;
		open_.push_back({.kind = kind, .span = known ? call_->open(kind, definition) : telemetry::OpenSpan()});
		return {};
	}
	telemetry::CallStart start;
	start.kind = kind;
	start.definition = definition;
	start.role = vocabulary_->role(span.role);
	start.binding = telemetry::bindingOf(span.binding).value_or(telemetry::Binding::inside);
	start.caller = telemetry::parseTraceparent(span.trace);
	start.ours = span.binding.empty();
	call_ = std::make_unique<telemetry::Call>(telemetry_.begin(served_, start));
	open_.push_back({.call = true, .kind = kind});
	return call_->trace();
}

void Watched::ended(const Span& span) {
	if(open_.empty()) return;
	Open& last = open_.back();
	const telemetry::Outcome outcome = outcomeOf(span, last.kind);
	if(!last.call) {
		last.span.outcome(outcome);
		if(span.attributes.contains("watchers")) {
			last.span.number(telemetry::Count::watchers, span.attributes["watchers"].get<std::int64_t>());
			last.span.number(telemetry::Count::bytes, span.attributes["bytes"].get<std::int64_t>());
		}
		open_.pop_back();
		return;
	}
	if(outcome == telemetry::Outcome::refused) {
		Kind kind = Kind::rule;
		const std::string by = span.attributes.value("rule", "");
		telemetry::Definition refuser = find("rule " + by, kind);
		if(!refuser) refuser = find("middleware " + by, kind);
		call_->refuse(refusalOf(span.attributes["kind"].get<std::string>()), refuser);
	}
	if(!span.failedAt.is_null()) call_->log(telemetry::Level::error, "A call failed.", span.failedAt);
	call_->finish(outcome);
	open_.pop_back();
	call_.reset();
}

void Watched::noted(const std::string& what, const std::string& outcome, const json& numbers) {
	if(!call_) return;
	Kind kind = Kind::rule;
	const telemetry::Definition definition = find(what, kind);
	if(!definition && kind != Kind::journal) return;
	const auto number = [&](std::size_t at) -> telemetry::Number { // Count::none for one there isn't
		if(at >= numbers.size()) return {};
		const auto said = std::next(numbers.begin(), static_cast<std::ptrdiff_t>(at));
		return {.of = telemetry::countOf(said.key()).value_or(telemetry::Count::none),
		        .value = said.value().get<std::int64_t>()};
	};
	const telemetry::Outcome how = telemetry::outcomeOf(outcome).value_or(telemetry::Outcome::none);
	if(numbers.empty()) call_->note(kind, definition, how);
	else if(numbers.size() == 1) call_->note(kind, definition, how, {number(0)});
	else call_->note(kind, definition, how, {number(0), number(1)});
}

void Watched::watching(const std::string& name, std::size_t count) {
	if(!served_) return;
	Kind kind = Kind::watch;
	if(const telemetry::Definition query = find("watch " + name, kind)) served_->watching(query, count);
}

void Watched::logged(const std::string& level, const std::string& message, const json& fields,
                     const std::string& /*trace*/) {
	const telemetry::Level said = telemetry::levelOf(level).value_or(telemetry::Level::info);
	if(call_) call_->log(said, message, fields);
	else telemetry_.say(said, message, fields);
}

void Watched::queued() {
	for(const auto& queued : whenQueued_) queued();
}

} // namespace affresco::server
