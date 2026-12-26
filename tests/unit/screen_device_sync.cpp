/// @file
/// An app open on several devices (DeviceSync.hpp): what a device starts with, changes both ways, conflicts, what each
/// device keeps for itself, timers, versions of the app, the assistant, reconnecting, and a device that means harm.

#include "DevicePair.hpp"

#include <affresco/channel/Session.hpp>
#include <affresco/lisp/Document.hpp>

#include <chrono>
#include <fstream>
#include <map>
#include <thread>

using affresco::json;
using namespace devicepair;

namespace {

/// A list of notes, a counter with a timer, and a filter of each device's own.
/// @param more What to add to it.
/// @return The app.
std::string board(const json& more = json::object()) {
	json document = json::parse(R"json({
		"format": "affrescoui-screen",
		"version": 2,
		"state": { "items": [{ "title": "a" }, { "title": "b" }], "count": 0, "settings": { "theme": "light", "size": 3 },
		           "filter": "all", "seen": 0 },
		"stateTypes": { "count": { "type": "integer", "minimum": 0 } },
		"persist": ["state.items", "state.count", "state.settings"],
		"models": {
			"notes": { "version": 1, "fields": { "title": { "type": "string", "required": true, "maxLength": 20 },
			                                     "done": { "type": "boolean", "default": false } },
			           "seed": [{ "id": "n1", "title": "First" }] }
		},
		"actions": {
			"add": [{ "push": "state.items", "value": { "title": "{{event.title}}" } }],
			"rename": [{ "set": "state.items[event.at].title", "to": "{{event.title}}" }],
			"size": [{ "set": "state.settings.size", "to": "{{event.size}}" }],
			"theme": [{ "set": "state.settings.theme", "to": "{{event.theme}}" }],
			"count": [{ "set": "state.count", "to": "{{state.count + 1}}" }],
			"later": [{ "after": 100, "do": [{ "set": "state.count", "to": "{{state.count + 10}}" }] }],
			"filter": [{ "set": "state.filter", "to": "{{event.filter}}" }],
			"note": [{ "insert": "notes", "value": { "title": "{{event.title}}" } }],
			"done": [{ "update": "notes", "id": "{{event.id}}", "fields": { "done": true } }],
			"drop": [{ "delete": "notes", "id": "{{event.id}}" }]
		},
		"root": { "type": "column", "id": "main", "children": [
			{ "type": "label", "id": "title", "text": "{{state.count}}" }
		] }
	})json");
	document.merge_patch(more);
	return document.dump();
}

/// The notes of a screen, in order, as `[id, title, done, created]`.
/// @param screen The screen.
/// @return They.
json notes(affresco::Screen& screen) {
	json list = json::array();
	for(const affresco::data::PlacedRecord& note : screen.data().placedAfter("notes", 0, 1000))
		list.push_back({note.record.id, note.record.fields, note.record.created, note.record.updated});
	return list;
}

/// A screen's document, without the state it was opened with.
/// @param screen The screen.
/// @return It.
json documentOf(const affresco::Screen& screen) {
	json document = json::parse(screen.documentJson());
	document.erase("state");
	return document;
}

/// The parts of a state every device of board() shares.
/// @param state The state.
/// @return They.
json shared(const json& state) { return {state["items"], state["count"], state["settings"]}; }

/// An app that numbers its tickets, as a tracker does: past the newest's, as another device may have made one too.
/// @return It.
std::string tickets() {
	return board(json::parse(R"json({
		"state": { "next": 1 },
		"devices": { "shared": ["state.next"], "numbered": ["tickets"] },
		"models": { "tickets": { "version": 1, "fields": { "ref": { "type": "string" }, "title": { "type": "string" } } } },
		"queries": { "newest": { "from": "tickets", "sort": [{ "field": "created", "descending": true }], "limit": 50 } },
		"computed": { "number": "{{max(concat([state.next], map(data.newest, number(slice(it.id, 2)) + 1)))}}" },
		"actions": {
			"make": [{ "insert": "tickets", "value": { "id": "T-{{computed.number}}", "ref": "T-{{computed.number}}",
			                                           "title": "{{event.title}}" } },
			         { "set": "state.next", "to": "{{state.next + 1}}" }],
			"name": [{ "update": "tickets", "id": "{{event.id}}", "fields": { "title": "{{event.title}}" } }]
		}
	})json"));
}

/// Makes a ticket, at a moment of its own: when a record was stored tells it from another with its id.
/// @param screen A home or a device.
/// @param title Its title.
void makeTicket(auto& screen, const char* title) {
	std::this_thread::sleep_for(std::chrono::milliseconds(3));
	screen.run("make", {{"title", title}});
}

/// The tickets of a screen by their ids, each with its title; a ticket whose ref isn't its id says so.
/// @param screen The screen.
/// @return They.
std::map<std::string, std::string> ticketsOf(affresco::Screen& screen) {
	std::map<std::string, std::string> all;
	for(const affresco::data::PlacedRecord& ticket : screen.data().placedAfter("tickets", 0, 1000))
		all[ticket.record.id] = ticket.record.fields["ref"] == ticket.record.id
		                            ? ticket.record.fields["title"].get<std::string>()
		                            : "wrong ref";
	return all;
}

/// Checks that a home and a device hold the same shared state and records.
/// @param home The home.
/// @param device The device.
void checkSame(Home& home, const Device& device) {
	CHECK(shared(home.state()) == shared(device.state()));
	CHECK(notes(home.screen) == notes(device.screen()));
}

} // namespace

TEST_CASE("devices: a device starts with the app, its state and its records") {
	Home home(board());
	home.run("add", {{"title", "c"}});
	home.run("filter", {{"filter", "open"}});
	home.run("note", {{"title", "Second"}});
	Device phone(home);
	CHECK(phone.mirror->screen() == nullptr);
	settle(home, phone);
	CHECK(phone.failures.empty());
	CHECK(phone.opened == 1);
	CHECK(phone.state() == home.state()); // its own places start as the home's
	CHECK(notes(phone.screen()) == notes(home.screen));
	CHECK(documentOf(phone.screen()) == documentOf(home.screen));
	CHECK(home.devices->devices() == std::vector<std::string>{"phone"});
}

TEST_CASE("devices: a device starts with what the app's features keep") {
	json app = json::parse(board());
	app["features"]["counter"] = {
	    {"release", "1.0.0"},
	    {"enabled", true},
	    {"provides",
		 {{"state", {{"count", 0}}},
		  {"actions", {{"add", {{{"set", "state.counter.count"}, {"to", "{{state.counter.count + 1}}"}}}}}}}}};
	Home home(app.dump());
	home.run("counter.add");
	Device phone(home);
	settle(home, phone);
	CHECK(phone.failures.empty());
	REQUIRE(phone.opened == 1);
	CHECK(phone.state()["counter"]["count"] == 1);
	phone.run("counter.add");
	settle(home, phone);
	CHECK(phone.state()["counter"]["count"] == 2);
	CHECK(home.state()["counter"]["count"] == 1); // neither kept nor shared: each device's own
}
TEST_CASE("devices: changes of the state go both ways, and each device keeps its own places") {
	Home home(board());
	Device phone(home);
	settle(home, phone);
	Device tablet(home, "tablet");
	settle(home, phone, tablet);

	phone.run("add", {{"title", "from the phone"}});
	settle(home, phone, tablet);
	CHECK(home.state()["items"].size() == 3);
	checkSame(home, phone);
	checkSame(home, tablet);

	home.run("rename", {{"at", 0}, {"title", "from home"}});
	settle(home, phone, tablet);
	CHECK(phone.state()["items"][0]["title"] == "from home");
	checkSame(home, tablet);

	phone.run("filter", {{"filter", "done"}});
	home.run("filter", {{"filter", "open"}});
	settle(home, phone, tablet);
	CHECK(phone.state()["filter"] == "done");
	CHECK(home.state()["filter"] == "open");
	CHECK(tablet.state()["filter"] == "all");
	CHECK(phone.notices.empty());
}

TEST_CASE("devices: records go both ways with their ids and times") {
	Home home(board());
	Device phone(home);
	settle(home, phone);
	phone.run("note", {{"title", "On the phone"}});
	home.run("note", {{"title", "At home"}});
	settle(home, phone);
	CHECK(notes(home.screen).size() == 3);
	checkSame(home, phone);

	phone.run("done", {{"id", "n1"}});
	settle(home, phone);
	CHECK(home.screen.data().get("notes", "n1").value_or(affresco::data::Record{}).fields["done"] == true);
	checkSame(home, phone);

	home.run("drop", {{"id", "n1"}});
	settle(home, phone);
	CHECK_FALSE(phone.screen().data().get("notes", "n1").has_value());
	checkSame(home, phone);
}

TEST_CASE("devices: the \"devices\" section says what is shared") {
	Home home(board({{"devices", {{"own", {"state.settings"}}, {"shared", {"state.filter"}}}}}));
	Device phone(home);
	settle(home, phone);
	phone.run("size", {{"size", 9}});
	phone.run("filter", {{"filter", "done"}});
	settle(home, phone);
	CHECK(home.state()["settings"]["size"] == 3);
	CHECK(phone.state()["settings"]["size"] == 9);
	CHECK(home.state()["filter"] == "done");
}

TEST_CASE("devices: a change made meanwhile at the home wins, and others are kept") {
	Home home(board());
	Device phone(home);
	settle(home, phone);

	home.run("rename", {{"at", 0}, {"title", "home first"}});
	phone.run("rename", {{"at", 1}, {"title", "phone second"}}); // the same list, changed on both sides
	phone.run("theme", {{"theme", "dark"}});                     // and something else, on its own
	settle(home, phone);
	CHECK(home.state()["items"] == json::parse(R"([{"title": "home first"}, {"title": "b"}])"));
	CHECK(home.state()["settings"]["theme"] == "dark");
	checkSame(home, phone);
	CHECK(phone.notices.size() == 1);

	home.run("size", {{"size", 5}});
	phone.run("theme", {{"theme", "light"}}); // two members of one object: both stay
	settle(home, phone);
	CHECK(home.state()["settings"] == json::parse(R"({"theme": "light", "size": 5})"));
	checkSame(home, phone);
}

TEST_CASE("devices: a record changed on both sides keeps the home's change") {
	Home home(board());
	Device phone(home);
	settle(home, phone);
	home.run("drop", {{"id", "n1"}});
	phone.run("done", {{"id", "n1"}});
	settle(home, phone);
	CHECK(notes(home.screen).empty());
	checkSame(home, phone);
	CHECK(phone.notices.size() == 1);
}

TEST_CASE("devices: tickets numbered the same on two devices are two tickets") {
	Home home(tickets());
	Device phone(home, "phone");
	Device tablet(home, "tablet");
	settle(home, phone, tablet);
	makeTicket(phone, "phone's");
	makeTicket(tablet, "tablet's");
	settle(home, phone, tablet);
	const std::map<std::string, std::string> both = {{"T-1", "phone's"}, {"T-2", "tablet's"}};
	CHECK(ticketsOf(home.screen) == both);
	CHECK(ticketsOf(phone.screen()) == both);
	CHECK(ticketsOf(tablet.screen()) == both);
	CHECK(phone.notices.empty());
	CHECK(tablet.notices == std::vector<std::string>{"T-1 was made somewhere else first: yours is now T-2."});

	makeTicket(home, "home's"); // the counter was written by both, once: the next number is still free
	settle(home, phone, tablet);
	CHECK(ticketsOf(tablet.screen())["T-3"] == "home's");
	phone.run("name", {{"id", "T-1"}, {"title", "renamed"}}); // an ordinary change, of an ordinary ticket
	home.run("name", {{"id", "T-1"}, {"title", "renamed first"}});
	settle(home, phone, tablet);
	CHECK(ticketsOf(phone.screen()).size() == 3);
	CHECK(ticketsOf(phone.screen())["T-1"] == "renamed first");
}

TEST_CASE("devices: what refers to a ticket still does when it takes another number") {
	json document = json::parse(tickets());
	document["models"]["comments"] = json::parse(R"json({ "version": 1, "fields": { "text": { "type": "string" },
	    "ticket": { "type": "reference", "to": "tickets" },
	    "also": { "type": "list", "of": { "type": "reference", "to": "tickets" } } } })json");
	document["actions"]["comment"] = json::parse(R"json([{ "insert": "comments", "value": { "id": "{{event.id}}",
	    "text": "T-1", "ticket": "{{event.ticket}}", "also": ["{{event.ticket}}"] } }])json");
	Home home(document.dump());
	Device phone(home);
	settle(home, phone);
	phone.cut(home);
	makeTicket(home, "home's");
	makeTicket(phone, "phone's");
	phone.run("comment", {{"id", "c1"}, {"ticket", "T-1"}});
	phone.mirror->reconnect(phone.join(home));
	settle(home, phone);
	phone.run("comment", {{"id", "c2"}, {"ticket", "T-1"}}); // the home's now, as the phone knows
	settle(home, phone);
	const std::map<std::string, std::string> both = {{"T-1", "home's"}, {"T-2", "phone's"}};
	CHECK(ticketsOf(home.screen) == both);
	for(affresco::Screen* screen : {&home.screen, &phone.screen()}) {
		const auto first = screen->data().get("comments", "c1");
		CHECK((first && first->fields == json::parse(R"({"text": "T-1", "ticket": "T-2", "also": ["T-2"]})")));
		const auto second = screen->data().get("comments", "c2");
		CHECK((second && second->fields["ticket"] == "T-1"));
	}
}

TEST_CASE("devices: tickets made while the link is down are numbered once when it is back") {
	Home home(tickets());
	Device phone(home);
	settle(home, phone);
	phone.cut(home);
	makeTicket(phone, "a");
	makeTicket(phone, "b");
	makeTicket(phone, "c");
	makeTicket(home, "x");
	makeTicket(home, "y");
	phone.mirror->reconnect(phone.join(home));
	while(deliver(*phone.link.toHome, phone.link.home)) {
	}
	while(deliver(*phone.link.toDevice, phone.link.device) && phone.link.toHome->waiting.empty()) {
	}
	while(deliver(*phone.link.toHome, phone.link.home)) {
	} // the home has them; its answer is lost, and they come again, one changed
	phone.cut(home);
	phone.run("name", {{"id", "T-2"}, {"title", "b, again"}});
	phone.mirror->reconnect(phone.join(home));
	settle(home, phone);
	const std::map<std::string, std::string> all = {
	    {"T-1", "x"}, {"T-2", "y"}, {"T-3", "c"}, {"T-4", "a"}, {"T-5", "b, again"}};
	CHECK(ticketsOf(home.screen) == all);
	CHECK(ticketsOf(phone.screen()) == all);
}

TEST_CASE("devices: a ticket changed by two before its maker hears of it stays one ticket") {
	Home home(tickets());
	Device phone(home, "phone");
	Device tablet(home, "tablet");
	settle(home, phone, tablet);
	makeTicket(phone, "new");
	while(deliver(*phone.link.toHome, phone.link.home)) {
	}
	phone.cut(home, "phone"); // the home has it, and the phone doesn't know when it was stored there
	settle(home, tablet);
	tablet.run("name", {{"id", "T-1"}, {"title", "the tablet's"}});
	settle(home, tablet);
	phone.run("name", {{"id", "T-1"}, {"title", "the phone's"}});
	phone.mirror->reconnect(phone.join(home, "phone"));
	settle(home, phone, tablet);
	CHECK(ticketsOf(home.screen) == std::map<std::string, std::string>{{"T-1", "the tablet's"}});
	CHECK(ticketsOf(phone.screen()) == ticketsOf(home.screen));
	CHECK(phone.notices.size() == 1);
}

TEST_CASE("devices: a timer of the app counts once, at the home, and what the person does counts too") {
	json document = json::parse(board());
	document["root"]["every"] = json::parse(
	    R"({ "ms": 1000, "do": [{ "set": "state.count", "to": "{{state.count + 1}}" }, { "insert": "notes", "value": { "title": "tick" } },
		      { "set": "state.seen", "to": "{{state.seen + 1}}" }] })");
	document["onLoad"] = json::parse(R"([{ "set": "state.settings.theme", "to": "loaded" }])");
	Home home(document.dump());
	home.run("theme", {{"theme", "chosen"}});
	Device phone(home);
	settle(home, phone);
	CHECK(phone.state()["settings"]["theme"] == "chosen"); // opening the app on the phone changes nothing at home
	CHECK(home.state()["settings"]["theme"] == "chosen");

	const std::size_t before = countOf(*phone.link.toHome, "write");
	for(int i = 0; i < 3; ++i) {
		phone.wait(1001);
		settle(home, phone);
	}
	CHECK(countOf(*phone.link.toHome, "write") == before);
	CHECK(home.state()["count"] == 0);
	CHECK(phone.state()["count"] == 0);
	CHECK(phone.state()["seen"] == 3); // its own place: the phone's timer keeps it

	home.wait(1001);
	home.wait(1001);
	settle(home, phone);
	CHECK(home.state()["count"] == 2);
	checkSame(home, phone);

	phone.run("count"); // the person's, and theirs again a moment later
	phone.run("later");
	phone.wait(150);
	settle(home, phone);
	CHECK(home.state()["count"] == 13);
	checkSame(home, phone);
}

TEST_CASE("devices: many changes in a row go as few, and none is lost") {
	Home home(board());
	Device phone(home);
	settle(home, phone);
	const std::size_t before = countOf(*phone.link.toHome, "write");
	for(int i = 1; i <= 200; ++i) phone.run("size", {{"size", i}}); // nothing is delivered meanwhile
	settle(home, phone);
	CHECK(home.state()["settings"]["size"] == 200);
	CHECK(countOf(*phone.link.toHome, "write") - before < 20);
	checkSame(home, phone);
}

TEST_CASE("devices: a device that reads slowly gets what is so now, and the home keeps nothing more for it") {
	Home home(board());
	Device phone(home);
	settle(home, phone);
	for(int i = 1; i <= 300; ++i) {
		home.run("size", {{"size", i}});
		home.run("add", {{"title", std::to_string(i)}});
	}
	CHECK(phone.link.toDevice->waiting.size() <= 8);
	settle(home, phone);
	checkSame(home, phone);
}

TEST_CASE("devices: a version of the app lands on a device as it does on the desktop") {
	Home home(board());
	Device phone(home);
	settle(home, phone);
	phone.run("filter", {{"filter", "done"}});
	std::string error;
	REQUIRE(home.screen.applyRevision(R"json({ "author": "studio", "message": "A greeting", "patch": [
		{ "op": "add", "path": "/state/greeting", "value": "Hello" },
		{ "op": "add", "path": "/root/children/-", "value": { "type": "label", "id": "hello", "text": "{{state.greeting}}" } }
	] })json",
	                                  &error));
	settle(home, phone);
	CHECK(phone.opened == 1); // the same screen, so what it showed stays
	CHECK(phone.screen().find("hello") != nullptr);
	CHECK(phone.state()["greeting"] == "Hello");
	CHECK(phone.state()["filter"] == "done");
	CHECK(documentOf(phone.screen()) == documentOf(home.screen));
	phone.run("count");
	settle(home, phone);
	checkSame(home, phone);
}

TEST_CASE("devices: while the home looks at a proposal, devices keep the app as it is") {
	Home home(board({{"permissions", {{"allow", {"studio"}}, {"reviewers", {"studio"}}}}}));
	Device phone(home);
	settle(home, phone);
	const affresco::RevisionResult proposal = home.screen.submitRevision(
	    R"json({ "author": "agent", "message": "m", "patch": [{ "op": "replace", "path": "/root/children/0/text", "value": "Proposed" }] })json");
	REQUIRE(proposal.status == affresco::RevisionStatus::Proposed);
	REQUIRE(home.screen.previewProposal(proposal.proposal));
	home.window->render();
	phone.run("count");
	settle(home, phone);
	CHECK_FALSE(phone.screen().documentJson().contains("Proposed"));
	CHECK(phone.state()["count"] == 1);
	Device late(home, "late"); // one that comes meanwhile waits
	settle(home, phone, late);
	CHECK(late.mirror->screen() == nullptr);
	home.screen.endPreview();
	settle(home, phone, late);
	CHECK(home.state()["count"] == 1);
	checkSame(home, phone);
	checkSame(home, late);
	for(const json& message : phone.link.toDevice->all) CHECK_FALSE(message.dump().contains("Proposed"));
}

TEST_CASE("devices: a program runs as a program on a device") {
	const std::string text = R"((defstate items ["a"] "Items.")
(defstate count 0 "A count.")
(defn grow "Counts." [] (set "state.count" (inc state.count)))
(defcommand add "Adds." :title "Add" [] (push "state.items" "b") (grow))
(defview names "The names." [] `(column#names ~(repeat [x state.items] `(label :text ~x))))
(defscreen main :persist ["state.items" "state.count"] :devices {:own ["state.count"]}
  (column#root ~(names))))";
	Home home(affresco::lisp::sourceDocument(text, "app.lisp").dump());
	Device phone(home);
	settle(home, phone);
	INFO(phone.why());
	REQUIRE(phone.mirror->screen() != nullptr);
	phone.run("add");
	settle(home, phone);
	CHECK(home.state()["items"].size() == 2);
	CHECK(phone.state()["count"] == 1);
	CHECK(home.state()["count"] == 0);
	std::string error;
	REQUIRE(home.screen.applyRevision(
	    json{{"author", "studio"},
		     {"message", "Twice"},
		     {"set", {{"/program/app.lisp/grow", R"((defn grow "Counts." [] (set "state.count" (+ 2 state.count))))"}}}}
	        .dump(),
	    &error));
	INFO(error);
	settle(home, phone);
	phone.run("add");
	settle(home, phone);
	CHECK(phone.state()["count"] == 3);
	CHECK(home.state()["items"].size() == 3);
}

TEST_CASE("devices: a device that comes back goes on, and sends what it changed meanwhile") {
	Home home(board());
	Device phone(home);
	settle(home, phone);
	phone.cut(home);
	phone.run("theme", {{"theme", "dark"}});
	phone.run("rename", {{"at", 0}, {"title", "phone, alone"}});
	phone.run("note", {{"title", "Alone"}});
	home.run("rename", {{"at", 1}, {"title", "home, meanwhile"}});
	home.run("note", {{"title", "Meanwhile"}});
	CHECK(phone.state()["settings"]["theme"] == "dark");
	phone.mirror->reconnect(phone.join(home));
	settle(home, phone);
	CHECK(phone.opened == 1);
	CHECK(countOf(*phone.link.toDevice, "snapshot") == 0);
	CHECK(home.state()["settings"]["theme"] == "dark");
	CHECK(home.state()["items"][0]["title"] == "a"); // the list was changed at home first
	CHECK(phone.notices.size() == 1);
	CHECK(notes(home.screen).size() == 3);
	checkSame(home, phone);
}

TEST_CASE("devices: a change on its way when the link breaks is made once") {
	Home home(board());
	Device phone(home);
	settle(home, phone);
	phone.run("add", {{"title", "c"}});
	phone.run("note", {{"title", "n"}});
	while(deliver(*phone.link.toHome, phone.link.home)) {
	} // the home has them; its answer is lost
	phone.cut(home);
	phone.mirror->reconnect(phone.join(home));
	settle(home, phone);
	CHECK(home.state()["items"].size() == 3);
	CHECK(notes(home.screen).size() == 2);
	checkSame(home, phone);
	CHECK(phone.notices.empty());
}

TEST_CASE("devices: a device that connects again under its id takes the place of its old link") {
	Home home(board());
	Device phone(home);
	settle(home, phone);

	// The device link's order: the old channel says it closed, then the new one comes, in the same turn of the loop
	phone.run("add", {{"title", "c"}});
	const std::shared_ptr<Wire> before = phone.link.toDevice;
	phone.link.device->onClosed();
	phone.link.home->onClosed();
	CHECK(home.gone == std::vector<std::string>{"phone"});
	CHECK(home.devices->devices().empty());
	phone.mirror->reconnect(phone.join(home));
	const std::size_t said = before->all.size();
	CHECK(home.devices->devices() == std::vector<std::string>{"phone"});
	settle(home, phone);
	home.run("theme", {{"theme", "dark"}});
	settle(home, phone);
	CHECK(home.state()["items"].size() == 3);
	CHECK(phone.state()["settings"]["theme"] == "dark");
	checkSame(home, phone);
	CHECK(before->all.size() == said); // the old link hears nothing more
	CHECK(phone.opened == 1);
	CHECK(home.gone.size() == 1);

	phone.mirror->reconnect(phone.join(home)); // the new one comes while the old one still looks open
	CHECK(home.devices->devices() == std::vector<std::string>{"phone"});
	CHECK(home.gone.size() == 1); // it didn't leave
	phone.run("count");
	settle(home, phone);
	CHECK(home.state()["count"] == 1);
	checkSame(home, phone);

	// A host that adds it again as soon as it hears it left, from inside the old channel's own signal
	std::unique_ptr<affresco::Channel> again;
	End* const old = phone.link.home;
	const auto adding = home.devices->onGone.connect([&](const std::string&) { again = phone.join(home); });
	old->onClosed();
	home.devices->onGone.disconnect(adding);
	REQUIRE(again != nullptr);
	phone.mirror->reconnect(std::move(again));
	settle(home, phone);
	phone.run("count");
	settle(home, phone);
	CHECK(home.state()["count"] == 2);
	CHECK(home.devices->devices().size() == 1);
	checkSame(home, phone);
}

TEST_CASE("devices: a home started again gives a device the app again") {
	auto home = std::make_unique<Home>(board());
	Device phone(*home);
	settle(*home, phone);
	phone.cut(*home);
	phone.run("theme", {{"theme", "dark"}});
	home = std::make_unique<Home>(board());
	home->run("add", {{"title", "new"}});
	phone.mirror->reconnect(phone.join(*home));
	settle(*home, phone);
	CHECK(phone.opened == 2);
	CHECK(phone.notices.size() == 1);
	checkSame(*home, phone);
}

TEST_CASE("devices: a change of the app made on a device waits for the home's yes") {
	Home home(board());
	Device phone(home);
	settle(home, phone);
	const std::string change =
	    R"json({ "author": "user", "message": "Bigger", "patch": [{ "op": "replace", "path": "/root/children/0/text", "value": "Changed" }] })json";
	std::string error;
	CHECK(phone.screen().applyRevision(change, &error));
	CHECK(phone.screen().revision() == 0);
	settle(home, phone);
	REQUIRE(home.screen.proposals().size() == 1);
	CHECK(home.screen.proposals()[0].author == "device");
	CHECK(home.screen.revision() == 0);
	CHECK(phone.notices.size() == 1);
	REQUIRE(home.screen.acceptProposal(home.screen.proposals()[0].id, home.screen.proposals()[0].head, &error));
	settle(home, phone);
	CHECK(phone.screen().documentJson().contains("Changed"));
	CHECK(phone.notices.size() == 2);
}

TEST_CASE("devices: a step that needs the computer is refused on a device, and says so") {
	json document = json::parse(board());
	document["services"] = json::parse(R"({ "files": { "provider": "folder" } })");
	document["actions"]["read"] = json::parse(
	    R"([{ "chooseFolder": "files", "then": [], "onError": [{ "set": "state.filter", "to": "{{error.code}}" }] }])");
	Home home(document.dump());
	Device phone(home);
	settle(home, phone);
	INFO(phone.why());
	phone.run("read");
	CHECK(phone.state()["filter"] == "notAllowed");
}

TEST_CASE("devices: a device's requests go to the home's assistant, whose replies come back to it alone") {
	json document = json::parse(board());
	document["actions"]["ask"] = json::parse(R"([{ "ask": "Make it blue" }])");
	document["actions"]["ask:reply"] =
	    json::parse(R"([{ "set": "state.filter", "to": "{{event.text + event.error}}" }])");
	const auto wire = std::make_shared<Wire>();
	const auto agent = std::make_unique<End>(wire); // outlives the screen it is connected to
	End& end = *agent;
	Home home(document.dump());
	Device phone(home);
	Device tablet(home, "tablet");
	settle(home, phone, tablet);

	phone.run("ask"); // nobody answers here
	settle(home, phone, tablet);
	CHECK(phone.state()["filter"] == "no agent is connected");
	CHECK(home.state()["filter"] == "all");

	home.screen.connect(end, "agent");
	phone.run("ask");
	settle(home, phone, tablet);
	const auto request =
	    std::ranges::find_if(wire->all, [](const json& m) { return m.value("type", "") == "request"; });
	REQUIRE(request != wire->all.end());
	CHECK((*request)["text"] == "Make it blue");
	const std::string id = (*request)["id"];
	end.onMessage(json{{"type", "reply"}, {"request", id}, {"text", "Working"}, {"done", false}}.dump());
	settle(home, phone, tablet);
	CHECK(phone.state()["filter"] == "Working");
	end.onMessage(json{{"type", "reply"}, {"request", id}, {"text", "Done"}}.dump());
	settle(home, phone, tablet);
	CHECK(phone.state()["filter"] == "Done");
	CHECK(tablet.state()["filter"] == "all");
	CHECK(home.state()["filter"] == "all");
}
