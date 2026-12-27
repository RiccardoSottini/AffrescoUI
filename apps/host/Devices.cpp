/// @file
/// host::DeviceShare and host::Devices: the code a device opens, the devices that came and what is asked of them, the
/// panel that shows them, the mark that leads back to it, and where a part cut out goes.

#include "Devices.hpp"

#include "HostKeys.hpp"
#include "HostScreens.hpp"
#include "HostWords.hpp"

#include <affresco/format/Locale.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <exception>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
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

/// How long the mark says that a device couldn't be asked, in milliseconds.
constexpr double toldMs = 8000.0;

/// What the mark says of one device.
constexpr Words oneDevice{"1 device can use this app: open the panel",
                          "1 dispositivo puede usar esta aplicación: abre el panel",
                          "1 appareil peut utiliser cette application : ouvrir le panneau"};
/// What it says of more, after how many.
constexpr Words manyDevices{" devices can use this app: open the panel",
                            " dispositivos pueden usar esta aplicación: abre el panel",
                            " appareils peuvent utiliser cette application : ouvrir le panneau"};
/// What it says of a device that offers to go on here, after its name.
constexpr Words offersThis{": go on here with what you were doing?", ": ¿seguir aquí con lo que estabas haciendo?",
                           " : continuer ici ce que vous faisiez ?"};
/// What it says of a device that couldn't be asked, after its name.
constexpr Words couldNot{": this couldn't be done. Open the panel to see why",
                         ": no se ha podido hacer. Abre el panel para saber por qué",
                         " : impossible. Ouvrez le panneau pour savoir pourquoi"};
/// The menu that names the panel, after the app's own.
constexpr Words menuTitle{"Devices", "Dispositivos", "Appareils"};
/// Its command.
constexpr Words menuOpens{"Open on another device…", "Abrir en otro dispositivo…", "Ouvrir sur un autre appareil…"};
/// The panel's chord, as the system writes it.
constexpr const char* chordShown =
#ifdef __APPLE__
    "⌘⇧Y";
#else
    "Ctrl+Shift+Y";
#endif
/// What the choice of a place for a part asks.
constexpr Words whereTo{"Where does this part go?", "¿Dónde va esta parte?", "Où va cette partie ?"};
/// Its first place.
constexpr Words thisComputer{"This computer", "Este ordenador", "Cet ordinateur"};
/// What that place means.
constexpr Words inItsWindow{"It stays in its own window here", "Se queda aquí, en su propia ventana",
                            "Elle reste ici, dans sa propre fenêtre"};
/// What a device means.
constexpr Words aloneThere{"It shows alone there, live, and its window here closes",
                           "Se ve allí sola, en vivo, y su ventana de aquí se cierra",
                           "Elle s'affiche seule là-bas, en direct, et sa fenêtre ici se ferme"};

/// A device's name as the panel shows it: what its browser said, as plain text of at most maxDeviceNameBytes.
/// @param said What it said.
/// @return It; "Device" when nothing is left.
std::string shownName(const std::string& said) {
	const std::string name = plainText(said, maxDeviceNameBytes);
	return name.empty() ? "Device" : name;
}

/// The name of a part a device shows alone, as the panel shows it.
/// @param name What it was called.
/// @return It, never empty: empty is the whole app.
std::string shownPart(const std::string& name) {
	const std::string shown = plainText(name, maxDeviceNameBytes);
	return shown.empty() ? "…" : shown;
}

/// What an answer to showing a part, or to going on elsewhere, comes to when it isn't Sent.
/// @param answer The answer.
/// @param sent What Sent comes to.
/// @return It.
DeviceOutcome outcomeOf(affresco::DeviceAnswer answer, DeviceOutcome sent) {
	switch(answer) {
	case affresco::DeviceAnswer::Sent:
		return sent;
	case affresco::DeviceAnswer::NotConnected:
		return DeviceOutcome::NotConnected;
	case affresco::DeviceAnswer::Unsupported:
		return DeviceOutcome::Unsupported;
	case affresco::DeviceAnswer::Busy:
		return DeviceOutcome::Busy;
	case affresco::DeviceAnswer::Hidden:
		return DeviceOutcome::Hidden;
	case affresco::DeviceAnswer::Missing:
		return DeviceOutcome::Missing;
	}
	return DeviceOutcome::NotConnected;
}

/// The panel's name for an outcome, which its sentences go by.
/// @param outcome It.
/// @return Its name; empty for none.
const char* outcomeName(DeviceOutcome outcome) {
	switch(outcome) {
	case DeviceOutcome::None:
		return "";
	case DeviceOutcome::Continued:
		return "continued";
	case DeviceOutcome::Taken:
		return "taken";
	case DeviceOutcome::NotTaken:
		return "notTaken";
	case DeviceOutcome::Shown:
		return "shown";
	case DeviceOutcome::NotConnected:
		return "notConnected";
	case DeviceOutcome::Unsupported:
		return "unsupported";
	case DeviceOutcome::Busy:
		return "busy";
	case DeviceOutcome::Hidden:
		return "hidden";
	case DeviceOutcome::Missing:
		return "missing";
	}
	return "";
}

/// Whether a device couldn't do what it was asked.
/// @param outcome What became of it.
/// @return true if it couldn't.
bool refused(DeviceOutcome outcome) {
	return outcome != DeviceOutcome::None && outcome != DeviceOutcome::Continued && outcome != DeviceOutcome::Taken &&
	       outcome != DeviceOutcome::Shown;
}

/// The panel's name for what is in the way.
/// @param problem It, not None.
/// @return "noSite", "noNetwork" or "refused".
const char* problemName(ShareProblem problem) {
	if(problem == ShareProblem::NoSite) return "noSite";
	return problem == ShareProblem::NoNetwork ? "noNetwork" : "refused";
}

} // namespace

DeviceShare::DeviceShare(DeviceShareLink link, std::string app) : link_(std::move(link)), app_(std::move(app)) {}

DeviceShare::~DeviceShare() { end(); }

void DeviceShare::open() {
	if(!sharing_) {
		alive_ = std::make_shared<bool>(true);
		const std::weak_ptr<bool> alive = alive_;
		problem_ = link_.start({.arrived =
		                            [this, alive](DeviceArrival device) {
			                            if(!alive.expired()) arrived(std::move(device));
		                            },
		                        .gone =
		                            [this, alive](const std::string& id) {
			                            if(!alive.expired()) gone(id);
		                            },
		                        .viewed =
		                            [this, alive](const std::string&) {
			                            if(!alive.expired()) onChanged.emit();
		                            }});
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
	told_ = {};                 // read by now
	if(devices_.empty()) end(); // nobody to listen for
	onChanged.emit();
}

const DeviceShare::Device* DeviceShare::known(std::string_view id) const {
	const auto device = std::ranges::find(devices_, id, &Device::id);
	return device == devices_.end() ? nullptr : &*device;
}

affresco::DeviceView DeviceShare::viewOf(const Device& device) const {
	return device.here && link_.view ? link_.view(device.id) : affresco::DeviceView{};
}

const DeviceShare::Device* DeviceShare::offering() const {
	const auto device =
	    std::ranges::find_if(devices_, [this](const Device& each) { return viewOf(each).offer.has_value(); });
	return device == devices_.end() ? nullptr : &*device;
}

void DeviceShare::tell(const Device& device, DeviceOutcome outcome) {
	told_ = {outcome, device.name};
	onChanged.emit();
}

void DeviceShare::forget(std::string_view id) {
	const auto device = std::ranges::find(devices_, id, &Device::id);
	if(device == devices_.end()) return;
	const std::string gone = device->id;
	devices_.erase(device); // first: its channel closing tells gone(), which then finds nothing
	told_ = {};
	link_.forget(gone);
	onChanged.emit();
}

void DeviceShare::undo() {
	told_ = {};
	if(sharing_ && link_.undo) link_.undo();
	onChanged.emit();
}

void DeviceShare::hush() {
	if(told_.outcome == DeviceOutcome::None) return;
	told_ = {};
	onChanged.emit();
}

void DeviceShare::continueOn(std::string_view id) {
	const Device* const device = known(id);
	if(!device) return;
	const affresco::DeviceAnswer answer =
	    link_.continueOn ? link_.continueOn(device->id) : affresco::DeviceAnswer::NotConnected;
	tell(*device, outcomeOf(answer, DeviceOutcome::Continued));
}

void DeviceShare::accept(std::string_view id) {
	const Device* const device = known(id);
	if(!device || !viewOf(*device).offer || !link_.acceptContinue) return;
	tell(*device, link_.acceptContinue(device->id) ? DeviceOutcome::Taken : DeviceOutcome::NotTaken);
}

void DeviceShare::decline(std::string_view id) {
	const Device* const device = known(id);
	if(!device || !link_.declineContinue) return;
	link_.declineContinue(device->id);
	tell(*device, DeviceOutcome::None);
}

bool DeviceShare::showPart(std::string_view id, const affresco::format::PortalSpec& part, const std::string& name) {
	const Device* const device = known(id);
	if(!device) return false;
	const affresco::DeviceAnswer answer =
	    link_.showPart ? link_.showPart(device->id, part, name) : affresco::DeviceAnswer::NotConnected;
	tell(*device, outcomeOf(answer, DeviceOutcome::Shown));
	return answer == affresco::DeviceAnswer::Sent;
}

void DeviceShare::bringBack(std::string_view id) {
	const Device* const device = known(id);
	if(!device || !link_.showWhole) return;
	link_.showWhole(device->id);
	tell(*device, DeviceOutcome::None);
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
	told_ = {};
	if(std::exchange(sharing_, false)) link_.stop();
}

bool DeviceShare::codeLive() const { return sharing_ && !address_.empty() && link_.codeLive(); }

void DeviceShare::arrived(DeviceArrival device) {
	const auto same = std::ranges::find(devices_, device.id, &Device::id);
	if(same == devices_.end()) {
		devices_.push_back({device.id, shownName(device.name), true});
		used_ = !address_.empty(); // a new one came by the code
	} else {
		same->here = true;
	}
	onChanged.emit();
}

void DeviceShare::gone(const std::string& id) {
	const auto device = std::ranges::find(devices_, id, &Device::id);
	if(device == devices_.end() || !device->here) return;
	device->here = false;
	onChanged.emit();
}

json DeviceShare::status() const {
	json devices = json::array();
	for(const Device& device : devices_) {
		const affresco::DeviceView view = viewOf(device);
		devices.push_back({{"id", device.id},
		                   {"name", device.name},
		                   {"here", device.here},
		                   {"part", view.part ? shownPart(*view.part) : std::string()},
		                   {"offers", view.offer.has_value()},
		                   {"text", view.offer ? plainText(view.offer->text, maxOfferTextBytes) : std::string()}});
	}
	json status = {{"state", "stopped"}, {"app", app_},         {"address", ""},
	               {"left", 0},          {"sharing", sharing_}, {"devices", std::move(devices)}};
	status["told"] = {{"what", outcomeName(told_.outcome)}, {"name", told_.name}};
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
	// Registers a call that answers only the person's own press, with what is shared after it.
	const auto onPress = [&panel, answer](const char* name, std::function<void(const std::string& id)> act) {
		panel.onCall(name, [&panel, answer, act = std::move(act)](const std::string& text) {
			if(!panel.personPressing()) throw std::runtime_error("only the person's own click or key does this");
			const json arguments = json::parse(text, nullptr, false);
			const json id = arguments.is_object() ? arguments.value("id", json()) : json();
			act(id.is_string() ? id.get<std::string>() : std::string());
			return answer();
		});
	};
	onPress("devices.newCode", [&share](const std::string&) { share.open(); });
	onPress("devices.continue", [&share](const std::string& id) { share.continueOn(id); });
	onPress("devices.accept", [&share](const std::string& id) { share.accept(id); });
	onPress("devices.decline", [&share](const std::string& id) { share.decline(id); });
	onPress("devices.bringBack", [&share](const std::string& id) { share.bringBack(id); });
	onPress("devices.disconnect", [&share](const std::string& id) { share.forget(id); });
	onPress("devices.undo", [&share](const std::string&) { share.undo(); });
	onPress("devices.stop", [&share](const std::string&) { share.stop(); });
	panel.onCall("devices.close", [close = std::move(close)](const std::string&) {
		close();
		return std::string("null");
	});
}

std::string deviceMarkText(const DeviceShare& share, std::string_view locale) {
	if(const DeviceShare::Device* const device = share.offering())
		return device->name + std::string(offersThis.in(locale));
	if(refused(share.told().outcome)) return share.told().name + std::string(couldNot.in(locale));
	const std::size_t count = share.devices().size();
	return count == 1U ? std::string(oneDevice.in(locale))
	                   : std::to_string(count) + std::string(manyDevices.in(locale));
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
	std::uint64_t hushing = 0;          ///< The timer that ends what the mark says couldn't be done, on the app's.
	std::string locale{};               ///< The person's language.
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
	    : application(app), main(appWindow), file(std::move(panel)), share(std::move(link), std::move(name)),
	      locale(affresco::format::systemLocale()) {}

	/// Opens the panel with a new code, or brings it to the front.
	void open() {
		if(window != nullptr) {
			window->focus();
			return;
		}
		share.open();
		try {
			screen.emplace(readHostScreen(file));
			screen->setLocale(locale);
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
	/// otherwise. What needs the person is said in words, and what couldn't be done only for a while.
	void showMark() {
		if(mark != 0) main.hideMark(std::exchange(mark, 0));
		if(hushing != 0) main.cancelTimer(std::exchange(hushing, 0));
		if(share.devices().empty() || main.areaMark() != nullptr) return;
		const bool failed = refused(share.told().outcome);
		if(failed && window == nullptr) // the panel says why, while it is open
			hushing = main.setTimer(toldMs, [weak = self] {
				const std::shared_ptr<State> state = weak.lock();
				if(!state) return;
				state->hushing = 0;
				state->share.hush();
			});
		const auto width = static_cast<float>(main.width()), height = static_cast<float>(main.height());
		const affresco::Rect area{0.0f, std::max(height - markRise, 0.0f), width, height};
		const char* const icon = failed || share.offering() != nullptr ? "" : "smartphone";
		mark = main.showMark(affresco::AreaMark{area, icon, deviceMarkText(share, locale)}, [weak = self] {
			if(const std::shared_ptr<State> state = weak.lock()) state->open();
		});
	}

	/// Names the panel in the system's menu bar, after the app's menus: an app without one has none, and the bar the
	/// app sets anew (its document changed) gets it again as the person moves or types.
	void showMenu() {
		if(!main.nativeMenuBar() || main.menuBar().empty()) return;
		const std::string_view title = menuTitle.in(locale);
		if(main.menuBar().back().title == title) return; // there already
		std::vector<affresco::MenuItem> menus = main.menuBar();
		affresco::MenuItem command;
		command.title = menuOpens.in(locale);
		command.keyLabel = chordShown;
		command.run = [weak = self] { // the system's menu: only the person chooses there
			if(const std::shared_ptr<State> state = weak.lock()) state->open();
		};
		affresco::MenuItem menu;
		menu.title = title;
		menu.submenu.push_back(std::move(command));
		menus.push_back(std::move(menu));
		main.setMenuBar(std::move(menus));
	}

	/// See Devices::offerPart().
	/// @param part The part.
	/// @param name What the person calls it.
	/// @param area Where it was in the app's window.
	/// @param sent Runs once a device was asked to show it.
	void offerPart(affresco::format::PortalSpec part, std::string name, const affresco::Rect& area,
	               std::function<void()> sent) {
		affresco::ChooseOptions options;
		options.area = area;
		options.caption = whereTo.in(locale);
		options.options.push_back({.id = {},
		                           .label = std::string(thisComputer.in(locale)),
		                           .icon = "monitor",
		                           .note = std::string(inItsWindow.in(locale))});
		for(const DeviceShare::Device& device : share.devices())
			if(device.here)
				options.options.push_back({.id = device.id,
				                           .label = device.name,
				                           .icon = "smartphone",
				                           .note = std::string(aloneThere.in(locale))});
		if(options.options.size() == 1U) return; // only here: nothing to choose
		std::vector<std::string> ids;
		ids.reserve(options.options.size());
		for(const affresco::ChooseOption& option : options.options) ids.push_back(option.id);
		main.choose(std::move(options),
		            [weak = self, ids = std::move(ids), part = std::move(part), name = std::move(name),
		             sent = std::move(sent)](const affresco::ChooseResult& chosen) {
			            const std::shared_ptr<State> state = weak.lock();
			            if(!state || chosen.closed || chosen.option == 0U || chosen.option >= ids.size()) return;
			            if(state->share.showPart(ids[chosen.option], part, name)) sent();
		            });
	}

	/// Opens the panel on the person's own chord.
	/// @param event The key.
	void key(const affresco::KeyEvent& event) {
		showMenu();
		// a binding of the app took the chord: the app's wins; and only a press from outside the window opens it
		if(!devicesChord(event) || main.keyTaken() || !main.routingOwnPress()) return;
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
		state->showMenu();
		if(!state->share.devices().empty() && state->main.areaMark() == nullptr) state->showMark();
	});
	state->resizes = window.onResize.connect([state](const affresco::ResizeEvent&) { state->showMark(); });
	state->closes =
	    application.onWindowClosed.connect([state](const affresco::Window& closed) { state->closed(closed); });
	state->changes = state->share.onChanged.connect([state] { state->refreshSoon(); });
	state->showMenu();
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
	if(state.hushing != 0) state.main.cancelTimer(state.hushing);
}

void Devices::open() { state_->open(); }

void Devices::offerPart(affresco::format::PortalSpec part, std::string name, const affresco::Rect& area,
                        std::function<void()> sent) {
	state_->offerPart(std::move(part), std::move(name), area, std::move(sent));
}

#ifdef AFFRESCOUI_TEST_DEVICES
void Devices::openForTest() {
	state_->telling = true;
	state_->open();
}
#endif

affresco::Screen* Devices::panel() const noexcept { return state_->screen ? &*state_->screen : nullptr; }

const DeviceShare& Devices::share() const noexcept { return state_->share; }

} // namespace host
