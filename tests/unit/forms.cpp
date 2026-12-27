/// @file
/// Forms: other roots of the same screen ("forms"). The first form whose "when" holds is shown in place of the root,
/// else the root; a pin (the `form` step, Screen::setForm()) wins. A switch keeps the state and the focus by id, and
/// never changes the document. Ids are unique per form; reserved names and the bounds are refused; `defform` builds
/// the same section in Lisp.

#include "Checker.hpp"
#include "Headless.hpp"
#include "HistoryFiles.hpp" // TemporaryFolder

#include <affresco/affresco.hpp>
#include <affresco/lisp/Document.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <format>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// NOLINTBEGIN(bugprone-unchecked-optional-access): REQUIRE checks each optional first, and a missed one
// fails the test rather than reading an empty value

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// A screen with a root and a "mini" form for narrow windows, sharing the "shared" button and the state.
/// Generated test data only.
/// @return The document.
json formsScreen() {
	return json::parse(R"json({
	"format": "affrescoui-screen", "version": 2,
	"state": { "count": 0, "seen": "" },
	"actions": {
		"add": [{ "increment": "state.count" }],
		"see": [{ "set": "state.seen", "to": "{{form}}" }],
		"pinFull": [{ "form": "full" }],
		"pinMini": [{ "form": "mini" }],
		"unpin": [{ "form": "auto" }],
		"pinNothing": [{ "form": "nothing" }]
	},
	"root": { "type": "column", "children": [
		{ "type": "label", "id": "fullOnly", "text": "Full {{state.count}}", "height": 20 },
		{ "type": "label", "id": "shared", "text": "Add", "onClick": "add", "height": 24 }
	] },
	"forms": {
		"mini": { "when": "{{window.width <= 380}}", "note": "A narrow window", "node": { "type": "row", "children": [
			{ "type": "label", "id": "shared", "text": "+", "onClick": "add", "height": 24 },
			{ "type": "label", "id": "miniOnly", "text": "{{state.count}}", "height": 20 }
		] } },
		"tile": { "node": { "type": "label", "id": "tileOnly", "text": "{{state.count}}" } }
	}
})json");
}

/// A screen on a headless window, counting onFormChanged.
struct Shown {
	ManualClock clock;                                                                ///< The window's time.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(480, 480, clock); ///< Outlives the screen.
	affresco::Screen screen;                                                          ///< The screen.
	std::vector<std::string> errors;                                                  ///< What it reported.
	int changes = 0;                                                                  ///< onFormChanged's calls.

	/// Builds a screen.
	/// @param made The screen, loaded.
	explicit Shown(affresco::Screen made) : screen(std::move(made)) {
		screen.onError([this](const std::string& message) { errors.push_back(message); });
		screen.onFormChanged([this] { ++changes; });
		screen.build(*window);
		settle();
	}

	/// Lets what an event deferred happen, and draws.
	void settle() {
		for(int i = 0; i < 3; ++i) {
			clock.advance(20.0);
			window->runDeferredTasks();
			window->render();
		}
	}

	/// Gives the window another size, as the OS does, and settles.
	/// @param width Its width.
	void resize(int width) {
		window->setSize(width, 480);
		settle();
	}

	/// Runs one of the screen's actions from the root, and settles.
	/// @param name The action.
	void run(std::string_view name) {
		screen.runAction(name, window->root());
		settle();
	}

	/// A key of the state.
	/// @param key The key.
	/// @return Its value.
	[[nodiscard]] json state(const std::string& key) const { return json::parse(screen.stateJson())[key]; }
};

/// Tells whether a document can't be loaded.
/// @param document It.
/// @return true if Screen::fromString() refuses it.
bool refused(const json& document) {
	try {
		static_cast<void>(affresco::Screen::fromString(document.dump()));
	} catch(const affresco::ScreenError&) {
		return true;
	}
	return false;
}

} // namespace

TEST_CASE("forms: listed, and the first whose \"when\" holds replaces the root on a resize, the state kept") {
	Shown shown(affresco::Screen::fromString(formsScreen().dump()));
	const std::string document = shown.screen.documentJson();
	const std::vector<affresco::format::FormInfo> forms = shown.screen.forms();
	REQUIRE(forms.size() == 2u);
	CHECK(forms[0].name == "mini");
	CHECK(forms[0].when == "{{window.width <= 380}}");
	CHECK(forms[0].note == "A narrow window");
	CHECK(forms[1].name == "tile");
	CHECK(forms[1].when.empty());
	CHECK(shown.screen.form() == "full");
	CHECK(shown.screen.find("fullOnly"));
	CHECK_FALSE(shown.screen.find("miniOnly"));

	shown.run("add");
	REQUIRE(shown.screen.find("shared"));
	shown.window->setFocus(shown.screen.find("shared"));
	shown.resize(360);
	CHECK(shown.screen.form() == "mini");
	CHECK(shown.changes == 1);
	CHECK_FALSE(shown.screen.find("fullOnly"));
	REQUIRE(shown.screen.find("miniOnly"));
	CHECK(shown.state("count") == 1); // the state is the same
	REQUIRE(shown.window->focusedPanel());
	CHECK(shown.window->focusedPanel()->id() == "shared"); // the focus follows the id
	shown.run("see");
	CHECK(shown.state("seen") == "mini");
	CHECK(shown.screen.documentJson() == document); // a view, never a change of the document

	shown.resize(400);
	CHECK(shown.screen.form() == "full");
	CHECK(shown.changes == 2);
	CHECK(shown.screen.find("fullOnly"));
	shown.run("see");
	CHECK(shown.state("seen") == "full");
	shown.resize(420); // nothing the "when" reads changes the form
	CHECK(shown.changes == 2);
	CHECK(shown.errors.empty());
}

TEST_CASE("forms: the form step pins a form whatever the size, \"auto\" unpins, and an unknown name is refused") {
	Shown shown(affresco::Screen::fromString(formsScreen().dump()));
	shown.run("pinMini");
	CHECK(shown.screen.form() == "mini");
	shown.resize(360);
	shown.run("pinFull");
	CHECK(shown.screen.form() == "full"); // the pin wins over "when"
	CHECK(shown.screen.find("fullOnly"));
	shown.run("unpin");
	CHECK(shown.screen.form() == "mini");
	CHECK(shown.errors.empty());

	CHECK(shown.screen.setForm("tile")); // a form with no "when": shown only when chosen
	shown.settle();
	CHECK(shown.screen.form() == "tile");
	CHECK(shown.screen.find("tileOnly"));
	CHECK_FALSE(shown.screen.setForm("nothing"));
	CHECK(shown.screen.form() == "tile");
	shown.run("pinNothing");
	CHECK(shown.screen.form() == "tile");
	CHECK_FALSE(shown.errors.empty());

	// A revision that removes the form pinned shows the root again
	REQUIRE(shown.screen.applyRevision(R"({"remove": ["/forms/tile"]})"));
	shown.settle();
	CHECK(shown.screen.form() == "mini");
	REQUIRE(shown.screen.applyRevision(R"({"remove": ["/forms"]})"));
	shown.settle();
	CHECK(shown.screen.form() == "full");
	CHECK(shown.screen.find("fullOnly"));
}

TEST_CASE("forms: a document without forms costs nothing and shows the root") {
	json document = formsScreen();
	document.erase("forms");
	Shown shown(affresco::Screen::fromString(document.dump()));
	shown.resize(360);
	CHECK(shown.screen.form() == "full");
	CHECK(shown.screen.forms().empty());
	CHECK(shown.changes == 0);
	shown.run("see");
	CHECK(shown.state("seen") == "full");
}

TEST_CASE("forms: the form step leaves every other step to its own group, with forms and without") {
	for(const bool withForms : {true, false}) {
		CAPTURE(withForms);
		json document = formsScreen();
		if(!withForms) document.erase("forms");
		document["actions"]["plain"] =
		    json::parse(R"([{ "note": "steps of other groups" }, { "log": "plain" }, { "increment": "state.count" }])");
		Shown shown(affresco::Screen::fromString(document.dump()));
		shown.run("plain");
		CHECK(shown.state("count") == 1);
		CHECK(shown.errors.empty());
	}
}

TEST_CASE("forms: a collection of the form shown is named where the form writes it, so a lens lands there") {
	json document = formsScreen();
	document["state"]["items"] = json::parse(R"([{ "name": "One" }, { "name": "Two" }])");
	const json rows = json::parse(R"({ "id": "rows", "repeat": { "for": "item", "in": "state.items" },
	    "children": [{ "id": "rowName", "type": "label", "text": "{{item.name}}", "height": 20 }] })");
	document["root"]["children"].push_back(rows);
	document["forms"]["tile"]["node"] = {{"id", "tileRoot"}, {"children", json::array({rows})}};
	Shown shown(affresco::Screen::fromString(document.dump()));
	const auto addresses = [&] {
		std::vector<std::string> found;
		for(const affresco::format::Collection& collection : shown.screen.collections())
			found.push_back(collection.address);
		return found;
	};
	const auto anyStarts = [](const std::vector<std::string>& found, std::string_view start) {
		return std::ranges::any_of(found, [&](const std::string& address) { return address.starts_with(start); });
	};
	CHECK(anyStarts(addresses(), "/root/"));
	REQUIRE(shown.screen.setForm("tile"));
	shown.settle();
	REQUIRE(shown.screen.form() == "tile");
	const std::vector<std::string> inForm = addresses();
	INFO(inForm.size());
	CHECK(anyStarts(inForm, "/forms/tile/node/"));
	CHECK_FALSE(anyStarts(inForm, "/root/"));
	CHECK(shown.errors.empty());
}

TEST_CASE("forms: reserved names, the bounds and malformed forms are refused") {
	CHECK_FALSE(refused(formsScreen()));
	for(const char* name : {"full", "auto", "1st", "-a", "a b", ""}) {
		json document = formsScreen();
		document["forms"][name] = document["forms"]["tile"];
		CHECK_MESSAGE(refused(document), name);
	}
	json kebab = formsScreen();
	kebab["forms"]["mini-player"] = kebab["forms"]["tile"];
	CHECK_FALSE(refused(kebab)); // as Lisp names are
	json longName = formsScreen();
	longName["forms"][std::string(64, 'a')] = longName["forms"]["tile"];
	CHECK_FALSE(refused(longName));
	longName["forms"][std::string(65, 'a')] = longName["forms"]["tile"];
	CHECK(refused(longName));

	json many = formsScreen();
	for(int i = 0; i < 14; ++i) many["forms"][std::format("f{}", i)] = json{{"node", {{"type", "label"}}}};
	CHECK_FALSE(refused(many)); // sixteen
	many["forms"]["f14"] = json{{"node", {{"type", "label"}}}};
	CHECK(refused(many));

	json noNode = formsScreen();
	noNode["forms"]["tile"].erase("node");
	CHECK(refused(noNode));
	json unknownKey = formsScreen();
	unknownKey["forms"]["tile"]["state"] = json::object(); // a form is a view: it has no state of its own
	CHECK(refused(unknownKey));
	json notText = formsScreen();
	notText["forms"]["mini"]["when"] = true;
	CHECK(refused(notText));
}

TEST_CASE("forms: ids are unique per form, and the checker reads the forms' nodes") {
	const json document = formsScreen(); // "shared" once in the root and once in mini
	CHECK(affresco::format::duplicateIdFindings(document).empty());
	const auto findings = affresco::format::check(document, document["state"]);
	REQUIRE(findings);
	CHECK(findings->empty());

	json twice = formsScreen();
	twice["forms"]["mini"]["node"]["children"].push_back({{"type", "label"}, {"id", "miniOnly"}});
	CHECK(affresco::format::duplicateIdFindings(twice).size() == 1u);

	json typo = formsScreen();
	typo["forms"]["mini"]["node"]["children"][1]["text"] = "{{state.cuont}}";
	const auto typoFindings = affresco::format::check(typo, typo["state"]);
	REQUIRE(typoFindings);
	REQUIRE(typoFindings->size() == 1u);
	CHECK(typoFindings->front().place.starts_with("forms.mini.node"));
}

TEST_CASE("forms: a Lisp program's forms are listed, pinned and chosen by the form step") {
	const affresco::test::TemporaryFolder folder;
	const std::filesystem::path path = folder.path() / "index.screen.lisp";
	std::ofstream(path) << R"((ns forms.index)

(defscreen main "Full."
  (column
    (label#fullOnly :text "Full" :height 20)))

(defform mini "A narrow window"
  :when (<= window.width 380)
  (row
    (label#miniOnly :text "Mini" :height 20)))

(defn pin-mini "Shows the mini form whatever the size." []
  (form "mini"))

(defn unpin "Lets the size choose again." []
  (form "auto"))
)";
	Shown shown(affresco::Screen::fromFile(path, folder.path(), affresco::Screen::History::InMemory));
	REQUIRE(shown.screen.forms().size() == 1);
	CHECK(shown.screen.forms()[0].name == "mini");
	CHECK(shown.screen.form() == "full");
	CHECK(shown.screen.setForm("mini"));
	shown.settle();
	CHECK(shown.screen.form() == "mini");
	CHECK(shown.screen.setForm("auto"));
	shown.settle();
	CHECK(shown.screen.form() == "full");
	shown.run("pin-mini");
	CHECK(shown.screen.form() == "mini");
	CHECK(shown.screen.find("miniOnly"));
	shown.run("unpin");
	CHECK(shown.screen.form() == "full");
	CHECK(shown.errors.empty());
}

TEST_CASE("forms: defform builds the section in Lisp, and the screen switches as the JSON one does") {
	constexpr std::string_view program = R"((ns forms.index)

(defstate count 0)

(defscreen main "Full."
  (column
    (label#fullOnly :text "Full" :height 20)))

(defform mini "A narrow window"
  :when (<= window.width 380)
  (row
    (label#miniOnly :text ~state.count :height 20)))

(defform tile
  (label#tileOnly :text "Tile"))
)";
	const json document = affresco::lisp::buildDocument(affresco::lisp::readDocument(program, "index.screen.lisp"));
	REQUIRE(document.contains("forms"));
	const json& mini = document["forms"]["mini"];
	CHECK(mini["note"] == "A narrow window");
	REQUIRE(mini["when"].is_string());
	CHECK(mini["when"].get<std::string>().find("window.width") != std::string::npos);
	CHECK(mini["node"]["type"] == "row");
	CHECK_FALSE(document["forms"]["tile"].contains("when"));
	CHECK_FALSE(document["forms"]["tile"].contains("note"));

	const json always = affresco::lisp::buildDocument(
	    affresco::lisp::readDocument("(ns forms.index)\n(defscreen main (label :text \"Full\"))\n(defform always-on "
		                             ":when true (label :text \"On\"))",
		                             "index.screen.lisp"));
	CHECK(always["forms"]["always-on"]["when"].is_string()); // a boolean is a binding as any value
	CHECK_FALSE(refused(always));

	Shown shown(affresco::Screen::fromString(document.dump()));
	CHECK(shown.screen.form() == "full");
	shown.resize(360);
	CHECK(shown.screen.form() == "mini");
	CHECK(shown.screen.find("miniOnly"));
	CHECK(shown.errors.empty());
}

namespace {

/// Which of the parts with an id the focused one is, in the order of the tree; -1 if none of them has the focus.
/// @param shown The screen.
/// @param id The id its copies share.
/// @return Its place among them.
int focusedCopy(Shown& shown, std::string_view id) {
	int seen = 0;
	int found = -1;
	const auto walk = [&](const auto& self, affresco::Panel& panel) -> void {
		if(panel.id() == id) {
			if(panel.hasFocus()) found = seen;
			++seen;
		}
		for(const std::unique_ptr<affresco::Panel>& child : panel.children()) self(self, *child);
	};
	walk(walk, shown.window->root());
	return found;
}

} // namespace

TEST_CASE("forms: a repeat's copy keeps the focus across a switch, through a form without it, not its first copy") {
	Shown shown(affresco::Screen::fromString(R"json({
	"format": "affrescoui-screen", "version": 2,
	"state": { "items": ["a", "b", "c"] },
	"actions": { "pinTile": [{ "form": "tile" }], "unpin": [{ "form": "auto" }] },
	"root": { "type": "column", "children": [
		{ "type": "label", "id": "item", "repeat": { "for": "it", "in": "state.items" }, "text": "{{it}}", "height": 20 }
	] },
	"forms": {
		"mini": { "when": "{{window.width <= 380}}", "node": { "type": "row", "children": [
			{ "type": "label", "id": "item", "repeat": { "for": "it", "in": "state.items" }, "text": "{{it}}", "width": 40 }
		] } },
		"tile": { "node": { "type": "label", "id": "tileOnly", "text": "Tile" } }
	}
})json"));
	affresco::Panel* second = nullptr;
	int seen = 0;
	for(const std::unique_ptr<affresco::Panel>& child : shown.window->root().children())
		if(child->id() == "item" && seen++ == 1) second = child.get();
	REQUIRE(second);
	shown.window->setFocus(second);
	REQUIRE(focusedCopy(shown, "item") == 1);
	shown.resize(360);
	REQUIRE(shown.screen.form() == "mini");
	CHECK(focusedCopy(shown, "item") == 1); // the second copy, as before; not the first of the id
	shown.run("pinTile");
	REQUIRE(shown.screen.form() == "tile");
	CHECK(focusedCopy(shown, "item") == -1);
	shown.run("unpin");
	REQUIRE(shown.screen.form() == "mini");
	CHECK(focusedCopy(shown, "item") == 1); // and back, through a form without it
	CHECK(shown.errors.empty());
}

TEST_CASE("forms: a \"when\" that reads a computed value follows what that value reads, through others") {
	json document = formsScreen();
	document["computed"] = {{"narrow", "{{window.width <= 380}}"}, {"mini", "{{computed.narrow && state.count < 1}}"}};
	document["forms"]["mini"]["when"] = "{{computed.mini}}";
	Shown shown(affresco::Screen::fromString(document.dump()));
	CHECK(shown.screen.form() == "full");
	shown.resize(360);
	CHECK(shown.screen.form() == "mini");
	shown.resize(480);
	CHECK(shown.screen.form() == "full");
	shown.resize(360);
	CHECK(shown.screen.form() == "mini");
	shown.run("add");
	CHECK(shown.screen.form() == "full");
	CHECK(shown.changes == 4);
	CHECK(shown.errors.empty());
}

// NOLINTEND(bugprone-unchecked-optional-access)
