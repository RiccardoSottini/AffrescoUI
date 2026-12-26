/// @file
/// A device that means harm (DeviceSync.hpp): its messages are anyone's, so an app's home takes only what its own
/// person could do from another device, and nothing it doesn't share.

#include "DevicePair.hpp"
#include "Helpers.hpp"
#include "devices/Places.hpp"

#include "affresco/core/Log.hpp"
#include "affresco/lisp/Document.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <utility>
#include <vector>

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
	/// What the home said, its long messages joined.
	/// @return The messages.
	[[nodiscard]] std::vector<json> messages() const {
		std::vector<json> all;
		std::string text;
		for(const json& message : heard->all) {
			if(message["type"] != "part") {
				all.push_back(message);
				continue;
			}
			text += message["text"].get<std::string>();
			if(message["last"] == true) all.push_back(json::parse(std::exchange(text, {})));
		}
		return all;
	}
	/// Tells the home how much of what it said arrived, as a device does.
	void got() const {
		const std::vector<json> all = messages();
		const auto files = std::ranges::count(all, json("file"), [](const json& message) { return message["type"]; });
		say({{"type", "got"}, {"count", all.size() - static_cast<std::size_t>(files)}});
	}
	/// Takes everything the home has to say.
	void hear() const {
		std::size_t before = 0;
		do {
			before = heard->all.size();
			got();
		} while(heard->all.size() != before);
	}
	/// Everything the home said, as text.
	/// @return It.
	[[nodiscard]] std::string said() const {
		std::string text;
		for(const json& message : heard->all) text += message.dump();
		return text;
	}
	/// Writes, on what the home has now, and takes everything it answers.
	/// @param state The state's changes.
	/// @param records The records'.
	/// @return What the home said of it: null if nothing, "taken", "lost" if any changed meanwhile, or why it
	/// refused them.
	json write(const json& state, const json& records = json::array()) const {
		const std::size_t before = messages().size();
		got();
		std::uint64_t seq = 0;
		for(const json& message : messages())
			if(message.contains("seq")) seq = message["seq"];
		say({{"type", "write"}, {"n", 1}, {"base", seq}, {"state", state}, {"records", records}});
		home.window->render();
		for(const std::vector<json> all = messages(); const json& message : all | std::views::drop(before)) {
			if(!message.contains("answers")) continue;
			const json& answer = message["answers"][0];
			return answer.value("refused", json(answer.contains("lost") ? "lost" : "taken"));
		}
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

	const Attack padded; // only what holds something may be long, and it is refused before it is read
	padded.say({{"type", "got"}, {"count", 1}, {"more", std::string(5000, 'x')}});
	CHECK_FALSE(padded.connected());
	const Attack inParts;
	const std::string text = json{{"type", "got"}, {"count", 1}, {"more", std::string(5000, 'x')}}.dump();
	inParts.say({{"type", "part"}, {"last", false}, {"text", text.substr(0, 3000)}});
	inParts.say({{"type", "part"}, {"last", true}, {"text", text.substr(3000)}});
	CHECK_FALSE(inParts.connected());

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

TEST_CASE("devices, rules: the person's key bindings stay on the computer") {
	json document = app();
	document["state"]["own"] = {{"keys", json::array()}};
	document["keyBindings"] = "state.own.keys";
	document["persist"].push_back("state.own");
	document["actions"]["bind"] =
	    json::parse(R"([{ "push": "state.own.keys", "value": { "keys": "{{event.keys}}", "command": "bind" } }])");
	Attack attack(document);
	attack.home.run("bind", {{"keys", "mod+alt+b"}});
	attack.again();
	attack.hear();
	CHECK_FALSE(attack.said().contains("mod+alt+b"));
	document["devices"]["shared"] = {"state.own.keys"};
	CHECK_THROWS_WITH_AS(static_cast<void>(affresco::Screen::fromString(document.dump())),
	                     doctest::Contains("devices.shared[0]: the person's own key bindings"),
	                     affresco::DocumentError);
}

TEST_CASE("devices, rules: a device reads and writes what the document's data rules let \"device\"") {
	json document = app();
	document["state"]["token"] = "s3cret";
	document["state"]["board"] = {{"cards", json::array()}, {"budget", 41}};
	document["persist"].push_back("state.board");
	document["models"]["salaries"] = document["models"]["notes"];
	document["actions"] = json::parse(R"json({ "spend": [{ "set": "state.board.budget", "to": "{{event.to}}" }],
	    "pay": [{ "insert": "salaries", "value": { "title": "{{event.to}}" } }] })json");
	document["permissions"]["data"] = json::parse(R"json([{ "author": "device",
	    "never": ["/state/token", "/state/board/budget", "/data/salaries"] }])json");
	Attack attack(document);
	CHECK(attack.write(change("/board", {{"cards", json::array()}})) == // what it can't see isn't dropped
	      "permission denied: data rule: 'device' may never touch /state/board/budget");
	CHECK(attack.write(change("/board/budget", 1)) ==
	      "permission denied: data rule: 'device' may never touch /state/board/budget");
	attack.home.run("pay", {{"to", "s3cret pay"}});
	attack.home.run("spend", {{"to", 4242424242424242}}); // long, so no random name or hash holds it by chance
	attack.hear();
	CHECK_FALSE(attack.said().contains("s3cret"));
	CHECK_FALSE(attack.said().contains(R"("budget":)"));
	CHECK_FALSE(attack.said().contains("4242424242424242"));
	const json before = attack.home.state();
	CHECK(attack.write(change("/board", {{"cards", json::array()}})) != "taken"); // nor taken back
	const json pay = {{{"collection", "salaries"}, {"id", "x1"}, {"fields", {{"title", "more"}}}}};
	CHECK(attack.write(json::array(), pay) != "taken");
	CHECK(attack.home.screen.data().size("salaries") == 1);
	CHECK(attack.home.state() == before);
	CHECK(attack.write(change("/board/cards", {"one"})) == "taken");
	const auto result = attack.home.screen.submitRevision(json::parse(R"json({ "author": "studio",
	    "message": "Raise the budget to s3cret", "patch": [{ "op": "replace", "path": "/state/token", "value": "s3cret2" },
	    { "op": "add", "path": "/root/children/-", "value": { "type": "label", "id": "l", "text": "new" } }] })json")
	                                                          .dump());
	REQUIRE(result.status == affresco::RevisionStatus::Proposed);
	const auto proposal = attack.home.screen.proposals()[0];
	std::string error;
	REQUIRE(attack.home.screen.acceptProposal(proposal.id, proposal.head, &error));
	attack.home.window->render();
	attack.hear();
	CHECK(attack.said().contains(R"("text":"new")"));
	CHECK_FALSE(attack.said().contains("s3cret"));
}

TEST_CASE("devices, rules: a device gets the home's own places once, then only what is shared") {
	json document = app();
	document["actions"]["hide"] = json::parse(R"([{ "set": "state.private", "to": "{{event.to}}" }])");
	Attack attack(document);
	CHECK(attack.heard->all[0]["state"]["private"] == "mine");
	attack.home.run("hide", {{"to", "later"}});
	attack.write(change("/count", 2));
	const std::size_t before = attack.heard->all.size();
	attack.say(json::object({{"type", "again"}}));
	attack.hear();
	REQUIRE(attack.heard->all.size() > before);
	attack.again();
	attack.hear();
	CHECK_FALSE(attack.said().contains("later"));
	CHECK(attack.heard->all[0]["state"]["private"] == "mine"); // as the app begins
	CHECK(attack.heard->all[0]["state"]["count"] == 2);
}

TEST_CASE("devices, rules: in every mode a device's change of the app waits for the home's yes") {
	Attack attack;
	attack.home.screen.versions().setMode(affresco::Mode::AcceptEdits);
	attack.say({{"type", "change"},
	            {"n", 1},
	            {"head", attack.heard->all[0]["head"]},
	            {"revision",
	             {{"message", "m"}, {"patch", json::parse(R"([{ "op": "add", "path": "/note", "value": "hi" }])")}}}});
	CHECK(attack.home.screen.revision() == 0);
	CHECK(attack.home.screen.proposals().size() == 1);
}

TEST_CASE("devices, rules: a device's changes are counted, over all its connections") {
	json changes = json::array();
	for(int i = 0; i < 512; ++i) changes.push_back({"/deep/k" + std::to_string(i), i});
	Attack attack;
	int taken = 0;
	for(int i = 0; i < 40; ++i) {
		if(!attack.connected()) attack.again();
		if(attack.write(changes) == "taken") ++taken;
	}
	CHECK(taken >= 16); // a backlog passes at once
	CHECK(taken < 36);
	CHECK(attack.write(change("/count", 1)).is_null() == !attack.connected());
}

TEST_CASE("devices, rules: its messages are counted over all its connections") {
	Attack attack;
	int sent = 0;
	for(int i = 0; i < 20; ++i) {
		attack.again();
		for(int j = 0; j < 500 && attack.connected(); ++j, ++sent) attack.say({{"type", "got"}, {"count", 0}});
	}
	CHECK(sent < 5000);
}

TEST_CASE("devices, rules: what a program's kept part begins with isn't in the program a device gets") {
	const auto program = [](const std::string& token) {
		return affresco::lisp::sourceDocument(token + R"lisp(
(defstate items ["a"] "Items.")
(defcommand note "Notes." :title "Note" [] (set "state.items" ["b"]))
(defscreen main :persist ["state.items"] (column#root)))lisp",
		                                      "app.lisp");
	};
	const auto limited = [&](const std::string& token) {
		json document = program(token);
		document["permissions"] = json::parse(R"json({ "allow": ["studio"], "ask": ["*"], "reviewers": ["studio"],
		    "data": [{ "author": "device", "read": ["/program", "/state"], "never": ["/state/token"] }] })json");
		return document;
	};
	Attack attack(limited(R"((defstate token "s3cret" "What opens it."))"));
	attack.hear();
	REQUIRE(attack.connected());
	CHECK(attack.said().contains("defstate token"));
	CHECK_FALSE(attack.said().contains("s3cret"));
	CHECK(json::parse(attack.home.screen.stateJson())["token"] == "s3cret");
	// Nor in a change of the program
	const json path = "/program/app.lisp/state.token";
	std::string error;
	const bool applied = attack.home.screen.applyRevision(
	    json{{"author", "app"},
		     {"message", "Another"},
		     {"patch", {{{"op", "replace"}, {"path", path}, {"value", R"((defstate token "s3cret2" "It."))"}}}}}
	        .dump(),
	    &error);
	INFO(error);
	CHECK(applied);
	attack.home.window->render();
	attack.hear();
	CHECK_FALSE(attack.said().contains("s3cret"));

	// Where it can't be taken out, the app isn't sent
	const Attack other(limited(R"((defmacro kept [name] (list (quote defstate) name "s3cret" "It."))
(kept token))"));
	other.hear();
	CHECK_FALSE(other.said().contains("s3cret"));
	CHECK_FALSE(other.connected());
}

TEST_CASE("devices, rules: what a write costs grows with what is around its places, and is counted up to a limit") {
	json state = {{"deep", json::object()}, {"list", {json::object({{"a", 1}})}}, {"count", 0}};
	for(int i = 0; i < 100; ++i) state["deep"]["k" + std::to_string(i)] = 0;
	using affresco::devices::membersAround;
	CHECK(membersAround(state, {{"/count", 1}}, 1000) == 3);
	CHECK(membersAround(state, {{"/deep/k1", 1}, {"/deep/new", 1}}, 1000) == 206);
	CHECK(membersAround(state, {{"/list/0/a", 1}}, 1000) == 5);
	CHECK(membersAround(state, {{"/none/at/all", 1}}, 1000) == 3);
	CHECK(membersAround(state, std::vector<affresco::devices::PlaceChange>(512, {"/deep/k1", 1}), 1000) < 1200);
}

TEST_CASE("devices, rules: a picture is offered by the name the document or the home gave it, not a device") {
	const std::filesystem::path folder = affresco::test::uniqueTemporaryPath("devices");
	std::filesystem::create_directories(folder / "app/art");
	const auto draw = [&](const char* name, int size) {
		std::ofstream(folder / "app" / name, std::ios::binary)
		    << R"(<svg xmlns="http://www.w3.org/2000/svg" width=")" << size << R"(" height="4"></svg>)";
	};
	draw("art/one.svg", 1);
	draw("art/two.svg", 2);
	draw("own.svg", 3);
	draw("sent.svg", 4);
	draw("hidden.svg", 5);
	json document = app();
	document["persist"].push_back("state.copy");
	document["state"]["copy"] = "";
	document["watch"] =
	    json::parse(R"json({ "state.count": [{ "set": "state.copy", "to": "{{state.items[0]}}" }] })json");
	document["actions"] = json::parse(R"json({ "show": [{ "push": "state.items", "value": "{{event.file}}" }],
	    "repeat": [{ "set": "state.private", "to": "{{state.items}}" }, { "set": "state.copy", "to": "{{state.items[0]}}" }] })json");
	const auto offered = [](const Attack& attack) {
		std::set<std::string> names;
		for(const json& message : attack.heard->all)
			if(const auto files = message.find("files"); files != message.end())
				for(const json& file : *files) names.insert(file["name"]);
		return names;
	};
	Attack attack(document, folder / "app");
	attack.hear();
	attack.home.run("show", {{"file", "art/{{x}}.svg"}});
	attack.hear();
	CHECK(offered(attack).empty()); // a pattern in the state is text
	CHECK(attack.write(change("/items", {"sent.svg", "art/{{x}}.svg"})) == "taken");
	attack.home.run("repeat"); // the home's person puts it elsewhere: it is the device's text still
	CHECK(attack.write(change("/count", 1)) == "taken"); // and so does what follows from the device's write
	attack.home.wait(20);
	attack.hear();
	CHECK(offered(attack).empty());
	attack.home.run("show", {{"file", "own.svg"}});
	attack.hear();
	CHECK(offered(attack) == std::set<std::string>{"own.svg"});
	attack.home.devices.reset(); // begun again, what the state held is of a writer nobody knows
	attack.home.devices = std::make_unique<affresco::DeviceHome>(attack.home.screen);
	attack.again();
	attack.hear();
	CHECK(offered(attack).empty());
	std::filesystem::remove_all(folder);
}

TEST_CASE("devices, rules: what follows at the home from a device's write uses no service; the app's own timer does") {
	const std::filesystem::path folder = affresco::test::uniqueTemporaryPath("devices");
	std::filesystem::create_directories(folder);
	std::ofstream(folder / "diary.txt") << "dear diary";
	json document = app();
	document["state"].update(json::parse(
	    R"json({ "path": "", "wanted": "", "loaded": "", "shown": "", "feeds": { "diary": "diary.txt" }, "hops": 0 })json"));
	document["persist"] = json::parse(R"(["state.path", "state.wanted"])");
	document["services"] = json::parse(R"({ "files": { "provider": "fs", "root": "work" } })");
	document["actions"] = json::parse(R"json({
	    "read": [{ "invoke": "files.read", "with": { "path": "{{state.path}}" }, "into": "state.loaded" }],
	    "open": [{ "set": "state.path", "to": "diary.txt" }] })json");
	document["computed"] = json::parse(R"json({ "place": "{{state.path}}" })json");
	document["watch"] = json::parse(R"json({ "computed.place": [{ "set": "state.hops", "to": "{{state.hops + 1}}" }],
	    "state.hops": [{ "after": 10, "do": [{ "run": "read" }] }] })json");
	document["root"]["every"] =
	    json::parse(R"json({ "ms": 5000, "do": [{ "if": "{{state.feeds[state.wanted] != null}}", "then": [
	    { "invoke": "files.read", "with": { "path": "{{state.feeds[state.wanted]}}" }, "into": "state.shown" }] }] })json");
	affresco::test::PumpedExecutor executor;
	affresco::detail::ManualClock clock;
	const auto window = affresco::detail::createHeadlessWindow(400, 300, clock);
	affresco::Screen screen = affresco::Screen::fromString(document.dump());
	screen.services().addRoot("work", folder);
	screen.setExecutor(&executor);
	screen.build(*window);
	window->render();
	affresco::DeviceHome home(screen);
	const auto heard = std::make_shared<Wire>();
	auto channel = std::make_unique<End>(heard);
	End* const end = channel.get();
	home.add(std::move(channel), "phone");
	const auto say = [&](const json& message) { end->onMessage(message.dump()); };
	const auto state = [&](const char* key) { return json::parse(screen.stateJson())[key]; };
	const auto runs = [&](const auto& until) {
		for(int i = 0; i < 100 && !until(); ++i) {
			clock.advance(20);
			window->render();
			executor.runFor(std::chrono::milliseconds(5));
		}
	};
	say({{"type", "hello"}, {"protocol", 1}, {"mirror", "m"}});
	const json& seq = heard->all[0]["seq"];
	say({{"type", "write"}, {"n", 1}, {"base", seq}, {"state", change("/path", "diary.txt")}});
	std::string logged;
	affresco::setLogSink([&](affresco::LogLevel, std::string_view line) { logged += line; });
	runs([&] { return !logged.empty(); });
	affresco::setLogSink(nullptr);
	CHECK(state("hops") == 1);
	CHECK(logged.contains("actions.read[0]: code by \"device/write\" led here"));
	CHECK_FALSE(state("loaded").is_object());
	logged.clear();
	affresco::setLogSink([&](affresco::LogLevel, std::string_view line) { logged += line; });
	screen.runAction("read", window->root(), "{}"); // the same steps by the person at the home: the name is a device's
	runs([&] { return !logged.empty(); });
	affresco::setLogSink(nullptr);
	CHECK_FALSE(state("loaded").is_object());
	screen.runAction("open", window->root(), "{}"); // until the app writes one
	screen.runAction("read", window->root(), "{}");
	runs([&] { return state("loaded").is_object(); });
	CHECK(state("loaded")["text"] == "dear diary");
	say({{"type", "write"}, {"n", 2}, {"base", seq}, {"state", change("/wanted", "diary")}});
	clock.advance(5000);
	runs([&] { return state("shown").is_object(); });
	CHECK(state("shown")["text"] == "dear diary");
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
