/// @file
/// DeviceHome::State: what devices send an app's home, each message checked as anyone's (Home.hpp).

#include "Home.hpp"

#include "DeviceMarks.hpp"
#include "DeviceWrites.hpp"
#include "Limits.hpp"
#include "Mirror.hpp"
#include "StateTypes.hpp"

#include "affresco/core/Assets.hpp"
#include "affresco/core/Log.hpp"
#include "affresco/format/Devices.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <format>
#include <ranges>

namespace affresco {

using namespace devices;

namespace {

constexpr std::size_t maxShortText = 256; ///< An id, a type or a title in a message.
constexpr std::size_t noticesKept = 64;   ///< Replies and decisions waiting for one device.
constexpr std::size_t deepestValue = 96;  ///< How deep a value may lie in the state after a device's write.
constexpr std::size_t measured = std::size_t{1} << 20; ///< The state is measured again after this much is written.
constexpr std::size_t proposalsKept = 64;              ///< Proposals whose sender is remembered: the open ones.
constexpr std::size_t numberedKept = 512;              ///< Numbered records devices made that are remembered.
constexpr std::size_t mostDigits = 15;                 ///< The longest number in an id.
constexpr std::size_t numbersTried = 1000;             ///< Numbers tried for a free one, past one for each record.

/// A text of a message, of a bounded length.
/// @param message The message.
/// @param key Its member.
/// @param most The longest.
/// @return It.
/// @throws DocumentError If it isn't there, is empty or is longer.
std::string required(const json& message, const char* key, std::size_t most = maxShortText) {
	std::string text = textOf(message, key);
	if(text.empty() || text.size() > most) throw DocumentError(std::string("a message without a proper ") + key);
	return text;
}

/// How deep a value goes.
/// @param value The value.
/// @return 0 for one that isn't an object or a list.
std::size_t depthOf(const json& value) { // NOLINT(misc-no-recursion): parseUntrusted() bounds it
	if(!value.is_structured()) return 0;
	std::size_t depth = 0;
	for(const json& inside : value) depth = std::max(depth, depthOf(inside));
	return depth + 1;
}

/// About how long a value is as JSON.
/// @param value The value.
/// @return Its size, or more than any message's.
std::size_t sizeOf(const json& value) { return format::approximateBytes(value, HomeLimits::messageBytes); }

/// Whether records a device sends have the shape they should.
/// @param records They: a list of `{"collection", "id", "base"?, "fields"?}`.
/// @param latest The latest change here: none can be based on a later one.
/// @return Whether they do.
bool areRecords(const json& records, std::uint64_t latest) {
	if(!records.is_array() || records.size() > HomeLimits::recordChanges) return false;
	return std::ranges::all_of(records, [latest](const json& record) {
		const json& fields = member(record, "fields");
		return !textOf(record, "collection").empty() && !textOf(record, "id").empty() &&
		       numberOf(record, "base") <= latest && (fields.is_object() || !record.contains("fields"));
	});
}

/// The assets of a change of the app, with only what a device may bring: their content.
/// @param assets They, from the device.
/// @return They.
/// @throws DocumentError If one is anything else.
json assetsOf(const json& assets) {
	json list = json::array();
	if(!assets.is_array() || assets.size() > maxAssets) throw DocumentError("a change with malformed assets");
	for(const json& asset : assets) {
		json kept = {{"name", required(asset, "name")}, {"type", required(asset, "type")}};
		const char* content = member(asset, "text").is_string() ? "text" : "data";
		if(!member(asset, content).is_string()) throw DocumentError("an asset without content");
		kept[content] = asset[content];
		list.push_back(std::move(kept));
	}
	return list;
}

/// The id with the next number: "FLO-21" gives "FLO-22", "007" gives "008".
/// @param id The id.
/// @return It; empty if it doesn't end in a number.
std::string nextNumbered(const std::string& id) {
	const std::size_t digits = id.size() - 1U - id.find_last_not_of("0123456789"); // npos + 1 is 0
	if(digits == 0 || digits > mostDigits) return {};
	const std::string number = id.substr(id.size() - digits);
	return id.substr(0, id.size() - digits) + std::format("{:0{}}", std::stoll(number) + 1, digits);
}

/// Finds free numbers for the records of one message: each number is tried once, and a bounded count of them.
class FreeNumbers {
public:
	/// Starts with the numbers the message itself uses as taken.
	/// @param records The message's changes of the records.
	/// @param free Tells whether a record's key is free at the home.
	FreeNumbers(const json& records, std::function<bool(const RecordKey&)> free)
	    : free_(std::move(free)), tries_(records.size() + numbersTried) {
		for(const json& record : records) taken_.insert({textOf(record, "collection"), textOf(record, "id")});
	}

	/// The next free number after a record's, now taken.
	/// @param key The record's key.
	/// @return The id; empty when it doesn't end in a number, or too many were tried.
	std::string after(const RecordKey& key) {
		const std::string prefix = key.second.substr(0, key.second.find_last_not_of("0123456789") + 1U);
		std::string& last = last_.try_emplace({key.first, prefix}, key.second).first->second;
		while(tries_ > 0) {
			--tries_;
			std::string id = nextNumbered(last);
			if(id.empty()) break;
			last = std::move(id);
			if(free_({key.first, last}) && taken_.insert({key.first, last}).second) return last;
		}
		return {};
	}

private:
	std::function<bool(const RecordKey&)> free_; ///< Whether a key is free at the home.
	std::size_t tries_;                          ///< Numbers it may still try.
	std::set<RecordKey> taken_;                  ///< The keys the message uses.
	std::map<RecordKey, std::string> last_;      ///< The last id tried, by collection and what comes before the number.
};

/// The latest change a device knew of when it changed a record.
/// @param record The change.
/// @param base The message's.
/// @return The record's own, else the message's.
std::uint64_t baseOf(const json& record, std::uint64_t base) {
	return record.contains("base") ? numberOf(record, "base") : base;
}

/// Gives a record another id, in its change and in the fields that held it.
/// @param record The change.
/// @param id The id.
void giveId(json& record, const std::string& id) {
	const std::string was = textOf(record, "id");
	if(was == id) return;
	record["id"] = id;
	if(const auto fields = record.find("fields"); fields != record.end())
		for(json& value : *fields)
			if(value == was) value = id;
}

/// Turns the references of a record to the ids their records have here.
/// @param fields The record's fields.
/// @param model Its model.
/// @param idHere Gives the id here of a record, by its key as the device names it.
void followIds(json& fields, const data::Model& model, const std::function<std::string(const RecordKey&)>& idHere) {
	for(auto& [name, value] : fields.items()) {
		const auto known = model.fields.find(name);
		if(known == model.fields.end()) continue;
		const data::Field& field = known->second;
		const bool list = field.type == data::FieldType::List && field.of && value.is_array();
		const data::Field& kind = list ? *field.of : field;
		if(kind.type != data::FieldType::Reference) continue;
		const auto follow = [&](json& id) {
			if(id.is_string()) id = idHere({kind.to, id.get<std::string>()});
		};
		if(list) std::ranges::for_each(value, follow);
		else follow(value);
	}
}

/// The first key of each place.
/// @param places The places.
/// @return The keys, unescaped and as places ("/board"), each once.
std::set<std::string> topPlaces(const std::vector<PlaceChange>& places) {
	std::set<std::string> tops;
	for(const PlaceChange& change : places) tops.insert(change.place.substr(0, change.place.find('/', 1)));
	return tops;
}

} // namespace

bool DeviceHome::State::settle(Visitor& visitor, double now) {
	if(!visitor.work.spend(visitor.owed, now)) return false;
	visitor.owed = 0.0;
	return true;
}

void DeviceHome::State::receive(Device& device, const std::string& text) {
	if(device.gone) return;
	const std::shared_ptr<Visitor> visitor = device.visitor; // all it costs here, whatever the message
	try {
		const double now = secondsNow();
		if(!visitor->messages.spend(1.0, now) || !visitor->bytes.spend(static_cast<double>(text.size()), now))
			throw DocumentError("more messages than a device may send");
		if(!settle(*visitor, now)) throw DocumentError("more work than a device may give");
		const Work work(visitor->owed);
		if(const std::optional<json> message = device.parts.take(text)) take(device, *message);
	} catch(const std::exception& error) {
		drop(device, error.what(), true);
	}
}

void DeviceHome::State::take(Device& device, const json& message) {
	const std::string type = textOf(message, "type");
	if(type == "hello") return hello(device, message);
	if(!device.ready) throw DocumentError("a message before \"hello\"");
	if(type == "got") {
		const std::uint64_t got = numberOf(message, "count");
		if(got < device.got || got > device.sent) throw DocumentError("a message about more than was sent");
		device.got = got;
		return deliver(device);
	}
	if(type == "file") return sendFile(device, message);
	if(type == "again") {
		if(!device.visitor->requests.spend(1.0, secondsNow()))
			throw DocumentError("more requests than a device may make");
		device.head.clear();
		return deliver(device);
	}
	takeForApp(device, type, message);
}

void DeviceHome::State::takeForApp(Device& device, const std::string& type, const json& message) {
	const auto handler = type == "write"      ? &State::write
	                     : type == "change"   ? &State::change
	                     : type == "ask"      ? &State::ask
	                     : type == "cancel"   ? &State::cancel
	                     : type == "continue" ? &State::offered
	                     : type == "left"     ? &State::left
	                                          : nullptr;
	if(!handler) throw DocumentError("a message a device can't send");
	if(!elsewhere()) return (this->*handler)(device, message);
	device.heldBytes += format::approximateBytes(message, HomeLimits::heldBytes);
	if(device.held.size() >= HomeLimits::heldMessages || device.heldBytes > HomeLimits::heldBytes)
		throw DocumentError("more changes than can wait while another version is open");
	device.held.push_back(message);
}

void DeviceHome::State::hello(Device& device, const json& message) {
	if(device.ready) throw DocumentError("a second \"hello\"");
	if(numberOf(message, "protocol") != static_cast<std::uint64_t>(protocolVersion))
		throw DocumentError("this app and this device are of different versions: update the older one");
	device.author = device.id + "/" + required(message, "mirror", 64);
	device.ready = true;
	if(!elsewhere() && behind) absorb({});
	const json& known = member(message, "known");
	const std::uint64_t seq = numberOf(known, "seq");
	const bool here = textOf(known, "home") == token && seq >= sharedSince && seq <= log.latest() && !head.empty();
	if(here) {
		device.head = required(known, "head", 64);
		device.known = seq;
		device.pagedAt = seq;
		send(device, json::object({{"type", "resumed"}}));
	}
	beginView(device, message);
	deliver(device);
}

void DeviceHome::State::sendFile(Device& device, const json& message) {
	const std::string sha256 = required(message, "sha256", 64);
	if(sha256.size() != 64 || sha256.find_first_not_of("0123456789abcdef") != std::string::npos)
		throw DocumentError("a file asked for by something else than its hash");
	const std::uint64_t offset = numberOf(message, "offset");
	json answer = {{"type", "file"}, {"sha256", sha256}, {"offset", offset}};
	if(const std::optional<std::string> piece = files.piece(sha256, offset)) answer["data"] = encodeBase64(*piece);
	sendMessage(*device.channel, answer); // one for each asked: a device asks for the next when it has it
}

/* Changes of the state and the records */

void DeviceHome::State::write(Device& device, const json& message) {
	const std::uint64_t base = numberOf(message, "base");
	auto places = changesIn(message.value("state", json::array()), HomeLimits::stateChanges);
	json records = message.value("records", json::array());
	if(!places || !areRecords(records, log.latest()) || base > log.latest()) throw DocumentError("a malformed change");
	const double now = secondsNow();
	if(!device.visitor->places.spend(static_cast<double>(places->size()), now) ||
	   !device.visitor->records.spend(static_cast<double>(records.size()), now))
		throw DocumentError("more changes than a device may make");
	json answer = {{"n", numberOf(message, "n")}};
	static_cast<void>(followDocument());
	const bool wide =
	    membersAround(impl.repository.state(), *places, HomeLimits::membersPassed) > HomeLimits::membersPassed;
	const std::vector<std::string> conflicts = wide ? shared : conflictsOf(*places);
	absorbPlaces({}, conflicts); // what happened here first came first
	for(const json& record : records) device.again.insert({textOf(record, "collection"), textOf(record, "id")});
	const std::optional<std::string> refused = wide ? "too many changes at once to a part of the app this large"
	                                                : takeWrite(device, *places, records, base, answer);
	if(refused) {
		answer["refused"] = *refused;
		device.againPlaces.insert(conflicts.begin(), conflicts.end()); // it shows what it wrote until it is told
	} else {
		absorbPlaces(device.author, conflicts);
	}
	device.answers.push_back(std::move(answer));
	deliver();
}

std::optional<std::string> DeviceHome::State::takeWrite(Device& device, std::vector<PlaceChange>& places, json& records,
                                                        std::uint64_t base, json& answer) {
	std::optional<std::string> refused = refusal(device, places, records, base);
	if(refused) return refused;
	std::vector<Numbered> made = renumber(device, records, base);
	if(json lost = takeOutChanged(device, places, records, base); !lost.empty()) {
		for(const json& place : member(lost, "state")) device.againPlaces.insert(conflictOf(place.get<std::string>()));
		answer["lost"] = std::move(lost);
	}
	refused = stateProblem(places);
	if(!refused) refused = excess(device, places);
	if(refused) return refused;
	impl.runtime.deviceWrites().run([&] { // what follows from it here has a stranger's authority
		refused = writeRecords(records);
		if(refused) return;
		for(const PlaceChange& change : places)
			static_cast<void>(impl.runtime.mirror().replace(change.place, change.value ? &*change.value : nullptr));
	});
	if(refused) return refused;
	for(Numbered& record : made) {
		if(record.id != record.made.second)
			answer["renumbered"].push_back({record.made.first, record.made.second, record.id});
		if(numbered.size() >= numberedKept) numbered.pop_front();
		numbered.push_back(std::move(record));
	}
	return std::nullopt;
}

std::optional<std::string> DeviceHome::State::refusal(const Device& device, const std::vector<PlaceChange>& places,
                                                      const json& records, std::uint64_t base) const {
	if(base < sharedSince || device.head.empty()) return ""; // it is about to get the app again
	if(auto refused = placesRefusal(places)) return refused;
	return recordsRefusal(records);
}

std::optional<std::string> DeviceHome::State::excess(Device& device, const std::vector<PlaceChange>& places) const {
	for(const PlaceChange& change : places)
		if(change.value) device.written += format::approximateBytes(*change.value, format::maxStateBytes);
	if(device.written < measured) return std::nullopt;
	if(format::approximateBytes(impl.repository.state(), format::maxStateBytes) + device.written >
	   format::maxStateBytes)
		return "the app holds as much as it can";
	device.written = 0;
	return std::nullopt;
}

const DeviceHome::State::Numbered* DeviceHome::State::numberedAs(const Device& device, const RecordKey& key,
                                                                 const json& record, std::uint64_t base) const {
	const std::uint64_t created = numberOf(record, "created");
	const bool deleted = !record.contains("fields");
	const auto known = std::ranges::find_if(numbered, [&](const Numbered& one) {
		return one.author == device.author && one.made == key && (deleted ? base <= one.at : one.created == created);
	});
	return known != numbered.end() ? &*known : nullptr;
}

std::vector<DeviceHome::State::Numbered> DeviceHome::State::renumber(const Device& device, json& records,
                                                                     std::uint64_t base) const {
	const data::Store& store = impl.runtime.mirror().records();
	std::set<RecordKey> own; // what the device made, by the ids here
	for(const Numbered& one : numbered)
		if(one.author == device.author) own.insert({one.made.first, one.id});
	const auto free = [&](const RecordKey& key) {
		return !store.get(key.first, key.second) && !log.changedByOthers(key, base, device.author);
	};
	FreeNumbers numbers(records, free);
	std::vector<Numbered> made;
	for(json& record : records) {
		const RecordKey key(textOf(record, "collection"), textOf(record, "id"));
		if(!format::isNumbered(impl.repository.document(), key.first)) continue;
		const std::uint64_t from = baseOf(record, base);
		if(const Numbered* known = numberedAs(device, key, record, from)) {
			giveId(record, known->id);
			continue;
		}
		if(member(record, "new") != true) continue; // a change of one it was told of
		const bool another = own.contains(key) || log.changedByOthers(key, from, device.author);
		const std::string id = another ? numbers.after(key) : key.second;
		if(id.empty()) continue; // no free number: a conflict
		giveId(record, id);
		made.push_back({device.author, key, id, numberOf(record, "created"), log.latest()});
	}
	followNumbers(device, records, base, made);
	return made;
}

void DeviceHome::State::followNumbers(const Device& device, json& records, std::uint64_t base,
                                      const std::vector<Numbered>& made) const {
	if(made.empty() && numbered.empty()) return;
	const data::Models& models = impl.runtime.mirror().records().models();
	for(json& record : records) {
		const auto model = models.find(textOf(record, "collection"));
		if(model == models.end() || !record.contains("fields")) continue;
		const std::uint64_t from = baseOf(record, base);
		followIds(record["fields"], model->second, [&](const RecordKey& key) {
			const auto meant = [&](const Numbered& one) {
				return one.author == device.author && one.made == key && from <= one.at;
			};
			if(const auto now = std::ranges::find_if(made, meant); now != made.end()) return now->id;
			const auto known = std::ranges::find_if(numbered, meant);
			return known != numbered.end() ? known->id : key.second;
		});
	}
}

json DeviceHome::State::takeOutChanged(const Device& device, std::vector<PlaceChange>& places, json& records,
                                       std::uint64_t base) const {
	json lost = json::object();
	std::map<std::string, bool> judged; // many places of one list are one conflict
	std::erase_if(places, [&](const PlaceChange& change) {
		const auto [conflict, first] = judged.try_emplace(conflictOf(change.place), false);
		if(first) conflict->second = log.changedByOthers(conflict->first, base, device.author);
		if(conflict->second) lost["state"].push_back(change.place);
		return conflict->second;
	});
	json kept = json::array();
	for(json& record : records) {
		RecordKey key(textOf(record, "collection"), textOf(record, "id"));
		if(!log.changedByOthers(key, baseOf(record, base), device.author)) kept.push_back(std::move(record));
		else lost["records"].push_back({std::move(key.first), std::move(key.second)});
	}
	records = std::move(kept);
	return lost;
}

std::optional<std::string> DeviceHome::State::stateProblem(const std::vector<PlaceChange>& places) const {
	json before = json::object(); // the top-level keys written, as they are
	const json& state = impl.repository.state();
	const std::set<std::string> tops = topPlaces(places);
	for(const std::string& top : tops)
		if(const json* value = valueAt(state, top)) put(before, {top, *value});
	json after = before; // and as they would be
	for(const PlaceChange& change : places) {
		const auto keys = static_cast<std::size_t>(std::ranges::count(change.place, '/'));
		if(change.value && keys + depthOf(*change.value) > deepestValue) return "a value nested too deep";
		if(!put(after, change)) return "that part of the app isn't there any more";
	}
	const json& types = member(impl.repository.document(), "stateTypes");
	for(const std::string& top : tops)
		if(!valueAt(after, top) && valueAt(types, top))
			return "a part of the app that is always there can't be removed";
	for(const auto& [key, value] : after.items())
		if(const json& type = member(types, key.c_str()); !type.is_null())
			if(const auto mismatch = format::typeMismatch(value, type, "state." + key))
				return "the value doesn't fit the app: " + mismatch->place + ": " + mismatch->problemWithoutValue();
	return stateRefusal(before, after);
}

std::optional<std::string> DeviceHome::State::writeRecords(const json& records) {
	if(records.empty()) return std::nullopt;
	data::Store& store = impl.runtime.mirror().records();
	std::vector<data::SentRecord> sent;
	std::vector<std::optional<data::Record>> before;
	for(const json& record : records) {
		std::optional<json> fields;
		if(record.contains("fields")) fields = record["fields"];
		sent.push_back({textOf(record, "collection"), textOf(record, "id"), std::move(fields)});
		before.push_back(store.models().contains(sent.back().collection)
		                     ? store.get(sent.back().collection, sent.back().id)
							 : std::nullopt);
	}
	try {
		store.take(sent, "app"); // the person's own use of the app, on another device
	} catch(const std::exception& error) {
		return error.what();
	}
	format::DeviceMarks& marks = impl.runtime.deviceWrites().marks();
	for(std::size_t i = 0; i < sent.size(); ++i) {
		const std::optional<data::Record> now = store.get(sent[i].collection, sent[i].id);
		const std::optional<data::Record>& was = before[i];
		marks.changed(format::recordPlace(sent[i].collection, sent[i].id), was ? &was->fields : nullptr,
		              now ? &now->fields : nullptr);
	}
	marks.keepRecords();
	return std::nullopt;
}

/* Changes of the app */

void DeviceHome::State::change(Device& device, const json& message) {
	const std::uint64_t number = numberOf(message, "n");
	const json& revision = member(message, "revision");
	const json& patch = member(revision, "patch");
	if(!patch.is_array() || sizeOf(revision) > HomeLimits::revisionBytes)
		throw DocumentError("a malformed change of the app");
	RevisionResult result{.status = RevisionStatus::Rejected, .commit = {}, .error = {}};
	if(useOnly) {
		result.error = "this app can't be changed from here";
	} else if(!device.visitor->requests.spend(1.0, secondsNow())) {
		result.error = "too many changes at once: try again in a moment";
	} else if(textOf(message, "head") != impl.repository.head().id) {
		result.error = "the app changed meanwhile: try again";
	} else {
		json own = {{"author", deviceAuthor},
		            {"message", textOf(revision, "message").substr(0, maxShortText)},
		            {"patch", patch}};
		if(revision.contains("assets")) own["assets"] = assetsOf(revision["assets"]);
		result = impl.repository.propose(own); // a device isn't the person until they say so, whatever the mode
	}
	const char* status = result.status == RevisionStatus::Applied    ? "applied"
	                     : result.status == RevisionStatus::Proposed ? "proposed"
	                                                                 : "rejected";
	json notice = {{"type", "proposal"}, {"n", number}, {"status", status}};
	if(!result.error.empty()) notice["error"] = result.error;
	if(result.status == RevisionStatus::Proposed) {
		if(proposals.size() >= proposalsKept) proposals.erase(proposals.begin());
		proposals.insert_or_assign(result.proposal, std::pair(device.author, number));
	}
	notify(device, std::move(notice));
}

void DeviceHome::State::decided(const Decision& decision) {
	const auto sent = proposals.find(decision.proposal);
	if(sent == proposals.end()) return;
	const auto [author, number] = sent->second;
	proposals.erase(sent);
	json notice = {{"type", "proposal"}, {"n", number}, {"status", decision.error ? "rejected" : "accepted"}};
	if(decision.error) notice["error"] = *decision.error;
	for(const std::shared_ptr<Device>& device : std::vector(list))
		if(device->author == author) notify(*device, notice);
}

void DeviceHome::State::notify(Device& device, json notice) {
	if(device.notices.size() >= noticesKept) device.notices.pop_front();
	device.notices.push_back(std::move(notice));
	deliver(device);
}

/* The assistant */

void DeviceHome::State::ask(Device& device, const json& message) {
	const std::string id = required(message, "id");
	const auto refuse = [&](const char* why) { notify(device, {{"type", "reply"}, {"request", id}, {"error", why}}); };
	json request = {{"type", "request"},
	                {"text", required(message, "text", HomeLimits::askBytes)},
	                {"from", "user"},
	                {"source", "screen"}};
	for(const char* detail : {"options", "picks"}) {
		const json& value = member(message, detail);
		if(value.is_null()) continue;
		if(!(detail == std::string_view("options") ? value.is_object() : value.is_array()) ||
		   sizeOf(value) > HomeLimits::askDetails)
			throw DocumentError("a malformed request");
		request[detail] = value;
	}
	if(useOnly) return refuse("nobody answers requests here");
	if(device.asks.size() >= HomeLimits::openRequests) return refuse("the assistant is still answering");
	if(!device.visitor->requests.spend(1.0, secondsNow()))
		return refuse("too many requests at once: try again in a moment");
	const std::string ours = std::format("device-{}-{}", token.substr(0, 8), ++asked);
	request["id"] = ours;
	device.asks.insert(ours);
	asks.insert_or_assign(ours, std::pair(device.author, id));
	impl.askAgents(request);
}

void DeviceHome::State::cancel(Device& device, const json& message) {
	const std::string id = required(message, "request");
	const auto request = std::ranges::find_if(
	    asks, [&](const auto& entry) { return entry.second.first == device.author && entry.second.second == id; });
	if(request == asks.end()) return; // answered already
	const std::string ours = request->first;
	asks.erase(request);
	device.asks.erase(ours);
	impl.askAgents({{"type", "cancel"}, {"request", ours}, {"from", "user"}, {"source", "screen"}});
}

bool DeviceHome::State::answered(const json& reply) {
	const auto asker = asks.find(textOf(reply, "request"));
	if(asker == asks.end()) return textOf(reply, "request").starts_with("device-"); // stopped, or the device left
	const auto [author, id] = asker->second;
	json notice = {{"type", "reply"}, {"request", id}};
	for(const char* key : {"from", "text", "error"})
		if(const std::string text = textOf(reply, key); !text.empty()) notice[key] = text;
	const bool done = member(reply, "done") != false;
	notice["done"] = done;
	const std::string ours = asker->first;
	if(done) asks.erase(asker);
	for(const std::shared_ptr<Device>& device : std::vector(list)) {
		if(device->author != author) continue;
		if(done) device->asks.erase(ours);
		notify(*device, std::move(notice));
		break;
	}
	return true;
}

} // namespace affresco
