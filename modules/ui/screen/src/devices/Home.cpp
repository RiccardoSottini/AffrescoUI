/// @file
/// DeviceHome::State: what changed in an app's home, and telling each device (Home.hpp).

#include "Home.hpp"

#include "DeviceMarks.hpp"
#include "DeviceWrites.hpp"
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

constexpr std::size_t maxAgents = 16;    ///< Agents a device is told of.
constexpr std::size_t maxAgentName = 64; ///< The longest name it is told.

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
	updates.emplace_back(&impl.repository.onReviewChanged,
	                     impl.repository.onReviewChanged.connect(later(&State::reviewChanged)));
	agents = agentsHere();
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

json DeviceHome::State::agentsHere() const {
	json answering = json::array();
	const json coordination = impl.repository.coordination();
	for(const json& peer : member(coordination, "peers")) {
		const std::string name = textOf(peer, "author").substr(0, maxAgentName);
		if(answering.size() < maxAgents && (name == "agent" || name.starts_with("agent/"))) answering.push_back(name);
	}
	return answering;
}

void DeviceHome::State::reviewChanged() {
	json now = agentsHere();
	if(now == agents) return;
	agents = std::move(now);
	deliver();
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
			const Work work(device->visitor->owed); // paid with its next message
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
	bool begun = false;
	for(const std::string& root : shared)
		if(!only || meetsAny(root, *only)) absorbPlace(author, root, root, begun);
	if(!only) behind = false;
	absorbRecords(author);
}

void DeviceHome::State::absorbPlaces(const std::string& author, const std::vector<std::string>& places) {
	bool begun = false;
	for(const std::string& place : places)
		for(const std::string& root : shared)
			if(isWithin(place, root)) absorbPlace(author, place, root, begun);
	absorbRecords(author);
}

void DeviceHome::State::absorbPlace(const std::string& author, const std::string& place, const std::string& root,
                                    bool& begun) {
	std::vector<PlaceChange> changes;
	addChanges(valueAt(values, place), valueAt(impl.repository.state(), place), place, changes);
	if(changes.empty()) return;
	if(!begun) log.begin();
	begun = true;
	const bool own = author.empty() && !impl.runtime.deviceWrites().ledTo();
	for(const PlaceChange& change : changes) {
		log.note(change.place, root, author);
		put(values, change);
		if(!change.value) continue;
		if(own) offerFiles(*change.value, impl.runtime.deviceWrites().marks().parts(change.place));
		else if(!author.empty()) files.exclude(*change.value);
	}
}

void DeviceHome::State::absorbRecords(const std::string& author) {
	data::Store& records = impl.runtime.mirror().records();
	const bool same = readFrom == &records;
	if(same && recordsAt == records.changes()) return;
	const auto written = same ? records.writtenSince(recordsAt) : std::nullopt;
	recordsAt = records.changes();
	readFrom = &records;
	log.begin();
	if(!written) { // another store, or more than it remembers one by one
		for(const auto& [name, model] : records.models()) log.noteAll(name);
		return;
	}
	const bool own = author.empty() && !impl.runtime.deviceWrites().ledTo();
	for(const data::WrittenRecord& record : *written) {
		log.note({record.collection, record.id}, author);
		if(!own && author.empty()) continue;
		const auto now = records.get(record.collection, record.id);
		if(now && own)
			offerFiles(now->fields,
			           impl.runtime.deviceWrites().marks().parts(format::recordPlace(record.collection, record.id)));
		else if(now) files.exclude(now->fields);
	}
}

bool DeviceHome::State::followDocument() {
	std::string now = impl.repository.head().id;
	if(now == head) return false;
	head = std::move(now);
	const json& document = impl.repository.document();
	readRules(document);
	unsendable = readableProblem();
	if(limited)
		files.offerDocument(
		    impl.repository.readableOf(document, deviceAuthor),
		    member(impl.repository.readableOf(impl.repository.sourceDocument(), deviceAuthor), "program"));
	else files.offerDocument(document, member(impl.repository.sourceDocument(), "program"));
	std::vector<std::string> places = format::sharedPlaces(document);
	if(following && places == shared) return false;
	following = true;
	shared = std::move(places);
	values = json::object();
	for(const std::string& root : shared)
		if(const json* value = valueAt(impl.repository.state(), root)) put(values, {root, *value});
	sharedSince = log.begin();
	behind = false;
	for(const std::shared_ptr<Device>& device : list) device->head.clear();
	absorbRecords({});
	return true;
}

void DeviceHome::State::offerFiles(const json& value, const format::MarkedParts& marked) {
	for(const std::string& part : marked) // what another device named, wherever it was copied, whenever the home began
		if(const json* const theirs = part.empty() ? &value : valueAt(value, part)) files.exclude(*theirs);
	files.offer(value);
}

void DeviceHome::State::deliver() {
	for(const std::shared_ptr<Device>& device : std::vector(list)) deliver(*device);
}

void DeviceHome::State::deliver(Device& device) {
	if(!device.ready || elsewhere()) return;
	if(!unsendable.empty()) return drop(device, unsendable, true);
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
	json document = impl.repository.readableOf(impl.repository.committedView(), deviceAuthor);
	document.erase("state");
	hideInitialValues(document);
	json state = readableState(std::exchange(device.visitor->begun, true) ? laterState() : firstState());
	device.head = head;
	device.known = device.pagedAt = log.latest();
	device.opening = true;
	device.answers = json::array();
	device.again.clear();
	device.againPlaces.clear();
	device.pages.clear();
	const data::Store& records = impl.runtime.mirror().records();
	for(const auto& [name, model] : records.models())
		if(!hides(name)) device.pages.push_back({name, 0});
	const json message = {{"type", "snapshot"},
	                      {"protocol", protocolVersion},
	                      {"home", token},
	                      {"seq", device.known},
	                      {"head", head},
	                      {"app", impl.app ? impl.app->name : std::string()},
	                      {"locale", impl.runtime.mirror().locale()},
	                      {"document", std::move(document)},
	                      {"authors", authorsFor()},
	                      {"limited", limited},
	                      {"state", std::move(state)},
	                      {"agents", agents},
	                      {"can", json::array({canContinue, canShowPart})},
	                      {"files", files.listed(0)}};
	device.agents = agents;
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

bool DeviceHome::State::upToDate(const Device& device) const {
	return device.known == log.latest() && device.head == head && device.files == files.count() &&
	       device.agents == agents && device.answers.empty() && device.again.empty() && device.againPlaces.empty();
}

json DeviceHome::State::changesFor(Device& device) {
	if(upToDate(device)) return nullptr;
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
	if(device.agents != agents) message["agents"] = device.agents = agents;
	if(json state = stateFor(device); !state.empty()) message["state"] = std::move(state);
	if(json records = recordsFor(device); !records.empty()) message["records"] = std::move(records);
	if(!device.answers.empty()) message["answers"] = std::exchange(device.answers, json::array());
	for(const std::string& collection : log.collectionsSince(device.pagedAt))
		if(!hides(collection)) device.pages.push_back({collection, 0});
	device.pagedAt = log.latest();
	device.again.clear();
	device.againPlaces.clear();
	const bool told = message.size() > 1U;
	device.known = log.latest();
	if(!told) return nullptr;
	message["seq"] = device.known;
	return message;
}

json DeviceHome::State::stateFor(const Device& device) const {
	std::set<std::string, std::less<>> lacking = device.againPlaces;
	for(std::string& place : log.placesSince(device.known, device.author)) lacking.insert(std::move(place));
	if(lacking.empty()) return json::array();
	const json readable = limited ? readableState(values) : json();
	std::vector<PlaceChange> places;
	for(const std::string& place : outermost(lacking)) {
		const json* value = valueAt(limited ? readable : values, place);
		if(!value && hidesPlace(place)) continue;
		places.push_back({place, value ? std::optional(*value) : std::nullopt});
	}
	return toMessage(places);
}

json DeviceHome::State::authorsFor() const {
	json authors = impl.repository.programAuthors();
	if(!limited) return authors;
	return impl.repository.readableOf({{"program", std::move(authors)}}, deviceAuthor).value("program", json::object());
}

json DeviceHome::State::commitFor(const Device& device) const {
	const vcs::Repository& repository = impl.repository;
	try {
		json own = json::array(); // the keys the versions between added that each device keeps to itself
		for(const json& operation : repository.stateOperations(device.head, head))
			if(const auto added = ownAddition(operation))
				own.push_back({{"op", "add"}, {"path", "/state" + added->place}, {"value", operation["value"]}});
		const CommitInfo commit = repository.head();
		return {{"head", head},
		        {"patch", limited ? hidingInitialValues(repository.readableDiff(device.head, head, deviceAuthor))
		                          : repository.diff(device.head, head)},
		        {"own", std::move(own)},
		        {"authors", authorsFor()},
		        {"author", commit.author},
		        {"message", limited ? "The app changed" : commit.message}}; // which may tell what a rule keeps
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
	std::string hidden;
	for(const auto& [collection, id] : keys) { // in order, so each collection's come together
		const bool begins = groups.empty() || groups.back()["collection"] != collection;
		if(collection == hidden) continue;
		if(begins && (hides(collection) || !records.models().contains(collection))) {
			hidden = collection;
			continue;
		}
		if(begins) groups.push_back({{"collection", collection}, {"put", json::array()}, {"gone", json::array()}});
		if(const auto record = records.placed(collection, id)) groups.back()["put"].push_back(toMessage(*record));
		else groups.back()["gone"].push_back(id);
	}
	return groups;
}

} // namespace affresco
