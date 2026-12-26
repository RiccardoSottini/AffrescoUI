/// @file
/// host::DeviceShare and host::Devices: the code a phone scans, the devices that came, the panel that shows them and
/// the mark that leads back to it.

#include "Devices.hpp"

#include "HostScreens.hpp"

#include <affresco/format/Locale.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <exception>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

#ifdef AFFRESCOUI_TEST_DEVICES
#include <iostream>
#endif

namespace host {

namespace {

using affresco::json;

/// How often the panel's time left is written again, in milliseconds.
constexpr double tickMs = 1000.0;
/// The mark's place: how far above the window's bottom its area starts, over the Toolbox's corner mark.
constexpr float markRise = 56.0f;

/// A device's name as the panel shows it: what its browser said, without control characters, cut to
/// maxDeviceNameBytes at a character's start.
/// @param said What it said.
/// @return It; "Device" when nothing is left.
std::string shownName(const std::string& said) {
	std::string name;
	for(const char character : said) {
		const auto byte = static_cast<unsigned char>(character);
		if(byte >= 0x20U && byte != 0x7FU) name += character;
	}
	if(name.size() > maxDeviceNameBytes) {
		std::size_t end = maxDeviceNameBytes;
		while(end > 0 && (static_cast<unsigned char>(name[end]) & 0xC0U) == 0x80U) --end;
		name.resize(end);
	}
	return name.empty() ? "Device" : name;
}

/// The panel's name for what is in the way.
/// @param problem It, not None.
/// @return "noSite", "noNetwork" or "refused".
const char* problemName(ShareProblem problem) {
	if(problem == ShareProblem::NoSite) return "noSite";
	return problem == ShareProblem::NoNetwork ? "noNetwork" : "refused";
}

/// Whether the person's command key is held: Cmd on macOS, Ctrl elsewhere.
/// @param mods The modifiers.
/// @return true if it is.
bool commandHeld(const affresco::Mods& mods) {
#ifdef __APPLE__
	return mods.super();
#else
	return mods.control();
#endif
}

} // namespace

DeviceShare::DeviceShare(DeviceShareLink link, std::string app) : link_(std::move(link)), app_(std::move(app)) {}

DeviceShare::~DeviceShare() { end(); }

void DeviceShare::open() {
	if(!sharing_) {
		alive_ = std::make_shared<bool>(true);
		const std::weak_ptr<bool> alive = alive_;
		problem_ = link_.start(
		    [this, alive](DeviceArrival device) {
			    if(!alive.expired()) arrived(std::move(device));
		    },
		    [this, alive](const std::string& id) {
			    if(!alive.expired()) gone(id);
		    });
		if(problem_ != ShareProblem::None) {
			alive_.reset();
			address_.clear();
			onChanged.emit();
			return;
		}
		sharing_ = true;
	}
	used_ = false;
	address_ = link_.newCode();
	made_ = link_.now();
	problem_ = address_.empty() ? ShareProblem::NoNetwork : ShareProblem::None;
	if(address_.empty() && devices_.empty()) end(); // nothing to reach it by
	onChanged.emit();
}

void DeviceShare::close() {
	if(!sharing_) return;
	link_.endCode();
	address_.clear();
	used_ = false;
	if(devices_.empty()) end(); // nobody to listen for
	onChanged.emit();
}

void DeviceShare::forget(std::string_view id) {
	const auto device = std::ranges::find(devices_, id, &Device::id);
	if(device == devices_.end()) return;
	const std::string known = device->id;
	devices_.erase(device); // first: its channel closing tells gone(), which then finds nothing
	link_.forget(known);
	onChanged.emit();
}

void DeviceShare::undo() {
	if(sharing_ && link_.undo) link_.undo();
	onChanged.emit();
}

void DeviceShare::stop() {
	end();
	problem_ = ShareProblem::None;
	onChanged.emit();
}

void DeviceShare::end() {
	alive_.reset(); // nothing it still tells is heard
	address_.clear();
	used_ = false;
	devices_.clear();
	if(std::exchange(sharing_, false)) link_.stop();
}

bool DeviceShare::codeLive() const { return sharing_ && !address_.empty() && link_.codeLive(); }

void DeviceShare::arrived(DeviceArrival device) {
	const auto known = std::ranges::find(devices_, device.id, &Device::id);
	if(known == devices_.end()) {
		devices_.push_back({device.id, shownName(device.name), true});
		used_ = !address_.empty(); // a new one came by the code
	} else {
		known->here = true;
	}
	onChanged.emit();
}

void DeviceShare::gone(const std::string& id) {
	const auto known = std::ranges::find(devices_, id, &Device::id);
	if(known == devices_.end() || !known->here) return;
	known->here = false;
	onChanged.emit();
}

json DeviceShare::status() const {
	json devices = json::array();
	for(const Device& device : devices_)
		devices.push_back({{"id", device.id}, {"name", device.name}, {"here", device.here}});
	json status = {{"state", "stopped"}, {"app", app_},         {"address", ""},
	               {"left", 0},          {"sharing", sharing_}, {"devices", std::move(devices)}};
	status["undo"] = sharing_ && link_.canUndo && link_.canUndo();
	if(problem_ != ShareProblem::None) {
		status["state"] = problemName(problem_);
	} else if(codeLive()) {
		const auto passed = std::chrono::duration_cast<std::chrono::seconds>(link_.now() - made_);
		status["state"] = "code";
		status["address"] = address_;
		status["left"] = std::max<long long>((link_.codeLifetime - passed).count(), 0);
	} else if(sharing_) {
		status["state"] = used_ ? "used" : "expired";
	}
	return status;
}

void giveDeviceCalls(affresco::Screen& panel, DeviceShare& share, std::function<void()> close) {
	const auto answer = [&share] { return share.status().dump(-1, ' ', false, json::error_handler_t::replace); };
	panel.onCall("devices.status", [answer](const std::string&) { return answer(); });
	panel.onCall("devices.newCode", [&share, answer](const std::string&) {
		share.open();
		return answer();
	});
	panel.onCall("devices.disconnect", [&share, answer](const std::string& text) {
		const json arguments = json::parse(text, nullptr, false);
		if(arguments.is_object() && arguments.contains("id") && arguments["id"].is_string())
			share.forget(arguments["id"].get<std::string>());
		return answer();
	});
	panel.onCall("devices.undo", [&share, answer](const std::string&) {
		share.undo();
		return answer();
	});
	panel.onCall("devices.stop", [&share, answer](const std::string&) {
		share.stop();
		return answer();
	});
	panel.onCall("devices.close", [close = std::move(close)](const std::string&) {
		close();
		return std::string("null");
	});
}

std::string deviceMarkText(std::size_t devices) {
	return (devices == 1U ? std::string("1 device") : std::to_string(devices) + " devices") +
	       " can use this app: open the panel";
}

std::filesystem::path deviceSite(const std::filesystem::path& given, const std::filesystem::path& program,
                                 const std::filesystem::path& source) {
	const auto holdsPage = [](const std::filesystem::path& folder) {
		std::error_code error;
		return !folder.empty() && std::filesystem::is_regular_file(folder / "device.html", error);
	};
	if(!given.empty()) return holdsPage(given) ? given : std::filesystem::path();
	const std::array<std::filesystem::path, 2> places{program.empty() ? program : program / "device-site",
	                                                  source.empty() ? source : source / "build-web" / "site"};
	const auto found = std::ranges::find_if(places, holdsPage);
	return found == places.end() ? std::filesystem::path() : *found;
}

/// What a Devices holds; its callbacks hold it weakly, or are disconnected when it goes.
struct Devices::State {
	affresco::Application& application; ///< The application.
	affresco::Window& main;             ///< The app's window.
	std::filesystem::path file;         ///< The panel's screen file.
	DeviceShare share;                  ///< What is shared.
	/// The panel's screen while it is open. Declared after what it calls.
	std::optional<affresco::Screen> screen{};
	affresco::Window* window = nullptr; ///< The panel's window while it is open.
	std::uint64_t tick = 0;             ///< The timer writing the time left, on the panel's window; 0 for none.
	std::uint64_t mark = 0;             ///< The mark over the app, or 0.
	affresco::Connection keys = 0;      ///< On the app's window: the chord.
	affresco::Connection moves = 0;     ///< On the app's window: the mark comes back after another took its place.
	affresco::Connection resizes = 0;   ///< On the app's window: the mark follows its edge.
	affresco::Connection closes = 0;    ///< On the application: the panel's window closed.
	affresco::Connection changes = 0;   ///< On the share.
	std::weak_ptr<State> self{};        ///< Itself, for what may run after it.
	bool posted = false;                ///< Whether a refresh waits to run (refreshSoon()).
#ifdef AFFRESCOUI_TEST_DEVICES
	bool telling = false; ///< See openForTest().
	std::string told{};   ///< The last address told.
#endif

	/// Holds what it is given.
	/// @param app The application.
	/// @param appWindow The app's window.
	/// @param panel The panel's screen file.
	/// @param link How it reaches the network and the app.
	/// @param name The app's name.
	State(affresco::Application& app, affresco::Window& appWindow, std::filesystem::path panel, DeviceShareLink link,
	      std::string name)
	    : application(app), main(appWindow), file(std::move(panel)), share(std::move(link), std::move(name)) {}

	/// Opens the panel with a new code, or brings it to the front.
	void open() {
		if(window != nullptr) {
			window->focus();
			return;
		}
		share.open();
		try {
			screen.emplace(readHostScreen(file));
			screen->setLocale(affresco::format::systemLocale());
			giveDeviceCalls(*screen, share, [this] {
				if(window != nullptr) window->setShouldClose(true); // the loop then tells closed()
			});
			window = &screen->createWindow(application, main);
		} catch(const std::exception& error) {
			affresco::log(affresco::LogLevel::Error,
			              std::string("AffrescoUI host: the panel for other devices didn't open: ") + error.what());
			screen.reset();
			share.close(); // no code stays live that nobody sees
			return;
		}
		refresh();
	}

	/// Shows the panel and the mark what is shared now, and again each second while something is: the time a code has
	/// left moves, and what a device did can be undone.
	void refresh() {
#ifdef AFFRESCOUI_TEST_DEVICES
		if(telling) tell();
#endif
		showMark();
		if(window == nullptr) return;
		screen->runAction("devices.show", window->root(),
		                  json{{"view", share.status()}}.dump(-1, ' ', false, json::error_handler_t::replace));
		if(tick != 0 || !share.sharing()) return;
		tick = window->setTimer(tickMs, [weak = self] {
			const std::shared_ptr<State> state = weak.lock();
			if(!state) return;
			state->tick = 0;
			state->refresh();
		});
	}

#ifdef AFFRESCOUI_TEST_DEVICES
	/// Says a new code's address on the terminal, and asks for another once one was used, so a test can open several
	/// devices.
	void tell() {
		const json status = share.status();
		if(status["state"] == "used") return share.open(); // which comes back here
		if(status["state"] != "code" || status["address"] == told) return;
		told = status["address"].get<std::string>();
		std::cerr << "affrescoui_launcher: for the test, " << told << '\n';
	}
#endif

	/// Runs refresh() once the loop turns: what is shared may change inside a call of the panel's own screen.
	void refreshSoon() {
		if(std::exchange(posted, true)) return;
		application.post([weak = self] {
			const std::shared_ptr<State> state = weak.lock();
			if(!state) return;
			state->posted = false;
			state->refresh();
		});
	}

	/// Shows the mark while a device is connected or can come back, unless another mark is on; takes it away
	/// otherwise.
	void showMark() {
		const std::size_t count = share.devices().size();
		if(mark != 0) main.hideMark(std::exchange(mark, 0));
		if(count == 0 || main.areaMark() != nullptr) return;
		const auto width = static_cast<float>(main.width()), height = static_cast<float>(main.height());
		const affresco::Rect area{0.0f, std::max(height - markRise, 0.0f), width, height};
		mark = main.showMark(affresco::AreaMark{area, "smartphone", deviceMarkText(count)}, [weak = self] {
			if(const std::shared_ptr<State> state = weak.lock()) state->open();
		});
	}

	/// Opens the panel on the person's own chord.
	/// @param event The key.
	void key(const affresco::KeyEvent& event) {
		if(event.key != affresco::Key::Y || event.action != affresco::Action::Press) return;
		// a binding of the app took the chord: the app's wins; and only a press from outside the window opens it
		if(!commandHeld(event.mods) || !event.mods.shift() || main.keyTaken() || !main.routingOwnPress()) return;
		open();
	}

	/// Ends the code once the panel's window closed, and frees it.
	/// @param closed The window that closed.
	void closed(const affresco::Window& closed) {
		if(&closed != window) return;
		dismiss();
		share.close();
	}

	/// Frees the panel, its screen before its window.
	void dismiss() {
		if(window == nullptr) return;
		if(tick != 0) window->cancelTimer(std::exchange(tick, 0));
		screen.reset();
		application.destroyWindow(*std::exchange(window, nullptr));
	}
};

Devices::Devices(affresco::Application& application, affresco::Window& window, std::filesystem::path panel,
                 DeviceShareLink link, std::string app)
    : state_(std::make_shared<State>(application, window, std::move(panel), std::move(link), std::move(app))) {
	State* state = state_.get();
	state->self = state_;
	state->keys = window.onKey.connect([state](const affresco::KeyEvent& event) { state->key(event); });
	state->moves = window.onMouseMove.connect([state](const affresco::MouseMoveEvent&) {
		if(!state->share.devices().empty() && state->main.areaMark() == nullptr) state->showMark();
	});
	state->resizes = window.onResize.connect([state](const affresco::ResizeEvent&) { state->showMark(); });
	state->closes =
	    application.onWindowClosed.connect([state](const affresco::Window& closed) { state->closed(closed); });
	state->changes = state->share.onChanged.connect([state] { state->refreshSoon(); });
}

Devices::~Devices() {
	State& state = *state_;
	state.share.onChanged.disconnect(state.changes);
	state.application.onWindowClosed.disconnect(state.closes);
	state.main.onResize.disconnect(state.resizes);
	state.main.onMouseMove.disconnect(state.moves);
	state.main.onKey.disconnect(state.keys);
	state.dismiss();
	state.share.stop();
	if(state.mark != 0) state.main.hideMark(state.mark);
}

void Devices::open() { state_->open(); }

#ifdef AFFRESCOUI_TEST_DEVICES
void Devices::openForTest() {
	state_->telling = true;
	state_->open();
}
#endif

affresco::Screen* Devices::panel() const noexcept { return state_->screen ? &*state_->screen : nullptr; }

const DeviceShare& Devices::share() const noexcept { return state_->share; }

} // namespace host
