/// @file
/// When the format asks the window's Morph to capture (modules/ui/format/src/updates/UpdateFrame.cpp): once per change,
/// with the strongest cause, and never where a morph would be wrong (the first build, a picture's preview flips,
/// verify mode's full pass). Counted with UpdateStatistics::morphCaptures, on headless windows.

#include "Headless.hpp"
#include "LispApp.hpp"
#include "pictures/OffscreenImages.hpp" // modules/ui/screen/src

#include <affresco/affresco.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using affresco::json;
using affresco::MorphCause;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// A screen of three parts: "tap" counts clicks, "dark" turns the dark theme on, "go" shows the screen "two". The
/// theme reads the count too, so a click on "tap" evaluates it again without changing it.
/// @param morph The `morph` value of the panel "tap", as JSON text.
/// @return The screen.
json triggersScreen(const std::string& morph = "true") {
	return json::parse(R"({
		"format": "affrescoui-screen", "version": 2,
		"state": { "n": 0, "dark": false },
		"theme": "{{state.dark || state.n > 100 ? 'dark' : 'light'}}",
		"colors": { "ground": { "light": "#ffffff", "dark": "#101010" } },
		"tokens": { "kit.morphMs": { "light": 120, "dark": 300 } },
		"screens": {
			"one": { "id": "one", "width": 100, "height": 20 },
			"two": { "id": "two", "width": 100, "height": 40 }
		},
		"root": { "id": "root", "color": "@ground", "children": [
			{ "id": "tap", "width": 100, "height": 30, "morph": )" +
	                   morph + R"(, "onClick": [{ "increment": "state.n" }] },
			{ "id": "dark", "y": 40, "width": 100, "height": 30, "onClick": [{ "set": "state.dark", "to": true }] },
			{ "id": "go", "y": 80, "width": 100, "height": 30, "onClick": [{ "navigate": "two" }] },
			{ "id": "card", "y": 120, "width": 100, "height": 30, "color": "#ffffff", "transition": { "color": 200 } },
			{ "type": "outlet", "y": 160, "width": 100, "height": 40 }
		] }
	})");
}

/// A screen built on a headless window with Morph on, and its history.
struct Built {
	ManualClock clock;                                                                ///< The window's time.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock); ///< Outlives the runtime.
	affresco::format::Rules rules;                                                    ///< The format's rules.
	affresco::vcs::Repository repository;                                             ///< The document.
	affresco::format::Runtime runtime;                                                ///< The panels.
	std::vector<MorphCause> causes; ///< The cause of each capture, in order.
	std::uint64_t seen = 0;         ///< The captures `causes` holds.

	/// Builds a screen with Morph on.
	/// @param document It.
	/// @param verify Whether every update is checked against a full pass (Runtime::setVerifyUpdates()).
	explicit Built(const json& document = triggersScreen(), bool verify = false)
	    : repository(rules, document), runtime(repository, ".") {
		window->morph().setEnabled(true);
		runtime.setVerifyUpdates(verify);
		runtime.onUpdated.connect([this] {
			const affresco::format::UpdateStatistics& update = runtime.lastUpdate();
			if(update.morphCaptures == seen) return;
			seen = update.morphCaptures;
			causes.push_back(update.morphCause.value_or(MorphCause::Scrub)); // Scrub: never one of the format's
		});
		runtime.build(*window);
		window->render();
	}

	/// Commits a revision as a peer, which must apply, and lets the window show it.
	/// @param revision The revision; its author and message are added.
	void commit(json revision) {
		revision["author"] = "agent/x";
		revision["message"] = "m";
		const std::optional<std::string> error = repository.commit(revision);
		INFO(error.value_or(""));
		REQUIRE_FALSE(error.has_value());
		window->render();
	}

	/// Clicks a panel, as the person does, and lets the window show what it did.
	/// @param id The panel's id.
	void click(const char* id) {
		const affresco::Panel* panel = runtime.find(id);
		REQUIRE(panel);
		const affresco::Rect bounds = panel->bounds();
		const affresco::Vec2 at{(bounds.left + bounds.right) / 2.0f, (bounds.top + bounds.bottom) / 2.0f};
		for(const affresco::Action action : {affresco::Action::Press, affresco::Action::Release})
			window->routeMouseButton({affresco::MouseButton::Left, action, {}, at});
		window->render();
		window->render();
	}

	/// Opens a proposal by an agent, which must open.
	/// @param patch What it sets.
	/// @return Its id.
	int propose(const json& patch) {
		const affresco::RevisionResult proposed =
		    repository.propose({{"author", "agent/y"}, {"message", "m"}, {"set", patch}});
		REQUIRE(proposed.status == affresco::RevisionStatus::Proposed);
		return proposed.proposal;
	}

	/// The captures since the screen was built.
	/// @return Their causes, then forgets them.
	std::vector<MorphCause> taken() { return std::exchange(causes, {}); }
};

/// A list of causes.
using Causes = std::vector<MorphCause>;

} // namespace

TEST_CASE("morph triggers: the first build captures nothing, a peer's revision captures once") {
	Built built;
	CHECK(built.runtime.lastUpdate().morphCaptures == 0);
	CHECK(built.taken().empty());

	built.commit({{"set", {{"#tap/height", 50}}}});
	CHECK(built.taken() == Causes{MorphCause::Revision});
	// Nothing more until something changes again
	built.window->render();
	CHECK(built.taken().empty());
}

TEST_CASE("morph triggers: Morph off, a window absent: nothing is captured, and Morph off reads no timing") {
	SUBCASE("Morph off") {
		Built built;
		built.window->morph().setEnabled(false);
		built.commit({{"set", {{"#tap/height", 50}}}});
		CHECK(built.taken().empty());
		// Off, a theme that changes kit.morphMs leaves the timing; the first update once it is on gives it
		built.click("dark");
		CHECK(built.window->morph().timing().ms == 120);
		built.window->morph().setEnabled(true);
		built.click("tap");
		CHECK(built.window->morph().timing().ms == 300);
		CHECK(built.taken().empty());
	}
	SUBCASE("no window") {
		const affresco::format::Rules rules;
		affresco::vcs::Repository repository(rules, triggersScreen());
		const affresco::format::Runtime runtime(repository, ".");
		REQUIRE_FALSE(repository.commit({{"author", "agent/x"}, {"message", "m"}, {"set", {{"/state/n", 2}}}}));
		CHECK(runtime.lastUpdate().morphCaptures == 0);
	}
}

TEST_CASE("morph triggers: a previewed proposal, accepted while shown, captures once each time") {
	Built built;
	const int proposal = built.propose({{"#tap/height", 60}});
	CHECK(built.taken().empty()); // opening it changes nothing shown

	REQUIRE_FALSE(built.repository.preview(proposal).has_value());
	built.window->render();
	CHECK(built.taken() == Causes{MorphCause::Revision});

	// The preview ends and main moves in the same call: one capture, of what the person saw
	const std::string head = built.repository.proposals().at(0).head;
	const std::optional<std::string> error = built.repository.accept(proposal, {"user", head, false});
	INFO(error.value_or(""));
	REQUIRE_FALSE(error.has_value());
	built.window->render();
	CHECK(built.taken() == Causes{MorphCause::Revision});

	REQUIRE_FALSE(built.repository.preview(built.propose({{"#tap/height", 70}})).has_value());
	built.window->render();
	built.repository.endPreview();
	built.window->render();
	CHECK(built.taken() == Causes{MorphCause::Revision, MorphCause::Revision});
}

TEST_CASE("morph triggers: an undo and a restore capture") {
	Built built;
	built.commit({{"set", {{"#tap/height", 50}}}});
	const int changed = built.repository.head().number;
	built.commit(built.repository.undoRevision(changed, "user"));
	built.commit(built.repository.restoreRevision(changed, "user"));
	CHECK(built.taken() == Causes{MorphCause::Revision, MorphCause::Revision, MorphCause::Revision});
}

TEST_CASE("morph triggers: a theme that changes captures its look once; one evaluated again the same, nothing") {
	Built built;
	built.click("tap"); // the theme reads the count: evaluated again, still light
	CHECK(built.taken().empty());
	built.click("dark");
	CHECK(built.taken() == Causes{MorphCause::Appearance});
	built.click("dark"); // already dark
	CHECK(built.taken().empty());
}

TEST_CASE("morph triggers: a revision that switches the theme captures once, and the window cross-fades") {
	Built built;
	const affresco::MorphStatistics before = built.window->morph().statistics();
	built.commit({{"set", {{"/state/dark", true}}}});
	CHECK(built.taken() == Causes{MorphCause::Appearance});
	const affresco::MorphStatistics after = built.window->morph().statistics();
	CHECK(after.captures == before.captures + 1U);
	CHECK(after.crossFades == before.crossFades + 1U);
	CHECK(after.lookBlends == before.lookBlends);

	built.commit({{"set", {{"#tap/height", 50}}}}); // a revision that leaves the theme: parts, as before
	CHECK(built.taken() == Causes{MorphCause::Revision});
	CHECK(built.window->morph().statistics().crossFades == after.crossFades);
}

TEST_CASE("morph triggers: a theme a state step switches cross-fades the window, while a panel says morph \"all\"") {
	Built built(triggersScreen(R"("all")"));
	built.window->morph().resetStatistics();
	built.click("dark"); // the step captures State first; the theme it switches, found later in the walk, wins
	CHECK(built.taken() == Causes{MorphCause::Appearance});
	CHECK(built.window->morph().statistics().captures == 1U);
	CHECK(built.window->morph().statistics().crossFades == 1U);
}

TEST_CASE("morph triggers: a form a state step switches flies every part, while a panel says morph \"all\"") {
	json document = triggersScreen(R"("all")");
	document["forms"] = json::parse(R"({ "slim": { "when": "{{state.n > 0}}", "node": { "id": "root",
		"color": "@ground", "children": [
			{ "id": "tap", "width": 100, "height": 30, "morph": "all", "onClick": [{ "increment": "state.n" }] },
			{ "id": "card", "y": 40, "width": 100, "height": 30, "color": "#ffffff" }
		] } } })");
	Built built(document);
	built.window->morph().resetStatistics();
	built.click("tap"); // the step captures State first; the form it switches, found in the same update, wins
	CHECK(built.taken() == Causes{MorphCause::Form});
	CHECK(built.window->morph().statistics().captures == 1U);
	CHECK(built.window->morph().statistics().movers >= 1U); // the card, which says nothing of morph, moves too
}

TEST_CASE("morph triggers: a state step or a navigation captures only while a panel says morph \"all\"") {
	SUBCASE("without") {
		Built built;
		built.click("tap");
		built.click("go");
		CHECK(built.runtime.find("two"));
		CHECK(built.taken().empty());
	}
	SUBCASE("with") {
		Built built(triggersScreen(R"("all")"));
		built.click("tap");
		CHECK(built.taken() == Causes{MorphCause::State});
		built.click("go");
		CHECK(built.runtime.find("two"));
		CHECK(built.taken() == Causes{MorphCause::Navigation});

		// The panel says true now (its changes only): a state step captures nothing again
		built.commit({{"set", {{"#tap/morph", true}}}});
		CHECK(built.taken() == Causes{MorphCause::Revision});
		built.click("tap");
		CHECK(built.taken().empty());
	}
	SUBCASE("the panel that says it goes away") {
		Built built(triggersScreen(R"("all")"));
		built.commit({{"remove", json::array({"#tap"})}});
		REQUIRE_FALSE(built.runtime.find("tap"));
		CHECK(built.taken() == Causes{MorphCause::Revision});
		built.click("go");
		CHECK(built.runtime.find("two"));
		CHECK(built.taken().empty());
	}
}

TEST_CASE("morph triggers: verify mode's full pass captures nothing of its own") {
	Built built(triggersScreen(), true);
	built.click("tap");
	CHECK(built.taken().empty());
	built.commit({{"set", {{"#tap/height", 50}}}});
	CHECK(built.taken() == Causes{MorphCause::Revision});
	built.click("dark");
	CHECK(built.taken() == Causes{MorphCause::Appearance});
}

TEST_CASE("morph triggers: a picture of a proposal captures nothing and keeps the person's preview") {
	Built built;
	affresco::detail::OffscreenImages images(built.repository, built.runtime);
	const int shown = built.propose({{"#tap/height", 60}});
	const int other = built.propose({{"#tap/height", 80}});
	REQUIRE_FALSE(built.repository.preview(shown).has_value());
	built.window->render();
	CHECK(built.taken() == Causes{MorphCause::Revision});

	// A headless window draws nothing, so the picture fails; its preview flips still ran, and were put back
	affresco::Image image;
	CHECK(images.render({other, 1}, image).has_value());
	CHECK(images.render({std::nullopt, 1}, image).has_value());
	built.window->render();
	CHECK(built.repository.previewing() == std::optional<int>(shown));
	CHECK(built.taken().empty());
}

TEST_CASE("morph triggers: a node's own colour transition runs alone, from the colour shown") {
	Built built;
	affresco::Panel* card = built.runtime.find("card");
	affresco::Panel* tap = built.runtime.find("tap");
	REQUIRE(card);
	REQUIRE(tap);
	// The builder's keys (MorphKeys.hpp) match the two panels across the change
	REQUIRE(tap->morphKey() != 0U);
	REQUIRE(card->morphKey() != 0U);
	const affresco::MorphStatistics before = built.window->morph().statistics();
	// The same change on a panel without a transition: Morph blends that one, and only that one
	built.commit({{"set", {{"#card/color", "#000000"}, {"#tap/color", "#000000"}}}});
	CHECK(built.taken() == Causes{MorphCause::Revision});
	const affresco::MorphStatistics& after = built.window->morph().statistics();
	CHECK(after.captures == before.captures + 1);
	CHECK(after.lookBlends == before.lookBlends + 1);
	// After the layout the panel still has the colour the capture read: a morph finds no colour of its own to blend
	CHECK(card->color() == affresco::Color::hex(0xffffff));
	CHECK_FALSE(card->presentation().background.has_value());
	built.clock.advance(250.0);
	built.window->render();
	built.window->render();
	CHECK(card->color() == affresco::Color::hex(0x000000));
}

TEST_CASE("morph triggers: kit.morphMs reaches the window's Morph, with the theme and revisions") {
	Built built;
	CHECK(built.window->morph().timing().ms == 120);
	built.click("dark");
	CHECK(built.window->morph().timing().ms == 300);
	built.commit({{"set", {{"/tokens/kit.morphMs", 90}}}});
	CHECK(built.window->morph().timing().ms == 90);
}

TEST_CASE("morph triggers: a program's revision captures once") {
	lispapp::App app(R"lisp(
(defview logo "The logo." [] `(label#logo :text "Logo" :width 200 :height 30))
(defscreen main :state {:count 0} (panel#root ~(logo)))
)lisp");
	app.window->morph().setEnabled(true);
	Causes causes;
	std::uint64_t seen = app.runtime->lastUpdate().morphCaptures;
	CHECK(seen == 0);
	app.runtime->onUpdated.connect([&] {
		const affresco::format::UpdateStatistics& update = app.runtime->lastUpdate();
		if(update.morphCaptures == seen) return;
		seen = update.morphCaptures;
		causes.push_back(update.morphCause.value_or(MorphCause::Scrub));
	});
	app.write("logo", R"((defview logo "The logo." [] `(label#logo :text "Logo" :width 240 :height 30)))");
	app.settle();
	CHECK(causes == Causes{MorphCause::Revision});
	CHECK(app.runtime->find("logo")->bounds().width() == doctest::Approx(240.0));
}
