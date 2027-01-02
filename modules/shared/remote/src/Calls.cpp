/// @file
/// What a client's connection carries: queries watched, topics heard, commands run.

#include "affresco/remote/Connection.hpp"

#include <algorithm>
#include <utility>

namespace affresco::remote {

std::uint64_t Connection::watch(Ask ask, std::function<void()> told) {
	if(watches_.size() >= Limits::watches) return 0;
	const std::uint64_t id = next_++;
	Watch watch;
	watch.ask = std::move(ask);
	watch.changed = std::move(told);
	const auto kept = std::ranges::find(kept_, watch.ask, &Kept::ask);
	if(kept != kept_.end()) {
		watch.value = std::move(kept->value);
		watch.version = kept->version;
		watch.bytes = kept->bytes;
		kept_.erase(kept);
	}
	this->ask(id, watches_.emplace(id, std::move(watch)).first->second);
	return id;
}

std::uint64_t Connection::hear(std::string topic, std::function<void(const json&)> told) {
	if(watches_.size() >= Limits::watches) return 0;
	const std::uint64_t id = next_++;
	Watch watch;
	watch.ask.query = std::move(topic);
	watch.topic = true;
	watch.happened = std::move(told);
	ask(id, watches_.emplace(id, std::move(watch)).first->second);
	return id;
}

void Connection::stop(std::uint64_t id) {
	const auto found = watches_.find(id);
	if(found == watches_.end()) return;
	if(ready_) say(messageText({{"type", "unwatch"}, {"id", id}}));
	asked_.erase(id);
	keep(std::move(found->second));
	watches_.erase(found);
}

void Connection::keep(Watch watch) {
	if(watch.topic || !watch.value || !watch.version || watch.bytes > Limits::keptBytes) return;
	kept_.push_front({std::move(watch.ask), std::move(*watch.value), *watch.version, watch.bytes});
	std::size_t bytes = 0;
	std::size_t held = 0;
	for(const Kept& one : kept_) {
		bytes += one.bytes;
		if(bytes > Limits::keptBytes || held == Limits::kept) break;
		++held;
	}
	kept_.resize(held);
}

const json* Connection::answer(std::uint64_t id) const {
	const auto found = watches_.find(id);
	return found == watches_.end() || !found->second.value ? nullptr : &*found->second.value;
}

const Refusal* Connection::refusal(std::uint64_t id) const {
	const auto found = watches_.find(id);
	return found == watches_.end() || !found->second.refused ? nullptr : &*found->second.refused;
}

void Connection::begin() {
	for(const auto& [id, watch] : watches_) ask(id, watch);
	send();
}

void Connection::ask(std::uint64_t id, const Watch& watch) {
	if(!ready_ || held_) return; // begin() asks for each
	json message = {{"type", "watch"}, {"id", id}, {watch.topic ? "topic" : "query", watch.ask.query}};
	if(!watch.topic) {
		if(watch.ask.with.is_object() && !watch.ask.with.empty()) message["with"] = watch.ask.with;
		if(!watch.ask.pull.is_null()) message["pull"] = watch.ask.pull;
		if(watch.value && watch.version) message["since"] = *watch.version;
		asked_.insert(id); // a topic answers nothing until something happens
		expect(id);
	}
	say(messageText(message));
}

std::uint64_t Connection::run(std::string command, json with, std::function<void(const Outcome&)> told) {
	json message = {{"type", "run"}, {"command", std::move(command)}};
	if(with.is_object() && !with.empty()) message["with"] = std::move(with);
	return add(std::move(message), std::move(told));
}

std::uint64_t Connection::undo(std::string token, std::function<void(const Outcome&)> told) {
	return add({{"type", "undo"}, {"undo", std::move(token)}}, std::move(told));
}

std::uint64_t Connection::add(json message, std::function<void(const Outcome&)> told) {
	if(calls_.size() >= Limits::waiting) return 0;
	const std::uint64_t id = next_++;
	message["id"] = id;
	message["key"] = options_.key();
	calls_.push_back({id, messageText(message), std::move(told), false});
	send();
	settle();
	return id;
}

void Connection::send() {
	if(!ready_ || held_) return;
	std::size_t sent = 0;
	for(Call& call : calls_) {
		if(sent == Limits::sent) return;
		++sent;
		if(call.sent) continue;
		call.sent = true;
		say(call.text);
		expect(call.id);
	}
}

void Connection::forget(std::uint64_t id) {
	const auto call = std::ranges::find(calls_, id, &Call::id);
	if(call == calls_.end()) return;
	call->told = nullptr;
	if(!call->sent) calls_.erase(call);
	settle();
}

void Connection::expect(std::uint64_t id) {
	options_.later(options_.answerWithin, [this, id, alive = std::weak_ptr<bool>(alive_), wire = wire_] {
		if(!alive.lock() || wire != wire_) return;
		if(asked_.contains(id) || std::ranges::contains(calls_, id, &Call::id)) lost();
	});
}

void Connection::answered(Result&& result, std::size_t bytes) {
	asked_.erase(result.id);
	const auto found = watches_.find(result.id);
	if(found == watches_.end()) {
		const std::uint64_t id = result.id;
		static_cast<void>(finish(id, std::move(result)));
		return;
	}
	Watch& watch = found->second;
	watch.value = std::move(result.value);
	watch.version = result.version;
	watch.bytes = bytes;
	watch.again = false;
	watch.refused.reset();
	const std::function<void()> told = watch.changed; // it may stop watching
	if(told) told();
}

void Connection::changed(const Changed& change, std::size_t bytes) {
	const auto found = watches_.find(change.id);
	if(found == watches_.end()) return;
	Watch& watch = found->second;
	if(!watch.version) return; // from before it was asked afresh: the whole answer is on its way
	asked_.erase(change.id);
	watch.bytes += bytes;
	if(!watch.value || watch.bytes > Limits::patchedBytes || !applyPatch(*watch.value, change.patch)) {
		watch.version.reset();
		say(messageText({{"type", "unwatch"}, {"id", change.id}}));
		return ask(change.id, watch);
	}
	watch.version = change.version;
	watch.refused.reset();
	const std::function<void()> told = watch.changed;
	if(told && !change.patch.empty()) told();
}

void Connection::refusedCall(std::uint64_t id, Refusal refusal) {
	if(id == seeking_) return sought(); // it gives no contract: the client goes on with the one it holds
	asked_.erase(id);
	const auto found = watches_.find(id);
	if(found == watches_.end()) {
		static_cast<void>(finish(id, std::move(refusal)));
		return;
	}
	Watch& watch = found->second;
	const bool busy = refusal.kind == "limit" || refusal.kind == "failed"; // not a no: the last answer stays
	watch.again = false;
	watch.refused = std::move(refusal);
	if(!busy) {
		watch.value.reset();
		watch.version.reset();
	}
	const std::function<void()> told = watch.changed;
	if(told) told();
}

bool Connection::finish(std::uint64_t id, const Outcome& outcome) {
	const auto call = std::ranges::find(calls_, id, &Call::id);
	if(call == calls_.end()) return false;
	const std::function<void(const Outcome&)> told = std::move(call->told);
	calls_.erase(call);
	const auto alive = std::weak_ptr<bool>(alive_);
	if(told) told(outcome);
	if(alive.lock()) send();
	return true;
}

} // namespace affresco::remote
