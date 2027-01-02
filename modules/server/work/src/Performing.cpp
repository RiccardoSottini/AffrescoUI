/// @file
/// One try at a message (Performing.hpp).

#include "Performing.hpp"

#include "Traces.hpp"

#include <algorithm>
#include <stdexcept>
#include <variant>
#include <vector>

namespace affresco::server {

namespace {

/// Whether the same call may do better later. @param kind Why it was refused. @return false for what the program, its
/// rules or its caller decided.
bool mayPass(RefusalKind kind) noexcept { return kind == RefusalKind::Failed || kind == RefusalKind::Limit; }

/// How a call to another system ended. @param status What it answered, or 0. @return The outcome.
telemetry::Outcome outcomeOf(int status) noexcept {
	if(status == 404 || status == 410) return telemetry::Outcome::missing;
	return status >= 400 && status < 500 ? telemetry::Outcome::refused : telemetry::Outcome::failed;
}

/// What a body is given. @param definition It. @param message What it is about. @return Its arguments, in order.
std::vector<json> argumentsOf(const Definition& definition, const data::Message& message) {
	if(definition.kind != "defworkflow")
		return definition.parameters.empty() ? std::vector<json>{} : std::vector<json>(1, message.body);
	std::vector<json> given;
	given.reserve(definition.parameters.size());
	for(const std::string& name : definition.parameters)
		given.push_back(message.body.is_object() ? message.body.value(name, json()) : json());
	return given;
}

} // namespace

Performing::Performing(const Try& about) : about_(about) {
	if(about_.definition.kind == "defworkflow")
		for(data::FinishedStep& step : data::stepsOf(*about_.options.store, about_.message.id))
			steps_[step.name] = std::move(step.result);
}

bool Performing::run(const std::string& step) {
	back_ = step;
	using telemetry::Kind;
	using telemetry::Sort;
	if(about_.definition.kind == "defworker") watch(Kind::worker, Sort::worker, about_.definition.name, "");
	if(about_.definition.kind == "defjob") watch(Kind::job, Sort::job, about_.definition.name, "");
	WorkCall call;
	call.definition = &about_.definition;
	call.arguments = argumentsOf(about_.definition, about_.message);
	call.viewer = about_.options.acting ? about_.options.acting(about_.definition) : Server::acting(about_.definition);
	call.key = about_.message.id;
	call.trace = about_.message.trace;
	if(const auto context = call_ ? call_->context() : std::nullopt) call.trace = telemetry::traceparent(*context);
	call.takeBack = step;
	const Answer answer = about_.server.perform(call, *this);
	if(const auto* refusal = std::get_if<Refusal>(&answer)) {
		if(why_.empty()) { // no call to another system: a rule, or the program
			why_ = refusal->message;
			again_ = mayPass(refusal->kind);
		}
		return false;
	}
	if(call_) call_->finish(step.empty() ? telemetry::Outcome::done : telemetry::Outcome::takenBack);
	return true;
}

void Performing::ends(telemetry::Outcome outcome) {
	if(call_) call_->finish(outcome);
}

std::string Performing::why() const {
	const std::string where = back_.empty() ? step_ : back_;
	return where.empty() ? why_ : "The step " + where + (back_.empty() ? "" : " couldn't be taken back") + ": " + why_;
}

void Performing::watch(telemetry::Kind kind, telemetry::Sort sort, const std::string& name, const std::string& owner) {
	if(!about_.options.telemetry || !about_.options.program) return;
	const telemetry::Vocabulary& names = about_.options.program->vocabulary();
	telemetry::CallStart start;
	start.kind = kind;
	start.definition = names.find(sort, name, owner);
	start.role = names.role(about_.definition.options.value("as", ""));
	start.caller = traceOf(about_.message.trace);
	start.ours = true;
	call_.reset();
	call_.emplace(about_.options.telemetry->begin(about_.options.program, start));
	if(kind == telemetry::Kind::worker) call_->number(telemetry::Count::tries, about_.message.tries + 1);
}

void Performing::hold(std::int64_t extraMs) {
	const std::int64_t until = about_.options.clock() + about_.options.leaseMs + extraMs;
	if(data::hold(*about_.options.store, about_.message, until)) return;
	lost_ = true;
	why_ = "Another process took it.";
	throw std::runtime_error(why_);
}

void Performing::stopOnce(bool on, const std::string& place) {
	if(!on || !about_.stopped.emplace(about_.message.id, place).second) return;
	stopped_ = true;
	why_ = "It was stopped on purpose.";
	throw std::runtime_error(why_);
}

json Performing::request(const std::string& operation, const json& with) {
	hold(Connections::timeoutOf(about_.server.program(), operation)); // it is silent until the answer comes
	const std::size_t dot = operation.find('.');
	std::optional<telemetry::OpenSpan> open;
	if(call_ && call_->watched() && dot != std::string::npos)
		open.emplace(call_->open(telemetry::Kind::connection,
		                         about_.options.program->vocabulary().find(telemetry::Sort::connection,
		                                                                   operation.substr(dot + 1),
		                                                                   operation.substr(0, dot))));
	const std::optional<telemetry::TraceContext> context =
	    open && call_ ? call_->context() : traceOf(about_.message.trace);
	int status = 0;
	const auto ended = [&](telemetry::Outcome outcome) {
		if(!open) return;
		if(status != 0) open->number(telemetry::Count::status, status);
		open->outcome(outcome);
	};
	try {
		if(!about_.options.connections)
			throw CallFailed("Nothing here calls other systems: " + operation + " wasn't called.", false);
		json value = about_.options.connections->call(about_.server.program(), operation, with,
		                                              context ? telemetry::traceparent(*context) : "", status);
		ended(telemetry::Outcome::done);
		return value;
	} catch(const CallFailed& failed) {
		ended(outcomeOf(status));
		why_ = failed.what();
		again_ = failed.again();
		throw;
	}
}

std::optional<json> Performing::finished(const std::string& step) {
	const auto found = steps_.find(step);
	if(found != steps_.end() && step != back_) return found->second;
	if(back_.empty() || step == back_) {
		step_ = step;
		watch(telemetry::Kind::step, telemetry::Sort::step, step, about_.definition.name);
	}
	return found == steps_.end() ? std::nullopt : std::optional(found->second);
}

void Performing::finish(const std::string& step, const json& result) {
	stopOnce(about_.options.faults.stopBeforeKeeping, "before " + step);
	hold(0);
	if(!data::keepStep(*about_.options.store, about_.message, step, result)) {
		lost_ = true;
		why_ = "Another process took it.";
		throw std::runtime_error(why_);
	}
	steps_[step] = result;
	progressed_ = true;
	if(call_) call_->finish(telemetry::Outcome::done);
	step_.clear();
	stopOnce(about_.options.faults.stopBetweenSteps, "after " + step);
}

std::string Performing::stepKey(const std::string& step) { return about_.message.id + "/" + step; }

} // namespace affresco::server
