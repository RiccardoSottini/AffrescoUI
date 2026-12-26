/// @file
/// DeviceMirror::State: bringing in what changed at the home, and sending what is changed here (MirrorState.hpp).

#include "MirrorState.hpp"

#include "Limits.hpp"
#include "Mirror.hpp"

#include "affresco/core/Log.hpp"

#include <algorithm>
#include <exception>
#include <iterator>
#include <ranges>
#include <utility>

namespace affresco {

using namespace devices;

namespace {

constexpr std::size_t messageGoal = HomeLimits::messageBytes / 4U; ///< About the size changes are put together to.
constexpr int triesOfOneChange = 5; ///< Links that may close in a row on the same changes before they are given up.

/// How long a value is in a message.
/// @param value The value.
/// @return Its size as JSON, its escaped characters as they are written.
std::size_t writtenBytes(const json& value) {
	return value.dump(-1, ' ', false, json::error_handler_t::replace).size();
}

/// Whether a place meets any of a list.
/// @param place The place.
/// @param places The list; "" in it is every place.
/// @return Whether it does.
bool meetsAny(std::string_view place, const std::vector<std::string>& places) {
	return std::ranges::any_of(places, [&](const std::string& other) { return meet(place, other); });
}

} // namespace

json DeviceMirror::State::writeMessage(const Write& write) {
	json message = {{"type", "write"}, {"n", write.number}, {"base", write.base}};
	if(!write.places.empty()) message["state"] = toMessage(write.places);
	std::vector<const std::pair<const RecordKey, RecordWrite>*> ordered;
	ordered.reserve(write.records.size());
	for(const auto& entry : write.records) ordered.push_back(&entry);
	std::ranges::sort(ordered, {}, [](const auto* entry) { return entry->second.order; });
	for(const auto* entry : ordered) {
		const auto& [key, record] = *entry;
		json change = {{"collection", key.first}, {"id", key.second}, {"base", record.base}};
		if(record.fields) {
			change["fields"] = *record.fields;
			change["created"] = record.created;
			if(record.made) change["new"] = true;
		}
		message["records"].push_back(std::move(change));
	}
	return message;
}

/* What the home changed */

void DeviceMirror::State::apply(const json& message) {
	collectRecords(); // what was changed here first is still this device's
	if(message.contains("answers")) takeAnswers(message["answers"]);
	seq = numberOf(message, "seq");
	if(message.contains("agents")) impl->runtime.mirror().setPeers(message["agents"]);
	if(message.contains("state")) {
		const auto news = changesIn(message["state"], ChangeLog::maxPlaces + 1);
		bool fit = news.has_value();
		for(const PlaceChange& change : fit ? *news : std::vector<PlaceChange>()) fit = put(values, change) && fit;
		if(!fit) return again("a change of the state that doesn't fit");
	}
	show();
	if(message.contains("commit") && !land(message["commit"])) return;
	for(const json& changed : message.value("records", json::array()))
		replicate(textOf(changed, "collection"), member(changed, "put"), member(changed, "gone"), false);
	flush();
}

void DeviceMirror::State::takeAnswers(const json& answers) {
	unanswered = 0;
	for(const json& answer : answers) {
		const std::uint64_t number = numberOf(answer, "n");
		while(!sent.empty() && sent.front().number <= number) {
			const Write write = std::move(sent.front());
			sent.pop_front();
			takeAnswer(write, answer);
		}
	}
}

void DeviceMirror::State::takeAnswer(const Write& write, const json& answer) {
	const json& lost = member(answer, "lost");
	const std::string why = textOf(answer, "refused");
	if(!answer.contains("refused")) { // the home has the others now, and doesn't send them back
		const json& gone = member(lost, "state");
		for(const PlaceChange& change : write.places)
			if(!gone.is_array() || std::ranges::find(gone, json(change.place)) == gone.end())
				static_cast<void>(put(values, change));
	}
	const json& renumbered = member(answer, "renumbered");
	for(const json& change : renumbered)
		if(change.is_array() && change.size() == 3U && change[1].is_string() && change[2].is_string())
			owner.onNotice(change[1].get<std::string>() + " was made somewhere else first: yours is now " +
			               change[2].get<std::string>() + ".");
	if(!why.empty()) owner.onNotice("What you just changed couldn't be kept: " + why);
	else if(answer.contains("refused") || (!lost.is_null() && renumbered.is_null()))
		owner.onNotice("What you just changed was changed somewhere else first: that change was kept.");
}

void DeviceMirror::State::show() {
	json next = values;
	for(const Write& write : sent)
		for(const PlaceChange& change : write.places) static_cast<void>(put(next, change));
	std::erase_if(places, [&](const auto& waiting) {
		const json* value = valueAt(shown, waiting.first);
		return !put(next, {waiting.first, value ? std::optional(*value) : std::nullopt}); // its place is gone
	});
	format::Mirror& mirror = impl->runtime.mirror();
	const json& state = impl->repository.state();
	std::vector<PlaceChange> changes;
	for(const std::string& root : shared) addChanges(valueAt(state, root), valueAt(next, root), root, changes);
	for(const PlaceChange& change : changes)
		static_cast<void>(mirror.replace(change.place, change.value ? &*change.value : nullptr));
	shown = std::move(next);
}

bool DeviceMirror::State::land(const json& commit) {
	json revision = {{"author", textOf(commit, "author")}, {"message", textOf(commit, "message")}};
	const json& patch = member(commit, "patch");
	const json& own = member(commit, "own");
	json with = patch;
	const json& state = impl->repository.state();
	for(const json& operation : own) // a key new here, not one this device has
		if(!valueAt(state, std::string_view(textOf(operation, "path")).substr(std::string_view("/state").size())))
			with.push_back(operation);
	const json& authors = member(commit, "authors");
	const auto lands = [&](json operations) -> std::optional<std::string> {
		if(operations.empty()) return std::nullopt;
		revision["patch"] = std::move(operations);
		landing = true;
		std::optional<std::string> refused = impl->repository.commitFollowed(revision, authors);
		landing = false;
		return refused;
	};
	std::optional<std::string> refused = lands(std::move(with));
	if(refused && !own.empty()) refused = lands(patch); // this device's own places aren't as the home's were
	if(refused) {
		again(*refused);
		return false;
	}
	head = textOf(commit, "head");
	recordsAt = impl->runtime.mirror().records().changes(); // the home migrates its own, and sends them
	return true;
}

void DeviceMirror::State::replicate(const std::string& collection, const json& put, const json& gone, bool whole) {
	data::Store& store = impl->runtime.mirror().records();
	std::vector<data::PlacedRecord> placed;
	std::vector<std::string> removed;
	for(const json& record : put) {
		data::PlacedRecord read = recordIn(record);
		if(!unsettled({collection, read.record.id})) placed.push_back(std::move(read));
	}
	for(const json& id : gone)
		if(id.is_string() && !unsettled({collection, id.get<std::string>()})) removed.push_back(id.get<std::string>());
	std::vector<std::string> kept;
	for(const Write& write : sent)
		for(const auto& [key, record] : write.records)
			if(key.first == collection) kept.push_back(key.second);
	for(const auto& [key, record] : records)
		if(key.first == collection) kept.push_back(key.second);
	store.replicate(collection, placed, removed, whole, kept);
	recordsAt = store.changes();
}

bool DeviceMirror::State::unsettled(const RecordKey& key) const {
	return records.contains(key) ||
	       std::ranges::any_of(sent, [&](const Write& write) { return write.records.contains(key); });
}

/* What is changed here */

void DeviceMirror::State::wrote(const format::MirroredWrites& writes) {
	if(!impl) return;
	const json& state = impl->repository.state();
	std::vector<PlaceChange> changes;
	for(const std::string& root : shared) addChanges(valueAt(shown, root), valueAt(state, root), root, changes);
	for(const PlaceChange& change : changes) {
		if(!meetsAny(change.place, writes.person)) {
			const json* before = valueAt(shown, change.place); // the home does this itself, and says so
			const std::optional<json> value = before ? std::optional(*before) : std::nullopt;
			static_cast<void>(impl->runtime.mirror().replace(change.place, value ? &*value : nullptr));
			continue;
		}
		static_cast<void>(put(shown, change));
		const auto around =
		    std::ranges::find_if(places, [&](const auto& waiting) { return isWithin(change.place, waiting.first); });
		if(around != places.end()) continue; // sent with it
		std::uint64_t base = baseOf(change.place);
		std::erase_if(places, [&](const auto& waiting) {
			if(!isWithin(waiting.first, change.place)) return false;
			base = std::min(base, waiting.second);
			return true;
		});
		places.emplace(change.place, base);
	}
	if(places.size() > FlowLimits::waitingChanges) { // each shared place whole instead
		std::uint64_t base = seq;
		for(const auto& [place, from] : places) base = std::min(base, from);
		places.clear();
		for(const std::string& root : shared) places.emplace(root, base);
	}
}

std::uint64_t DeviceMirror::State::baseOf(const std::string& place) const {
	std::uint64_t base = seq;
	for(const Write& write : sent)
		if(std::ranges::any_of(write.places, [&](const PlaceChange& change) { return meet(change.place, place); }))
			base = std::min(base, write.base);
	return base;
}

std::uint64_t DeviceMirror::State::baseOf(const RecordKey& key) const {
	std::uint64_t base = seq;
	for(const Write& write : sent)
		if(const auto before = write.records.find(key); before != write.records.end())
			base = std::min(base, before->second.base);
	return base;
}

void DeviceMirror::State::collectRecords() {
	const data::Store& store = impl->runtime.mirror().records();
	if(landing || recordsAt == store.changes()) return;
	const auto writes = store.writtenSince(recordsAt);
	recordsAt = store.changes();
	if(!writes) return again("more records written at once than can be told apart");
	for(const data::WrittenRecord& write : *writes) {
		const std::optional<data::Record> now = store.get(write.collection, write.id);
		const RecordKey key(write.collection, write.id);
		const auto [found, first] = records.try_emplace(key);
		RecordWrite& waiting = found->second;
		if(first) waiting.base = baseOf(key);
		if(first) waiting.order = ++counted;
		if(first) waiting.made = write.made;
		waiting.fields = now ? std::optional(now->fields) : std::nullopt;
		if(now) waiting.created = now->created;
	}
	std::size_t bytes = 0;
	for(const auto& [key, waiting] : records)
		if(waiting.fields && bytes <= FlowLimits::waitingBytes)
			bytes += format::approximateBytes(*waiting.fields, FlowLimits::waitingBytes);
	if(records.size() > FlowLimits::waitingChanges || bytes > FlowLimits::waitingBytes)
		again("more records wait for the home than a device keeps");
}

void DeviceMirror::State::flush() {
	if(unanswered >= triesOfOneChange) {
		unanswered = 0;
		return again("the link closed each time on the same changes");
	}
	while(ready && !stale && sent.size() < FlowLimits::messages && !(places.empty() && records.empty())) {
		Write write = nextWrite();
		const json message = writeMessage(write);
		if(writtenBytes(message) > HomeLimits::messageBytes / 2U) { // half of what it takes
			owner.onNotice("What you just changed is too large to send from this device, so it was taken back.");
			show(); // it was one place alone (nextWrite()), as a record is never that large: the others stay
			continue;
		}
		send(message);
		sent.push_back(std::move(write));
	}
}

DeviceMirror::State::Write DeviceMirror::State::nextWrite() {
	Write write{++written, seq, {}, {}};
	for(const auto& [place, base] : places) write.base = std::min(write.base, base);
	std::size_t bytes = 0; // one larger than this goes alone
	const auto fits = [&](const std::string& key, const json* value) {
		const std::size_t before = bytes;
		bytes += key.size() + (value ? writtenBytes(*value) : 0);
		return before == 0 || bytes <= messageGoal;
	};
	for(auto it = places.begin(); it != places.end() && write.places.size() < HomeLimits::stateChanges / 2U;) {
		if(it->second != write.base) { // on something newer: a message of its own, or it would be refused for nothing
			++it;
			continue;
		}
		const json* value = valueAt(shown, it->first);
		if(!fits(it->first, value)) return write;
		write.places.push_back({it->first, value ? std::optional(*value) : std::nullopt});
		it = places.erase(it);
	}
	std::vector<std::pair<std::uint64_t, RecordKey>> next; // the first changed: one may refer to those before it
	next.reserve(records.size());
	for(const auto& [key, record] : records) next.emplace_back(record.order, key);
	std::ranges::sort(next);
	for(const auto& [order, key] : next | std::views::take(HomeLimits::recordChanges / 2U)) {
		const std::optional<json>& fields = records.at(key).fields;
		if(!fits(key.second, fields ? &*fields : nullptr)) break;
		write.records.insert(records.extract(key));
	}
	return write;
}

void DeviceMirror::State::takeBack() {
	if(!sent.empty()) ++unanswered;
	for(Write& write : sent | std::views::reverse) {
		for(const PlaceChange& change : write.places) {
			std::uint64_t& base = places.try_emplace(change.place, write.base).first->second;
			base = std::min(base, write.base);
		}
		for(auto& [key, record] : write.records) {
			const auto [waiting, added] = records.try_emplace(key, record);
			if(added) continue;
			waiting->second.base = std::min(waiting->second.base, record.base);
			waiting->second.order = std::min(waiting->second.order, record.order);
			waiting->second.made = waiting->second.made || record.made;
		}
	}
	sent.clear();
	for(const std::string& id : std::exchange(asking, {}))
		if(impl)
			static_cast<void>(
			    impl->runtime.receiveReply({{"request", id}, {"error", "the connection closed before the answer"}}));
}

void DeviceMirror::State::dropWaiting() {
	const bool any = !places.empty() || !records.empty() || !sent.empty();
	places.clear();
	records.clear();
	sent.clear();
	if(any) owner.onNotice("Some of what you changed here couldn't be kept: the app was opened again as it is now.");
}

} // namespace affresco
