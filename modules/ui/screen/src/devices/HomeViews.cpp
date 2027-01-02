/// @file
/// affresco::DeviceHome: going on at another device with what the person is in the middle of, and a device that shows a
/// part of the app alone (Home.hpp). What a device offers waits for the person here, and is then written as any
/// device's words.

#include "Home.hpp"

#include "DeviceWrites.hpp"
#include "Handover.hpp"
#include "Limits.hpp"
#include "Mirror.hpp"
#include "OwnState.hpp"
#include "Picks.hpp"
#include "affresco/core/Utf8.hpp"

#include <algorithm>
#include <chrono>
#include <map>
#include <utility>

namespace affresco {

using namespace devices;

namespace {

/// Whether a place meets any of a list.
/// @param place The place.
/// @param places The list.
/// @return Whether it does.
bool meetsAny(std::string_view place, const std::vector<std::string>& places) {
	return std::ranges::any_of(places, [&](const std::string& other) { return meet(place, other); });
}

/// A text on one line, for a person to read.
/// @param text The text, from anyone.
/// @param most The most bytes.
/// @return Its beginning, its line breaks and other controls as spaces.
std::string oneLine(std::string text, std::size_t most) {
	text = cutToCharacter(std::move(text), most);
	for(char& character : text)
		if(static_cast<unsigned char>(character) < 0x20U || character == '\x7F') character = ' ';
	return text;
}

/// Whether a document has a node with an id, in its root, its other views or its forms.
/// @param document The document.
/// @param id The id.
/// @return It.
bool hasNode(const json& document, const std::string& id) {
	if(format::nodePointer(document, id)) return true;
	const json& forms = member(document, "forms");
	return forms.is_object() && std::ranges::any_of(forms, [&id](const json& form) {
		       return format::nodePointer(json::object({{"root", member(form, "node")}}), id).has_value();
	       });
}

/// The message that has a device show a part alone.
/// @param spec The part.
/// @param name What to call it.
/// @return It.
json showMessage(const format::PortalSpec& spec, const std::string& name) {
	return {{"type", "show"}, {"part", {{"address", spec.address}, {"item", spec.item}, {"name", name}}}};
}

/// The message that has a device show the whole app.
/// @return It.
json showWholeMessage() { return {{"type", "show"}, {"part", nullptr}}; }

} // namespace

/* What the host asks */

void DeviceHome::setUseOnly(bool only) { state_->useOnly = only; }

DeviceAnswer DeviceHome::continueOn(std::string_view id) {
	const std::shared_ptr<State::Device> device = state_->ready(id);
	if(!device) return DeviceAnswer::NotConnected;
	if(!device->continues) return DeviceAnswer::Unsupported;
	if(state_->elsewhere()) return DeviceAnswer::Busy;
	state_->notify(*device, state_->viewHere());
	return DeviceAnswer::Sent;
}

bool DeviceHome::acceptContinue(std::string_view id) {
	const std::shared_ptr<State::Device> device = state_->ready(id);
	if(!device || device->offer.is_null() || state_->elsewhere()) return false;
	const json offer = std::exchange(device->offer, nullptr);
	state_->goOn(*device, offer);
	onView(device->id);
	return true;
}

void DeviceHome::declineContinue(std::string_view id) {
	const std::shared_ptr<State::Device> device = state_->ready(id);
	if(!device || device->offer.is_null()) return;
	device->offer = nullptr;
	onView(device->id);
}

DeviceAnswer DeviceHome::showPart(std::string_view id, const format::PortalSpec& part, std::string name) {
	const std::shared_ptr<State::Device> device = state_->ready(id);
	if(!device) return DeviceAnswer::NotConnected;
	if(!device->showsParts) return DeviceAnswer::Unsupported;
	if(state_->elsewhere()) return DeviceAnswer::Busy;
	std::optional<std::string> node = state_->impl.runtime.handover().idOf(part);
	if(!node && part.address.starts_with('#') && part.address.size() <= HomeLimits::nameBytes &&
	   hasNode(state_->impl.repository.document(), part.address.substr(1)))
		node = part.address.substr(1); // in a form this window doesn't show
	if(!node) return DeviceAnswer::Missing;
	if(state_->hidesPart(*node)) return DeviceAnswer::Hidden;
	State::Visitor::Part& shown = device->visitor->part.emplace();
	shown.spec.address = part.address;
	shown.spec.item = part.item;
	shown.name = oneLine(std::move(name), HomeLimits::nameBytes);
	state_->notify(*device, showMessage(shown.spec, shown.name));
	onView(device->id);
	return DeviceAnswer::Sent;
}

void DeviceHome::showWhole(std::string_view id) {
	const std::shared_ptr<State::Device> device = state_->ready(id);
	if(!device || !device->visitor->part) return;
	device->visitor->part.reset();
	state_->notify(*device, showWholeMessage());
	onView(device->id);
}

DeviceView DeviceHome::view(std::string_view id) const {
	const std::shared_ptr<State::Device> device = state_->ready(id);
	DeviceView view;
	if(!device) return view;
	if(const auto& shown = device->visitor->part) view.part = shown->name;
	if(!device->offer.is_null())
		view.offer = {oneLine(textOf(member(device->offer, "focus"), "text"), HomeLimits::offerText),
		              member(device->offer, "state").size()};
	return view;
}

/* What is told */

std::shared_ptr<DeviceHome::State::Device> DeviceHome::State::ready(std::string_view id) const {
	const auto found = std::ranges::find_if(list, [id](const auto& device) { return device->id == id; });
	return found != list.end() && (*found)->ready && !(*found)->gone ? *found : nullptr;
}

void DeviceHome::State::beginView(Device& device, const json& message) {
	device.continues = can(message, canContinue);
	device.showsParts = can(message, canShowPart);
	const json& known = member(message, "known"); // null for one that begins with nothing
	const bool shows = member(known, "part") == true;
	std::optional<Visitor::Part>& part = device.visitor->part;
	if(!part) {
		if(shows) notify(device, showWholeMessage()); // of a home that isn't any more, or of the app before
	} else if(!device.showsParts || (known.is_object() && !shows)) {
		part.reset(); // its person left it while it was away
	} else if(!shows) {
		notify(device, showMessage(part->spec, part->name));
	}
	home.onView(device.id);
}

std::vector<std::string> DeviceHome::State::apart() const {
	std::vector<std::string> places = impl.runtime.handover().keptPlaces();
	places.insert(places.end(), shared.begin(), shared.end());
	places.insert(places.end(), bindings.begin(), bindings.end());
	return places;
}

bool DeviceHome::State::hidesPart(const std::string& id) const {
	return limited && !hasNode(impl.repository.readableOf(impl.repository.document(), deviceAuthor), id);
}

void DeviceHome::State::readableView(json& message) const {
	if(!limited) return;
	const json document = impl.repository.readableOf(impl.repository.document(), deviceAuthor);
	const auto hidden = [&document](const json& address) {
		return !address.is_string() || !hasNode(document, address.get<std::string>().substr(1));
	};
	// Neither a text, which may show what a rule keeps from devices, nor which record a row is of
	json& focus = message["focus"];
	if(focus.is_object()) focus.erase("text");
	if(focus.is_object() && (focus.contains("item") || hidden(focus["id"]))) focus = nullptr;
	json scrolls = json::array();
	for(json& scroll : message["scroll"])
		if(scroll.size() == 3 && !hidden(scroll[0])) scrolls.push_back(std::move(scroll));
	message["scroll"] = std::move(scrolls);
}

json DeviceHome::State::viewHere() const {
	const format::Handover& handover = impl.runtime.handover();
	json message = {
	    {"type", "continue"},
	    {"state", toMessage(ownState(readableState(impl.repository.state()), apart(), handover.secretTest()))},
	    {"focus", handover.focus()},
	    {"scroll", handover.scrolls()}};
	readableView(message);
	return message;
}

/* What a device offers */

void DeviceHome::State::offered(Device& device, const json& message) {
	const json& focus = member(message, "focus");
	const json& scroll = member(message, "scroll");
	const bool shaped = changesIn(member(message, "state"), ContinueLimits::places).has_value() &&
	                    (focus.is_null() || focus.is_object()) && scroll.is_array() &&
	                    scroll.size() <= format::Handover::maxScrolls;
	if(!shaped) throw DocumentError("a malformed offer to go on");
	if(!device.visitor->requests.spend(1.0, secondsNow())) return; // it may offer again in a moment
	device.offer = {{"state", message["state"]}, {"focus", focus}, {"scroll", scroll}};
	home.onView(device.id);
}

void DeviceHome::State::goOn(Device& device, const json& offer) {
	const std::vector<PlaceChange> places = takeable(device, offer);
	impl.runtime.deviceWrites().run([&] {
		for(const PlaceChange& change : places)
			static_cast<void>(impl.runtime.mirror().replace(change.place, &*change.value));
	});
	impl.runtime.handover().goOn(member(offer, "focus"), member(offer, "scroll"), true);
}

std::vector<PlaceChange> DeviceHome::State::takeable(Device& device, const json& offer) const {
	const std::vector<std::string> kept = apart();
	std::map<std::string, std::vector<PlaceChange>> groups; // by key of the state: one that doesn't fit stays out
	for(PlaceChange& change :
	    changesIn(member(offer, "state"), ContinueLimits::places).value_or(std::vector<PlaceChange>())) {
		const std::string top = change.place.substr(0, change.place.find('/', 1));
		if(!change.value || !valueAt(impl.repository.state(), top) || meetsAny(change.place, kept) ||
		   hidesPlace(change.place))
			continue;
		groups[top].push_back(std::move(change));
	}
	std::vector<PlaceChange> places;
	for(auto& [top, group] : groups)
		if(!stateProblem(group)) std::ranges::move(group, std::back_inserter(places));
	if(excess(device, places)) places.clear();
	return places;
}

void DeviceHome::State::left(Device& device, const json& message) {
	static_cast<void>(message);
	if(!device.visitor->part) return;
	device.visitor->part.reset();
	home.onView(device.id);
}

} // namespace affresco
