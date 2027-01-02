/// @file
/// The codes and the devices of a device server.

#include "devices/DeviceKeys.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace affresco::net::device {

namespace {

/// Wrong proofs for a code that end it.
constexpr int maxCodeFailures = 5;
/// Codes remembered after they stopped working.
constexpr std::size_t maxOldCodes = 16;
/// Devices remembered; past it, the oldest one that isn't connected is forgotten.
constexpr std::size_t maxKnownDevices = 32;

} // namespace

Secret DeviceKeys::newCode() {
	Secret secret = Secret::random();
	const std::scoped_lock lock(mutex_);
	retireCode();
	code_ = Code{
	    .credential = credentialOf(SecretKind::Code, secret), .until = Clock::now() + codeLifetime_, .failures = 0};
	return secret;
}

void DeviceKeys::endCode() {
	const std::scoped_lock lock(mutex_);
	retireCode();
}

void DeviceKeys::retireCode() {
	if(!code_) return;
	oldCodes_.push_back(code_->credential.id);
	if(oldCodes_.size() > maxOldCodes) oldCodes_.pop_front();
	code_.reset();
}

const DeviceKeys::Code* DeviceKeys::liveCode() const {
	return code_ && Clock::now() < code_->until ? &*code_ : nullptr;
}

bool DeviceKeys::codeLive() const {
	const std::scoped_lock lock(mutex_);
	return liveCode() != nullptr;
}

DeviceKeys::Device* DeviceKeys::deviceOf(const SecretId& id) {
	const auto found = std::ranges::find_if(devices_, [&id](const Device& device) {
		return device.current.id == id || (device.next && device.next->id == id);
	});
	return found == devices_.end() ? nullptr : &*found;
}

std::optional<Credential> DeviceKeys::find(const Hello& hello) const {
	const std::scoped_lock lock(mutex_);
	if(hello.kind == SecretKind::Code) {
		const Code* const code = liveCode();
		if(code && code->credential.id == hello.id) return code->credential;
		return std::nullopt;
	}
	for(const Device& device : devices_) {
		if(device.current.id == hello.id) return device.current;
		if(device.next && device.next->id == hello.id) return device.next;
	}
	return std::nullopt;
}

bool DeviceKeys::wasCode(const Hello& hello) const {
	const std::scoped_lock lock(mutex_);
	if(hello.kind != SecretKind::Code) return false;
	return std::ranges::contains(oldCodes_, hello.id) || (code_ && code_->credential.id == hello.id && !liveCode());
}

void DeviceKeys::failed(const Hello& hello) {
	const std::scoped_lock lock(mutex_);
	if(hello.kind != SecretKind::Code || !code_ || code_->credential.id != hello.id) return;
	if(++code_->failures >= maxCodeFailures) retireCode();
}

bool DeviceKeys::hasRoom(const Device* device) const {
	if(device && device->connections > 0) return true; // it takes the place it has
	const auto connected = std::ranges::count_if(devices_, [](const Device& known) { return known.connections > 0; });
	return std::cmp_less(connected, maxConnected_);
}

DeviceKeys::Device& DeviceKeys::addDevice(std::string_view name) {
	if(devices_.size() >= maxKnownDevices) {
		const auto idle = std::ranges::find(devices_, 0, &Device::connections);
		if(idle != devices_.end()) devices_.erase(idle);
	}
	Device device;
	device.info = {.id = "device-" + std::to_string(++lastDevice_), .name = std::string(name)};
	return devices_.emplace_back(std::move(device));
}

DeviceKeys::Take DeviceKeys::take(const Hello& hello, std::string_view name) {
	Take result;
	result.ticket = Secret::random();
	const Credential given = credentialOf(SecretKind::Ticket, result.ticket);
	const std::scoped_lock lock(mutex_);
	Device* device = nullptr;
	if(hello.kind == SecretKind::Code) {
		const Code* const code = liveCode();
		if(!code || code->credential.id != hello.id) return result; // another device was faster, or it ran out
	} else {
		device = deviceOf(hello.id);
		if(!device) return result;
	}
	if(!hasRoom(device)) {
		result.taken = Taken::Full;
		return result;
	}
	if(device) {
		if(device->next && device->next->id == hello.id) device->current = std::move(*device->next);
		device->next = given; // the one it used works until it has this one
	} else {
		retireCode();
		device = &addDevice(name);
		device->current = given;
	}
	++device->connections;
	result.device = device->info;
	result.taken = Taken::Yes;
	return result;
}

void DeviceKeys::ticketKept(std::string_view id) {
	const std::scoped_lock lock(mutex_);
	for(Device& device : devices_) {
		if(device.info.id != id || !device.next) continue;
		device.current = *device.next;
		device.next.reset();
	}
}

void DeviceKeys::release(std::string_view id) {
	const std::scoped_lock lock(mutex_);
	for(Device& device : devices_)
		if(device.info.id == id) --device.connections;
}

void DeviceKeys::forget(std::string_view id) {
	const std::scoped_lock lock(mutex_);
	std::erase_if(devices_, [id](const Device& device) { return device.info.id == id; });
}

bool DeviceKeys::knows(std::string_view id) const {
	const std::scoped_lock lock(mutex_);
	return std::ranges::any_of(devices_, [id](const Device& device) { return device.info.id == id; });
}

void DeviceKeys::forgetAll() {
	const std::scoped_lock lock(mutex_);
	retireCode();
	devices_.clear();
}

std::string_view deviceName(std::string_view agent) noexcept {
	// Looked for in this order: an iPhone's text also says "Mac OS X", an Android one's "Linux"
	static constexpr std::array<std::pair<std::string_view, std::string_view>, 6> names{
	    {{"iPhone", "iPhone"},
		 {"iPad", "iPad"},
		 {"Android", "Android tablet"},
		 {"Macintosh", "Mac"},
		 {"Windows", "Windows computer"},
		 {"Linux", "Linux computer"}}};
	for(const auto& [part, name] : names) {
		if(!agent.contains(part)) continue;
		return part == "Android" && agent.contains("Mobile") ? "Android phone" : name;
	}
	return "Device";
}

} // namespace affresco::net::device
