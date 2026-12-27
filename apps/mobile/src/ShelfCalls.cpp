/// @file
/// The natives of the player's first screen.

#include "ShelfCalls.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace player {

using affresco::json;

namespace {

/// JSON text that is valid whatever bytes a name holds.
/// @param value The value.
/// @return It.
std::string dumped(const json& value) { return value.dump(-1, ' ', false, json::error_handler_t::replace); }

/// The app a native's arguments name, if it is one of the screen's.
/// @param text The arguments.
/// @param apps The screen's apps.
/// @return It.
/// @throws std::invalid_argument If it isn't.
std::string appNamed(const std::string& text, const std::vector<std::string>& apps) {
	const json arguments = json::parse(text, nullptr, false);
	const json id = arguments.is_object() ? arguments.value("id", json()) : json();
	if(!id.is_string() || !std::ranges::contains(apps, id.get<std::string>()))
		throw std::invalid_argument("it isn't one of the apps here");
	return id.get<std::string>();
}

} // namespace

json shelfView(bool canScan, const std::vector<std::string>& kept, const Joining& joining) {
	return {{"scan", canScan},
	        {"kept", kept},
	        {"again", joining.knownApp()},
	        {"joining", nameOf(joining.stage())},
	        {"detail", joining.detail()}};
}

std::vector<std::string> shelfApps(const affresco::Screen& shelf) {
	std::vector<std::string> names;
	const json state = json::parse(shelf.stateJson(), nullptr, false);
	const json apps = state.is_object() ? state.value("apps", json::array()) : json::array();
	for(const json& app : apps)
		if(const auto id = app.find("id"); app.is_object() && id != app.end() && id->is_string())
			names.push_back(id->get<std::string>());
	return names;
}

void giveShelfCalls(affresco::Screen& shelf, std::vector<std::string> apps, ShelfActions actions) {
	const auto view = [show = std::move(actions.view)] { return dumped(show()); };
	shelf.onCall("player.view", [view](const std::string&) { return view(); });
	const auto pressed = [&shelf] {
		if(!shelf.personPressing()) throw std::runtime_error("only a person's own press does this");
	};
	const auto give = [&](const char* name, std::function<void()> act) {
		shelf.onCall(name, [pressed, view, act = std::move(act)](const std::string&) {
			pressed();
			act();
			return view();
		});
	};
	give("player.scan", std::move(actions.scan));
	give("player.paste", std::move(actions.paste));
	give("player.again", std::move(actions.again));
	give("player.forget", std::move(actions.forget));
	give("player.stop", std::move(actions.stop));
	shelf.onCall("player.deleteData",
	             [pressed, view, apps, act = std::move(actions.deleteData)](const std::string& text) {
		             pressed();
		             act(appNamed(text, apps));
		             return view();
	             });
	shelf.onCall("player.open",
	             [pressed, apps = std::move(apps), act = std::move(actions.open)](const std::string& text) {
		             pressed();
		             act(appNamed(text, apps));
		             return std::string("null");
	             });
}

} // namespace player
