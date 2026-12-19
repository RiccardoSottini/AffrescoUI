/// @file
/// Forms across the modules: a document's "forms" read by the format, chosen by the screen on a headless window,
/// changed by revisions through version control and written in either notation. Revisions add, change and remove
/// forms while one is shown; a document whose forms break the rules (a reserved name, too many, a name too long, a
/// form without a node) is refused whole, and a revision that would make one is refused with nothing changed; the
/// choice is the same for a width however often it is made; and the rendering check's shelf screen, in JSON and in
/// Lisp, lists the same forms and draws the same panels in each.

#include "Headless.hpp"
#include "MorphTwins.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

using affresco::json;

namespace {

/// The rendering check's screens, where the shelf is written in both notations.
/// @return Their folder.
std::filesystem::path renderScreens() {
	return std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / ".." / "tests" / "render" / "screens";
}

/// A small screen with two forms: `narrow` (400 wide at most) and `focus` (only when chosen).
/// @return Its document.
json formedDocument() {
	return json::parse(R"({
		"format": "affrescoui-screen", "version": 2,
		"window": { "width": 800, "height": 300, "minWidth": 100, "minHeight": 100 },
		"state": { "count": 0 },
		"actions": { "more": [ { "set": "state.count", "to": "{{state.count + 1}}" } ],
		             "focus": [ { "form": "focus" } ], "auto": [ { "form": "auto" } ] },
		"root": { "id": "root", "type": "row", "children": [
			{ "id": "title", "type": "label", "width": 200, "height": 24, "text": "{{form}} {{state.count}}" },
			{ "id": "more", "type": "label", "width": 80, "height": 24, "text": "More", "onClick": "more" } ] },
		"forms": {
			"narrow": { "when": "{{window.width <= 400}}", "note": "One column",
			            "node": { "id": "root", "type": "column", "children": [
			                { "id": "title", "type": "label", "width": 200, "height": 24, "text": "{{form}} {{state.count}}" },
			                { "id": "more", "type": "label", "width": 80, "height": 24, "text": "More", "onClick": "more" } ] } },
			"focus": { "node": { "id": "root", "type": "column", "children": [
			               { "id": "title", "type": "label", "width": 200, "height": 24, "text": "{{form}}" } ] } }
		}
	})");
}

/// A screen on a headless window, Morph off.
struct Shown {
	affresco::detail::ManualClock clock{}; ///< The window's time.
	std::unique_ptr<affresco::Window> window =
	    affresco::detail::createHeadlessWindow(800, 300, clock); ///< Its window; outlives the screen.
	affresco::Screen screen;                                     ///< The screen.

	/// Builds a screen on the window.
	/// @param loaded The screen, loaded and not yet built.
	explicit Shown(affresco::Screen loaded) : screen(std::move(loaded)) {
		window->morph().setEnabled(false);
		screen.build(*window);
		settle();
	}

	/// Runs what is queued and draws a frame, so a change of size or form is shown.
	void settle() const {
		window->runDeferredTasks();
		window->render();
	}

	/// Sets the window's width and shows it.
	/// @param width The width.
	void widen(int width) const {
		window->setSize(width, window->height());
		settle();
	}

	/// Applies a revision from an agent and shows it.
	/// @param revision The revision.
	/// @return Whether it was applied.
	bool revise(const json& revision) {
		std::string error;
		const bool applied = screen.applyRevision(revision.dump(), &error);
		if(!applied) MESSAGE("refused: ", error);
		settle();
		return applied;
	}
};

/// A revision of JSON Patch operations, by an agent.
/// @param patch The operations.
/// @return The revision.
json revisionOf(json patch) { return {{"author", "agent"}, {"message", "forms"}, {"patch", std::move(patch)}}; }

/// Whether a document loads.
/// @param document The document.
/// @return Whether Screen::fromString() takes it.
bool loads(const json& document) {
	try {
		const affresco::Screen screen = affresco::Screen::fromString(document.dump());
		return true;
	} catch(const affresco::ScreenError&) {
		return false;
	}
}

} // namespace

TEST_CASE("forms across modules: chosen by width, pinned and unpinned, and the same choice every time") {
	Shown shown(affresco::Screen::fromString(formedDocument().dump()));
	REQUIRE(shown.screen.forms().size() == 2u);
	CHECK(shown.screen.forms()[0].name == "narrow");
	CHECK(shown.screen.forms()[0].when == "{{window.width <= 400}}");
	CHECK(shown.screen.forms()[0].note == "One column");
	CHECK(shown.screen.forms()[1].when.empty());
	CHECK(shown.screen.form() == "full");
	shown.widen(400);
	CHECK(shown.screen.form() == "narrow");
	const std::string narrowPanels = affresco::test::panelsOf(*shown.window);
	for(int again = 0; again < 3; ++again) { // the same width, the same form and the same panels
		shown.widen(401);
		CHECK(shown.screen.form() == "full");
		shown.widen(400);
		CHECK(shown.screen.form() == "narrow");
		CHECK(affresco::test::panelsOf(*shown.window) == narrowPanels);
	}
	CHECK(shown.screen.setForm("focus"));
	shown.settle();
	CHECK(shown.screen.form() == "focus");
	shown.widen(800); // a pinned form stays whatever the width
	CHECK(shown.screen.form() == "focus");
	CHECK_FALSE(shown.screen.setForm("nowhere"));
	shown.widen(300); // the pin a refused name leaves in place
	CHECK(shown.screen.form() == "focus");
	CHECK(shown.screen.setForm("full"));
	shown.settle();
	CHECK(shown.screen.form() == "full");
	CHECK(shown.screen.setForm("auto"));
	shown.widen(300);
	CHECK(shown.screen.form() == "narrow");
	shown.widen(800); // unpinned: the width chooses again
	CHECK(shown.screen.form() == "full");
}

TEST_CASE("forms across modules: revisions add, change and remove forms while one is shown") {
	Shown shown(affresco::Screen::fromString(formedDocument().dump()));
	const std::size_t commits = shown.screen.log().size();
	shown.widen(300);
	REQUIRE(shown.screen.form() == "narrow");

	// A form added is tried after those written before it; once they go, it wins where its `when` holds.
	json tiny = formedDocument()["forms"]["narrow"];
	tiny["when"] = "{{window.width <= 350}}";
	CHECK(shown.revise(revisionOf({{{"op", "add"}, {"path", "/forms/tiny"}, {"value", tiny}}})));
	REQUIRE(shown.screen.forms().size() == 3u);
	CHECK(shown.screen.form() == "narrow"); // written first, tried first
	CHECK(shown.revise(revisionOf({{{"op", "remove"}, {"path", "/forms/narrow"}}})));
	CHECK(shown.screen.form() == "tiny");

	// A form's `when` changed: the choice follows at once.
	CHECK(shown.revise(
	    revisionOf({{{"op", "replace"}, {"path", "/forms/tiny/when"}, {"value", "{{window.width <= 200}}"}}})));
	CHECK(shown.screen.form() == "full");

	// The form shown removed while pinned: the screen falls back to the choice by width.
	CHECK(shown.screen.setForm("focus"));
	shown.settle();
	REQUIRE(shown.screen.form() == "focus");
	CHECK(shown.revise(revisionOf({{{"op", "remove"}, {"path", "/forms/focus"}}})));
	CHECK(shown.screen.form() != "focus");
	CHECK(shown.screen.setForm("auto"));

	// Every form removed: "full", and the history has each revision.
	CHECK(shown.revise(revisionOf({{{"op", "remove"}, {"path", "/forms"}}})));
	CHECK(shown.screen.forms().empty());
	CHECK(shown.screen.form() == "full");
	CHECK(shown.screen.log().size() == commits + 5u);
}

TEST_CASE("forms across modules: forms that break the rules are refused, in a document and in a revision") {
	CHECK(loads(formedDocument()));
	json noForms = formedDocument();
	noForms.erase("forms");
	CHECK(loads(noForms));

	const json node = formedDocument()["forms"]["focus"]["node"];
	json reservedFull = formedDocument();
	reservedFull["forms"]["full"] = {{"node", node}};
	CHECK_FALSE(loads(reservedFull));
	json reservedAuto = formedDocument();
	reservedAuto["forms"]["auto"] = {{"node", node}};
	CHECK_FALSE(loads(reservedAuto));
	json tooMany = formedDocument();
	for(int index = 0; index < 15; ++index) tooMany["forms"]["extra" + std::to_string(index)] = {{"node", node}};
	REQUIRE(tooMany["forms"].size() == 17u);
	CHECK_FALSE(loads(tooMany));
	json longName = formedDocument();
	longName["forms"][std::string(65, 'f')] = {{"node", node}};
	CHECK_FALSE(loads(longName));
	json noNode = formedDocument();
	noNode["forms"]["bare"] = {{"when", "{{window.width <= 100}}"}};
	CHECK_FALSE(loads(noNode));

	Shown shown(affresco::Screen::fromString(formedDocument().dump()));
	const std::string document = shown.screen.documentJson();
	const std::size_t commits = shown.screen.log().size();
	CHECK_FALSE(shown.revise(revisionOf({{{"op", "add"}, {"path", "/forms/auto"}, {"value", {{"node", node}}}}})));
	CHECK_FALSE(shown.revise(revisionOf({{{"op", "remove"}, {"path", "/forms/focus/node"}}})));
	CHECK(shown.screen.documentJson() == document); // on error nothing changes
	CHECK(shown.screen.log().size() == commits);
	CHECK(shown.screen.forms().size() == 2u);
}

TEST_CASE("forms across modules: the shelf in JSON and in Lisp lists the same forms and draws the same panels") {
	Shown written(affresco::Screen::fromFile(renderScreens() / "forms-shelf.screen.json"));
	Shown lisp(affresco::Screen::fromFile(renderScreens() / "forms-shelf.screen.lisp"));
	REQUIRE(written.screen.forms().size() == 1u);
	REQUIRE(lisp.screen.forms().size() == 1u);
	CHECK(lisp.screen.forms()[0].name == written.screen.forms()[0].name);
	CHECK(lisp.screen.forms()[0].note == written.screen.forms()[0].note);
	for(const int width : {720, 480, 360, 481}) {
		CAPTURE(width);
		written.widen(width);
		lisp.widen(width);
		CHECK(written.screen.form() == (width <= 480 ? "compact" : "full"));
		CHECK(lisp.screen.form() == written.screen.form());
		CHECK(affresco::test::panelsOf(*lisp.window) == affresco::test::panelsOf(*written.window));
	}
}
