/// @file
/// The host's side of drawing to ask (apps/ui/launcher): the Toolbox offers Draw only while the app has the assistant's
/// draw action, and choosing it starts the drawing; a drawing's ink shows over the preview of a proposal that answers
/// it, and is gone when the preview ends (host::Draw); and a gesture Sculpt hands to the assistant carries its parts as
/// the engine's own picks.

#include "Headless.hpp" // drawOffscreen
#include "Helpers.hpp"  // MemoryChannel
#include "../../../apps/ui/launcher/Draw.hpp"
#include "../../../apps/ui/launcher/Sculpt.hpp"
#include "../../../apps/ui/launcher/Toolbox.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using affresco::Action;
using affresco::json;
using affresco::Key;
using affresco::Mods;
using affresco::MouseButton;
using affresco::Panel;
using affresco::Rect;
using affresco::Tool;
using affresco::Vec2;
using affresco::Window;

namespace {

/// An app with the assistant's draw action, as the add-on writes it, and a send that asks with the drawing.
constexpr const char* drawingScreen = R"json({
	"format": "affrescoui-screen", "version": 2,
	"window": { "title": "app", "width": 400, "height": 200 },
	"state": { "drawn": null, "note": "" },
	"permissions": { "allow": ["studio"], "reviewers": ["studio"] },
	"actions": {
		"assistant.draw": [{ "pick": "sketch", "hint": "Draw where it goes", "into": "state.drawn" }],
		"send": [{ "ask": "Put it here", "picks": ["{{state.drawn.id}}"] }]
	},
	"root": { "id": "root", "children": [
		{ "type": "row", "id": "bar", "fill": true, "padding": 20, "gap": 20, "children": [
			{ "type": "label", "id": "one", "text": "One", "width": 100, "height": 40 },
			{ "type": "label", "id": "two", "text": "Two", "width": 100, "height": 40 },
			{ "type": "label", "id": "draw", "text": "Draw", "width": 100, "height": 40,
			  "onClick": [{ "run": "assistant.draw" }] } ] } ] } })json";

/// An app without it: no assistant.
constexpr const char* plainScreen = R"json({
	"format": "affrescoui-screen", "version": 2,
	"window": { "title": "app", "width": 400, "height": 200 },
	"root": { "id": "root", "children": [{ "type": "label", "id": "one", "text": "One" }] } })json";

/// An app with an assistant to ask, whose cards are made from its state: moving one is a question, not an edit.
constexpr const char* cardsScreen = R"json({
	"format": "affrescoui-screen", "version": 2,
	"window": { "title": "app", "width": 400, "height": 200 },
	"state": { "cards": [{ "name": "One", "id": "a" }, { "name": "Two", "id": "b" }], "started": null },
	"actions": { "assistant.start": [{ "set": "state.started", "to": "{{event}}" }] },
	"root": { "id": "root", "children": [
		{ "id": "cards", "type": "column", "fill": true, "children": [
			{ "id": "card", "repeat": { "for": "card", "in": "state.cards", "key": "id" },
			  "type": "label", "text": "{{card.name}}", "width": 100, "height": 30 } ] } ] } })json";

/// The centre of a rectangle.
/// @param rect The rectangle.
/// @return Its centre.
Vec2 centre(const Rect& rect) { return {(rect.left + rect.right) / 2.0f, (rect.top + rect.bottom) / 2.0f}; }

/// The platform's command modifier's bit: Cmd on macOS, Ctrl elsewhere.
#ifdef __APPLE__
constexpr int modKey = 0x0008;
#else
constexpr int modKey = 0x0002;
#endif

/// Presses and lets go of a key.
/// @param window The window.
/// @param key The key.
/// @param mods The modifier bits held.
void type(Window& window, Key key, int mods = 0) {
	window.routeKey({key, 0, Action::Press, Mods{mods}});
	window.routeKey({key, 0, Action::Release, Mods{mods}});
	window.render();
}

/// Clicks a point, the person's own press.
/// @param window The window.
/// @param at The point.
void click(Window& window, Vec2 at) {
	window.routeMouseButton({MouseButton::Left, Action::Press, Mods{}, at});
	window.routeMouseButton({MouseButton::Left, Action::Release, Mods{}, at});
	window.render();
}

/// Draws a box around a panel in one stroke, a press to a release.
/// @param window The window, drawing.
/// @param bounds The panel's bounds on screen.
void boxAround(Window& window, const Rect& bounds) {
	const std::vector<Vec2> corners = {{bounds.left - 6.0f, bounds.top - 6.0f},
	                                   {bounds.right + 6.0f, bounds.top - 6.0f},
	                                   {bounds.right + 6.0f, bounds.bottom + 6.0f},
	                                   {bounds.left - 6.0f, bounds.bottom + 6.0f},
	                                   {bounds.left - 6.0f, bounds.top - 6.0f}};
	window.routeMouseButton({MouseButton::Left, Action::Press, Mods{}, corners.front()});
	for(std::size_t side = 0; side + 1U < corners.size(); ++side)
		for(int step = 1; step <= 20; ++step) {
			const float along = static_cast<float>(step) / 20.0f;
			const Vec2 from = corners[side];
			const Vec2 to = corners[side + 1U];
			window.routeMouseMove({from.x + (to.x - from.x) * along, from.y + (to.y - from.y) * along});
		}
	window.routeMouseButton({MouseButton::Left, Action::Release, Mods{}, corners.back()});
	window.render();
}

/// The panel with an id in a window.
/// @param window The window.
/// @param id The id.
/// @return It.
Panel& panelWithId(Window& window, std::string_view id) {
	Panel* found = window.root().findById(id);
	REQUIRE(found != nullptr);
	return *found;
}

} // namespace

TEST_CASE("draw host: the Toolbox offers Draw only with the assistant's draw action, and Draw starts the drawing") {
	affresco::Application app({nullptr, true});
	affresco::Screen plain = affresco::Screen::fromString(plainScreen, {});
	Window& plainWindow = plain.createWindow(app);
	affresco::Screen drawing = affresco::Screen::fromString(drawingScreen, {});
	Window& window = drawing.createWindow(app);
	window.render();
	{
		const host::Toolbox none(plain, plainWindow, nullptr);
		CHECK_FALSE(plainWindow.toolOffered(Tool::Draw));
		const host::Toolbox toolbox(drawing, window, nullptr);
		CHECK(window.toolOffered(Tool::Draw));
		type(window, Key::T, modKey); // the strip, then its Draw: the person's own keys
		type(window, Key::D, modKey);
		CHECK(window.tool() == Tool::Draw);
		CHECK(window.sketching());
		type(window, Key::Escape);
		CHECK_FALSE(window.sketching());
		CHECK(window.tool() == Tool::Use); // the tool lasts as long as the drawing
	}
}

TEST_CASE("draw host: a drawing's ink shows over the preview of a proposal that answers it, and goes after") {
	affresco::Application app({nullptr, true});
	affresco::test::MemoryChannel agent; // before the screen, which it must outlive
	affresco::Screen screen = affresco::Screen::fromString(drawingScreen, {});
	screen.connect(agent, "agent");
	Window& window = screen.createWindow(app);
	window.morph().setEnabled(false); // the frames compared are settled ones
	window.render();
	const host::Draw draw(screen, window);
	const std::vector<std::uint8_t> before = affresco::detail::drawOffscreen(window, 1.0f);
	REQUIRE_FALSE(before.empty());

	click(window, centre(panelWithId(window, "draw").screenBounds()));
	REQUIRE(window.sketching());
	boxAround(window, panelWithId(window, "one").screenBounds());
	type(window, Key::Enter);
	REQUIRE_FALSE(window.sketching());
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) == before); // done drawing, the ink is gone
	screen.runAction("send", window.root());
	window.render();

	// A proposal with no edit to see: its preview shows the same app, and the drawing over it
	const affresco::RevisionResult proposed = screen.submitRevision(
	    json{{"author", "agent/helper"},
		     {"message", "A note"},
		     {"patch", json::array({{{"op", "replace"}, {"path", "/state/note"}, {"value", "Here"}}})}}
	        .dump());
	REQUIRE_MESSAGE(proposed.status == affresco::RevisionStatus::Proposed, proposed.error);
	std::string request;
	for(const json& message : agent.sent)
		if(message.value("type", "") == "request") request = message.value("id", "");
	REQUIRE_FALSE(request.empty());
	agent.receive(json{{"type", "reply"}, {"request", request}, {"text", "Done."}}.dump());
	window.render();
	REQUIRE(screen.sketchFor(proposed.proposal).has_value());
	REQUIRE(screen.previewProposal(proposed.proposal));
	window.render();
	const std::vector<std::uint8_t> previewed = affresco::detail::drawOffscreen(window, 1.0f);
	CHECK(previewed != before);
	window.hideInk(); // what differs is the ink
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) == before);

	screen.endPreview();
	window.render();
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) == before);
	REQUIRE(screen.previewProposal(proposed.proposal)); // previewed again, shown again
	window.render();
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) == previewed);
	screen.endPreview();
	window.render();
	CHECK(affresco::detail::drawOffscreen(window, 1.0f) == before);
}

TEST_CASE("draw host: the first region of a drawing is where its proposal grows from") {
	CHECK_FALSE(host::firstRegion(json()).has_value());
	CHECK_FALSE(host::firstRegion(json{{"marks", json::array({{{"shape", "arrow"}, {"bounds", {0, 0, 9, 9}}}})}}));
	const std::optional<Rect> region =
	    host::firstRegion(json{{"marks", json::array({{{"shape", "cross"}, {"bounds", {1, 1, 2, 2}}},
		                                              {{"shape", "box"}, {"bounds", {10, 20, 30, 40}}}})}});
	REQUIRE(region.has_value());
	const Rect found = region.value_or(Rect{});
	CHECK(found.left == 10.0f);
	CHECK(found.top == 20.0f);
	CHECK(found.right == 40.0f);
	CHECK(found.bottom == 60.0f);
	CHECK_FALSE(host::firstRegion(json{{"marks", json::array({{{"shape", "box"}, {"bounds", {0, 0, -1, 4}}}})}}));
}

TEST_CASE("draw host: a gesture Sculpt hands to the assistant carries its parts as the engine's own picks") {
	affresco::Application app({nullptr, true});
	affresco::Screen screen = affresco::Screen::fromString(cardsScreen, {});
	Window& window = screen.createWindow(app);
	window.render();
	host::Sculpt sculpt(screen, window);
	sculpt.follow(Tool::Sculpt);
	REQUIRE(window.sculpting());
	const Panel& card = panelWithId(window, "card");
	window.routeMouseMove(centre(card.screenBounds()));
	REQUIRE(window.sculptedPart() != nullptr);
	type(window, Key::Delete, 0x0001); // Shift+Delete: putting away a card the state makes is a question

	const json started = screen.versions().state().value("started", json());
	REQUIRE(started.is_object());
	const json picks = started.value("picks", json::array());
	REQUIRE(picks.size() == 1U);
	const std::string id = picks[0].value("id", "");
	CHECK(id.starts_with("pick-")); // kept by the engine: what the request sends is its own record
	REQUIRE(screen.picks().size() == 1U);
	CHECK(screen.picks()[0]["id"] == id);
	CHECK(started.value("text", "").find("#card") == std::string::npos);
}
