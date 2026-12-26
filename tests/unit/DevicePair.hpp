#pragma once

/// @file
/// What the tests of an app open on several devices share: a home and its devices on headless windows, joined by
/// channels kept in memory that deliver when a test says so.

#include "Headless.hpp"

#include <affresco/DeviceSync.hpp>
#include <affresco/affresco.hpp>
#include <affresco/data/Store.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <deque>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace devicepair {

using affresco::json;

/// One direction of a link: what was sent and not delivered.
struct Wire {
	std::deque<std::string> waiting; ///< Oldest first.
	std::vector<json> all;           ///< Every message sent, parsed.
	bool open = true;                ///< Whether the link is open.
};

/// One end of a link kept in memory.
class End final : public affresco::Channel {
public:
	/// An end that sends on one wire and hears another.
	/// @param out Where it sends.
	explicit End(std::shared_ptr<Wire> out) : out_(std::move(out)) {}
	/// Keeps a message for the other end, unless the link is closed.
	/// @param message The message.
	void send(std::string_view message) override {
		if(!out_->open) return;
		out_->waiting.emplace_back(message);
		out_->all.push_back(json::parse(message));
	}

private:
	std::shared_ptr<Wire> out_; ///< Where it sends.
};

/// A link between a home and a device: both ends' wires, and the ends while their owners have them.
struct Link {
	std::shared_ptr<Wire> toHome = std::make_shared<Wire>();   ///< What the device sent.
	std::shared_ptr<Wire> toDevice = std::make_shared<Wire>(); ///< What the home sent.
	End* home = nullptr;                                       ///< The home's end.
	End* device = nullptr;                                     ///< The device's end.
};

/// A screen of an app at its home.
struct Home {
	affresco::detail::ManualClock clock;           ///< The window's clock.
	std::unique_ptr<affresco::Window> window;      ///< Its window, which outlives the screen.
	affresco::Screen screen;                       ///< The screen.
	std::unique_ptr<affresco::DeviceHome> devices; ///< Its devices.
	std::vector<std::string> gone;                 ///< Those that went away.

	/// Opens an app.
	/// @param text The app, as JSON or as a program's document.
	/// @param folder Where its files are.
	explicit Home(const std::string& text, const std::filesystem::path& folder = {})
	    : window(affresco::detail::createHeadlessWindow(400, 300, clock)),
	      screen(affresco::Screen::fromString(text, folder)) {
		screen.build(*window);
		window->render();
		devices = std::make_unique<affresco::DeviceHome>(screen);
		devices->onGone.connect([this](const std::string& id) { gone.push_back(id); });
	}

	/// Reads the state.
	/// @return It.
	[[nodiscard]] json state() const { return json::parse(screen.stateJson()); }
	/// Runs an action, as the person's.
	/// @param name The action.
	/// @param event Its event.
	void run(const std::string& name, const json& event = json::object()) {
		screen.runAction(name, window->root(), event.dump());
		window->render();
	}
	/// Moves the clock on, with frames.
	/// @param ms How long.
	void wait(double ms) {
		clock.advance(ms);
		window->render();
		window->render();
	}
};

/// A device of a home.
struct Device {
	affresco::detail::ManualClock clock;            ///< The window's clock.
	Link link;                                      ///< Its link to the home.
	std::unique_ptr<affresco::Window> window;       ///< Its window, which outlives the screen.
	std::unique_ptr<affresco::DeviceMirror> mirror; ///< The mirror.
	std::vector<std::string> notices;               ///< What the person was told.
	std::vector<std::string> failures;              ///< Why the app couldn't be opened.
	int opened = 0;                                 ///< Screens opened.

	/// Connects to a home.
	/// @param home The home.
	/// @param id Its id.
	explicit Device(Home& home, const std::string& id = "phone") {
		auto end = join(home, id);
		mirror = std::make_unique<affresco::DeviceMirror>(std::move(end), [this](affresco::Screen& screen) {
			++opened;
			window = affresco::detail::createHeadlessWindow(200, 400, clock);
			screen.build(*window);
			window->render();
		});
		mirror->onNotice.connect([this](const std::string& text) { notices.push_back(text); });
		mirror->onFailed.connect([this](const std::string& why) { failures.push_back(why); });
	}
	/// Ends the screen before its window.
	~Device() { mirror.reset(); }
	Device(const Device&) = delete;
	Device& operator=(const Device&) = delete;
	Device(Device&&) = delete;
	Device& operator=(Device&&) = delete;

	/// Makes a new link to a home.
	/// @param home The home.
	/// @param id The device's id.
	/// @return This device's end.
	std::unique_ptr<affresco::Channel> join(Home& home, const std::string& id = "phone") {
		link = Link{};
		auto there = std::make_unique<End>(link.toDevice);
		auto here = std::make_unique<End>(link.toHome);
		link.home = there.get();
		link.device = here.get();
		home.devices->add(std::move(there), id);
		return here;
	}
	/// Breaks the link: neither end hears the other any more.
	/// @param home The home.
	/// @param id The device's id.
	void cut(Home& home, const std::string& id = "phone") {
		link.toHome->open = link.toDevice->open = false;
		link.toHome->waiting.clear();
		link.toDevice->waiting.clear();
		link.device->onClosed();
		home.devices->remove(id);
		link.home = nullptr;
	}

	/// Why the app couldn't be opened.
	/// @return It; empty if it could.
	[[nodiscard]] std::string why() const { return failures.empty() ? std::string() : failures.front(); }
	/// The screen, which must be open.
	/// @return It.
	[[nodiscard]] affresco::Screen& screen() const {
		REQUIRE(mirror->screen() != nullptr);
		return *mirror->screen();
	}
	/// Reads the state.
	/// @return It.
	[[nodiscard]] json state() const { return json::parse(screen().stateJson()); }
	/// Runs an action, as the person's.
	/// @param name The action.
	/// @param event Its event.
	void run(const std::string& name, const json& event = json::object()) const {
		screen().runAction(name, window->root(), event.dump());
		window->render();
	}
	/// Moves the clock on, with frames.
	/// @param ms How long.
	void wait(double ms) {
		clock.advance(ms);
		window->render();
		window->render();
	}
};

/// Delivers what waits on one wire.
/// @param wire The wire.
/// @param to The end that hears it.
/// @return Whether there was anything.
inline bool deliver(Wire& wire, End* to) {
	if(wire.waiting.empty() || !to) return false;
	const std::string message = std::move(wire.waiting.front());
	wire.waiting.pop_front();
	to->onMessage(message);
	return true;
}

/// Delivers everything both ways, with frames, until nothing more is said.
/// @param home The home.
/// @param devices Its devices.
template <typename... Devices> void settle(Home& home, Devices&... devices) {
	bool more = true;
	for(int round = 0; more && round < 1000; ++round) {
		more = false;
		const auto each = [&](Device& device) {
			while(deliver(*device.link.toHome, device.link.home) ||
			      (device.link.device && deliver(*device.link.toDevice, device.link.device)))
				more = true;
			if(device.window) device.window->render();
		};
		(each(devices), ...);
		home.window->render();
		more = more || (... || !devices.link.toDevice->waiting.empty());
	}
	CHECK_FALSE(more);
}

/// How many messages of a type a wire carried.
/// @param wire The wire.
/// @param type The type.
/// @return The count.
inline std::size_t countOf(const Wire& wire, std::string_view type) {
	return static_cast<std::size_t>(std::ranges::count_if(
	    wire.all, [&](const json& message) { return message.value("type", std::string()) == type; }));
}

} // namespace devicepair
