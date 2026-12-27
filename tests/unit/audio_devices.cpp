/// @file
/// The sounds of an app open on several devices (DeviceSync.hpp): what it plays by itself is heard at its home, what a
/// press plays where the person pressed, and never twice.

#include "DevicePair.hpp"

#include <affresco/audio/Engine.hpp>

using affresco::json;
using namespace devicepair;
namespace audio = affresco::audio;

namespace {

/// An app whose shared count rings a bell when it changes, whose own page ticks when it turns, and whose buttons play.
/// @param more What to add to it.
/// @return The app.
std::string bells(const json& more = json::object()) {
	json document = json::parse(R"json({
		"format": "affrescoui-screen", "version": 2,
		"state": { "count": 0, "page": 0 }, "persist": ["state.count"],
		"audio": { "bell": { "tone": { "frequency": 440, "seconds": 60 }, "into": "state.bell" },
		           "page": { "tone": { "frequency": 440, "seconds": 60 }, "into": "state.turned" },
		           "tap": { "tone": { "frequency": 440, "seconds": 60 }, "into": "state.tap" } },
		"watch": { "state.count": [{ "audio": "play", "of": "bell" }], "state.page": [{ "audio": "play", "of": "page" }] },
		"actions": {
			"tap": [{ "audio": "play", "of": "tap" }],
			"toggle": [{ "audio": "toggle", "of": "tap" }],
			"silence": [{ "audio": "stop", "of": "bell" }],
			"turn": [{ "set": "state.page", "to": "{{state.page + 1}}" }],
			"count": [{ "set": "state.count", "to": "{{state.count + 1}}" }],
			"soon": [{ "after": 100, "do": [{ "audio": "play", "of": "tap" }] }]
		},
		"root": { "type": "column", "id": "main", "children": [{ "type": "label", "text": "{{state.count}}" }] }
	})json");
	document.merge_patch(more);
	return document.dump();
}

/// Lets an app make sounds nobody hears.
/// @param app The app.
void giveSound(const auto& app) {
	audio::EngineOptions options;
	options.output = audio::Output::Manual;
	affresco::Screen* screen = nullptr;
	if constexpr(requires { app.mirror; }) screen = &app.screen();
	else screen = const_cast<affresco::Screen*>(&app.screen);
	screen->setAudio(std::make_shared<audio::Engine>(options));
	app.window->render();
}

/// Whether an app plays a sound.
/// @param app The app.
/// @param into The place of the state its state is kept at.
/// @return Whether it does.
bool plays(const auto& app, const char* into) {
	const json state = app.state();
	return state.contains(into) && state[into].value("playing", false);
}

/// Moves a home's and its devices' clocks on, everything delivered.
/// @param ms How long.
/// @param home The home.
/// @param devices Its devices.
template <typename... Devices> void pass(double ms, Home& home, Devices&... devices) {
	home.wait(ms);
	(devices.wait(ms), ...);
	settle(home, devices...);
}

} // namespace

TEST_CASE("devices, sounds: what a press plays is heard where the person pressed") {
	Home home(bells());
	Device phone(home);
	Device tablet(home, "tablet");
	settle(home, phone, tablet);
	giveSound(home);
	giveSound(phone);
	giveSound(tablet);

	phone.run("tap");
	pass(1, home, phone, tablet);
	CHECK(plays(phone, "tap"));
	CHECK_FALSE(plays(home, "tap"));
	CHECK_FALSE(plays(tablet, "tap"));
	phone.run("toggle");
	pass(1, home, phone, tablet);
	CHECK_FALSE(plays(phone, "tap"));

	home.run("tap");
	pass(1, home, phone, tablet);
	CHECK(plays(home, "tap"));
	CHECK_FALSE(plays(phone, "tap"));

	tablet.run("soon"); // later, and still the person's
	pass(101, home, phone, tablet);
	CHECK(plays(tablet, "tap"));
	CHECK_FALSE(plays(phone, "tap"));

	phone.run("turn"); // a place of the phone's own: what follows is the phone's
	pass(1, home, phone, tablet);
	CHECK(plays(phone, "turned"));
	CHECK_FALSE(plays(home, "turned"));
	CHECK_FALSE(plays(tablet, "turned"));
}

TEST_CASE("devices, sounds: what the shared state plays is heard at the home, whoever changed it") {
	Home home(bells());
	Device phone(home);
	Device tablet(home, "tablet");
	settle(home, phone, tablet);
	giveSound(home);
	giveSound(phone);
	giveSound(tablet);
	SUBCASE("a device") { phone.run("count"); }
	SUBCASE("the home") { home.run("count"); }
	pass(1, home, phone, tablet);
	CHECK(phone.state()["count"] == 1);
	CHECK(plays(home, "bell"));
	CHECK_FALSE(plays(phone, "bell"));
	CHECK_FALSE(plays(tablet, "bell"));
	home.run("silence");
	pass(1, home, phone, tablet);
	CHECK_FALSE(plays(home, "bell"));
}

TEST_CASE("devices, sounds: a timer and the start of the app are heard at the home only") {
	const char* step = nullptr;
	SUBCASE("play") { step = "play"; }
	SUBCASE("toggle") { step = "toggle"; }
	const json steps = json::array({{{"audio", step}, {"of", "bell"}}});
	Home home(bells({{"root", {{"every", {{"ms", 1000}, {"do", steps}}}}}}));
	Device phone(home);
	settle(home, phone);
	giveSound(home);
	giveSound(phone);
	pass(1001, home, phone);
	CHECK(plays(home, "bell"));
	CHECK_FALSE(plays(phone, "bell"));
}
