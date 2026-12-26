/// @file
/// An app open on several devices (DeviceSync.hpp): whatever is changed where, in whatever order it arrives, every
/// device ends with what the home has, and undo takes back what was done on the device where it is pressed.

#include "DevicePair.hpp"
#include "Helpers.hpp"

#include "affresco/core/Log.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

using affresco::json;
using namespace devicepair;

namespace {

/// Folders, and the cards in them: a card's collection comes before its folder's in every order by name.
/// @return The app.
json shelf() {
	return json::parse(R"json({
		"format": "affrescoui-screen",
		"version": 2,
		"state": { "items": ["a", "b", "c"], "settings": { "theme": "light", "size": 3 }, "count": 0, "tags": {}, "filter": "all", "seen": 0 },
		"persist": ["state.items", "state.settings", "state.count", "state.tags"],
		"models": {
			"cards": { "version": 1, "fields": { "title": { "type": "string", "required": true },
			                                     "stars": { "type": "integer", "default": 0 },
			                                     "folder": { "type": "reference", "to": "folders" } },
			           "seed": [{ "id": "c1", "title": "First" }] },
			"folders": { "version": 1, "fields": { "name": { "type": "string", "required": true } } }
		},
		"actions": {
			"item": [{ "set": "state.items[event.at]", "to": "{{event.to}}" }],
			"push": [{ "push": "state.items", "value": "{{event.to}}" }],
			"pop": [{ "set": "state.items", "to": "{{slice(state.items, 1)}}" }],
			"tag": [{ "set": "state.tags[event.to]", "to": "{{event.to}}" }],
			"retag": [{ "set": "state.tags[state.items[length(state.items) - 1]]", "to": 1 }],
			"runTag": [{ "run": "{{state.tags[event.key]}}" }],
			"size": [{ "set": "state.settings.size", "to": "{{event.to}}" }],
			"theme": [{ "set": "state.settings.theme", "to": "{{event.to}}" }],
			"filter": [{ "set": "state.filter", "to": "{{event.to}}" }],
			"file": [{ "insert": "folders", "value": { "id": "{{event.id}}", "name": "New" } },
			         { "insert": "cards", "value": { "title": "Filed", "folder": "{{event.id}}" } }],
			"unfile": [{ "delete": "cards", "id": "{{event.card}}" }, { "delete": "folders", "id": "{{event.id}}" }],
			"card": [{ "insert": "cards", "value": { "title": "{{event.to}}" } }],
			"title": [{ "update": "cards", "id": "{{event.id}}", "fields": { "title": "{{event.to}}" } }],
			"stars": [{ "update": "cards", "id": "{{event.id}}", "fields": { "stars": "{{event.to}}" } }],
			"drop": [{ "delete": "cards", "id": "{{event.id}}" }],
			"undo": [{ "undoData": true }],
			"redo": [{ "redoData": true }]
		},
		"root": { "type": "column", "id": "main", "children": [] }
	})json");
}

/// What every device shares of the app: the state's shared places, and the records in order.
/// @param screen The screen.
/// @return It.
json sharedOf(affresco::Screen& screen) {
	const json state = json::parse(screen.stateJson());
	// Two devices may have added the tags in another order: a map's members have none that is shared
	const auto tags = state["tags"].get<std::map<std::string, json>>();
	json all = {state["items"], state["settings"], state["count"], json(tags)};
	for(const char* collection : {"cards", "folders"})
		for(const affresco::data::PlacedRecord& record : screen.data().placedAfter(collection, 0, 1000))
			all.push_back({record.record.id, record.record.fields, record.record.created});
	return all;
}

/// A field of a record.
/// @param screen The screen.
/// @param id The card.
/// @param field The field.
/// @return It; null if there is no such card.
json cardOf(affresco::Screen& screen, const std::string& id, const char* field) {
	const auto card = screen.data().get("cards", id);
	return card ? card->fields.value(field, json()) : json();
}

/// Delivers everything a device sent, and nothing to it.
/// @param device The device.
void hearIt(const Device& device) {
	while(deliver(*device.link.toHome, device.link.home)) {
	}
}

} // namespace

TEST_CASE("devices, agree: a change taken whose answer was lost, and another of the same list since") {
	Home home(shelf().dump());
	Device phone(home);
	settle(home, phone);
	phone.run("item", {{"at", 0}, {"to", "phone"}});
	hearIt(phone);
	CHECK(home.state()["items"][0] == "phone");
	phone.cut(home); // before the answer
	home.run("item", {{"at", 1}, {"to", "home"}});
	phone.mirror->reconnect(phone.join(home));
	settle(home, phone);
	CHECK(home.state()["items"] == json::array({"phone", "home", "c"}));
	CHECK(sharedOf(phone.screen()) == sharedOf(home.screen));
}

TEST_CASE("devices, agree: a change the home refuses shows what the home has again") {
	json document = shelf();
	document["stateTypes"]["settings"] =
	    json::parse(R"({ "type": "object", "properties": { "size": { "type": "integer" } } })");
	document["permissions"]["data"] = json::parse(R"([{ "author": "device", "never": ["/state/settings/theme"] }])");
	Home home(document.dump());
	Device phone(home);
	settle(home, phone);
	phone.run("theme", {{"to", "dark"}});
	phone.run("size", {{"to", 7}});
	settle(home, phone);
	CHECK(home.state()["settings"]["theme"] == "light");
	CHECK_FALSE(phone.state()["settings"].contains("theme"));
	CHECK(phone.notices.size() == 1);
}

TEST_CASE("devices, agree: records that refer to each other arrive together, whatever their names") {
	Home home(shelf().dump());
	Device phone(home);
	settle(home, phone);
	phone.run("file", {{"id", "f1"}});
	settle(home, phone);
	CHECK(home.screen.data().size("folders") == 1);
	CHECK(home.screen.data().size("cards") == 2);
	phone.cut(home);
	for(int i = 2; i < 300; ++i) phone.run("file", {{"id", "f" + std::to_string(i)}}); // more than one message holds
	phone.mirror->reconnect(phone.join(home));
	settle(home, phone);
	CHECK(home.screen.data().size("folders") == 299);
	CHECK(phone.notices.empty());
	const std::string card = home.screen.data().placedAfter("cards", 0, 2)[1].record.id;
	phone.run("unfile", {{"id", "f1"}, {"card", card}});
	settle(home, phone);
	CHECK(home.screen.data().size("folders") == 298);
	CHECK(phone.notices.empty());
	CHECK(sharedOf(phone.screen()) == sharedOf(home.screen));
}

TEST_CASE("devices, agree: undo never takes back what another device did, and says so") {
	Home home(shelf().dump());
	Device phone(home);
	settle(home, phone);
	phone.run("title", {{"id", "c1"}, {"to", "phone"}});
	settle(home, phone);
	home.run("undo"); // nothing was done here
	settle(home, phone);
	CHECK(cardOf(home.screen, "c1", "title") == "phone");
	home.run("stars", {{"id", "c1"}, {"to", 5}});
	settle(home, phone);
	phone.run("undo"); // the home changed that card since
	settle(home, phone);
	CHECK(cardOf(phone.screen(), "c1", "stars") == 5);
	CHECK(cardOf(phone.screen(), "c1", "title") == "phone");
	REQUIRE(phone.notices.size() == 1);
	CHECK(phone.notices[0].contains("another device"));
	phone.run("card", {{"to", "mine"}});
	home.run("card", {{"to", "theirs"}});
	settle(home, phone);
	CHECK(home.screen.data().size("cards") == 3);
	phone.run("undo");
	settle(home, phone);
	CHECK(home.screen.data().size("cards") == 2);
	home.run("undo");
	settle(home, phone);
	CHECK(home.screen.data().size("cards") == 1);
	CHECK(sharedOf(phone.screen()) == sharedOf(home.screen));
}

TEST_CASE("devices, agree: undo goes on after a change that was lost or refused") {
	Home home(shelf().dump());
	Device phone(home);
	settle(home, phone);
	home.run("title", {{"id", "c1"}, {"to", "home"}});
	phone.run("drop", {{"id", "c1"}}); // lost: the home changed it first, so it comes back
	settle(home, phone);
	CHECK(cardOf(phone.screen(), "c1", "title") == "home");
	phone.notices.clear();
	phone.run("undo");
	CHECK(phone.notices.size() == 1);
	phone.run("card", {{"to", "mine"}});
	phone.run("undo");
	settle(home, phone);
	CHECK(home.screen.data().size("cards") == 1);
	CHECK(sharedOf(phone.screen()) == sharedOf(home.screen));
}

TEST_CASE("devices, agree: a second change made before the answer to the first keeps what the home did between") {
	Home home(shelf().dump());
	Device phone(home);
	settle(home, phone);
	phone.run("title", {{"id", "c1"}, {"to", "one"}});
	phone.run("item", {{"at", 0}, {"to", "one"}});
	home.run("stars", {{"id", "c1"}, {"to", 4}});
	home.run("item", {{"at", 2}, {"to", "home"}});
	while(deliver(*phone.link.toDevice, phone.link.device)) {
	} // the home's change is seen; what was sent isn't answered
	phone.run("title", {{"id", "c1"}, {"to", "two"}});
	phone.run("item", {{"at", 0}, {"to", "two"}});
	settle(home, phone);
	CHECK(cardOf(home.screen, "c1", "stars") == 4);
	CHECK(home.state()["items"][2] == "home");
	CHECK(sharedOf(phone.screen()) == sharedOf(home.screen));
}

TEST_CASE("devices, agree: a version with a new model leaves a device's own places, and what it did, alone") {
	Home home(shelf().dump());
	Device phone(home);
	settle(home, phone);
	phone.run("filter", {{"to", "mine"}});
	phone.cut(home);
	phone.run("card", {{"to", "alone"}});
	const json patch = json::parse(R"json([{ "op": "add", "path": "/models/tags", "value": { "version": 1,
	    "fields": { "name": { "type": "string", "required": true } }, "seed": [{ "id": "t1", "name": "New" }] } }])json");
	CHECK(home.screen.versions().commit({{"message", "Tags"}, {"patch", patch}}) == std::nullopt);
	home.window->render();
	phone.mirror->reconnect(phone.join(home));
	while(deliver(*phone.link.toHome, phone.link.home) && countOf(*phone.link.toDevice, "records") == 0) {
	}
	const std::shared_ptr<Wire> unanswered = phone.link.toDevice; // every collection comes whole, before the answer
	while(!unanswered->waiting.empty() && !unanswered->waiting.front().contains("answers"))
		deliver(*unanswered, phone.link.device);
	CHECK(phone.screen().data().size("cards") == 2); // not gone meanwhile
	settle(home, phone);
	CHECK(phone.opened == 1);
	CHECK(phone.state()["filter"] == "mine");
	CHECK(home.screen.data().size("cards") == 2);
	CHECK(phone.screen().data().size("tags") == 1);
	CHECK(phone.notices.empty());
	CHECK(sharedOf(phone.screen()) == sharedOf(home.screen));
}

TEST_CASE("devices, agree: an app asked for again keeps the device's own places") {
	Home home(shelf().dump());
	Device phone(home);
	settle(home, phone);
	home.run("filter", {{"to", "home"}});
	phone.run("filter", {{"to", "mine"}});
	phone.link.home->onMessage(R"({"type": "again"})");
	settle(home, phone);
	CHECK(phone.opened == 2);
	CHECK(phone.state()["filter"] == "mine");
	Device tablet(home, "tablet");
	settle(home, tablet);
	CHECK(tablet.state()["filter"] == "home");
}

TEST_CASE("devices, agree: a file is asked for once, one after the other") {
	const std::filesystem::path folder = affresco::test::uniqueTemporaryPath("devices");
	std::filesystem::create_directories(folder);
	json document = shelf();
	for(int i = 0; i < 30; ++i) {
		const std::string name = "p" + std::to_string(i) + ".svg";
		std::ofstream(folder / name, std::ios::binary)
		    << R"(<svg xmlns="http://www.w3.org/2000/svg" width=")" << i + 1 << R"(" height="4"></svg>)";
		document["root"]["children"].push_back(
		    {{"type", "image"}, {"id", name}, {"file", name}, {"width", 4}, {"height", 4}});
	}
	Home home(document.dump(), folder);
	Device phone(home);
	settle(home, phone);
	CHECK(phone.opened == 1);
	CHECK(countOf(*phone.link.toHome, "file") == 30);
	std::filesystem::remove_all(folder);
}

TEST_CASE("devices, agree: what the app does by itself after the person did something is still the home's") {
	json document = shelf();
	document["root"]["every"] =
	    json::parse(R"({ "ms": 1000, "do": [{ "set": "state.seen", "to": "{{state.seen + 1}}" }] })");
	document["watch"] = json::parse(R"json({ "state.seen": [{ "set": "state.count", "to": "{{state.count + 1}}" }],
	    "state.filter": [{ "set": "state.filterShown", "to": "{{state.filter}}" }] })json");
	document["state"]["filterShown"] = "";
	Home home(document.dump());
	Device phone(home);
	settle(home, phone);
	phone.run("filter", {{"to", "mine"}});
	settle(home, phone);
	phone.wait(1000);
	settle(home, phone);
	CHECK(phone.state()["seen"] == 1);
	CHECK(home.state()["count"] == 0); // its own timer hasn't run
	CHECK(phone.state()["count"] == 0);
}

namespace {

/// A home and two devices whose people do things, over links that break.
class Crowd {
public:
	/// Opens the app everywhere.
	/// @param seed What decides what happens.
	explicit Crowd(std::uint32_t seed) : random_(seed) { settle(home, phone, tablet); }

	/// Something happens: an action somewhere, a message arrives, a link breaks or is made again.
	void step() {
		const std::uint32_t what = next(10);
		Device& device = next(2) == 0 ? phone : tablet;
		if(what < 3) act(home);
		else if(what < 6) act(device);
		else if(what < 7) deliver(*device.link.toHome, device.link.home);
		else if(what < 8) deliver(*device.link.toDevice, device.link.device);
		else if(what < 9) settle(home, device);
		else if(device.link.home) device.cut(home, idOf(device));
		else device.mirror->reconnect(device.join(home, idOf(device)));
	}

	/// Joins what is apart, delivers everything, and checks that all have the same.
	void agree() {
		for(Device* device : {&phone, &tablet})
			if(!device->link.home) device->mirror->reconnect(device->join(home, idOf(*device)));
		settle(home, phone, tablet);
		CHECK(phone.why() == "");
		CHECK(tablet.why() == "");
		CHECK(sharedOf(phone.screen()) == sharedOf(home.screen));
		CHECK(sharedOf(tablet.screen()) == sharedOf(home.screen));
		namedByDevices();
	}

private:
	/// Checks that a tag named by a device's word is a device's at the home, whoever wrote it there.
	void namedByDevices() {
		std::string logged;
		affresco::setLogSink([&logged](affresco::LogLevel, std::string_view line) { logged += line; });
		const json tags = home.state()["tags"];
		for(const auto& [tag, unused] : tags.items()) {
			if(!said_.contains(tag)) continue;
			CAPTURE(tag);
			logged.clear();
			home.run("runTag", {{"key", tag}});
			CHECK(logged.contains("another device wrote"));
		}
		affresco::setLogSink(nullptr);
	}

	/// A number below another.
	/// @param below The other.
	/// @return It.
	std::uint32_t next(std::uint32_t below) { return static_cast<std::uint32_t>(random_()) % below; }

	/// A device's id at the home.
	/// @param device The device.
	/// @return It.
	[[nodiscard]] const char* idOf(const Device& device) const { return &device == &phone ? "phone" : "tablet"; }

	/// The person of a screen adds a tag, by their word or by the last item's.
	/// @param at The home or a device.
	/// @param text The word.
	template <typename Place> void tag(Place& at, const std::string& text) {
		if(next(3) == 0) at.run("tag", {{"to", text}});
		else if(!at.state()["items"].empty()) at.run("retag");
	}

	/// The person of a screen does something.
	/// @param at The home or a device.
	template <typename Place> void act(Place& at) {
		const std::string text = "t" + std::to_string(++done_);
		if constexpr(std::is_same_v<Place, Device>) said_.insert(text);
		if(next(4) == 0) tag(at, text);
		else change(at, text);
	}

	/// The person of a screen changes something.
	/// @param at The home or a device.
	/// @param text What they say.
	template <typename Place> void change(Place& at, const std::string& text) {
		const json items = at.state()["items"];
		std::vector<std::string> cards;
		for(const auto& card : screenOf(at).data().placedAfter("cards", 0, 100)) cards.push_back(card.record.id);
		const std::string card = cards.empty() ? "none" : cards[next(static_cast<std::uint32_t>(cards.size()))];
		switch(next(11)) {
		case 0:
			if(!items.empty()) at.run("item", {{"at", next(static_cast<std::uint32_t>(items.size()))}, {"to", text}});
			break;
		case 1:
			at.run("push", {{"to", text}});
			break;
		case 2:
			at.run("pop");
			break;
		case 3:
			at.run("size", {{"to", done_}});
			break;
		case 4:
			at.run("theme", {{"to", text}});
			break;
		case 5:
			at.run("file", {{"id", "f" + text}});
			break;
		case 6:
			at.run("card", {{"to", text}});
			break;
		case 7:
			at.run("title", {{"id", card}, {"to", text}});
			break;
		case 8:
			at.run("drop", {{"id", card}});
			break;
		case 9:
			at.run("undo");
			break;
		default:
			at.run("redo");
			break;
		}
	}

	/// A home's screen.
	/// @param at The home.
	/// @return It.
	static affresco::Screen& screenOf(Home& at) { return at.screen; }
	/// A device's.
	/// @param at The device.
	/// @return It.
	static affresco::Screen& screenOf(Device& at) { return at.screen(); }

	std::mt19937 random_;        ///< Decides.
	int done_ = 0;               ///< Things done, to tell them apart.
	std::set<std::string> said_; ///< The words of the devices' people.

public:
	Home home{shelf().dump()};     ///< The home.
	Device phone{home};            ///< A device.
	Device tablet{home, "tablet"}; ///< Another.
};

} // namespace

TEST_CASE("devices, agree: a change too large to send is taken back, and said; the others go") {
	json document = shelf();
	document["state"]["draft"] = "";
	Home home(document.dump());
	Device phone(home);
	settle(home, phone);
	const std::string near(std::size_t{4000000}, 'n');
	const std::string over(std::size_t{4500000}, 'o');
	const std::string escaped(std::size_t{900000}, '\x01'); // six characters each in a message
	phone.run("theme", {{"to", near}});
	settle(home, phone);
	CHECK(home.state()["settings"]["theme"] == near);
	CHECK(phone.notices.empty());

	std::size_t writes = countOf(*phone.link.toHome, "write") + countOf(*phone.link.toHome, "part");
	for(const std::string* text : {&over, &escaped}) {
		phone.notices.clear();
		phone.screen().runAction("theme", phone.window->root(), json{{"to", *text}}.dump());
		phone.screen().runAction("push", phone.window->root(), R"({"to": "with it"})");
		phone.window->render();
		settle(home, phone);
		CHECK(phone.notices ==
		      std::vector<std::string>{
		          "What you just changed is too large to send from this device, so it was taken back."});
		CHECK(home.state()["settings"]["theme"] == near);
		CHECK(home.state()["items"].back() == "with it");
		CHECK((phone.state()["settings"] == home.state()["settings"]));
		CHECK((phone.state()["items"] == home.state()["items"]));
		CHECK(countOf(*phone.link.toHome, "write") + countOf(*phone.link.toHome, "part") == ++writes); // once
	}
	CHECK(phone.opened == 1);

	CHECK(home.devices->devices().size() == 1);
}

TEST_CASE("devices, agree: many records of some size go in as many messages as they need") {
	Home home(shelf().dump());
	Device phone(home);
	settle(home, phone);
	for(int i = 0; i < 12; ++i)
		phone.screen().runAction("card", phone.window->root(), json{{"to", std::string(300000, 'x')}}.dump());
	phone.window->render();
	settle(home, phone);
	CHECK(home.screen.data().size("cards") == 13);
	CHECK(phone.notices.empty());
	CHECK(phone.opened == 1);
}

TEST_CASE("devices, agree: a change on which the link closes each time is given up, and said") {
	Home home(shelf().dump());
	Device phone(home);
	settle(home, phone);
	phone.run("size", {{"to", 9}});
	for(int i = 0; i < 5; ++i) {
		CHECK(phone.notices.empty());
		phone.cut(home); // before the home heard it
		phone.mirror->reconnect(phone.join(home));
		while(deliver(*phone.link.toHome, phone.link.home) && countOf(*phone.link.toDevice, "resumed") == 0) {
		}
		while(countOf(*phone.link.toHome, "write") == 0 && deliver(*phone.link.toDevice, phone.link.device)) {
		}
	}
	settle(home, phone);
	CHECK(phone.notices ==
	      std::vector<std::string>{
	          "Some of what you changed here couldn't be kept: the app was opened again as it is now."});
	CHECK(phone.state()["settings"]["size"] == 3);
	phone.run("size", {{"to", 4}});
	settle(home, phone);
	CHECK(home.state()["settings"]["size"] == 4);
}

TEST_CASE("devices, agree: a device knows which agents are at the home, and nothing else of them") {
	json document = shelf();
	document["actions"]["look"] = json::parse(R"json([{ "set": "state.seen", "to": "{{peers}}" }])json");
	Home home(document.dump());
	const int studio = 0;
	const int agent = 0;
	affresco::VersionControl& versions = home.screen.versions();
	versions.join(&studio, "studio");
	Device phone(home);
	settle(home, phone);
	const auto shown = [&] {
		phone.run("look");
		return phone.state()["seen"];
	};
	CHECK(shown() == json::array()); // another program's name says nothing of who would answer
	versions.join(&agent, "agent/helper");
	settle(home, phone);
	CHECK(shown() == json::parse(R"([{ "author": "agent/helper" }])"));
	for(const json& message : phone.link.toDevice->all)
		if(message.contains("agents")) CHECK_FALSE(message["agents"].dump().contains("studio"));
	phone.cut(home);
	versions.leave(&agent);
	phone.mirror->reconnect(phone.join(home));
	settle(home, phone);
	CHECK(shown() == json::array());
	versions.leave(&studio);
}

TEST_CASE("devices, agree: whatever three people do over links that break, all end with the same") {
	for(std::uint32_t seed = 1; seed <= 12; ++seed) {
		CAPTURE(seed);
		Crowd crowd(seed);
		for(int step = 0; step < 60; ++step) crowd.step();
		crowd.agree();
	}
}
