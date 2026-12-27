/// @file
/// affresco::DeviceHome: the devices connected to an app's home. What it tells them is in Home.cpp, and what it takes
/// from them in HomeMessages.cpp.

#include "Home.hpp"
#include "DeviceMarks.hpp"
#include "DeviceWrites.hpp"

#include "affresco/core/Log.hpp"
#include "affresco/data/Store.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace affresco {

using namespace devices;

DeviceHome::DeviceHome(Screen& screen) : state_(std::make_shared<State>(*this, *screen.impl_)) { state_->follow(); }

DeviceHome::~DeviceHome() = default;

void DeviceHome::add(std::unique_ptr<Channel> channel, std::string id) {
	remove(id);
	state_->bury();
	auto device = std::make_shared<State::Device>();
	device->visitor = state_->visitor(id);
	device->id = std::move(id);
	device->channel = std::move(channel);
	const std::weak_ptr<State> state = state_;
	const std::weak_ptr<State::Device> held = device;
	const auto run = [state, held](const std::function<void(State&, State::Device&)>& what) {
		const std::shared_ptr<State> home = state.lock();
		const std::shared_ptr<State::Device> one = held.lock();
		if(!home || !one) return;
		++home->running;
		what(*home, *one);
		--home->running;
	};
	device->channel->onMessage.connect(
	    [run](const std::string& text) { run([&text](State& home, State::Device& one) { home.receive(one, text); }); });
	device->channel->onClosed.connect(
	    [run] { run([](State& home, State::Device& one) { home.drop(one, {}, true); }); });
	state_->list.push_back(std::move(device));
}

void DeviceHome::remove(std::string_view id) {
	const auto found = std::ranges::find(state_->list, id, [](const auto& device) { return device->id; });
	if(found != state_->list.end()) state_->drop(*std::shared_ptr(*found), {}, false);
}

std::vector<std::string> DeviceHome::devices() const {
	std::vector<std::string> ids;
	for(const auto& device : state_->list) ids.push_back(device->id);
	return ids;
}

bool DeviceHome::canUndo() const { return state_->impl.runtime.dataStore().canUndoElsewhere(); }

bool DeviceHome::undo() {
	format::Runtime& runtime = state_->impl.runtime;
	data::Store& store = runtime.dataStore();
	const std::uint64_t before = store.changes();
	try {
		if(!store.undoElsewhere()) return false;
	} catch(const data::DataError&) { // one of its records was changed since: that change stays
		return false;
	}
	runtime.deviceWrites().marks().restoredRecords(before);
	return true;
}

DeviceAnswer DeviceHome::continueOn(std::string_view id) {
	static_cast<void>(id);
	return DeviceAnswer::Unsupported;
}

bool DeviceHome::acceptContinue(std::string_view id) {
	static_cast<void>(id);
	return false;
}

void DeviceHome::declineContinue(std::string_view id) { static_cast<void>(id); }

DeviceAnswer DeviceHome::showPart(std::string_view id, const format::PortalSpec& part, std::string name) {
	static_cast<void>(id);
	static_cast<void>(part);
	static_cast<void>(name);
	return DeviceAnswer::Unsupported;
}

void DeviceHome::showWhole(std::string_view id) { static_cast<void>(id); }

DeviceView DeviceHome::view(std::string_view id) const {
	static_cast<void>(id);
	return {};
}

void DeviceHome::State::drop(Device& device, const std::string& reason, bool tell) {
	if(std::exchange(device.gone, true)) return;
	if(!reason.empty()) {
		affresco::log(LogLevel::Warning, "AffrescoUI devices: a device is let go: " + reason);
		sendMessage(*device.channel, {{"type", "bye"}, {"reason", reason}});
	}
	std::erase_if(asks, [&](const auto& entry) {
		if(entry.second.first != device.author) return false;
		impl.askAgents({{"type", "cancel"}, {"request", entry.first}, {"from", "user"}, {"source", "screen"}});
		return true;
	});
	const auto place = std::ranges::find_if(list, [&](const auto& other) { return other.get() == &device; });
	if(place != list.end()) {
		buried.push_back(std::move(*place)); // its channel may be the one running this
		list.erase(place);
	}
	impl.relay.post([self = weak_from_this()] {
		if(const std::shared_ptr<State> state = self.lock()) state->bury();
	});
	const std::string id = device.id;
	if(tell) home.onGone(id);
}

void DeviceHome::State::bury() {
	if(running == 0) buried.clear();
}

} // namespace affresco
