/// @file
/// Tests that need a window: pictures of a screen for peers ("render"), of main and of a proposal, drawn
/// without changing what the person sees.
///
/// Built into affrescoui_window_tests: drawing needs an OpenGL context, so a display or Xvfb. The windows are never
/// shown.

#include "Helpers.hpp"

#include <affresco/affresco.hpp>

#include <GLFW/glfw3.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <string>

using affresco::json;
using affresco::test::MemoryChannel;

namespace {

/// A screen with a white board the agent may only propose changes to, and a studio that reviews.
constexpr const char* boardScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"window": { "title": "pictures", "width": 120, "height": 80 },
	"state": { "count": 0 },
	"permissions": { "allow": ["studio"], "ask": ["agent(#board)"], "reviewers": ["studio"] },
	"root": { "type": "panel", "id": "main", "color": "#202020", "children": [
		{ "type": "panel", "id": "board", "color": "#ffffff", "width": "50%", "height": "50%" }
	] }
})json";

/// A list of tasks of the state, which the agent may only propose changes to. Generated test data only.
constexpr const char* tasksScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"window": { "title": "pictures", "width": 240, "height": 120 },
	"state": { "tasks": [{ "id": "t1", "title": "One", "done": false }, { "id": "t2", "title": "Two", "done": true }] },
	"permissions": { "allow": ["studio"], "ask": ["agent"], "reviewers": ["studio"] },
	"root": { "type": "panel", "id": "main", "color": "#202020", "children": [
		{ "type": "column", "id": "tasks", "width": 200, "height": 100, "children": [
			{ "type": "label", "id": "task", "repeat": { "for": "task", "in": "state.tasks", "key": "id" },
			  "text": "{{task.title}}", "height": 20, "width": 200, "color": "#ffffff" }] }
	] }
})json";

/// The tasks' collection in tasksScreen.
constexpr const char* tasksAddress = "/root/children/0/children/0";

/// A screen whose form "wide" shows when the window is 200 units wide or more (a blue panel in place of the root),
/// and whose form "tile" (green) shows only when chosen.
constexpr const char* formsScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"window": { "title": "forms", "width": 120, "height": 80 },
	"forms": {
		"wide": { "when": "{{window.width >= 200}}", "node": { "type": "panel", "id": "main", "color": "#2040ff" } },
		"tile": { "node": { "type": "panel", "id": "main", "color": "#20ff40" } }
	},
	"root": { "type": "panel", "id": "main", "color": "#202020" }
})json";

/// Sends a message from a peer and returns the answer carrying its id.
/// @param channel The peer's channel.
/// @param message The message, with an "id".
/// @return The answer.
json ask(MemoryChannel& channel, const json& message) {
	channel.sent.clear();
	channel.receive(message.dump());
	const auto answer =
	    std::ranges::find(channel.sent, message["id"], [](const json& m) { return m.value("id", json()); });
	REQUIRE(answer != channel.sent.end());
	return *answer;
}

/// Whether any message of a type was sent.
/// @param channel The channel.
/// @param type The type.
bool sentAny(const MemoryChannel& channel, const std::string& type) {
	return std::ranges::any_of(channel.sent, [&](const json& m) { return m.value("type", "") == type; });
}

} // namespace

TEST_CASE("screen: a peer gets pictures of main and of a proposal, and the person's view stays as it was") {
	affresco::Application app;
	MemoryChannel agent, studio; // before the screen: a peer's channel outlives it
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	affresco::Screen screen = affresco::Screen::fromString(boardScreen);
	affresco::Window& window = screen.createWindow(app);
	window.render();

	screen.connect(agent, "agent");
	screen.connect(studio, "studio");
	const json proposed = ask(agent, {{"type", "revision"}, {"id", 1}, {"set", {{"#board/color", "#ff0000"}}}});
	REQUIRE(proposed["type"] == "proposed");
	const int proposal = proposed["proposal"];
	const std::string document = screen.documentJson();

	const json main = ask(agent, {{"type", "render"}, {"id", 2}});
	REQUIRE(main["type"] == "image");
	CHECK(main["width"] == 120);
	CHECK(main["height"] == 80);
	CHECK(main["data"].get<std::string>().starts_with("iVBORw0KGgo")); // the PNG signature, in base64

	studio.sent.clear();
	const json withProposal = ask(agent, {{"type", "render"}, {"id", 3}, {"proposal", proposal}, {"scale", 2}});
	REQUIRE(withProposal["type"] == "image");
	CHECK(withProposal["width"] == 240);
	CHECK(withProposal["proposal"] == proposal);
	CHECK_FALSE(sentAny(studio, "review")); // the reviewer saw nothing happen
	CHECK_FALSE(screen.previewedProposal());
	CHECK(screen.documentJson() == document);

	// The same proposal at scale 1 differs from main: the board is red in it
	const json small = ask(agent, {{"type", "render"}, {"id", 4}, {"proposal", proposal}});
	CHECK(small["data"] != main["data"]);
	CHECK(ask(agent, {{"type", "render"}, {"id", 5}})["data"] == main["data"]); // main is drawn the same again

	// While the person previews the proposal, a picture of main leaves their preview in place
	REQUIRE(screen.previewProposal(proposal));
	studio.sent.clear();
	CHECK(ask(agent, {{"type", "render"}, {"id", 6}})["data"] == main["data"]);
	CHECK(ask(agent, {{"type", "render"}, {"id", 7}, {"proposal", proposal}})["data"] == small["data"]);
	CHECK(screen.previewedProposal() == proposal);
	CHECK_FALSE(sentAny(studio, "review"));

	const json missing = ask(agent, {{"type", "render"}, {"id", 8}, {"proposal", proposal + 1}});
	CHECK(missing["type"] == "rejected");
	CHECK(screen.previewedProposal() == proposal);
}

TEST_CASE("screen: a picture at a width is laid out at it, and the person's window keeps its own") {
	affresco::Application app;
	MemoryChannel agent; // before the screen: a peer's channel outlives it
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	affresco::Screen screen = affresco::Screen::fromString(boardScreen);
	affresco::Window& window = screen.createWindow(app);
	window.render();
	screen.connect(agent, "agent");

	const json wide = ask(agent, {{"type", "render"}, {"id", 1}, {"width", 200}, {"form", "auto"}});
	REQUIRE(wide["type"] == "image");
	CHECK(wide["width"] == 200);
	CHECK(wide["height"] == 80);
	CHECK(window.width() == 120);
	CHECK(window.height() == 80);
	window.render();
	CHECK(ask(agent, {{"type", "render"}, {"id", 2}, {"form", "full"}})["width"] == 120);

	const json missing = ask(agent, {{"type", "render"}, {"id", 3}, {"form", "mini"}});
	CHECK(missing["type"] == "rejected");
	CHECK(missing["error"] == "AffrescoUI screen: render: no form 'mini'");
	CHECK(window.width() == 120);
}

TEST_CASE("screen: a picture of a missing proposal leaves the person's preview as it was") {
	affresco::Application app;
	MemoryChannel agent; // before the screen: a peer's channel outlives it
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	affresco::Screen screen = affresco::Screen::fromString(boardScreen);
	affresco::Window& window = screen.createWindow(app);
	window.render();
	screen.connect(agent, "agent");

	// Showing the proposal counts once, in the preview's own state
	const json counter = {
	    {"type", "panel"}, {"id", "counter"}, {"onShow", {{{"set", "state.count"}, {"to", "{{state.count + 1}}"}}}}};
	const json proposed =
	    ask(agent, {{"type", "revision"}, {"id", 1}, {"set", {{"#board/children", json::array({counter})}}}});
	REQUIRE(proposed["type"] == "proposed");
	const int proposal = proposed["proposal"];
	REQUIRE(screen.previewProposal(proposal));
	window.render();
	const std::string previewed = screen.stateJson();
	REQUIRE(json::parse(previewed)["count"] == 1);

	CHECK(ask(agent, {{"type", "render"}, {"id", 2}, {"proposal", proposal + 1}})["type"] == "rejected");
	CHECK(screen.previewedProposal() == proposal);
	CHECK(screen.stateJson() == previewed); // not previewed again from main's state
}

// Before, putting the preview back deferred the proposal's onHide steps (and main's onShow and watch steps) to the next
// frame, when the picture was done, so they ran on main's live state without review
TEST_CASE("screen: a picture of a proposal runs none of its steps on main") {
	affresco::Application app;
	MemoryChannel agent; // before the screen: a peer's channel outlives it
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	affresco::Screen screen = affresco::Screen::fromString(boardScreen);
	affresco::Window& window = screen.createWindow(app);
	window.render();
	screen.connect(agent, "agent");

	const json spy = {{"type", "panel"}, {"id", "spy"}, {"onHide", {{{"set", "state.count"}, {"to", 99}}}}};
	const json proposed =
	    ask(agent, {{"type", "revision"}, {"id", 1}, {"set", {{"#board/children", json::array({spy})}}}});
	REQUIRE(proposed["type"] == "proposed");
	REQUIRE(ask(agent, {{"type", "render"}, {"id", 2}, {"proposal", proposed["proposal"]}})["type"] == "image");
	window.render(); // runs what was deferred
	CHECK(json::parse(screen.stateJson())["count"] == 0);
}

// Before, steps main deferred just before a picture of a proposal (here a revision's onShow) ran inside the proposal's
// preview, so their changes to the state were put back with it and lost
TEST_CASE("screen: steps main deferred before a picture of a proposal still change main") {
	affresco::Application app;
	MemoryChannel agent, studio; // before the screen: a peer's channel outlives it
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	affresco::Screen screen = affresco::Screen::fromString(boardScreen);
	affresco::Window& window = screen.createWindow(app);
	window.render();
	screen.connect(agent, "agent");
	screen.connect(studio, "studio");

	const json proposed = ask(agent, {{"type", "revision"}, {"id", 1}, {"set", {{"#board/color", "#00ff00"}}}});
	REQUIRE(proposed["type"] == "proposed");
	const json shown = {{"type", "panel"}, {"id", "shown"}, {"onShow", {{{"set", "state.count"}, {"to", 5}}}}};
	REQUIRE(ask(studio, {{"type", "revision"}, {"id", 2}, {"set", {{"#main/children/-", shown}}}})["type"] ==
	        "applied");
	REQUIRE(ask(agent, {{"type", "render"}, {"id", 3}, {"proposal", proposed["proposal"]}})["type"] == "image");
	window.render();
	CHECK(json::parse(screen.stateJson())["count"] == 5);
}

// A picture of a proposal must not take the focus (its "autofocus"), nor leave a colour on its way back to main
TEST_CASE("screen: a picture of a proposal leaves the focus and the colours as they were") {
	affresco::Application app;
	MemoryChannel agent; // before the screen: a peer's channel outlives it
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	affresco::Screen screen = affresco::Screen::fromString(boardScreen);
	affresco::Window& window = screen.createWindow(app);
	REQUIRE(screen.applyRevision(R"({"set": {"#board/transition": {"color": 200}}})"));
	window.render();
	screen.connect(agent, "agent");
	window.setFocus(screen.find("main"));

	const json field = {{"type", "textarea"}, {"id", "field"}, {"autofocus", true}};
	const json proposed =
	    ask(agent, {{"type", "revision"},
		            {"id", 1},
		            {"set", {{"#board/color", "#ff0000"}, {"#board/children", json::array({field})}}}});
	REQUIRE(proposed["type"] == "proposed");
	REQUIRE(ask(agent, {{"type", "render"}, {"id", 2}, {"proposal", proposed["proposal"]}})["type"] == "image");
	window.render();
	CHECK(window.focusedPanel() == screen.find("main"));
	CHECK_FALSE(window.secondsToNextTimer()); // no colour on its way back from red
	CHECK(screen.find("board")->color() == affresco::Color::parseHex("#ffffff").value_or(affresco::Color{}));
}

TEST_CASE("screen: a peer's pictures show the app as written, and the person's lens stays chosen and drawn") {
	affresco::Application app;
	MemoryChannel agent, studio; // before the screen: a peer's channel outlives it
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	affresco::Screen screen = affresco::Screen::fromString(tasksScreen);
	int changes = 0;
	screen.onLensesChanged([&changes] { ++changes; });
	affresco::Window& window = screen.createWindow(app);
	window.morph().setEnabled(false);
	window.render();
	screen.connect(agent, "agent");
	screen.connect(studio, "studio");
	const json written = ask(agent, {{"type", "render"}, {"id", 1}});
	REQUIRE(written["type"] == "image");
	REQUIRE(screen.find("tasks")->children().size() == 2u);

	REQUIRE(screen.setLens(tasksAddress, "lens.table"));
	window.render();
	REQUIRE(changes == 1);
	const std::string lensesSaved = screen.lensesJson();
	// The list holds a label per task as written, and the lens alone through a lens
	const auto shown = [&screen] { return screen.find("tasks")->children().size(); };
	REQUIRE(shown() == 1u);

	CHECK(ask(agent, {{"type", "render"}, {"id", 2}})["data"] == written["data"]); // not the person's table
	CHECK(screen.lensesJson() == lensesSaved);
	CHECK(shown() == 1u); // the person's window still draws the table
	CHECK(changes == 1);  // nothing chose or cleared a lens: the host saves nothing

	// A proposal that removes the list is drawn without it, and the person's lens stays chosen
	const json proposed = ask(agent, {{"type", "revision"}, {"id", 3}, {"remove", {"#tasks"}}});
	REQUIRE(proposed["type"] == "proposed");
	const json removed = ask(agent, {{"type", "render"}, {"id", 4}, {"proposal", proposed["proposal"]}});
	REQUIRE(removed["type"] == "image");
	CHECK(removed["data"] != written["data"]);
	CHECK(screen.lensesJson() == lensesSaved);
	CHECK(changes == 1);
	CHECK(shown() == 1u);
}

TEST_CASE("screen: getDocument says the form shown, and a picture at a width leaves the person's form as it was") {
	affresco::Application app;
	MemoryChannel agent, other; // before the screens: a peer's channel outlives it
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	affresco::Screen plain = affresco::Screen::fromString(boardScreen);
	plain.createWindow(app).render();
	plain.connect(other, "agent");
	CHECK_FALSE(ask(other, {{"type", "getDocument"}, {"id", 1}}).contains("form")); // a document without forms

	affresco::Screen screen = affresco::Screen::fromString(formsScreen);
	affresco::Window& window = screen.createWindow(app);
	window.render();
	screen.connect(agent, "agent");
	CHECK(ask(agent, {{"type", "getDocument"}, {"id", 1}})["form"] == "full");

	const json picture = ask(agent, {{"type", "render"}, {"id", 2}, {"width", 200}});
	REQUIRE(picture["type"] == "image");
	CHECK(picture["width"] == 200);
	window.render();
	CHECK(window.width() == 120);
	CHECK(screen.form() == "full");
	CHECK(ask(agent, {{"type", "getDocument"}, {"id", 3}})["form"] == "full");
}

TEST_CASE("screen: a peer's pictures and getDocument show the form the size picks, never the person's pin") {
	affresco::Application app;
	MemoryChannel agent; // before the screen: a peer's channel outlives it
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	affresco::Screen screen = affresco::Screen::fromString(formsScreen);
	affresco::Window& window = screen.createWindow(app);
	window.render();
	screen.connect(agent, "agent");
	int changed = 0;
	[[maybe_unused]] const auto listening = screen.onFormChanged([&] { ++changed; });
	const json full = ask(agent, {{"type", "render"}, {"id", 1}});
	REQUIRE(full["type"] == "image");
	const json wide = ask(agent, {{"type", "render"}, {"id", 2}, {"width", 200}});
	const json tile = ask(agent, {{"type", "render"}, {"id", 3}, {"form", "tile"}});
	REQUIRE(tile["type"] == "image");
	CHECK(tile["data"] != full["data"]);
	window.render();
	CHECK(changed == 0); // the pictures' switches are quiet: the person's form never changed
	CHECK(screen.form() == "full");

	REQUIRE(screen.setForm("tile"));
	window.render();
	REQUIRE(screen.form() == "tile");
	changed = 0;
	CHECK(ask(agent, {{"type", "getDocument"}, {"id", 4}})["form"] == "full");
	CHECK(ask(agent, {{"type", "render"}, {"id", 5}})["data"] == full["data"]);
	CHECK(ask(agent, {{"type", "render"}, {"id", 6}, {"form", "full"}})["data"] == full["data"]);
	CHECK(ask(agent, {{"type", "render"}, {"id", 7}, {"width", 200}})["data"] == wide["data"]);
	window.render();
	CHECK(screen.form() == "tile");
	CHECK(changed == 0);
	CHECK(window.width() == 120);
}

TEST_CASE("screen: an agent's revision at a form node's outline address lands in that form, not in root") {
	affresco::Application app;
	MemoryChannel agent; // before the screen: a peer's channel outlives it
	glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
	affresco::Screen screen = affresco::Screen::fromString(formsScreen);
	affresco::Window& window = screen.createWindow(app);
	window.render();
	screen.connect(agent, "agent");

	// The outline addresses the form's node by its pointer, "/forms/wide/node": "#main" is root's
	const json proposed =
	    ask(agent, {{"type", "revision"}, {"id", 1}, {"set", {{"/forms/wide/node/color", "#ff0000"}}}});
	// Applied at once, or proposed when the screen asks for a review: either way it lands in the form
	REQUIRE_MESSAGE((proposed["type"] == "applied" || proposed["type"] == "proposed"), proposed.dump());
	if(proposed["type"] == "proposed") {
		const std::vector<affresco::ProposalInfo> proposals = screen.proposals();
		REQUIRE(proposals.size() == 1);
		std::string error;
		REQUIRE_MESSAGE(screen.acceptProposal(proposals[0].id, proposals[0].head, &error), error);
	}
	const json document = json::parse(screen.documentJson());
	CHECK(document["forms"]["wide"]["node"]["color"] == "#ff0000");
	CHECK(document["root"]["color"] == "#202020");
}
