/// @file
/// devices::ChangeLog: when each shared place and record last changed (ChangeLog.hpp).

#include "ChangeLog.hpp"
#include "Places.hpp"

#include <algorithm>
#include <functional>
#include <set>

namespace affresco::devices {

void ChangeLog::note(const std::string& place, const std::string& root, const std::string& author) {
	// The places inside it follow it in order: "/a/b" and "/a/c" come between "/a/" and "/a0"
	for(auto it = places_.lower_bound(place + "/"); it != places_.end() && isWithin(it->first, place);)
		it = places_.erase(it);
	places_.insert_or_assign(place, Change{latest_, author, root});
	if(places_.size() > maxPlaces) gatherPlaces();
}

void ChangeLog::gatherPlaces() {
	std::map<std::string, Change, std::less<>> roots;
	for(const auto& [place, change] : places_) {
		Change& root = roots.try_emplace(change.root, Change{0, {}, change.root}).first->second;
		root.number = std::max(root.number, change.number); // by no one device: a write based on less is refused
	}
	places_ = std::move(roots);
}

void ChangeLog::note(const RecordKey& record, const std::string& author) {
	records_.insert_or_assign(record, Change{latest_, author, {}});
	if(records_.size() <= maxRecords) return;
	std::vector<std::string> names;
	for(const auto& [key, change] : records_)
		if(names.empty() || names.back() != key.first) names.push_back(key.first);
	for(const std::string& name : names) noteAll(name);
}

void ChangeLog::noteAll(const std::string& collection) {
	collections_.insert_or_assign(collection, latest_);
	std::erase_if(records_, [&](const auto& entry) { return entry.first.first == collection; });
}

bool ChangeLog::changedByOthers(std::string_view place, std::uint64_t after, std::string_view author) const {
	const auto counts = [&](const Change& change) { return change.number > after && change.author != author; };
	for(std::string_view around = place; !around.empty(); around = around.substr(0, around.rfind('/')))
		if(const auto found = places_.find(around); found != places_.end() && counts(found->second)) return true;
	for(auto it = places_.lower_bound(std::string(place) + "/"); it != places_.end() && isWithin(it->first, place);
	    ++it)
		if(counts(it->second)) return true;
	return false;
}

bool ChangeLog::changedByOthers(const RecordKey& record, std::uint64_t after, std::string_view author) const {
	if(const auto whole = collections_.find(record.first); whole != collections_.end() && whole->second > after)
		return true;
	const auto found = records_.find(record);
	return found != records_.end() && found->second.number > after && found->second.author != author;
}

std::vector<std::string> ChangeLog::placesSince(std::uint64_t after, std::string_view author) const {
	std::set<std::string, std::less<>> places;
	for(const auto& [place, change] : places_)
		if(change.number > after && change.author != author) places.insert(place);
	return outermost(places);
}

std::vector<RecordKey> ChangeLog::recordsSince(std::uint64_t after) const {
	std::vector<RecordKey> records;
	for(const auto& [record, change] : records_)
		if(change.number > after) records.push_back(record);
	return records;
}

std::vector<std::string> ChangeLog::collectionsSince(std::uint64_t after) const {
	std::vector<std::string> names;
	for(const auto& [name, number] : collections_)
		if(number > after) names.push_back(name);
	return names;
}

} // namespace affresco::devices
