/// @file
/// format::Mirror: which writes the device's person caused, and the steps a mirror doesn't run.

#include "Mirror.hpp"
#include "Engine.hpp"
#include "FileSteps.hpp"

#include "affresco/core/Log.hpp"
#include "affresco/data/Store.hpp"

#include <algorithm>
#include <array>
#include <ranges>
#include <string>
#include <utility>
#include <vector>

namespace affresco::format {

namespace {

/// The steps that reach what only the home has: its programs, folders, files, servers and channels, the terminals,
/// the sign-in, and the decisions on the app's versions and runs.
constexpr auto homeSteps = std::to_array<std::string_view>(
    {"invoke",        "request",  "subscribe", "respond", "connect", "send",         "chooseFolder",  "attach",
	 "saveFile",      "openFile", "export",    "portal",  "signIn",  "signOut",      "runInTerminal", "clearTerminal",
	 "closeTerminal", "evaluate", "accept",    "reject",  "preview", "endPreview",   "restore",       "revert",
	 "undo",          "propose",  "allowRun",  "denyRun", "undoRun", "exportChanges"});

/// The steps that decide on the app's versions and runs, or that make something for whoever does: not a visitor's, when
/// a host shows its app to one (Runtime::allowReview()).
constexpr auto reviewSteps = std::to_array<std::string_view>(
    {"accept", "reject", "preview", "endPreview", "restore", "revert", "undo", "propose", "exportChanges", "allowRun",
	 "denyRun", "undoRun", "evaluate", "attach", "runInTerminal", "clearTerminal", "closeTerminal", "signIn"});

/// The steps that write records.
constexpr auto recordSteps =
    std::to_array<std::string_view>({"insert", "update", "delete", "undoData", "redoData", "importCsv"});

/// How many computed values reading each other sharedRead() follows.
constexpr int maxComputedReads = 16;

/// The step's name, if it is one of a list.
/// @param step The step.
/// @param names The list.
/// @return Its name; empty if it isn't.
template <std::size_t count>
std::string_view oneOf(const json& step, const std::array<std::string_view, count>& names) {
	const auto found = std::ranges::find_if(names, [&](std::string_view name) { return step.contains(name); });
	return found == names.end() ? std::string_view() : *found;
}

/// The value under a key of an object, or an index of a list.
/// @param around The object or list.
/// @param key The key or index.
/// @param make Whether to make a missing key of an object, or the item right after a list's last.
/// @return It, or nullptr if there is none.
json* childOf(json& around, const std::string& key, bool make) {
	if(around.is_object()) {
		const auto found = around.find(key);
		if(found != around.end()) return &*found;
		return make ? &around[key] : nullptr;
	}
	if(!around.is_array() || key.empty() || key.size() > 9 || key.find_first_not_of("0123456789") != std::string::npos)
		return nullptr;
	const std::size_t index = std::stoul(key);
	if(index < around.size()) return &around[index];
	if(!make || index != around.size()) return nullptr;
	around.push_back(nullptr);
	return &around.back();
}

/// Puts a value under a key of an object, or at an index of a list.
/// @param around The object or list.
/// @param key The key or index.
/// @param place The value's place in the state.
/// @param value The value.
/// @param marks Told what changed, when another device writes; else nullptr.
/// @return Whether there is such a place.
bool put(json& around, const std::string& key, const std::string& place, const json& value, DeviceMarks* marks) {
	const json* const lying = marks ? childOf(around, key, false) : nullptr;
	const std::optional<json> before = lying ? std::optional(*lying) : std::nullopt;
	json* const target = childOf(around, key, true);
	if(!target) return false;
	*target = value;
	if(marks) marks->changed(place, before ? &*before : nullptr, target);
	return true;
}

/// Takes out what is under a key of an object, or at an index of a list, if anything is.
/// @param around The object or list.
/// @param key The key or index.
/// @param pointer Its place in the state.
/// @param marks Told what changed, when another device writes; else nullptr.
/// @return true.
bool takeOut(json& around, const std::string& key, const json::json_pointer& pointer, DeviceMarks* marks) {
	if(around.is_object()) {
		around.erase(key);
		if(marks) marks->changed(pointer.to_string(), nullptr, nullptr);
	} else if(const json* const item = childOf(around, key, false)) {
		const std::ptrdiff_t index = item - &around[0];
		around.erase(around.begin() + index);
		if(marks) marks->moved(pointer.parent_pointer().to_string(), static_cast<std::size_t>(index), 1, true);
	}
	return true;
}

} // namespace

void Mirror::set(MirrorHooks hooks) {
	hooks_ = std::move(hooks);
	on_ = true;
	engine_.programs.reload();
}

void Mirror::setPeers(const json& names) {
	json peers = json::array();
	for(const json& name : names)
		if(name.is_string()) peers.push_back({{"author", name}});
	if(peers == peers_) return;
	peers_ = std::move(peers);
	engine_.document.markVariableChanged("peers");
	engine_.reconciler.requestStateUpdate();
}

data::Store& Mirror::records() { return engine_.data.mainStore(); }

const std::string& Mirror::locale() const { return engine_.document.hostLocale(); }

std::optional<std::filesystem::path> Mirror::file(const std::string& name) const {
	if(folder().empty()) return std::nullopt;
	std::filesystem::path file = folder() / name;
	return engine_.document.images().allows(file) ? std::optional(std::move(file)) : std::nullopt;
}

const std::filesystem::path& Mirror::folder() const { return engine_.document.baseDirectory(); }

bool Mirror::replace(const std::string& place, const json* value) {
	json* around = &engine_.versions.state();
	const json::json_pointer pointer(place);
	if(pointer.empty()) return false;
	std::vector<std::string> keys;
	for(json::json_pointer rest = pointer; !rest.empty(); rest.pop_back()) keys.push_back(rest.back());
	const std::string last = keys.front();
	keys.erase(keys.begin());
	for(const std::string& key : keys | std::views::reverse) {
		around = childOf(*around, key, value != nullptr);
		if(!around) return value == nullptr; // nothing there to remove
	}
	const bool device = engine_.authority && followsDeviceWrite(engine_.authority->authors);
	DeviceMarks* const marks = device ? &engine_.deviceWrites.marks() : nullptr;
	if(!(value ? put(*around, last, place, *value, marks) : takeOut(*around, last, pointer, marks))) return false;
	{
		std::optional<DocumentContext::OwnMarks> own; // said above, part by part
		if(device) own.emplace(engine_.document);
		engine_.document.markStateChanged(pointer);
	}
	engine_.reconciler.requestStateUpdate();
	return true;
}

bool Mirror::person() const {
	if(!on_) return true;
	if(cause_ != Cause::Unsaid) return cause_ == Cause::Person;
	return update_ || engine_.hostRunning > 0 || engine_.personRouting();
}

void Mirror::wrote(std::string_view place) {
	if(!on_ || telling_) return;
	const bool person = this->person();
	personActed_ = personActed_ || person;
	std::vector<std::string>& places = person ? writes_.person : writes_.others;
	if(!places.empty() && (places.back() == place || places.front().empty())) return; // noted already
	if(place.empty() || places.size() >= maxChangedPaths) places.assign(1, std::string());
	else places.emplace_back(place);
}

void Mirror::leave() {
	--depth_;
	if(!on_) return;
	personActed_ = personActed_ || person();
	if(depth_ == 0) tell();
}

void Mirror::beginUpdate() {
	if(!on_) return;
	if(depth_ == 0) tell();
	update_ = std::exchange(personActed_, false);
}

void Mirror::forget() { writes_ = {}; }

void Mirror::tell() {
	if(telling_ || (writes_.person.empty() && writes_.others.empty())) return;
	const auto unshared = [this](const std::string& place) {
		return std::ranges::none_of(hooks_.shared, [&](const std::string& shared) { return overlaps(place, shared); });
	};
	MirroredWrites writes = std::exchange(writes_, {});
	std::erase_if(writes.person, unshared);
	std::erase_if(writes.others, unshared);
	if(!hooks_.wrote || (writes.person.empty() && writes.others.empty())) return;
	telling_ = true;
	try {
		hooks_.wrote(writes);
	} catch(...) {
		telling_ = false;
		throw;
	}
	telling_ = false;
}

bool Mirror::sharedRead(std::string_view place, int depth) const {
	if(contains(places::data, place)) return true; // the records are every device's
	if(contains(places::computed, place) && place.size() > places::computed.size() + 1) {
		const ReadSet* reads = engine_.computed.readsAt(place);
		return reads && !reads->always && depth < maxComputedReads &&
		       std::ranges::all_of(reads->paths, [&](const std::string& read) { return sharedRead(read, depth + 1); });
	}
	return std::ranges::any_of(hooks_.shared, [&](const std::string& shared) { return contains(shared, place); });
}

bool Mirror::homeWatches(const ReadSet& reads) const {
	return on_ && !reads.always && !reads.paths.empty() &&
	       std::ranges::all_of(reads.paths, [this](const std::string& place) { return sharedRead(place, 0); });
}

std::optional<bool> Mirror::stop(const Running& step) const {
	if(!on_) {
		const std::string_view name = review_ ? std::string_view() : oneOf(step.step, reviewSteps);
		if(name.empty()) return std::nullopt;
		return refuse(step, "\"" + std::string(name) + "\" isn't for the people this app is shown to");
	}
	// The home asks and writes these itself, when its own timer or watch gets there
	const bool written =
	    !oneOf(step.step, recordSteps).empty() || step.step.contains("ask") || step.step.contains("patch");
	if(written && !person()) return true;
	const std::string_view name = oneOf(step.step, homeSteps);
	if(name.empty()) return std::nullopt;
	return refuse(step,
	              "\"" + std::string(name) + "\" runs only on the computer this app is open on, not on this device");
}

bool Mirror::refuse(const Running& step, const std::string& message) {
	log(LogLevel::Info, "AffrescoUI screen: " + step.where + ": " + message);
	const Followers followers = followersOf(step);
	followers.outcome->vars = json{{"error", {{"code", "notAllowed"}, {"message", message}}}};
	followers.failed();
	return true;
}

} // namespace affresco::format
