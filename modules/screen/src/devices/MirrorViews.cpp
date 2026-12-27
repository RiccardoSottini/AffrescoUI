/// @file
/// affresco::DeviceMirror: going on here with what the person was in the middle of at the home, offering it the same,
/// and showing a part of the app alone (MirrorState.hpp).

#include "MirrorState.hpp"

#include "Handover.hpp"
#include "Mirror.hpp"
#include "OwnState.hpp"
#include "Picks.hpp"

#include "affresco/format/Devices.hpp"
#include "affresco/format/Forms.hpp"

#include <algorithm>
#include <ranges>
#include <utility>

namespace affresco {

using namespace devices;

bool DeviceMirror::offerContinue() {
	State& state = *state_;
	if(!state.ready || !state.opened || !state.homeContinues) return false;
	const format::Handover& handover = state.impl->runtime.handover();
	std::vector<std::string> apart = handover.keptPlaces();
	std::ranges::move(format::bindingPlaces(state.impl->repository.document()), std::back_inserter(apart));
	apart.insert(apart.end(), state.shared.begin(), state.shared.end());
	state.send({{"type", "continue"},
	            {"state", toMessage(ownState(state.impl->repository.state(), apart, handover.secretTest()))},
	            {"focus", handover.focus()},
	            {"scroll", handover.scrolls()}});
	return true;
}

std::optional<std::string> DeviceMirror::part() const {
	const std::optional<State::Part>& shown = state_->part;
	return shown ? std::optional(shown->name) : std::nullopt;
}

void DeviceMirror::leavePart() {
	if(!state_->part) return;
	state_->showWhole();
	state_->tellLeft();
	onPart();
}

void DeviceMirror::State::goOn(const json& message) {
	if(!opened) {
		going = message;
		return;
	}
	std::vector<std::string> apart = format::bindingPlaces(impl->repository.document());
	apart.insert(apart.end(), shared.begin(), shared.end());
	for(const PlaceChange& change :
	    changesIn(member(message, "state"), ContinueLimits::places).value_or(std::vector<PlaceChange>())) {
		const std::string top = change.place.substr(0, change.place.find('/', 1));
		const auto meets = [&change](const std::string& other) { return meet(change.place, other); };
		if(!change.value || !valueAt(impl->repository.state(), top) || std::ranges::any_of(apart, meets)) continue;
		static_cast<void>(impl->runtime.mirror().replace(change.place, &*change.value));
	}
	impl->runtime.handover().goOn(member(message, "focus"), member(message, "scroll"), false);
}

void DeviceMirror::State::show(const json& message) {
	const json& wanted = member(message, "part");
	if(!wanted.is_object()) {
		if(!part) return;
		showWhole();
	} else {
		Part& one = part.emplace();
		one.spec.address = textOf(wanted, "address");
		one.spec.item = member(wanted, "item");
		one.name = textOf(wanted, "name");
		seeking.reset();
		findPart();
	}
	owner.onPart();
}

void DeviceMirror::State::findPart() {
	if(!opened || !part) return;
	if(impl->runtime.showAlone(part->spec)) {
		seeking.reset();
		return;
	}
	if(!seeking) seeking = formsOf(part->spec);
	while(!seeking->empty()) {
		const std::string form = std::move(seeking->back());
		seeking->pop_back();
		if(form == screen->form()) continue;
		if(!pinned) pinned = screen->pinnedForm();
		if(screen->setForm(form)) return; // looked for in it once it shows (confine())
	}
	showWhole();
	tellLeft();
	owner.onNotice("That part of the app isn't there any more: this is the whole app.");
	owner.onPart();
}

std::vector<std::string> DeviceMirror::State::formsOf(const format::PortalSpec& spec) const {
	const json& document = impl->repository.document();
	const bool named = spec.address.starts_with('#'); // else a definition's: any form may use it
	const std::string id = named ? spec.address.substr(1) : std::string();
	std::vector<std::string> forms;
	if(!named || format::nodePointer(document, id)) forms.emplace_back("full");
	for(const format::FormInfo& form : screen->forms() | std::views::reverse) {
		const json root = {{"root", member(member(member(document, "forms"), form.name.c_str()), "node")}};
		if(!named || format::nodePointer(root, id)) forms.push_back(form.name);
	}
	return forms;
}

void DeviceMirror::State::showWhole() {
	part.reset();
	seeking.reset();
	if(!opened) return;
	impl->runtime.showWhole();
	if(!pinned) return;
	static_cast<void>(screen->setForm(pinned->empty() ? std::string("auto") : *pinned));
	pinned.reset();
}

void DeviceMirror::State::tellLeft() const {
	send(json::object({{"type", "left"}})); // without a connection, its next "hello" says so
}

} // namespace affresco
