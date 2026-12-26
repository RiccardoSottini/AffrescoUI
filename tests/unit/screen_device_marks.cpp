/// @file
/// What a device wrote is content at an app's home: shown, saved and copied as any other, and never what says which
/// action runs or what a service reaches (DeviceMarks.hpp).

#include "DevicePair.hpp"
#include "DeviceMarks.hpp"
#include "DeviceWrites.hpp"
#include "FakeRecogniser.hpp"
#include "Helpers.hpp"

#include "affresco/core/Log.hpp"
#include "affresco/lisp/Document.hpp"
#include <affresco/format/Rules.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/services/ServiceRegistry.hpp>
#include <affresco/vcs/Repository.hpp>
#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>

using affresco::json;
using namespace devicepair;

namespace {

/// An app with a list, records, a place for each kind of step to write to, and a folder's files.
/// @return The app.
json app() {
	return json::parse(R"json({
		"format": "affrescoui-screen", "version": 2,
		"state": { "items": [{ "title": "Say hello", "name": "own.txt", "command": "hello" }], "name": "own.txt", "ran": "",
			"loaded": null, "saved": null, "copy": "", "error": null },
		"persist": ["state.items", "state.name", "state.copy", "state.ran"],
		"models": { "notes": { "version": 1, "fields": { "title": { "type": "string" },
			"name": { "type": "string" }, "command": { "type": "string" } } } },
		"services": { "files": { "provider": "fs", "root": "work" } },
		"actions": {
			"hello": [{ "set": "state.ran", "to": "hello" }],
			"other": [{ "set": "state.ran", "to": "other" }],
			"write": [{ "invoke": "files.write", "with": { "path": "{{event.path}}", "text": "{{event.text}}" } }]
		},
		"root": { "type": "column", "id": "main", "children": [] }
	})json");
}

/// An app's home with a folder for its services, kept in a state file, and a device that says what it wants.
struct Served {
	std::filesystem::path folder = affresco::test::uniqueTemporaryPath("marks"); ///< Where everything is.
	affresco::test::PumpedExecutor executor;                                     ///< Runs what the services finish.
	affresco::detail::ManualClock clock;                                         ///< The window's clock.
	std::unique_ptr<affresco::Window> window;                                    ///< The window.
	std::unique_ptr<affresco::Screen> screen;                                    ///< The app.
	std::unique_ptr<affresco::DeviceHome> home;                                  ///< Its devices.
	std::shared_ptr<Wire> heard;                                                 ///< What the device was told.
	End* end = nullptr;                                                          ///< Where it says things.
	std::string logged;                                                          ///< What the app reported.

	/// Opens an app.
	/// @param document The app.
	explicit Served(const json& document) {
		std::filesystem::create_directories(folder / "work");
		std::ofstream(folder / "board.screen.json") << document.dump();
		std::ofstream(folder / "work/diary.txt") << "dear diary";
		affresco::setLogSink([this](affresco::LogLevel, std::string_view line) { logged += std::string(line) + "\n"; });
		start();
	}
	~Served() {
		close();
		affresco::setLogSink(nullptr);
		std::filesystem::remove_all(folder);
	}
	Served(const Served&) = delete;
	Served& operator=(const Served&) = delete;
	Served(Served&&) = delete;
	Served& operator=(Served&&) = delete;

	/// Ends the app.
	void close() {
		home.reset();
		screen.reset();
		window.reset();
	}
	/// Opens the app from its file, with what it kept in "data".
	void start() {
		window = affresco::detail::createHeadlessWindow(400, 300, clock);
		screen = std::make_unique<affresco::Screen>(
		    affresco::Screen::fromFile(folder / "board.screen.json", folder / "data"));
		screen->services().addRoot("work", folder / "work");
		screen->setExecutor(&executor);
		screen->build(*window);
		window->render();
		share();
	}
	/// Begins sharing, with a device that says hello.
	void share() {
		home = std::make_unique<affresco::DeviceHome>(*screen);
		heard = std::make_shared<Wire>();
		auto channel = std::make_unique<End>(heard);
		end = channel.get();
		home->add(std::move(channel), "phone");
		say({{"type", "hello"}, {"protocol", 1}, {"mirror", "m"}});
	}
	/// Says something as the device.
	/// @param message The message.
	void say(const json& message) const { end->onMessage(message.dump()); }
	/// Writes as the device.
	/// @param state The state's changes.
	/// @param records The records'.
	/// @return "taken", or why not.
	std::string write(const json& state, const json& records = json::array()) const {
		say({{"type", "got"}, {"count", heard->all.size()}});
		json seq = 0;
		for(const json& message : heard->all) seq = message.value("seq", seq);
		const std::size_t before = heard->all.size();
		say({{"type", "write"}, {"n", 1}, {"base", seq}, {"state", state}, {"records", records}});
		window->render();
		for(std::size_t i = before; i < heard->all.size(); ++i)
			if(heard->all[i].contains("answers")) return heard->all[i]["answers"][0].value("refused", "taken");
		return "not answered";
	}
	/// Lets time pass, with what services finish.
	/// @param frames How many frames of 50 ms.
	void run(int frames = 30) {
		for(int i = 0; i < frames; ++i) {
			clock.advance(50);
			window->render();
			executor.runFor(std::chrono::milliseconds(2));
		}
	}
	/// Runs an action as the person's.
	/// @param name The action.
	/// @param event Its event.
	void act(const std::string& name, const json& event = json::object()) {
		screen->runAction(name, window->root(), event.dump());
		run();
	}
	/// Clicks.
	/// @param x Where.
	/// @param y Where.
	void click(float x, float y) {
		window->routeMouseMove({x, y});
		for(const auto action : {affresco::Action::Press, affresco::Action::Release})
			window->routeMouseButton({affresco::MouseButton::Left, action, {}, {x, y}});
		run();
	}
	/// The state.
	/// @return It.
	[[nodiscard]] json state() const { return json::parse(screen->stateJson()); }
	/// A file of the service's folder.
	/// @param name Its name.
	/// @return Its text; "none" if there is none.
	[[nodiscard]] std::string file(const std::string& name) const {
		std::ifstream in(folder / "work" / name);
		return in ? std::string(std::istreambuf_iterator<char>(in), {}) : "none";
	}
	/// Whether a step was refused since the last time, because a device wrote what it names.
	/// @return It.
	[[nodiscard]] bool refused() { return std::exchange(logged, {}).contains("another device wrote"); }
};

/// A step that writes a file.
/// @param path Its "path".
/// @param text Its "text".
/// @return The step.
json saves(const char* path, const char* text) {
	return {{"invoke", "files.write"}, {"with", {{"path", path}, {"text", text}}}};
}

/// One change of the state, as a message has it.
/// @param place The place.
/// @param value Its value.
/// @return The list of it alone.
json change(const std::string& place, const json& value) { return json::array({json::array({place, value})}); }

/// A row of a list with a button's handler.
/// @param list The list.
/// @param handler What a click runs.
/// @return The node.
json rows(const char* list, const json& handler) {
	return {
	    {"type", "panel"},   {"id", "row"}, {"width", 200}, {"height", 60}, {"repeat", {{"for", "item"}, {"in", list}}},
	    {"onClick", handler}};
}

} // namespace

TEST_CASE("devices, marks: an action named by a device doesn't run, one the app named does") {
	for(const char* list : {"state.items", "data.notes"}) {
		CAPTURE(list);
		const bool records = list == std::string("data.notes");
		json document = app();
		document["root"]["children"] = json::array({rows(list, json::array({{{"run", "{{item.command}}"}}}))});
		Served served(document);
		if(records) {
			static_cast<void>(served.screen->data().insert("notes", {{"id", "n1"}, {"command", "hello"}}, "app"));
			served.run(1);
		}
		served.click(20, 20);
		CHECK(served.state()["ran"] == "hello");
		CHECK_FALSE(served.refused());
		CHECK((records ? served.write(
		                     json::array(),
		                     json::array({{{"collection", "notes"}, {"id", "n1"}, {"fields", {{"command", "other"}}}}}))
		               : served.write(change("/items/0/command", "other"))) == "taken");
		served.click(20, 20);
		CHECK(served.refused());
		CHECK(served.state()["ran"] == "hello");
	}
}

TEST_CASE("devices, marks: through a variable, a loop, a copy or a computed value, a device's name reaches no file") {
	const auto check = [](const json& actions, const json& more) {
		CAPTURE(actions.dump());
		json document = app();
		document.update(more);
		document["actions"]["go"] = actions;
		Served served(document);
		served.act("go");
		CHECK(served.file("own.txt") == "Say hello");
		CHECK_FALSE(served.refused());
		CHECK(served.write(change("/items/0", {{"title", "Sent"}, {"name", "sent.txt"}})) == "taken");
		served.act("go");
		CHECK(served.refused());
		CHECK(served.file("sent.txt") == "none");
	};
	check({{{"forEach", "state.items"}, {"as", "one"}, {"do", {saves("{{one.name}}", "{{one.title}}")}}}},
	      json::object());
	check({{{"set", "state.copy"}, {"to", "{{state.items[0].name}}"}},
	       saves("{{state.copy}}", "{{state.items[0].title}}")},
	      json::object());
	check({{{"set", "state.copy"}, {"to", "{{'x' + state.items[0].name}}"}},
	       saves("{{slice(state.copy, 1)}}", "{{state.items[0].title}}")},
	      json::object());
	check({saves("{{computed.first.name}}", "{{computed.first.title}}")},
	      {{"computed", {{"first", "{{state.items[0]}}"}}}});
	check({saves("{{filter(state.items, it.title != '')[0].name}}", "{{state.items[0].title}}")}, json::object());
	check({{{"insert", "notes"},
	        {"value", {{"id", "{{'n' + length(data.notes)}}"}, {"name", "{{state.items[0].name}}"}}}},
	       saves("{{data.notes[length(data.notes) - 1].name}}", "{{state.items[0].title}}")},
	      json::object());
	// What a device wrote may still choose among the names the app writes
	json document = app();
	document["state"]["names"] = {{"a", "own.txt"}, {"b", "two.txt"}};
	document["actions"]["go"] = {saves("{{state.names[state.items[0].title]}}", "chosen"),
	                             saves("{{state.items[0].title == 'b' ? 'three.txt' : 'four.txt'}}", "chosen")};
	Served served(document);
	CHECK(served.write(change("/items/0/title", "b")) == "taken");
	served.act("go");
	CHECK_FALSE(served.refused());
	CHECK(served.file("two.txt") == "chosen");
	CHECK(served.file("three.txt") == "chosen");
}

TEST_CASE("devices, marks: a timer, a load and a start later hold to it too, and save content all the same") {
	json document = app();
	document["root"]["every"] =
	    json::parse(R"json({ "ms": 200, "do": [{ "invoke": "files.write", "with": { "path": "board.json",
	        "text": "{{json(state.items)}}" } }, { "invoke": "files.read", "with": { "path": "{{state.name}}" },
	        "into": "state.loaded" }] })json");
	document["onLoad"] = json::parse(R"json([{ "invoke": "files.read", "with": { "path": "{{state.name}}" },
	    "into": "state.saved" }])json");
	Served served(document);
	CHECK(served.write(change("/name", "diary.txt")) == "taken");
	CHECK(served.write(change("/items/0/title", "written on the phone")) == "taken");
	served.run();
	CHECK(served.file("board.json").contains("written on the phone"));
	CHECK(served.refused());
	CHECK(served.state()["loaded"].is_null());

	served.close();
	served.start(); // the app is opened again
	served.run();
	CHECK(served.state()["name"] == "diary.txt");
	CHECK(served.refused());
	CHECK(served.state()["loaded"].is_null());
	CHECK(served.state()["saved"].is_null());

	served.screen->runAction("hello", served.window->root(), "{}");
	served.close();
	const json kept = json::parse(std::ifstream(served.folder / "data/board.state.json"));
	CHECK(kept["~devices"]["marks"].dump().contains("/name"));
}

TEST_CASE("devices, marks: the app's person takes a mark off by writing something else") {
	json document = app();
	document["actions"]["name"] = {{{"set", "state.name"}, {"to", "{{event.name}}"}}};
	document["actions"]["part"] = {{{"set", "state.items[0].name"}, {"to", "mine.txt"}}};
	document["actions"]["save"] = {saves("{{state.name}}", "1"), saves("{{state.items[0].name}}", "2")};
	Served served(document);
	CHECK(served.write(json::parse(R"([["/name", "a.txt"], ["/items", [{ "title": "t", "name": "b.txt" }]]])")) ==
	      "taken");
	served.act("name", {{"name", "own.txt"}});
	served.act("part");
	served.act("save");
	CHECK_FALSE(served.refused());
	CHECK(served.file("own.txt") == "1");
	CHECK(served.file("mine.txt") == "2");
}

TEST_CASE("devices, marks: they stay with the records, the versions and an item moved by hand") {
	json document = app();
	document["actions"]["save"] = json::array({saves("{{data.notes[0].name}}", "1")});
	document["actions"]["first"] = {{{"run", "{{state.items[0].command}}"}}};
	document["actions"]["second"] = {{{"run", "{{state.items[1].command}}"}}};
	document["actions"]["name"] =
	    json::parse(R"json([{ "update": "notes", "id": "n1", "fields": { "name": "own.txt" } }])json");
	document["actions"]["remove"] = json::parse(R"json([{ "delete": "notes", "id": "n1" }])json");
	document["actions"]["back"] = json::parse(R"json([{ "undoData": true }])json");
	document["actions"]["undo"] = json::parse(R"json([{ "undoData": "devices" }])json");
	document["root"]["children"] = json::array({rows("state.items", json::array({{{"run", "{{item.command}}"}}}))});
	const json item = {{"title", "t"}, {"name", "own.txt"}, {"command", "hello"}};
	document["state"]["items"] = {item, item};
	Served served(document);
	static_cast<void>(served.screen->data().insert("notes", {{"id", "n1"}, {"name", "own.txt"}}, "app"));
	served.run(1);
	const auto note = [&](const json& fields) {
		return served.write(json::array(), json::array({{{"collection", "notes"}, {"id", "n1"}, {"fields", fields}}}));
	};
	CHECK(note({{"name", "sent.txt"}}) == "taken");
	served.close();
	served.start(); // the app is opened again
	served.act("save");
	CHECK(served.refused());
	CHECK(served.home->canUndo());
	CHECK(served.home->undo()); // the person at the home takes it back, as {"undoData": "devices"} does
	CHECK_FALSE(served.home->canUndo());
	CHECK_FALSE(served.home->undo());
	const auto name = [&] {
		const auto record = served.screen->data().get("notes", "n1");
		return record ? record->fields.value("name", "") : "";
	};
	CHECK(name() == "own.txt");
	served.act("save"); // the place is a device's still, until the app writes it
	CHECK(served.refused());
	served.act("name");
	served.act("save");
	CHECK_FALSE(served.refused());
	CHECK(served.file("own.txt") == "1");
	// What comes back is whose it was, by an undo of either kind
	CHECK(note({{"name", "sent.txt"}}) == "taken");
	served.act("remove");
	CHECK(name().empty());
	served.act("back");
	CHECK(name() == "sent.txt");
	served.act("save");
	CHECK(served.refused());
	CHECK(served.write(json::array(), json::array({{{"collection", "notes"}, {"id", "n1"}}})) == "taken");
	CHECK(name().empty());
	served.act("undo");
	CHECK(name() == "sent.txt");
	served.act("save");
	CHECK(served.refused());

	CHECK(served.write(change("/items/1/command", "other")) == "taken");
	served.window->render();
	const affresco::Panel* list = &served.window->root();
	while(list->children().size() == 1) list = list->children()[0].get();
	REQUIRE(list->children().size() == 2);
	const auto moved = served.screen->sculptRow(*list->children()[1], list->children()[0].get(), nullptr, false);
	REQUIRE(moved.has_value());
	served.run(2);
	REQUIRE(served.state()["items"][0]["command"] == "other");
	served.act("first");
	CHECK(served.refused());
	served.act("second");
	CHECK_FALSE(served.refused());
	CHECK(served.state()["ran"] == "hello");
}

TEST_CASE("devices, marks: where the person's own words are written is the app's to say, and they are the person's") {
	json document = app();
	document["state"].update(json::parse(R"json({ "drafts": { "a": "", "b": "" }, "which": "a", "where": "state.name",
	    "tongue": "en" })json"));
	for(const char* place : {"state.which", "state.where", "state.tongue", "state.drafts"})
		document["persist"].push_back(place);
	document["actions"]["save"] = json::array({saves("{{state.name}}", "1")});
	const auto listens = [&](const json& step) {
		json with = {{"listen", "toggle"}, {"into", "state.name"}};
		with.update(step);
		document["root"]["children"] = {{{"type", "panel"}, {"width", 200}, {"height", 60}, {"onClick", {with}}}};
		return document;
	};
	const auto begins = [](Served& served) {
		const auto microphone = std::make_shared<affresco::test::FakeRecogniser>();
		served.screen->setSpeech(microphone);
		served.click(20, 20);
		if(microphone->heard->on) microphone->heard->handlers.started();
		return microphone;
	};
	{
		Served served(listens({{"into", "state.drafts[state.which]"}}));
		CHECK(begins(served)->heard->on);
	}
	for(const auto& [step, place] : {std::pair{json{{"into", "state.drafts[state.which]"}}, "/which"},
	                                 std::pair{json{{"into", "{{state.where}}"}}, "/where"},
	                                 std::pair{json{{"language", "{{state.tongue}}"}}, "/tongue"}}) {
		CAPTURE(place);
		Served served(listens(step));
		CHECK(served.write(change(place, place == std::string("/where") ? "state.copy" : "b")) == "taken");
		CHECK_FALSE(begins(served)->heard->on);
		CHECK(served.refused());
	}
	// The words said over what a device wrote are the person's; those said beside it aren't all theirs
	Served served(listens(json::object()));
	CHECK(served.write(change("/name", "sent.txt")) == "taken");
	const auto microphone = begins(served);
	REQUIRE(microphone->heard->on);
	microphone->heard->handlers.partial("more");
	served.run(1);
	CHECK(served.state()["name"].get<std::string>().contains("more"));
	served.act("save");
	CHECK(served.refused());
	microphone->heard->handlers.finished("more");
	CHECK(served.write(change("/name", "")) == "taken");
	const auto again = begins(served);
	REQUIRE(again->heard->on);
	again->heard->handlers.partial("own.txt");
	served.run(1);
	served.act("save");
	CHECK_FALSE(served.refused());
	CHECK(served.file("own.txt") == "1");
}

TEST_CASE("devices, marks: a key bound by what a device wrote does nothing, one the person bound does") {
	json document = app();
	document["state"]["keys"] = json::array();
	document["state"]["mine"] = {{"keys", "a"}, {"command", "hello"}};
	document["keyBindings"] = "state.keys";
	document["actions"]["hello"] = {{"title", "Hello"}, {"do", document["actions"]["hello"]}};
	document["actions"]["other"] = {{"title", "Other"}, {"do", document["actions"]["other"]}};
	document["actions"]["bindMine"] = {{{"set", "state.keys"}, {"to", {"{{state.mine}}"}}}};
	document["actions"]["bindSent"] = {{{"set", "state.keys"}, {"to", {"{{state.items[0]}}"}}}};
	Served served(document);
	const auto press = [&] {
		for(const auto action : {affresco::Action::Press, affresco::Action::Release})
			served.window->routeKey({affresco::Key::A, 0, action, {}});
		served.run(2);
	};
	CHECK(served.write(change("/items/0", {{"keys", "a"}, {"command", "other"}})) == "taken");
	served.act("bindSent");
	press();
	CHECK(served.state()["ran"] == "");
	served.act("bindMine");
	press();
	CHECK(served.state()["ran"] == "hello");
}

TEST_CASE("devices, marks: what a panel gives of a device's words is a device's, what the person types isn't") {
	json document = app();
	document["state"]["picked"] = "";
	document["state"]["draft"] = "";
	document["root"]["children"] = json::parse(R"json([
		{ "type": "textarea", "id": "field", "width": 200, "height": 40, "bind": "state.draft",
		  "onSubmit": [{ "invoke": "files.write", "with": { "path": "{{event.text}}", "text": "typed" } }] }
	])json");
	document["persist"].push_back("state.draft");
	Served served(document);
	const auto type = [&](const std::string& text) {
		served.click(20, 20);
		for(const char letter : text) served.window->routeChar({static_cast<char32_t>(letter)});
		served.window->routeKey({affresco::Key::Enter, 0, affresco::Action::Press, {}});
		served.run();
	};
	type("a.txt");
	CHECK(served.file("a.txt") == "typed");
	CHECK_FALSE(served.refused());
	CHECK(served.write(change("/draft", "b.tx")) == "taken");
	type("t");
	CHECK(served.refused());
}

TEST_CASE("devices, marks: a program's own names follow a value, and carry who wrote it") {
	const std::string program = R"lisp((defstate items [{:title "Hello" :command "hello"}] "Items.")
(defstate ran "" "What ran.")
(defcommand hello "H." :title "Hello" [] (set "state.ran" "hello"))
(defcommand other "T." :title "Other" [] (set "state.ran" "other"))
(defn command-of [one] (:command one))
(defcommand go "Runs the first." :title "Go" [] (let [one (first state.items) name (command-of one)] (run name)))
(defcommand choose "Runs one." :title "Choose" [] (run (if (= (:title (first state.items)) "Hello") "hello" "other")))
(defscreen main :persist ["state.items"] (column#root)))lisp";
	Home home(affresco::lisp::sourceDocument(program, "app.lisp").dump());
	home.run("go");
	CHECK(home.state()["ran"] == "hello");
	const auto heard = std::make_shared<Wire>();
	auto channel = std::make_unique<End>(heard);
	End* const end = channel.get();
	home.devices->add(std::move(channel), "tablet");
	end->onMessage(json{{"type", "hello"}, {"protocol", 1}, {"mirror", "m"}}.dump());
	REQUIRE(!heard->all.empty());
	INFO("heard: " << heard->all[0].dump().substr(0, 300));
	REQUIRE(heard->all[0].contains("seq"));
	end->onMessage(json{{"type", "write"},
	                    {"n", 1},
	                    {"base", heard->all[0]["seq"]},
	                    {"state", change("/items/0", {{"title", "Hello"}, {"command", "other"}})}}
	                   .dump());
	home.window->render();
	REQUIRE(home.state()["items"][0]["command"] == "other");
	home.run("choose");
	CHECK(home.state()["ran"] == "hello");
	home.run("go");
	CHECK(home.state()["ran"] == "hello");
}

TEST_CASE("devices, marks: they move with a list's items, split where a part is written, and stay bounded") {
	const affresco::format::Rules rules;
	affresco::vcs::Repository repository(rules, json::parse(R"json({ "format": "affrescoui-screen", "version": 2,
	        "state": { "list": ["a", "b", "c"], "whole": {}, "name": "" }, "root": { "type": "panel", "id": "main" } })json"));
	affresco::format::Runtime runtime(repository, "");
	affresco::format::DeviceMarks& marks = runtime.deviceWrites().marks();
	CHECK_FALSE(marks.active());
	marks.mark("/list/1");
	CHECK(marks.parts("/list") == affresco::format::MarkedParts{"/1"});
	marks.moved("/list", 0, 1, false);
	CHECK(marks.parts("/list") == affresco::format::MarkedParts{"/2"});
	marks.moved("/list", 0, 2, true);
	CHECK(marks.parts("/list") == affresco::format::MarkedParts{"/0"});
	const json before = {"a", "b", "c"};
	const json after = {"new", "a", "b", "c"};
	CHECK(marks.wrote("/list", {}));
	marks.changed("/list", &before, &after);
	CHECK(marks.parts("/list") == affresco::format::MarkedParts{"/0"});
	for(std::size_t i = 0; i < affresco::format::DeviceMarks::maxPlaces + 10; ++i)
		marks.mark("/whole/k" + std::to_string(i));
	CHECK(marks.parts("/whole") == affresco::format::MarkedParts{""});
	CHECK(marks.parts("/name").empty());
}

TEST_CASE("devices, marks: a row's own data in an event is a device's when its name is, whoever handles the event") {
	const auto rightClick = [](Served& served) {
		served.window->routeMouseMove({20, 20});
		for(const auto action : {affresco::Action::Press, affresco::Action::Release})
			served.window->routeMouseButton({affresco::MouseButton::Right, action, {}, {20, 20}});
		served.run();
	};
	const json handler = json::parse(R"json([{ "run": "{{event.data.id}}" }])json");
	for(const bool parent : {false, true}) {
		CAPTURE(parent);
		json document = app();
		json tabs = json::parse(R"json({ "type": "tabs", "id": "tabs", "width": 300, "height": 32,
			"tabs": "{{map(state.items, { id: it.command, title: it.title })}}" })json");
		(parent ? document["root"] : tabs)["onContextMenu"] = handler;
		document["root"]["children"] = json::array({tabs});
		Served served(document);
		rightClick(served);
		CHECK(served.state()["ran"] == "hello");
		CHECK(served.write(change("/items/0/command", "other")) == "taken");
		rightClick(served);
		CHECK(served.refused());
		CHECK(served.state()["ran"] == "hello");
	}
}

TEST_CASE("devices, marks: a member named by a device's word is a device's, whoever makes it") {
	json document = app();
	document["state"]["boxes"] = json::object({{"hello", 1}});
	document["state"]["word"] = "hello";
	document["state"]["draft"] = "";
	for(const char* place : {"state.boxes", "state.word"}) document["persist"].push_back(place);
	document["actions"].update(json::parse(R"json({
		"make": [{ "set": "state.boxes[state.word]", "to": 1 }],
		"deep": [{ "set": "state.boxes[state.word].in.it", "to": 1 }],
		"broken": [{ "increment": "state.boxes[state.word].in", "by": "none" }],
		"copyTo": [{ "ask": "What?", "into": "state.boxes[state.word]" }],
		"last": [{ "run": "{{keys(state.boxes)[length(state.boxes) - 1]}}" }],
		"member": [{ "run": "{{state.boxes.hello == 1 ? 'hello' : 'other'}}" }]
	})json"));
	for(const char* how : {"make", "deep", "copyTo"}) {
		CAPTURE(how);
		Served served(document);
		served.act("make"); // the app's own word
		served.act("last");
		CHECK_FALSE(served.refused());
		CHECK(served.state()["ran"] == "hello");
		CHECK(served.write(change("/word", "other")) == "taken");
		served.act("make"); // it only chooses among what is there, or makes what a device named
		served.act("make"); // and again
		served.act(how);
		REQUIRE(served.state()["boxes"].contains("other"));
		static_cast<void>(served.refused());
		served.act("last");
		CHECK(served.refused());
		CHECK(served.state()["ran"] == "hello");
		served.act("member");
		CHECK_FALSE(served.refused());
	}
	Served served(document);
	CHECK(served.write(change("/word", "other")) == "taken");
	served.act("broken");
	static_cast<void>(served.refused());
	if(served.state()["boxes"].contains("other")) {
		served.act("last");
		CHECK(served.refused());
	}
}

TEST_CASE("devices, marks: what a person types into a member a device named keeps its name a device's") {
	json document = app();
	document["state"]["boxes"] = json::object();
	document["state"]["word"] = "";
	for(const char* place : {"state.boxes", "state.word"}) document["persist"].push_back(place);
	document["actions"]["first"] = json::parse(R"json([{ "run": "{{keys(state.boxes)[0]}}" }])json");
	document["root"]["children"] = json::parse(R"json([
		{ "type": "textarea", "id": "field", "width": 200, "height": 40, "bind": "state.boxes[state.word]" }])json");
	Served served(document);
	CHECK(served.write(change("/word", "other")) == "taken");
	served.click(20, 20);
	served.window->routeChar({U'a'});
	served.run();
	REQUIRE(served.state()["boxes"].contains("other"));
	static_cast<void>(served.refused());
	served.act("first");
	CHECK(served.refused());
	CHECK(served.state()["ran"] == "");
}

TEST_CASE("devices, marks: a field renamed for another version of its model stays a device's") {
	json document = app();
	document["actions"]["go"] = json::parse(R"json([{ "run": "{{data.notes[0].command}}" }])json");
	document["models"]["notes"]["seed"] = json::parse(R"json([{ "id": "n1", "command": "hello" }])json");
	Served served(document);
	served.act("go");
	CHECK(served.state()["ran"] == "hello");
	CHECK(served.write(json::array(),
	                   json::array({{{"collection", "notes"}, {"id", "n1"}, {"fields", {{"command", "other"}}}}})) ==
	      "taken");
	served.close();
	json& notes = document["models"]["notes"];
	notes = json::parse(R"json({ "version": 2, "fields": { "title": { "type": "string" }, "name": { "type": "string" },
		"does": { "type": "string" } }, "migrations": [{ "from": 1, "to": 2, "steps": [{ "rename": "command", "to": "does" }] }] })json");
	document["actions"]["go"] = json::parse(R"json([{ "run": "{{data.notes[0].does}}" }])json");
	std::ofstream(served.folder / "board.screen.json") << document.dump();
	served.start();
	served.act("go");
	CHECK(served.refused());
	CHECK(served.state()["ran"] == "hello");
}

TEST_CASE("devices, marks: a list of records a device wrote is content as text too, and an import of it a device's") {
	json document = app();
	document["models"]["copies"] = document["models"]["notes"];
	document["state"]["text"] = "";
	document["actions"].update(json::parse(R"json({
		"out": [{ "set": "state.text", "to": "{{'command\\n' + data.notes[0].command}}" }],
		"in": [{ "importCsv": "copies", "text": "{{state.text}}" }],
		"go": [{ "run": "{{data.copies[0].command}}" }]
	})json"));
	Served served(document);
	CHECK(served.write(json::array(),
	                   json::array({{{"collection", "notes"},
	                                 {"id", "n1"},
	                                 {"fields", {{"title", "t"}, {"name", "n"}, {"command", "other"}}}}})) == "taken");
	served.act("out");
	served.act("in");
	INFO(served.logged);
	REQUIRE(served.screen->data().size("copies") == 1);
	static_cast<void>(served.refused());
	served.act("go");
	CHECK(served.refused());
	CHECK(served.state()["ran"] == "");
}

TEST_CASE("devices, marks: in a program the key of a member a device added is a device's however it is taken out") {
	for(const std::string taken : {
	        "(first (keys state.boxes))",
	        "(first (first state.boxes))",
	        "(ffirst state.boxes)",
	        "(key (first state.boxes))",
	        "(let [[[k v]] (seq state.boxes)] k)",
	        "(reduce-kv (fn [found k v] k) nil state.boxes)",
	        "(first (for [[k v] state.boxes] k))",
	        "(first (map first state.boxes))",
	        "(nth (nth (vec state.boxes) 0) 0)",
	        "(first (last state.boxes))",
	        "(first (first (sort state.boxes)))",
	        "(first (first (sort-by first state.boxes)))",
	        "(first (keys (into {} state.boxes)))",
	        "(first (keys (merge {} state.boxes)))",
	        "(first (keys (update-vals state.boxes (fn [v] 1))))",
	        "(first (keys (zipmap (keys state.boxes) [1])))",
	        "(first (keys (group-by first state.boxes)))",
	        "(first (keys (frequencies (keys state.boxes))))",
	        "(first (keys (select-keys state.boxes (keys state.boxes))))",
	        "(first (first (into [] state.boxes)))",
	        "(first (vals (clojure.set/map-invert {\"x\" (first (keys state.boxes))})))",
	        "(first (keys (assoc {} (first (keys state.boxes)) 1)))",
	        "(first (into #{} (keys state.boxes)))",
	    }) {
		CAPTURE(taken);
		Served served(affresco::lisp::sourceDocument(std::string(R"lisp((defstate boxes {} "Boxes.")
(defstate ran "" "What ran.")
(defcommand hello "H." :title "Hello" [] (set "state.ran" "hello"))
(defcommand other "T." :title "Other" [] (set "state.ran" "other"))
(defcommand go "Runs one." :title "Go" [] (run )lisp") + taken +
		                                                 R"lisp())
(defscreen main :persist ["state.boxes"] (column#root)))lisp",
		                                             "app.lisp"));
		CHECK(served.write(change("/boxes/other", 1)) == "taken");
		static_cast<void>(served.refused());
		served.act("go");
		INFO(served.logged);
		CHECK(served.state()["ran"] == "");
		CHECK(served.refused());
	}
}

TEST_CASE("devices, marks: a file's proposal isn't made in a name a device wrote") {
	Served served(affresco::lisp::sourceDocument(R"lisp((defstate word "mine" "A word.")
(defcommand load "Proposes." :title "Load" [] (propose "(defstate extra 1 \"Extra.\")" :as state.word))
(defscreen main :persist ["state.word"] (column#root)))lisp",
	                                             "app.lisp"));
	served.act("load");
	CHECK_FALSE(served.refused());
	REQUIRE(served.screen->proposals().size() == 1);
	CHECK(served.screen->proposals()[0].author == "plugin:mine");
	CHECK(served.write(change("/word", "bank")) == "taken");
	served.act("load");
	CHECK(served.refused());
	CHECK(served.screen->proposals().size() == 1);
}

TEST_CASE("devices, marks: a device's change of the app, once accepted, is the app's") {
	json document = app();
	document["actions"]["go"] = json::parse(R"json([{ "run": "{{state.sent}}" }])json");
	document["actions"]["go2"] = json::parse(R"json([{ "run": "{{state.fresh}}" }])json");
	document["state"]["sent"] = "hello";
	document["state"]["fresh"] = "hello";
	document["persist"].push_back("state.sent");
	Served served(document);
	CHECK(served.write(change("/sent", "other")) == "taken");
	served.act("go");
	CHECK(served.refused());
	served.say(
	    {{"type", "change"},
		 {"n", 1},
		 {"head", served.heard->all[0]["head"]},
		 {"revision",
		  {{"message", "Another start"},
		   {"patch", json::parse(R"json([{ "op": "replace", "path": "/state/fresh", "value": "other" }])json")}}}});
	REQUIRE(served.screen->proposals().size() == 1);
	CHECK(served.state()["ran"] == "");
	const auto proposal = served.screen->proposals()[0];
	REQUIRE_FALSE(served.screen->versions().accept(proposal.id, {"user", proposal.head, false}).has_value());
	served.run(2);
	static_cast<void>(served.refused());
	served.act("go2"); // the person read it and said yes
	CHECK_FALSE(served.refused());
	CHECK(served.state()["ran"] == "other");
	served.act("go"); // what the state holds stays whose it was
	CHECK(served.refused());
}
