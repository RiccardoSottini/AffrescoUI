/// @file
/// host::Portals: the windows the person cut parts of an app out into, their file, and the app's main window while
/// they live.

#include "Portals.hpp"

#include "PersonFiles.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace host {

namespace {

/// What the portals file says it is, so that a later one can change its shape.
constexpr int portalsFileVersion = 1;
/// How a definition's program address starts.
constexpr std::string_view programPrefix = "/program/";

/// A point as the file keeps it.
/// @param point The point.
/// @return [x, y].
affresco::json pointJson(affresco::Vec2 point) { return affresco::json::array({point.x, point.y}); }

/// A point the file keeps: two finite numbers.
/// @param value [x, y], untrusted.
/// @return It, or std::nullopt when it isn't one.
std::optional<affresco::Vec2> pointOf(const affresco::json& value) {
	if(!value.is_array() || value.size() != 2 || !value[0].is_number() || !value[1].is_number()) return std::nullopt;
	const affresco::Vec2 point{value[0].get<float>(), value[1].get<float>()};
	if(!std::isfinite(point.x) || !std::isfinite(point.y)) return std::nullopt;
	return point;
}

/// A place the file keeps: a valid part (validPortalSpec()), where it was and how large, and whether it was pinned.
/// @param entry An entry of the file's list, untrusted.
/// @return It, or std::nullopt when it isn't one.
std::optional<PortalPlace> placeOf(const affresco::json& entry) {
	if(!entry.is_object()) return std::nullopt;
	PortalPlace place;
	if(const auto address = entry.find("address"); address != entry.end() && address->is_string())
		place.spec.address = address->get<std::string>();
	if(const auto item = entry.find("item"); item != entry.end()) place.spec.item = *item;
	if(!validPortalSpec(place.spec)) return std::nullopt;
	const std::optional<affresco::Vec2> position = pointOf(entry.value("position", affresco::json()));
	const std::optional<affresco::Vec2> size = pointOf(entry.value("size", affresco::json()));
	if(!position || !size) return std::nullopt;
	place.position = *position;
	place.size = *size;
	place.spec.frame = *size;
	if(const auto pinned = entry.find("pinned"); pinned != entry.end() && pinned->is_boolean())
		place.pinned = pinned->get<bool>();
	return place;
}

/// The name a portal's frame shows: its part's id, and its row's item.
/// @param spec The part.
/// @return It, as "transport" or "track (42)".
std::string portalTitle(const affresco::format::PortalSpec& spec) {
	std::string title = spec.address.starts_with('#') ? spec.address.substr(1) : spec.address;
	if(spec.item.is_string()) title += " (" + spec.item.get<std::string>() + ")";
	else if(spec.item.is_number()) title += " (" + spec.item.dump() + ")";
	return title;
}

} // namespace

bool validPortalSpec(const affresco::format::PortalSpec& spec) noexcept {
	const std::string_view address = spec.address;
	const bool named = address.starts_with('#') ? address.size() > 1 : address.starts_with(programPrefix);
	if(!named || address.size() > maxPortalAddressBytes) return false;
	if(spec.item.is_null() || spec.item.is_number()) return true;
	return spec.item.is_string() && spec.item.get_ref<const std::string&>().size() <= maxPortalItemBytes;
}

affresco::Vec2 portalSize(affresco::Vec2 part, affresco::Vec2 display) noexcept {
	const auto side = [](float wanted, float least, float room) {
		float size = std::isfinite(wanted) ? wanted : least;
		if(room > 0.0f && std::isfinite(room)) size = std::min(size, std::floor(room * maximumPortalShare));
		return std::round(std::max(size, least));
	};
	return {side(part.x, minimumPortalSize.x, display.x), side(part.y, minimumPortalSize.y, display.y)};
}

std::filesystem::path portalsFile(const std::filesystem::path& dataDirectory, std::string_view id,
                                  const std::filesystem::path& location) {
	if(dataDirectory.empty()) return {};
	try {
		return affresco::Screen::appDataDirectory(dataDirectory, id, location) / "portals.json";
	} catch(const affresco::ScreenError&) {
		return {}; // no folder can be this place's: nothing is kept, rather than another place's file
	}
}

std::vector<PortalPlace> loadPortals(const std::filesystem::path& file) {
	if(file.empty()) return {};
	const std::optional<std::string> text = readPersonFile(file, maxPortalsFileBytes);
	if(!text) return {};
	const affresco::json document = affresco::json::parse(*text, nullptr, false);
	if(!document.is_object()) return {};
	const auto list = document.find("portals");
	if(list == document.end() || !list->is_array()) return {};
	std::vector<PortalPlace> places;
	for(const affresco::json& entry : *list) {
		if(places.size() == maxPortalsPerApp) break;
		if(std::optional<PortalPlace> place = placeOf(entry)) places.push_back(std::move(*place));
	}
	return places;
}

bool savePortals(const std::filesystem::path& file, const std::vector<PortalPlace>& places) {
	if(file.empty()) return false;
	if(places.empty()) {
		std::error_code error;
		std::filesystem::remove(file, error); // none open: nothing reopens
		return !error;
	}
	affresco::json list = affresco::json::array();
	for(const PortalPlace& place : places)
		list.push_back({{"address", place.spec.address},
		                {"item", place.spec.item},
		                {"position", pointJson(place.position)},
		                {"size", pointJson(place.size)},
		                {"pinned", place.pinned}});
	return writePersonFile(file, affresco::json{{"version", portalsFileVersion}, {"portals", list}}.dump(1, '\t'));
}

/// What a Portals holds, shared with the callbacks it leaves (the frames', the posted closes) so that one coming
/// after it went is harmless.
struct Portals::State {
	/// One portal open.
	struct Open {
		affresco::format::PortalId id = 0;  ///< Its portal.
		affresco::Window* window = nullptr; ///< Its window, sharing the main window's context.
		PortalPlace place{};                ///< Where it is.
		affresco::Connection resized = 0;   ///< Listening for its window's size.
		affresco::Connection closing = 0;   ///< Listening for the person closing its window.
	};
	/// A portal following the pointer, from an Alt-press until its release.
	struct Drag {
		affresco::format::PortalId id = 0; ///< The portal.
		affresco::Vec2 grab{};             ///< Where the press was, in the main window.
		affresco::Vec2 origin{};           ///< Where the portal opened, on the desktop.
	};

	Link link;                         ///< What it works with.
	std::weak_ptr<State> self{};       ///< Itself, for the callbacks it leaves.
	std::vector<Open> open{};          ///< The portals open, in the order they were opened.
	std::optional<Drag> drag{};        ///< The portal an Alt-drag moves, or none.
	bool mainHidden = false;           ///< Whether the main window was closed while portals lived.
	bool changed = false;              ///< Whether a portal opened, moved or closed since the file was read.
	std::string error{};               ///< See Portals::error().
	affresco::Connection closeAsked{}; ///< Listening for the person closing the main window.
	affresco::Connection pressed{};    ///< Listening for Alt-presses in the main window.
	affresco::Connection moved{};      ///< Listening for the pointer, during an Alt-drag.
	affresco::Connection closed{};     ///< Listening for portal windows the system closed.

	/// The open portal with an id.
	/// @param id Its id.
	/// @return It, or open.end().
	std::vector<Open>::iterator find(affresco::format::PortalId id) { return std::ranges::find(open, id, &Open::id); }

	/// The open portal of a part.
	/// @param spec The part: its address and item.
	/// @return It, or open.end().
	std::vector<Open>::iterator findPart(const affresco::format::PortalSpec& spec) {
		return std::ranges::find_if(open, [&spec](const Open& portal) {
			return portal.place.spec.address == spec.address && portal.place.spec.item == spec.item;
		});
	}

	/// The panel a part's address and item name in the form the person sees: the one whose part
	/// (Screen::portalPartAt()) is that part.
	/// @param spec The part.
	/// @param panel Where to look, with all it holds.
	/// @return It, or nullptr when the form shown has no such part.
	affresco::Panel* shownPart(const affresco::format::PortalSpec& spec, affresco::Panel& panel) const {
		if(spec.address.size() > 1u && panel.id() == std::string_view(spec.address).substr(1)) {
			const std::optional<affresco::format::PortalPart> part = link.screen.portalPartAt(&panel);
			if(part && part->panel == &panel && part->spec.address == spec.address && part->spec.item == spec.item)
				return &panel;
		}
		for(const std::unique_ptr<affresco::Panel>& child : panel.children())
			if(affresco::Panel* found = shownPart(spec, *child)) return found;
		return nullptr;
	}

	/// The display's size, in window units, the 80% cap reads: the work area of the display the app's window is on.
	/// Where the system can't tell, the main window's size stands in for it, so a part is never larger than its own
	/// window.
	/// @return The size.
	[[nodiscard]] affresco::Vec2 display() const {
		if(const std::optional<affresco::Vec2> area = link.main.workArea()) return *area;
		return {static_cast<float>(link.main.width()) / maximumPortalShare,
		        static_cast<float>(link.main.height()) / maximumPortalShare};
	}

	/// Writes the portals open now, at their windows' places, to the file.
	void save() {
		changed = true;
		for(Open& portal : open) portal.place.position = portal.window->position();
		savePortals(link.file, places());
	}

	/// The portals open, as the file keeps them.
	/// @return Their places.
	[[nodiscard]] std::vector<PortalPlace> places() const {
		std::vector<PortalPlace> all;
		all.reserve(open.size());
		for(const Open& portal : open) all.push_back(portal.place);
		return all;
	}

	/// Opens a portal at a place: its window (borderless, above the app's when pinned, not taking the focus), the
	/// part in it, and its frame. The limits come first.
	/// @param place Where, and what.
	/// @return Its id, or std::nullopt with the reason in error.
	std::optional<affresco::format::PortalId> openAt(PortalPlace place) {
		if(const auto already = findPart(place.spec); already != open.end()) {
			error.clear();
			already->window->focus(); // one portal per part: it comes forward
			return already->id;
		}
		if(open.size() >= maxPortalsPerApp) {
			error = "This app has " + std::to_string(maxPortalsPerApp) + " portals open: close one first";
			return std::nullopt;
		}
		if(link.count.open >= maxPortalsPerProcess) {
			error = std::to_string(maxPortalsPerProcess) + " portals are open: close one first";
			return std::nullopt;
		}
		if(!validPortalSpec(place.spec)) {
			error = "This part has no name a portal can keep";
			return std::nullopt;
		}
		place.size = portalSize(place.size, display());
		place.spec.frame = place.size;
		const std::string title = portalTitle(place.spec);
		affresco::Window& window = link.application.createWindow(
		    title, static_cast<int>(place.size.x), static_cast<int>(place.size.y), link.main,
		    {.decorated = false, .floating = place.pinned, .position = place.position, .focusOnShow = false});
		const std::optional<affresco::format::PortalId> id = link.screen.openPortal(place.spec, window);
		if(!id) {
			error = link.screen.portalError();
			link.application.destroyWindow(window);
			return std::nullopt;
		}
		error.clear();
		Open portal{.id = *id, .window = &window, .place = std::move(place)};
		frame(portal, title);
		portal.resized = window.onResize.connect([weak = self, id = *id](const affresco::ResizeEvent& event) {
			const std::shared_ptr<State> alive = weak.lock();
			if(!alive) return;
			const auto found = alive->find(id);
			if(found == alive->open.end()) return;
			found->place.size = {static_cast<float>(event.width), static_cast<float>(event.height)};
			alive->save();
		});
		portal.closing = window.onCloseRequested.connect([this, id = *id](affresco::CloseRequest& request) {
			request.keepOpen = true; // it goes as its Close does: its portal, then its window
			closeLater(id);
		});
		open.push_back(std::move(portal));
		++link.count.open;
		save();
		return id;
	}

	/// Draws a portal's frame: the app's name and the part's, the pin, "Open the app" and Close.
	/// @param portal The portal.
	/// @param title The part's name.
	void frame(const Open& portal, const std::string& title) {
		affresco::FrameOptions options;
		options.title = link.name.empty() ? title : link.name + ": " + title;
		options.pinned = portal.place.pinned;
		options.close = [weak = self, id = portal.id] {
			if(const std::shared_ptr<State> alive = weak.lock()) alive->closeLater(id);
		};
		options.pin = [weak = self, id = portal.id](bool pinned) {
			const std::shared_ptr<State> alive = weak.lock();
			if(!alive) return;
			const auto found = alive->find(id);
			if(found == alive->open.end()) return;
			found->place.pinned = pinned;
			found->window->setFloating(pinned);
			alive->save();
		};
		options.openApplication = [weak = self] {
			if(const std::shared_ptr<State> alive = weak.lock()) alive->showMain();
		};
		portal.window->setFrame(options);
	}

	/// Closes a portal once the event that asked for it is over, so that its window isn't destroyed under its own
	/// input.
	/// @param id The portal.
	void closeLater(affresco::format::PortalId id) {
		link.application.post([weak = self, id] {
			if(const std::shared_ptr<State> alive = weak.lock()) alive->close(id);
		});
	}

	/// Closes a portal; the last one closed while the main window is hidden ends the app.
	/// @param id The portal.
	void close(affresco::format::PortalId id) {
		const auto found = find(id);
		if(found == open.end()) return;
		if(drag && drag->id == id) drag.reset();
		Open portal = std::move(*found);
		open.erase(found);
		--link.count.open;
		drop(portal);
		save();
		if(open.empty() && mainHidden) {
			mainHidden = false;
			link.main.setShouldClose(true); // the app ends as when its window closes
		}
	}

	/// Takes a portal down: its portal first, then its window.
	/// @param portal The portal, out of the list.
	void drop(const Open& portal) {
		portal.window->onResize.disconnect(portal.resized);
		portal.window->onCloseRequested.disconnect(portal.closing);
		link.screen.closePortal(portal.id);
		link.application.destroyWindow(*portal.window);
	}

	/// Shows the main window again, with the focus.
	void showMain() {
		mainHidden = false;
		link.main.focus();
	}

	/// Opens a portal of a part, exactly over it or at a place of the main window.
	/// @param part The part, in the main window.
	/// @param at Where its top-left corner goes, in the main window's units; std::nullopt: over the part.
	/// @return Its id, or std::nullopt with the reason in error.
	std::optional<affresco::format::PortalId> cut(const affresco::format::PortalPart& part,
	                                              std::optional<affresco::Vec2> at) {
		if(part.panel == nullptr) {
			error = "There is no part here to cut out";
			return std::nullopt;
		}
		const affresco::Rect bounds = part.panel->screenBounds();
		const affresco::Vec2 corner = link.main.position();
		const affresco::Vec2 from = at.value_or(affresco::Vec2{bounds.left, bounds.top});
		PortalPlace place{.spec = part.spec,
		                  .position = {corner.x + from.x, corner.y + from.y},
		                  .size = {bounds.width(), bounds.height()}};
		return openAt(std::move(place));
	}

	/// The app's own portal step, run from the person's press, asks for a portal of a part: it opens over the part
	/// in the form shown, else at the main window's corner, or the open one comes forward.
	/// @param spec The part, its frame its size at the press.
	void requested(const affresco::format::PortalSpec& spec) {
		std::optional<affresco::format::PortalId> id;
		if(affresco::Panel* panel = shownPart(spec, link.main.root())) {
			if(const std::optional<affresco::format::PortalPart> part = link.screen.portalPartAt(panel))
				id = cut(*part, std::nullopt);
		} else {
			id = openAt({.spec = spec, .position = link.main.position(), .size = spec.frame});
		}
		if(!id) // the screen's reasons name the part already
			affresco::log(affresco::LogLevel::Warning,
			              error.starts_with("AffrescoUI")
			                  ? error
							  : "AffrescoUI host: the portal of " + spec.address + ": " + error);
	}

	/// The app's own portal step, run from the person's press, asks to close the portal of a part.
	/// @param spec The part: its address and item.
	void closeRequested(const affresco::format::PortalSpec& spec) {
		const auto found = findPart(spec);
		if(found != open.end()) closeLater(found->id); // the press may be in the portal itself
	}

	/// An Alt-press on a part whose press is no one's cuts it out, and the portal follows the pointer until the
	/// release.
	/// @param event The button, after the app's panels had it.
	void button(const affresco::MouseButtonEvent& event) {
		if(event.button != affresco::MouseButton::Left) return;
		if(event.action == affresco::Action::Release) {
			if(drag) save(); // where it was let go
			drag.reset();
			return;
		}
		if(event.action != affresco::Action::Press || !event.mods.alt() || drag ||
		   link.main.tool() != affresco::Tool::Use)
			return;
		const std::optional<affresco::format::PortalPart> part =
		    link.screen.portalPartAt(link.main.panelAt(event.position));
		if(!part || part->takesPress) return;                // the press is the app's (P10)
		const bool had = findPart(part->spec) != open.end(); // it comes forward, where it is
		const std::optional<affresco::format::PortalId> id = cut(*part, std::nullopt);
		if(id && !had) drag = Drag{.id = *id, .grab = event.position, .origin = find(*id)->place.position};
	}

	/// Moves the portal an Alt-drag holds with the pointer.
	/// @param event The pointer, in the main window.
	void move(const affresco::MouseMoveEvent& event) {
		if(!drag) return;
		const auto found = find(drag->id);
		if(found == open.end()) return;
		found->window->setPosition(
		    {drag->origin.x + event.position.x - drag->grab.x, drag->origin.y + event.position.y - drag->grab.y});
	}
};

Portals::Portals(Link link) : state_(std::make_shared<State>(State{.link = std::move(link)})) {
	State& state = *state_;
	state.self = state_;
	state.closeAsked = state.link.main.onCloseRequested.connect([&state](affresco::CloseRequest& request) {
		if(state.open.empty()) return; // the app ends as before
		request.keepOpen = true;       // it keeps running in its portals (P3)
		state.mainHidden = true;
		state.link.main.setVisible(false);
	});
	state.pressed = state.link.main.onMouseButton.connect(
	    [&state](const affresco::MouseButtonEvent& event) { state.button(event); });
	state.moved =
	    state.link.main.onMouseMove.connect([&state](const affresco::MouseMoveEvent& event) { state.move(event); });
	state.closed = state.link.application.onWindowClosed.connect([&state](affresco::Window& window) {
		// A portal's window the system closed (its shortcut) goes as its Close does
		const auto found = std::ranges::find(state.open, &window, &State::Open::window);
		if(found != state.open.end()) state.closeLater(found->id);
	});
	// The screen keeps these as long as it lives, so they hold the state weakly
	state.link.screen.onPortalRequested([weak = state.self](const affresco::format::PortalSpec& spec) {
		if(const std::shared_ptr<State> alive = weak.lock()) alive->requested(spec);
	});
	state.link.screen.onPortalCloseRequested([weak = state.self](const affresco::format::PortalSpec& spec) {
		if(const std::shared_ptr<State> alive = weak.lock()) alive->closeRequested(spec);
	});
}

Portals::~Portals() {
	State& state = *state_;
	state.link.main.onCloseRequested.disconnect(state.closeAsked);
	state.link.main.onMouseButton.disconnect(state.pressed);
	state.link.main.onMouseMove.disconnect(state.moved);
	state.link.application.onWindowClosed.disconnect(state.closed);
	if(state.changed) state.save(); // they reopen with the app; untouched, the file stays as it was
	for(const State::Open& portal : state.open) state.drop(portal);
	state.link.count.open -= state.open.size();
	state.open.clear();
}

bool Portals::cut(const affresco::format::PortalPart& part, std::optional<affresco::Vec2> at) {
	return state_->cut(part, at).has_value();
}

void Portals::restore() {
	std::string refused;
	for(PortalPlace& place : loadPortals(state_->link.file)) {
		if(!state_->openAt(std::move(place)) && refused.empty()) refused = state_->error;
	}
	state_->error = std::move(refused);
}

void Portals::close(affresco::format::PortalId id) { state_->close(id); }

std::vector<PortalPlace> Portals::places() const { return state_->places(); }

affresco::Window* Portals::window(affresco::format::PortalId id) const noexcept {
	const auto found = std::ranges::find(state_->open, id, &State::Open::id);
	return found == state_->open.end() ? nullptr : found->window;
}

bool Portals::mainHidden() const noexcept { return state_->mainHidden; }

void Portals::showMain() { state_->showMain(); }

const std::string& Portals::error() const noexcept { return state_->error; }

} // namespace host
