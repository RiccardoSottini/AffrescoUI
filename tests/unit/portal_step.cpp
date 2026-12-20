/// @file
/// The portal step (PortalSteps.cpp): it asks the host for a portal of a part, or to close one, only from the
/// person's own press, never from a load or a timer; with no host listening it does nothing and says so in the log;
/// the checker finds an address that names no node; a revision may not add it; and the Lisp forms `portal` and
/// `portal-close` ask what the JSON steps ask, the steps reading back from the Lisp notation unchanged.

#include "Checker.hpp"
#include "Headless.hpp"
#include "LispApp.hpp"

#include <affresco/affresco.hpp>
#include <affresco/core/Log.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/notation/Notation.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using affresco::format::PortalSpec;

namespace {

/// A screen with a card, a button on it that pops it out, one that closes it, one that pops it out from a timer, and
/// a load that tries to pop it out at once.
constexpr const char* cardScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"onLoad": [{ "portal": "#card" }],
	"root": { "id": "root", "children": [{ "type": "column", "id": "main", "width": 200, "height": 300, "children": [
		{ "type": "panel", "id": "card", "width": 160, "height": 60, "children": [
			{ "type": "label", "id": "pop", "text": "Pop", "width": 60, "height": 24,
			  "onClick": [{ "portal": { "of": "#card", "item": "{{'room-' + 1}}" } }] }
		] },
		{ "type": "label", "id": "shut", "text": "Shut", "width": 120, "height": 24,
		  "onClick": [{ "portal": "close", "of": "#card", "item": 7 }] },
		{ "type": "label", "id": "later", "text": "Later", "width": 120, "height": 24,
		  "onClick": [{ "after": 10, "do": [{ "portal": "#card" }] }] }
	] }] }
})json";

/// What a press-only step says from anything but the person's own press.
constexpr std::string_view notTheirs = "a portal opens only from the person's own click or key";

/// The card screen in a headless window, with what it asked the host and the errors it reported.
struct Cards {
	ManualClock clock;                                                                ///< The window's time.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock); ///< Outlives the screen.
	affresco::Screen screen;                                                          ///< The screen.
	std::vector<std::string> errors;                                                  ///< What onError reported.

	/// Builds a screen.
	/// @param text Its document.
	explicit Cards(const std::string& text = cardScreen) : screen(affresco::Screen::fromString(text)) {
		static_cast<void>(screen.onError([this](const std::string& message) { errors.push_back(message); }));
		screen.build(*window);
		settle();
	}

	/// Lets what an event deferred happen, timers included.
	void settle() {
		for(int i = 0; i < 3; ++i) {
			clock.advance(20.0);
			window->runDeferredTasks();
			window->render();
		}
	}

	/// Clicks a panel's middle, the person's own press.
	/// @param id The panel's id.
	void click(const std::string& id) {
		const affresco::Rect frame = screen.get(id).screenBounds();
		const affresco::Vec2 at{(frame.left + frame.right) / 2.0f, (frame.top + frame.bottom) / 2.0f};
		window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, affresco::Mods{}, at});
		window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, affresco::Mods{}, at});
		settle();
	}

	/// Whether an error reported says something.
	/// @param text What it should contain.
	/// @return true if one does.
	[[nodiscard]] bool said(std::string_view text) const {
		return std::ranges::any_of(errors, [&](const std::string& error) { return error.contains(text); });
	}
};

/// What the checker finds in a screen whose root's click runs some steps (its state has a "part"), one line each.
/// @param steps The steps.
/// @return The findings' lines.
std::vector<std::string> findingsOf(const json& steps) {
	json document = json::parse(R"json({ "format": "affrescoui-screen", "version": 2, "root": { "id": "root",
		"children": [{ "id": "card", "children": [{ "id": "lights" }] }, { "id": "cart" }] } })json");
	document["root"]["onClick"] = steps;
	const json state = {{"part", "#card"}};
	const auto found = affresco::format::check(document, state);
	REQUIRE(found);
	std::vector<std::string> lines;
	if(!found) return lines; // never: REQUIRE has stopped the test, which clang-tidy can't tell
	for(const affresco::format::Finding& finding : *found) lines.push_back(finding.text());
	return lines;
}

/// A Lisp app that pops a card out and closes it from the person's keys, and pops it out from a timer.
constexpr const char* lispApp = R"lisp(
(defcommand pop-out "Pops the card out, its item a number." :title "P" [] (portal "#card" :item 3))
(defcommand shut "Closes the card's portal." :title "S" [] (portal-close "#card" :item 3))
(defn pop-later "Pops the card out by itself." [] (portal "#card"))
(defcommand arm "Pops the card out a little later." :title "A" [] (after 50 pop-later))
(defkey "ctrl+o" pop-out)
(defkey "ctrl+k" shut)
(defkey "ctrl+t" arm)
(defscreen main :state {}
  (panel#root (panel#card :width 160 :height 60)))
)lisp";

} // namespace

TEST_CASE("portal step: refused from a load and from a timer, asked of the host from the person's press") {
	Cards cards;
	CHECK(cards.said(notTheirs)); // onLoad
	cards.errors.clear();

	std::vector<PortalSpec> opened;
	std::vector<PortalSpec> closed;
	static_cast<void>(cards.screen.onPortalRequested([&](const PortalSpec& spec) { opened.push_back(spec); }));
	static_cast<void>(cards.screen.onPortalCloseRequested([&](const PortalSpec& spec) { closed.push_back(spec); }));

	cards.click("later");
	CHECK(cards.said(notTheirs)); // the timer the press set isn't the press
	CHECK(opened.empty());
	cards.errors.clear();

	cards.click("pop");
	CHECK(cards.errors.empty());
	REQUIRE(opened.size() == 1u);
	CHECK(opened[0].address == "#card");
	CHECK(opened[0].item == json("room-1"));
	CHECK(opened[0].frame.x == doctest::Approx(160.0f)); // the card's own size, the button inside it
	CHECK(opened[0].frame.y == doctest::Approx(60.0f));

	cards.click("shut");
	CHECK(cards.errors.empty());
	REQUIRE(closed.size() == 1u);
	CHECK(closed[0].address == "#card");
	CHECK(closed[0].item == json(7));
	CHECK(opened.size() == 1u);
}

TEST_CASE("portal step: with no host listening it does nothing, and says so in the log") {
	std::string logged;
	affresco::setLogSink([&](affresco::LogLevel, std::string_view message) { logged += message; });
	Cards cards;
	cards.errors.clear();
	cards.click("pop");
	affresco::setLogSink(nullptr);
	CHECK(cards.errors.empty()); // not the screen's fault
	CHECK(logged.contains("this host opens no portals"));
}

TEST_CASE("portal step: a value of the wrong shape is refused, saying what it takes") {
	for(const char* step : {R"({ "portal": "card" })", R"({ "portal": { "item": 1 } })",
	                        R"({ "portal": { "of": "#card", "item": [1] } })", R"({ "portal": "close" })"}) {
		CAPTURE(step);
		json document = json::parse(cardScreen);
		document.erase("onLoad");
		document["root"]["children"][0]["children"][0]["children"][0]["onClick"] = json::array({json::parse(step)});
		Cards cards(document.dump());
		static_cast<void>(cards.screen.onPortalRequested([](const PortalSpec&) {}));
		cards.errors.clear();
		cards.click("pop");
		CHECK(cards.errors.size() == 1u);
	}
}

TEST_CASE("portal step: the checker finds an address that names no node, with the nearest id") {
	CHECK(findingsOf(json::parse(R"([{ "portal": "#card" }, { "portal": "#card #lights" }])")).empty());
	CHECK(findingsOf(json::parse(R"([{ "portal": "{{state.part}}" }, { "portal": "/program/views/card" }])")).empty());
	const std::vector<std::string> found =
	    findingsOf(json::parse(R"([{ "portal": "#crad" }, { "portal": { "of": "#card #light" } },
		{ "portal": "close", "of": "#gone" }])"));
	REQUIRE(found.size() == 3u);
	CHECK(found[0].contains("no node has the id 'crad'"));
	CHECK(found[0].contains("#card"));
	CHECK(found[1].contains("no node has the id 'light'"));
	CHECK(found[2].contains("no node has the id 'gone'"));
}

TEST_CASE("portal step: a revision may not add it") {
	const json before = json::parse(R"json({"format": "affrescoui-screen", "version": 2,
		"actions": { "next": [{ "set": "state.p", "to": 1 }] }, "state": { "p": 0 }, "root": { "id": "root" }})json");
	json after = before;
	after["actions"]["next"] = json::parse(R"([{ "portal": "#root" }])");
	const affresco::format::Rules rules;
	CHECK_THROWS_WITH_AS(rules.checkChange(before, after), doctest::Contains("permission denied"),
	                     affresco::DocumentError);
}

TEST_CASE("portal step: the Lisp forms ask what the steps ask, and the steps read back from the Lisp notation") {
	lispapp::App app(lispApp);
	std::vector<PortalSpec> opened;
	std::vector<PortalSpec> closed;
	static_cast<void>(app.runtime->onPortalRequested.connect([&](const PortalSpec& spec) { opened.push_back(spec); }));
	static_cast<void>(
	    app.runtime->onPortalCloseRequested.connect([&](const PortalSpec& spec) { closed.push_back(spec); }));

	app.press(affresco::Key::O);
	app.settle();
	CHECK(app.errors.empty());
	REQUIRE(opened.size() == 1u);
	CHECK(opened[0].address == "#card");
	CHECK(opened[0].item == json(3));
	CHECK(opened[0].frame.x == doctest::Approx(160.0f));

	app.press(affresco::Key::K);
	app.settle();
	REQUIRE(closed.size() == 1u);
	CHECK(closed[0].address == "#card");
	CHECK(closed[0].item == json(3));

	app.press(affresco::Key::T);
	app.wait(100.0);
	CHECK(opened.size() == 1u); // the timer isn't the person
	CHECK(std::ranges::any_of(app.errors, [](const std::string& error) { return error.contains(notTheirs); }));

	using affresco::notation::Notation;
	for(const char* step : {R"({"portal": "#card"})", R"({"portal": {"of": "#card", "item": "{{item.id}}"}})",
	                        R"({"portal": "close", "of": "#card"})"}) {
		CAPTURE(step);
		const json value = json::parse(step);
		const std::string text = affresco::notation::write(value, Notation::Lisp);
		CHECK(affresco::notation::read(text, Notation::Lisp).dump() == value.dump());
	}
}
