/// @file
/// DeviceHome::State: what changed in an app's home, and telling each device (Home.hpp).

#include "Home.hpp"

#include "Mirror.hpp"

#include "affresco/core/Log.hpp"
#include "affresco/format/Devices.hpp"

#include <algorithm>
#include <ranges>
#include <span>

namespace affresco {

using namespace devices;

namespace {

constexpr std::size_t pageRecords = 256;                ///< Records in one page.
constexpr std::size_t pageBytes = std::size_t{1} << 20; ///< About its size: a page ends past this.
constexpr std::size_t recordsLooked = 65536;            ///< Records whose files are looked for at first.

/// Whether a place meets any of a list.
/// @param place The place.
/// @param places The list.
/// @return Whether it does.
bool meetsAny(std::string_view place, std::span<const std::string> places) {
	return std::ranges::any_of(places, [&](const std::string& other) { return meet(place, other); });
}

} // namespace

DeviceHome::State::State(DeviceHome& owner, Screen::Impl& modules)
    : home(owner), impl(modules), files(modules.runtime, modules.repository) {}

DeviceHome::State::~State() {
	for(const auto& [signal, connection] : updates) signal->disconnect(connection);
	impl.repository.onDecision.disconnect(decisions);
	impl.answered = nullptr;
}

void DeviceHome::State::follow() {
	const auto later = [this](void (State::*run)()) {
		return [self = weak_from_this(), run] {
			if(const std::shared_ptr<State> state = self.lock()) (state.get()->*run)();
		};
	};
	updates.emplace_back(&impl.runtime.onUpdated, impl.runtime.onUpdated.connect(later(&State::updated)));
	decisions = impl.repository.onDecision.connect([self = weak_from_this()](const Decision& decision) {
		if(const std::shared_ptr<State> state = self.lock()) state->decided(decision);
	});
	impl.answered = [self = weak_from_this()](const json& reply) {
		const std::shared_ptr<State> state = self.lock();
		return state && state->answered(reply);
	};
}

bool DeviceHome::State::elsewhere() const {
	return impl.images.rendering() || impl.repository.previewing() || impl.repository.previewedCommit();
}

void DeviceHome::State::updated() {
	if(list.empty() || elsewhere()) {
		behind = true; // looked at again when someone is there to tell
		return;
	}
	for(const std::shared_ptr<Device>& device : std::vector(list)) {
		const std::deque<json> messages = std::exchange(device->held, {});
		device->heldBytes = 0;
		for(const json& message : messages) {
			if(device->gone) break;
			try {
				take(*device, message);
			} catch(const std::exception& error) {
				drop(*device, error.what(), true);
			}
		}
	}
	const auto changes = impl.runtime.lastChanges();
	if(behind || !changes) {
		absorb({});
	} else if(!changes->empty()) {
		const std::vector<std::string> only(changes->begin(), changes->end());
		absorb({}, &only);
	} else {
		absorbRecords({});
	}
	deliver();
}

void DeviceHome::State::absorb(const std::string& author, const std::vector<std::string>* only) {
	if(followDocument()) return; // every place was read again
	const json& state = impl.repository.state();
	std::vector<PlaceChange> changes;
	bool begun = false;
	for(const std::string& root : shared) {
		if(only && !meetsAny(root, *only)) continue;
		changes.clear();
		addChanges(valueAt(values, root), valueAt(state, root), root, changes);
		if(changes.empty()) continue;
		if(!begun) log.begin();
		begun = true;
		for(const PlaceChange& change : changes) {
			log.note(change.place, root, author);
			put(values, change);
			if(author.empty() && change.value) files.offer(*change.value); // a file a device names is never looked up
		}
	}
	if(!only) behind = false;
	absorbRecords(author);
}

void DeviceHome::State::absorbRecords(const std::string& author) {
	data::Store& records = impl.runtime.mirror().records();
	const bool same = readFrom == &records;
	if(same && recordsAt == records.changes()) return;
	const auto written = same ? records.writtenSince(recordsAt) : std::nullopt;
	recordsAt = records.changes();
	readFrom = &records;
	log.begin();
	if(!same) offerRecords();
	if(!written) { // another store, or more than it remembers one by one
		for(const auto& [name, model] : records.models()) log.noteAll(name);
		return;
	}
	for(const data::WrittenRecord& record : *written) {
		log.note({record.collection, record.id}, author);
		if(!author.empty()) continue;
		if(const auto now = records.get(record.collection, record.id)) files.offer(now->fields);
	}
}

void DeviceHome::State::offerRecords() {
	const data::Store& records = impl.runtime.mirror().records();
	std::size_t looked = 0;
	for(const auto& [name, model] : records.models()) {
		std::int64_t after = 0;
		for(bool more = true; more && looked < recordsLooked;) {
			const std::vector<data::PlacedRecord> page = records.placedAfter(name, after, pageRecords);
			for(const data::PlacedRecord& record : page) files.offer(record.record.fields);
			more = page.size() == pageRecords;
			looked += page.size();
			if(more) after = page.back().sequence;
		}
	}
}

bool DeviceHome::State::followDocument() {
	std::string now = impl.repository.head().id;
	if(now == head) return false;
	head = std::move(now);
	const json& document = impl.repository.document();
	files.offerDocument(document, member(impl.repository.sourceDocument(), "program"));
	std::vector<std::string> places = format::sharedPlaces(document);
	if(following && places == shared) return false;
	following = true;
	shared = std::move(places);
	values = json::object();
	for(const std::string& root : shared)
		if(const json* value = valueAt(impl.repository.state(), root)) {
			put(values, {root, *value});
			files.offer(*value);
		}
	sharedSince = log.begin();
	behind = false;
	for(const std::shared_ptr<Device>& device : list) device->head.clear();
	absorbRecords({});
	return true;
}

void DeviceHome::State::deliver() {
	for(const std::shared_ptr<Device>& device : std::vector(list)) deliver(*device);
}

void DeviceHome::State::deliver(Device& device) {
	if(!device.ready || elsewhere()) return;
	while(!device.gone && device.sent - device.got < FlowLimits::messages) {
		if(!device.notices.empty()) {
			const json notice = std::move(device.notices.front());
			device.notices.pop_front();
			send(device, notice);
		} else if(device.head.empty()) {
			sendSnapshot(device);
		} else if(!device.pages.empty()) {
			sendPage(device);
		} else if(device.opening) {
			device.opening = false;
			send(device, json::object({{"type", "ready"}}));
		} else {
			const json changes = changesFor(device);
			if(changes.is_null()) return;
			send(device, changes);
		}
	}
}

void DeviceHome::State::send(Device& device, const json& message) {
	++device.sent;
	sendMessage(*device.channel, message);
}

void DeviceHome::State::sendSnapshot(Device& device) {
	json document = impl.repository.committedView();
	json state = json::object();
	if(const auto found = document.find("state"); found != document.end()) {
		state = std::move(*found);
		document.erase(found);
	}
	device.head = head;
	device.known = device.pagedAt = log.latest();
	device.opening = true;
	device.answers = json::array();
	device.again.clear();
	device.pages.clear();
	const data::Store& records = impl.runtime.mirror().records();
	for(const auto& [name, model] : records.models()) device.pages.push_back({name, 0});
	const json message = {{"type", "snapshot"},
	                      {"protocol", protocolVersion},
	                      {"home", token},
	                      {"seq", device.known},
	                      {"head", head},
	                      {"app", impl.app ? impl.app->name : std::string()},
	                      {"locale", impl.runtime.mirror().locale()},
	                      {"document", std::move(document)},
	                      {"authors", impl.repository.programAuthors()},
	                      {"state", std::move(state)},
	                      {"files", files.listed(0)}};
	device.files = files.count();
	send(device, message);
}

void DeviceHome::State::sendPage(Device& device) {
	Page& page = device.pages.front();
	const data::Store& records = impl.runtime.mirror().records();
	const bool first = page.after == 0;
	json put = json::array();
	std::size_t bytes = 0;
	const std::vector<data::PlacedRecord> found = records.placedAfter(page.collection, page.after, pageRecords);
	for(const data::PlacedRecord& record : found) {
		bytes += record.record.fields.dump().size();
		put.push_back(toMessage(record));
		page.after = record.sequence;
		if(bytes > pageBytes) break;
	}
	const bool last = put.size() == found.size() && found.size() < pageRecords;
	const json message = {
	    {"type", "records"}, {"collection", page.collection}, {"first", first}, {"put", std::move(put)}};
	if(last) device.pages.pop_front();
	send(device, message);
}

json DeviceHome::State::changesFor(Device& device) {
	if(device.known == log.latest() && device.head == head && device.files == files.count() && device.answers.empty() &&
	   device.again.empty())
		return nullptr;
	json message = {{"type", "changes"}};
	if(device.head != head) {
		message["commit"] = commitFor(device);
		if(message["commit"].is_null()) { // too far apart to tell: the app as it is
			device.head.clear();
			sendSnapshot(device);
			return nullptr;
		}
		device.head = head;
	}
	if(files.count() > device.files) message["files"] = files.listed(std::exchange(device.files, files.count()));
	if(json state = stateFor(device); !state.empty()) message["state"] = std::move(state);
	if(json records = recordsFor(device); !records.empty()) message["records"] = std::move(records);
	if(!device.answers.empty()) message["answers"] = std::exchange(device.answers, json::array());
	for(const std::string& collection : log.collectionsSince(device.pagedAt)) device.pages.push_back({collection, 0});
	device.pagedAt = log.latest();
	device.again.clear();
	const bool told = message.size() > 1U;
	device.known = log.latest();
	if(!told) return nullptr;
	message["seq"] = device.known;
	return message;
}

json DeviceHome::State::stateFor(const Device& device) const {
	std::vector<PlaceChange> places;
	for(const std::string& place : log.placesSince(device.known, device.author)) {
		const json* value = valueAt(values, place);
		places.push_back({place, value ? std::optional(*value) : std::nullopt});
	}
	return toMessage(places);
}

json DeviceHome::State::commitFor(const Device& device) const {
	const vcs::Repository& repository = impl.repository;
	try {
		json own = json::array(); // what the versions between wrote to the places each device keeps to itself
		for(const json& operation : repository.stateOperations(device.head, head)) {
			const std::string place = textOf(operation, "path").substr(std::string_view("/state").size());
			const std::string from = textOf(operation, "from");
			if(!place.empty() && !meetsAny(place, shared) && from.empty()) own.push_back(operation);
		}
		const CommitInfo commit = repository.head();
		return {{"head", head},
		        {"patch", repository.diff(device.head, head)},
		        {"own", std::move(own)},
		        {"authors", repository.programAuthors()},
		        {"author", commit.author},
		        {"message", commit.message}};
	} catch(const std::exception& error) {
		affresco::log(LogLevel::Info, std::string("AffrescoUI devices: a device gets the whole app: ") + error.what());
		return nullptr;
	}
}

json DeviceHome::State::recordsFor(const Device& device) const {
	const data::Store& records = impl.runtime.mirror().records();
	std::set<RecordKey> keys = device.again;
	for(RecordKey& key : log.recordsSince(device.known)) keys.insert(std::move(key));
	json groups = json::array();
	for(const auto& [collection, id] : keys) { // in order, so each collection's come together
		if(groups.empty() || groups.back()["collection"] != collection)
			groups.push_back({{"collection", collection}, {"put", json::array()}, {"gone", json::array()}});
		if(const auto record = records.placed(collection, id)) groups.back()["put"].push_back(toMessage(*record));
		else groups.back()["gone"].push_back(id);
	}
	return groups;
}

} // namespace affresco
