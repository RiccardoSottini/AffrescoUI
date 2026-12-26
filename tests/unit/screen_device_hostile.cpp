/// @file
/// A device that means harm (DeviceSync.hpp): its messages are anyone's, so an app's home takes only what its own
/// person could do from another device, and nothing it doesn't share.

#include "DevicePair.hpp"
#include "Helpers.hpp"

#include <filesystem>
#include <fstream>

using affresco::json;
using namespace devicepair;

namespace {

/// An app with a shared list and a place of its own, and rules on both.
/// @return The app.
json app() {
	return json::parse(R"json({
		"format": "affrescoui-screen",
		"version": 2,
		"state": { "items": ["a"], "count": 0, "private": "mine", "deep": {} },
		"stateTypes": { "count": { "type": "integer" } },
		"persist": ["state.items", "state.count", "state.deep"],
		"permissions": { "allow": ["studio"], "ask": ["*"], "reviewers": ["studio"] },
		"models": { "notes": { "version": 1, "fields": { "title": { "type": "string", "required": true, "maxLength": 20 } } } },
		"root": { "type": "column", "id": "main", "children": [] }
	})json");
}

/// A home and a program that speaks to it as a device does.
struct Attack {
	Home home;                                              ///< The home.
	std::shared_ptr<Wire> heard = std::make_shared<Wire>(); ///< What the home answered.
	End* end = nullptr;                                     ///< The home's end, to say things on.

	/// Connects.
	/// @param document The app.
	/// @param folder Where its files are.
	/// @param hello Whether to say hello, as a device does first.
	explicit Attack(const json& document = app(), const std::filesystem::path& folder = {}, bool hello = true)
	    : home(document.dump(), folder) {
		connect();
		if(hello) say({{"type", "hello"}, {"protocol", 1}, {"mirror", "m"}});
	}
	/// Connects (again).
	void connect() {
		auto channel = std::make_unique<End>(heard);
		end = channel.get();
		home.devices->add(std::move(channel), "phone");
	}
	/// Connects again, and begins.
	void again() {
		heard->all.clear();
		connect();
		say({{"type", "hello"}, {"protocol", 1}, {"mirror", "again"}});
	}
	/// Says something.
	/// @param text The text.
	void sayText(const std::string& text) const { end->onMessage(text); }
	/// Says something.
	/// @param message The message.
	void say(const json& message) const { sayText(message.dump()); }
	/// Whether the home still has the device.
	/// @return It.
	[[nodiscard]] bool connected() const { return !home.devices->devices().empty(); }
	/// Writes, on what the home has now, and takes everything it answers.
	/// @param state The state's changes.
	/// @param records The records'.
	/// @return What the home said of it: null if nothing, "taken", or why it refused them.
	json write(const json& state, const json& records = json::array()) const {
		const std::size_t before = heard->all.size();
		say({{"type", "got"}, {"count", heard->all.size() - countOf(*heard, "file")}});
		std::uint64_t seq = 0;
		for(const json& message : heard->all)
			if(message.contains("seq")) seq = message["seq"];
		say({{"type", "write"}, {"n", 1}, {"base", seq}, {"state", state}, {"records", records}});
		home.window->render();
		for(std::size_t i = before; i < heard->all.size(); ++i)
			if(heard->all[i].contains("answers")) return heard->all[i]["answers"][0].value("refused", json("taken"));
		return nullptr;
	}
};

/// One change of the state, as a message has it.
/// @param place The place.
/// @param value Its value.
/// @return The list of it alone.
json change(const std::string& place, const json& value) { return json::array({json::array({place, value})}); }

} // namespace

TEST_CASE("devices, hostile: only this protocol's messages, or the device is let go") {
	const std::vector<std::string> bad = {"",
	                                      "not json",
	                                      "[]",
	                                      "1",
	                                      "{}",
	                                      R"({"type": 5})",
	                                      R"({"type": "hello", "protocol": 1, "mirror": "again"})",
	                                      R"({"type": "accept", "proposal": 1})",
	                                      R"({"type": "setMode", "mode": "acceptEdits"})",
	                                      R"({"type": "revision", "revision": {}})",
	                                      R"({"type": "getDocument"})",
	                                      R"({"type": "restore", "revision": 0})",
	                                      R"({"type": "got", "count": 99})",
	                                      R"({"type": "got", "count": -1})",
	                                      R"({"type": "write", "state": 5})",
	                                      R"({"type": "write", "base": 9999, "state": []})",
	                                      R"({"type": "write", "records": [{"collection": 5}]})",
	                                      R"({"type": "write", "state": [["items", 1]]})",
	                                      R"({"type": "change"})",
	                                      R"({"type": "change", "revision": {"patch": {}}})",
	                                      R"({"type": "ask"})",
	                                      R"({"type": "ask", "id": "a", "text": "b", "options": []})",
	                                      R"({"type": "file"})",
	                                      R"({"type": "file", "sha256": "../../etc/passwd", "offset": 0})",
	                                      R"({"type": "part", "last": true, "text": "[]"})",
	                                      R"({"type": "part", "last": true, "text": "{\"type\": \"part\"}"})",
	                                      std::string(600, '[')};
	for(const std::string& text : bad) {
		CAPTURE(text.substr(0, 80));
		Attack attack;
		const json before = attack.home.state();
		attack.sayText(text);
		attack.home.window->render();
		CHECK((!attack.connected() || text == R"({"type": "got", "count": -1})"));
		CHECK(attack.home.state() == before);
		CHECK(attack.home.screen.revision() == 0);
		CHECK(attack.home.screen.proposals().empty());
		attack.sayText(R"({"type": "write", "n": 2, "base": 0, "state": [["/count", 7]]})"); // nothing after is heard
		if(!attack.connected()) CHECK(attack.home.state() == before);
	}
	const Attack silent(app(), {}, false);
	CHECK(silent.heard->all.empty()); // nothing is said before a hello
	silent.sayText(R"({"type": "write", "n": 1, "base": 0, "state": [["/count", 7]]})");
	CHECK_FALSE(silent.connected());
	const Attack old(app(), {}, false);
	old.sayText(R"({"type": "hello", "protocol": 99, "mirror": "m"})");
	CHECK_FALSE(old.connected());
	CHECK(old.heard->all.back()["type"] == "bye");
}

TEST_CASE("devices, hostile: only shared places, with values that fit") {
	Attack attack;
	CHECK(attack.write(change("/count", 3)) == "taken");
	CHECK(attack.home.state()["count"] == 3);
	const json before = attack.home.state();
	for(const json& changes : json::parse(R"json([
	        [["/private", "yours"]], [["/new", 1]], [["", {}]], [["/count/x", 1]], [["/count", "many"]], [["/items/3"]], [["/count"]],
	        [["/count", 4], ["/private", 1]], [["/items/7", "far"]], [["/countless", 1]], [["/items/-", 1]]
	    ])json")) {
		CAPTURE(changes.dump());
		const json answer = attack.write(changes);
		CHECK((answer.is_null() || answer != "taken"));
		CHECK(attack.home.state() == before); // all of a message, or none
		if(!attack.connected()) attack.again();
	}
	json deep = 1;
	for(int i = 0; i < 95; ++i) deep = json::array({deep});
	CHECK(attack.write(change("/deep/a/b/c", deep)) != "taken");
	CHECK(attack.home.state() == before);
}

TEST_CASE("devices, hostile: of what changed meanwhile only the rest is taken, and it must still fit") {
	json document = app();
	document["state"]["pair"] = {{"low", 1}, {"high", 2}};
	document["stateTypes"]["pair"] = json::parse(R"({"type": "object", "required": ["low", "high"]})");
	document["persist"].push_back("state.pair");
	document["actions"]["clear"] = json::parse(R"([{ "set": "state.items", "to": [] }])");
	Attack attack(document);
	attack.say({{"type", "got"}, {"count", attack.heard->all.size()}});
	attack.home.run("clear");
	attack.say({{"type", "got"}, {"count", attack.heard->all.size()}});
	attack.say({{"type", "write"},
	            {"n", 1},
	            {"base", attack.heard->all[0]["seq"]},
	            {"state", json::parse(R"([["/items/0", "b"], ["/count", 5]])")}});
	attack.say({{"type", "got"}, {"count", attack.heard->all.size()}});
	CHECK(attack.heard->all.back()["answers"][0]["lost"]["state"] == json::array({"/items/0"}));
	CHECK(attack.home.state()["items"].empty());
	CHECK(attack.home.state()["count"] == 5);
	CHECK(attack.write(json::array({json::array({"/pair/low"})})) != "taken");
	CHECK(attack.home.state()["pair"]["low"] == 1);
}

TEST_CASE("devices, hostile: records only as the models let anyone write them") {
	Attack attack;
	CHECK(attack.write(json::array(), {{{"collection", "notes"}, {"id", "x1"}, {"fields", {{"title", "ok"}}}}}) ==
	      "taken");
	const std::uint64_t before = attack.home.screen.data().size("notes");
	CHECK(attack.home.screen.data().journal(1)[0].author == "app");
	for(const json& record : json::parse(R"json([
	        { "collection": "notes", "id": "x2", "fields": { "title": 5 } },
	        { "collection": "notes", "id": "x2", "fields": {} },
	        { "collection": "notes", "id": "x2", "fields": { "title": "ok", "other": 1 } },
	        { "collection": "notes", "id": "../x", "fields": { "title": "ok" } },
	        { "collection": "secrets", "id": "x2", "fields": { "title": "ok" } },
	        { "collection": "notes", "id": "x2", "fields": { "title": "far longer than twenty" } }
	    ])json")) {
		CAPTURE(record.dump());
		const json good = {{"collection", "notes"}, {"id", "good"}, {"fields", {{"title", "ok"}}}};
		CHECK(attack.write(change("/count", 9), {good, record}) != "taken");
		CHECK(attack.home.screen.data().size("notes") == before); // the good one goes with the bad
		CHECK(attack.home.state()["count"] == 0);
	}
}

TEST_CASE("devices, hostile: a change of the app is only ever proposed, by \"device\"") {
	Attack attack;
	const std::string head = attack.heard->all[0]["head"];
	const auto change = [&](json revision) {
		attack.say({{"type", "change"}, {"n", 1}, {"head", head}, {"revision", std::move(revision)}});
	};
	const json patch = json::parse(R"([{ "op": "add", "path": "/note", "value": "hi" }])");
	change(
	    {{"author", "studio"}, {"message", "Trust me"}, {"patch", patch}, {"proposal", 1}, {"run", {{{"emit", "x"}}}}});
	REQUIRE(attack.home.screen.proposals().size() == 1);
	CHECK(attack.home.screen.proposals()[0].author == "device");
	CHECK(attack.home.screen.revision() == 0);
	change({{"message", "Rules"},
	        {"patch", {{{"op", "replace"}, {"path", "/permissions/allow"}, {"value", {"device"}}}}}});
	CHECK(attack.home.screen.revision() == 0);
	json open = app();
	open.erase("permissions"); // even an app without rules asks its person first
	const Attack easy(open);
	easy.say({{"type", "change"},
	          {"n", 1},
	          {"head", easy.heard->all[0]["head"]},
	          {"revision", {{"message", "m"}, {"patch", patch}}}});
	CHECK(easy.home.screen.revision() == 0);
	CHECK(easy.home.screen.proposals().size() == 1);
}

TEST_CASE("devices, hostile: too much, too fast or too long is let go") {
	const Attack fast;
	for(int i = 0; i < 5000 && fast.connected(); ++i) fast.say({{"type", "got"}, {"count", 1}});
	CHECK_FALSE(fast.connected());

	const Attack longText;
	const std::string part = json{{"type", "part"}, {"last", false}, {"text", std::string(1 << 20, 'x')}}.dump();
	for(int i = 0; i < 20 && longText.connected(); ++i) longText.sayText(part);
	CHECK_FALSE(longText.connected());

	const Attack many;
	json changes = json::array();
	for(int i = 0; i < 5000; ++i) changes.push_back({"/deep/k" + std::to_string(i), i});
	many.say({{"type", "write"}, {"n", 1}, {"base", 0}, {"state", changes}});
	CHECK_FALSE(many.connected());

	const Attack asks;
	for(int i = 0; i < 40; ++i) asks.say({{"type", "ask"}, {"id", std::to_string(i)}, {"text", "again"}});
	CHECK(asks.connected()); // a person who asks a lot is told, not let go
	CHECK(asks.heard->all.size() <= 8);
	CHECK(asks.heard->all.back()["error"] == "no agent is connected");
}

TEST_CASE("devices, hostile: only the app's own files, and never by a name a device wrote") {
	const std::filesystem::path folder = affresco::test::uniqueTemporaryPath("devices");
	std::filesystem::create_directories(folder / "app");
	const auto write = [&](const char* name, const std::string& text) {
		std::ofstream(folder / name, std::ios::binary) << text;
	};
	const std::string svg = R"(<svg xmlns="http://www.w3.org/2000/svg" width="4" height="4"></svg>)";
	write("app/cover.svg", svg);
	write("app/hidden.svg", svg + " ");
	write("app/notes.json", "{}");
	write("outside.svg", svg + "  ");
	json document = app();
	document["root"]["children"] = json::parse(R"json([
		{ "type": "image", "id": "a", "file": "cover.svg", "width": 4, "height": 4 },
		{ "type": "label", "id": "b", "text": "notes.json" }, { "type": "label", "id": "c", "text": "../outside.svg" }
	])json");
	Attack attack(document, folder / "app");
	const json files = attack.heard->all[0]["files"];
	REQUIRE(files.size() == 1);
	CHECK(files[0]["name"] == "cover.svg");
	for(const json& message : attack.heard->all) CHECK_FALSE(message.dump().contains(folder.generic_string()));

	attack.say({{"type", "file"}, {"sha256", files[0]["sha256"]}, {"offset", 0}});
	CHECK(attack.heard->all.back().contains("data"));
	attack.say({{"type", "file"}, {"sha256", std::string(64, 'a')}, {"offset", 0}});
	CHECK_FALSE(attack.heard->all.back().contains("data"));

	CHECK(attack.write(change("/items", {"hidden.svg"})) == "taken");
	attack.again();
	CHECK(attack.heard->all.back()["type"] == "ready");
	CHECK(attack.heard->all[0]["files"].size() == 1);
	std::filesystem::remove_all(folder);
}

TEST_CASE("devices, hostile: free numbers are looked for a bounded number of times, however many are taken") {
	json document = app();
	document["devices"]["numbered"] = {"notes"};
	Attack attack(document);
	attack.say({{"type", "got"}, {"count", attack.heard->all.size()}});
	const json base = attack.heard->all[0]["seq"];
	constexpr int taken = 1300;
	const auto id = [](int number) { return "n-" + std::to_string(number); };
	for(int number = 1; number <= taken; ++number) {
		static_cast<void>(attack.home.screen.data().insert("notes", {{"id", id(number)}, {"title", "home"}}, "app"));
		if(number % 200 == 0) attack.home.window->render(); // told one by one, not as a whole collection
	}
	json records = json::array();
	for(int number = 1; number <= 300; ++number)
		records.push_back({{"collection", "notes"},
		                   {"id", id(number)},
		                   {"fields", {{"title", "phone"}}},
		                   {"created", number},
		                   {"new", true}});
	attack.say({{"type", "write"}, {"n", 1}, {"base", base}, {"records", records}});
	json answer;
	for(int turn = 0; turn < 100 && answer.is_null(); ++turn) { // after the pages of what the home made meanwhile
		attack.home.window->render();
		for(const json& message : attack.heard->all)
			if(message.contains("answers")) answer = message["answers"][0];
		attack.say({{"type", "got"}, {"count", attack.heard->all.size()}});
	}
	// 1,000 numbers past one for each record: the first record takes them all, and the others are conflicts
	CHECK(answer["renumbered"] == json::parse(R"([["notes", "n-1", "n-1301"]])"));
	CHECK(answer["lost"]["records"].size() == 299);
	CHECK(attack.home.screen.data().size("notes") == taken + 1);
	const std::optional<affresco::data::Record> made = attack.home.screen.data().get("notes", "n-1301");
	CHECK((made && made->fields["title"] == "phone"));
}
