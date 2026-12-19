/// @file
/// The Toolbox's Wire: the format's "filter" in the catalogue, the revision a wire describes (in JSON and in a
/// program's terms), the wires a screen shows, and the window's drag from one part to another that offers them.

#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/format/Wires.hpp>
#include <affresco/lisp/Document.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using affresco::format::describeWire;
using affresco::format::WireRevision;

namespace {

/// A screen with a search field and a column of cards filled by a repeat.
/// @param search Keys for the search field, as JSON members ending in a comma, or "".
/// @param column Keys for the column the repeat fills, likewise.
/// @return The document.
json cardsScreen(const std::string& search, const std::string& column = "") {
	return json::parse(R"({
		"format": "affrescoui-screen", "version": 2,
		"state": { "search": "", "cards": [ { "title": "One", "id": "a" }, { "title": "Two", "id": "b" } ] },
		"root": { "id": "root", "type": "column", "children": [
			{ "id": "search", "type": "textarea", )" +
	                   search + R"("height": 24 },
			{ "id": "cards", "type": "column", )" +
	                   column + R"("children": [
				{ "repeat": { "for": "card", "in": "state.cards", "key": "id" },
				  "type": "label", "text": "{{card.title}}", "height": 20 }
			] },
			{ "id": "done", "type": "label", "text": "Done", "height": 24 }
		] }
	})");
}

/// A document built on a headless window.
struct Built {
	ManualClock clock;                                                                ///< The window's time.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock); ///< Outlives the runtime.
	affresco::format::Rules rules;                                                    ///< The format's rules.
	affresco::vcs::Repository repository;                                             ///< The document.
	affresco::format::Runtime runtime;                                                ///< The panels.

	/// Builds a document and draws its first frame.
	/// @param document It.
	explicit Built(const json& document) : repository(rules, document), runtime(repository, ".") {
		runtime.build(*window);
		window->render();
	}
};

/// A program's screen: a search field bound to a state, and a column of cards it narrows.
constexpr std::string_view cardsProgram = R"((ns cards.index)

(defstate search "")
(defstate cards [{:title "One" :id "a"} {:title "Two" :id "b"}])

(defscreen main "A search over a column of cards."
  (column
    (textarea#search :bind state.search :height 24)
    (column#cards :filter ~state.search
      ~(repeat [card state.cards :key card.id]
        `(label :text ~card.title :height 20)))))
)";

/// The revision a wire describes, failing the test if it describes none.
/// @param described What describeWire() gave.
/// @return The revision.
WireRevision revisionOf(const std::variant<WireRevision, std::string>& described) {
	if(const auto* reason = std::get_if<std::string>(&described)) FAIL_CHECK(*reason);
	REQUIRE(std::holds_alternative<WireRevision>(described));
	return std::get<WireRevision>(described);
}

/// Why a wire describes no revision, failing the test if it describes one.
/// @param described What describeWire() gave.
/// @return The reason.
std::string reasonOf(const std::variant<WireRevision, std::string>& described) {
	REQUIRE(std::holds_alternative<std::string>(described));
	return std::get<std::string>(described);
}

/// The centre of a panel, in window coordinates.
/// @param panel The panel.
/// @return Its centre.
affresco::Vec2 centre(const affresco::Panel& panel) {
	const affresco::Rect box = panel.bounds();
	return {(box.left + box.right) / 2.0f, (box.top + box.bottom) / 2.0f};
}

} // namespace

TEST_CASE("wires: the format offers \"filter\" from a text input to records with fields to match") {
	const affresco::format::Wires wires;
	affresco::format::Shape cards;
	cards.roles = {{"title", "title"}};
	const std::vector<affresco::format::WireOffer> offered = wires.offers(nullptr, &cards, "textarea", "column");
	REQUIRE(offered.size() == 1u);
	CHECK(offered.front().behaviour == "filter");
	CHECK(offered.front().label == "Filter the list");
	for(const char* role : {"description", "tags"}) {
		affresco::format::Shape described;
		described.roles = {{role, "x"}};
		CHECK(wires.offers(nullptr, &described, "textarea", "list").size() == 1u);
	}

	CHECK(wires.offers(nullptr, &cards, "label", "column").empty());     // not from what writes no text
	CHECK(wires.offers(nullptr, nullptr, "textarea", "column").empty()); // not to what shows no collection
	affresco::format::Shape dated;
	dated.roles = {{"date", "due"}};
	CHECK(wires.offers(nullptr, &dated, "textarea", "list").empty()); // nothing a filter matches
	affresco::format::Shape series = cards;
	series.kind = affresco::format::ShapeKind::Series;
	CHECK(wires.offers(nullptr, &series, "textarea", "list").empty());
	CHECK(affresco::format::filterMatches({.shape = nullptr, .kind = "textarea"}, {.shape = &cards, .kind = "list"}));
}

TEST_CASE("wires: a wire from a bound input sets the list's filter to the state it writes") {
	const json document = cardsScreen(R"("bind": "state.search",)");
	const WireRevision revision = revisionOf(describeWire(document, "#search", "#cards", "filter"));
	CHECK(revision.state.empty());
	CHECK(revision.stateForm.empty());
	REQUIRE(revision.keys.size() == 1u);
	CHECK(revision.keys[0].address == "#cards");
	CHECK(revision.keys[0].key == "filter");
	CHECK(revision.keys[0].value == "{{state.search}}");
	CHECK(revision.keys[0].form == "~state.search");
	CHECK(revision.message == "Sculpt: wired #search to #cards (filter)");
	CHECK(affresco::format::jsonEdits(revision) ==
	      json{{"message", revision.message}, {"set", {{"#cards/filter", "{{state.search}}"}}}});

	affresco::Screen screen = affresco::Screen::fromString(document.dump());
	std::string error;
	CHECK_MESSAGE(screen.applyRevision(affresco::format::jsonEdits(revision).dump(), &error), error);
	CHECK(screen.versions().document()["root"]["children"][1]["filter"] == "{{state.search}}");

	const WireRevision byPointer = revisionOf(describeWire(document, "/root/children/0", "/root/children/1", "filter"));
	REQUIRE(byPointer.keys.size() == 1u);
	CHECK(byPointer.keys[0].address == "/root/children/1");
}

TEST_CASE("wires: a wire from an unbound input adds a state of its own, never one there is") {
	json document = cardsScreen("");
	const WireRevision added = revisionOf(describeWire(document, "#search", "#cards", "filter"));
	CHECK(added.state == "search2"); // "search" is taken
	CHECK(added.stateForm == "(defstate search2 \"\")");
	REQUIRE(added.keys.size() == 2u);
	CHECK(added.keys[0].address == "#search");
	CHECK(added.keys[0].key == "bind");
	CHECK(added.keys[0].value == "state.search2");
	CHECK(added.keys[0].form == "state.search2");
	CHECK(added.keys[1].value == "{{state.search2}}");
	CHECK(added.keys[1].form == "~state.search2");
	const json edits = affresco::format::jsonEdits(added);
	CHECK(edits["set"] ==
	      json{{"/state/search2", ""}, {"#search/bind", "state.search2"}, {"#cards/filter", "{{state.search2}}"}});

	affresco::Screen screen = affresco::Screen::fromString(document.dump());
	std::string error;
	CHECK_MESSAGE(screen.applyRevision(edits.dump(), &error), error);
	CHECK(json::parse(screen.stateJson())["search2"] == ""); // a revision's /state/ is live, versioned data
	CHECK(screen.versions().document()["root"]["children"][0]["bind"] == "state.search2");
	CHECK(revisionOf(describeWire(document, "#search", "#cards", "filter", json::parse(screen.stateJson()))).state ==
	      "search3"); // a live state's name is taken too

	document["state"].erase("search");
	CHECK(revisionOf(describeWire(document, "#search", "#cards", "filter")).state == "search");
	for(int number = 2; number <= 999; ++number) document["state"]["search" + std::to_string(number)] = "";
	document["state"]["search"] = "";
	CHECK(reasonOf(describeWire(document, "#search", "#cards", "filter")) ==
	      "Every name for the input's new state is taken.");
}

TEST_CASE("wires: a new state's name is short, plain and never a path") {
	json document = cardsScreen("");
	const auto nameFor = [&](const std::string& id) {
		document["root"]["children"][0]["id"] = id;
		return revisionOf(describeWire(document, "#" + id, "#cards", "filter")).state;
	};
	CHECK(nameFor("search-box") == "searchBox");
	CHECK(nameFor("a/b~0..x") == "aB0X");
	CHECK(nameFor("../../state") == "state");
	CHECK(nameFor("9lives") == "lives");
	CHECK(nameFor("---") == "text");
	CHECK(nameFor("caf\xc3\xa9 name") == "cafName");
	const std::string longest = nameFor(std::string(200, 'q'));
	CHECK(longest.size() <= affresco::format::maxWireStateName);
	CHECK(longest.size() + 3u <= affresco::format::maxWireStateName); // room for a number up to 999
	for(const std::string& name : {nameFor("a/b~0..x"), nameFor("x y.z[0]")})
		CHECK(name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") ==
		      std::string::npos);
}

TEST_CASE("wires: a wire that can't be made says why, and describes nothing") {
	const json document = cardsScreen(R"("bind": "state.search",)");
	CHECK(reasonOf(describeWire(document, "#search", "#cards", "sort")) ==
	      "A wire can't do that: only filter is known.");
	CHECK(reasonOf(describeWire(document, "#cards", "#cards", "filter")) == "A wire joins two different parts.");
	CHECK(reasonOf(describeWire(document, "#nothing", "#cards", "filter")) == "No part is at #nothing.");
	CHECK(reasonOf(describeWire(document, "#search", "/root/children/9", "filter")) ==
	      "No part is at /root/children/9.");
	CHECK(reasonOf(describeWire(document, "#search", "/root/~x", "filter")) == "No part is at /root/~x.");
	const std::string longAddress = "#" + std::string(500, 'a');
	CHECK(reasonOf(describeWire(document, longAddress, "#cards", "filter")).size() < 100u); // quoted, cut short

	for(const char* bind :
	    {R"("bind": "data.items",)", R"("bind": "state.cards[0].title",)", R"("bind": "state.",)", R"("bind": 3,)"})
		CHECK(reasonOf(describeWire(cardsScreen(bind), "#search", "#cards", "filter")) ==
		      "The input writes something a filter can't read: only a state, like state.search.");
}

TEST_CASE("wires: a screen shows each list whose filter reads what an input writes") {
	const Built none(cardsScreen(R"("bind": "state.search",)"));
	CHECK(none.runtime.wireLinks().empty());

	Built wired(cardsScreen(R"("bind": "state.search",)", R"("filter": "{{state.search}}",)"));
	const std::vector<affresco::format::WireLink> links = wired.runtime.wireLinks();
	REQUIRE(links.size() == 1u);
	CHECK(links[0].from == wired.runtime.find("search"));
	CHECK(links[0].to == wired.runtime.find("cards"));
	CHECK(links[0].behaviour == "filter");

	const Built other(cardsScreen(R"("bind": "state.query",)", R"("filter": "{{state.search}}",)"));
	CHECK(other.runtime.wireLinks().empty()); // it reads what no input writes
	const Built expression(cardsScreen(R"("bind": "state.search",)", R"("filter": "{{state.search + 'x'}}",)"));
	CHECK(expression.runtime.wireLinks().empty()); // not a plain state: no line to draw

	const json program = affresco::lisp::buildDocument(affresco::lisp::readDocument(cardsProgram, "index.screen.lisp"));
	Built lisp(program);
	const std::vector<affresco::format::WireLink> lispLinks = lisp.runtime.wireLinks();
	REQUIRE(lispLinks.size() == 1u);
	CHECK(lispLinks[0].from == lisp.runtime.find("search"));
	CHECK(lispLinks[0].to == lisp.runtime.find("cards"));
}

// NOLINTBEGIN(bugprone-unchecked-optional-access): REQUIRE checks each optional first, and a missed one
// throws, failing the test
TEST_CASE("wires: a wire drawn between two panels names their parts and offers what it can do") {
	Built built(cardsScreen(R"("bind": "state.search",)"));
	const affresco::Panel* search = built.runtime.find("search");
	const affresco::Panel* cards = built.runtime.find("cards");
	const affresco::Panel* done = built.runtime.find("done");
	REQUIRE(search);
	REQUIRE(cards);
	REQUIRE(done);
	REQUIRE_FALSE(cards->children().empty());

	const std::optional<affresco::format::WireAt> found = built.runtime.wireAt(*search, *cards->children().front());
	REQUIRE(found.has_value());
	const affresco::format::WireAt& wire = found.value();
	CHECK(wire.from == "#search");
	CHECK(wire.to == "/root/children/1/children/0"); // the collection, as written: the repeat
	REQUIRE(wire.offers.size() == 1u);
	CHECK(wire.offers[0].behaviour == "filter");
	const WireRevision revision =
	    revisionOf(describeWire(built.repository.document(), wire.from, wire.to, wire.offers[0].behaviour));
	CHECK(revision.keys.back().address == "/root/children/1/children/0");

	const std::optional<affresco::format::WireAt> toLabel = built.runtime.wireAt(*search, *done);
	REQUIRE(toLabel.has_value());
	CHECK(toLabel.value().to == "#done");
	CHECK(toLabel.value().offers.empty());
	CHECK_FALSE(built.runtime.wireAt(*search, *search));
}
// NOLINTEND(bugprone-unchecked-optional-access)

namespace {

/// A headless window with two parts and a Wire handler that records what it is asked and what is chosen.
struct WireWindow {
	ManualClock clock{};                        ///< The window's clock.
	std::unique_ptr<affresco::Window> window{}; ///< The window.
	affresco::Panel* from = nullptr;            ///< The part a wire starts at.
	affresco::Panel* to = nullptr;              ///< The part it ends at.
	int heard = 0;                              ///< The buttons the two parts heard.
	std::vector<std::pair<const affresco::Panel*, const affresco::Panel*>> asked{}; ///< The offers asked for.
	std::vector<std::size_t> chosen{};                                              ///< The options chosen.
	std::vector<affresco::WireEnds> shown{}; ///< The wires the handler says there are.

	/// Builds the window, its two parts and the handler, and draws once.
	WireWindow()
	    : window(createHeadlessWindow(400, 300, clock)), from(&window->root().add<affresco::Panel>()),
	      to(&window->root().add<affresco::Panel>()) {
		from->setPosition(affresco::px(10), affresco::px(10));
		from->setSize(affresco::px(80), affresco::px(30));
		to->setPosition(affresco::px(200), affresco::px(150));
		to->setSize(affresco::px(100), affresco::px(60));
		from->onMouseButton.connect([this](const affresco::MouseButtonEvent&) { ++heard; });
		to->onMouseButton.connect([this](const affresco::MouseButtonEvent&) { ++heard; });
		window->setWiring({
		    .offers =
		        [this](const affresco::Panel& start, const affresco::Panel& end) {
			        asked.emplace_back(&start, &end);
			        affresco::WireMenu menu;
			        menu.options.options = {{.id = "filter", .label = "Filter the list", .icon = {}}};
			        menu.chosen = [this](std::size_t option) { chosen.push_back(option); };
			        return menu;
		        },
		    .wires = [this] { return shown; },
		});
		window->render();
	}

	/// Presses or releases the left button.
	/// @param at Where.
	/// @param action Press or Release.
	void press(affresco::Vec2 at, affresco::Action action) const {
		window->routeMouseButton({affresco::MouseButton::Left, action, {}, at});
	}

	/// Presses and releases a key.
	/// @param key The key.
	void tap(affresco::Key key) const {
		window->routeKey({key, 0, affresco::Action::Press, affresco::Mods{}});
		window->routeKey({key, 0, affresco::Action::Release, affresco::Mods{}});
	}

	/// Drags from the first part to the second with Tool::Wire.
	void drag() const {
		window->setTool(affresco::Tool::Wire);
		press(centre(*from), affresco::Action::Press);
		window->routeMouseMove(centre(*to));
		press(centre(*to), affresco::Action::Release);
	}
};

} // namespace

TEST_CASE("wires: with Tool::Use a drag is the app's, and no wire is drawn") {
	WireWindow w;
	w.shown = {{.from = w.from, .to = w.to}};
	w.press(centre(*w.from), affresco::Action::Press);
	w.window->routeMouseMove(centre(*w.to));
	w.press(centre(*w.to), affresco::Action::Release);
	w.window->render();
	CHECK(w.heard == 2);
	CHECK(w.asked.empty());
	CHECK(w.window->wiresLayer() == nullptr);
}

TEST_CASE("wires: with Tool::Wire a drag draws a line, and the release offers the wire's menu") {
	WireWindow w;
	w.window->setTool(affresco::Tool::Wire);
	w.press(centre(*w.from), affresco::Action::Press);
	w.window->routeMouseMove(centre(*w.to));
	w.window->render();
	REQUIRE(w.window->wiresLayer() != nullptr);
	CHECK_FALSE(w.window->wiresLayer()->children().empty());
	w.press(centre(*w.to), affresco::Action::Release);
	CHECK(w.heard == 0); // the app hears none of it
	REQUIRE(w.asked.size() == 1u);
	CHECK(w.asked[0].first == w.from);
	CHECK(w.asked[0].second == w.to);
	REQUIRE(w.window->choosing());
	w.tap(affresco::Key::Enter);
	CHECK_FALSE(w.window->choosing());
	CHECK(w.chosen == std::vector<std::size_t>{0});
	w.window->render();
	CHECK(w.window->wiresLayer() == nullptr); // the line is gone with the release
}

TEST_CASE("wires: a drag that ends nowhere, or a menu closed or empty, chooses nothing") {
	WireWindow w;
	SUBCASE("closing the menu") {
		w.drag();
		REQUIRE(w.window->choosing());
		w.tap(affresco::Key::Escape);
		CHECK_FALSE(w.window->choosing());
		CHECK(w.chosen.empty());
	}
	SUBCASE("a release on the same part, on nothing, or after Escape") {
		w.window->setTool(affresco::Tool::Wire);
		w.press(centre(*w.from), affresco::Action::Press);
		w.press(centre(*w.from), affresco::Action::Release);
		w.press(centre(*w.from), affresco::Action::Press);
		w.press({390.0f, 290.0f}, affresco::Action::Release); // the window's own background
		w.press(centre(*w.from), affresco::Action::Press);
		w.window->routeKey({affresco::Key::Escape, 0, affresco::Action::Press, affresco::Mods{}});
		w.press(centre(*w.to), affresco::Action::Release);
		CHECK(w.asked.empty());
		CHECK_FALSE(w.window->choosing());
		CHECK(w.heard == 0);
	}
	SUBCASE("a part destroyed while the line is drawn") {
		w.window->setTool(affresco::Tool::Wire);
		w.press(centre(*w.from), affresco::Action::Press);
		w.window->routeMouseMove({300.0f, 250.0f});
		w.window->root().removeChildren(); // both parts: the line has nowhere to start
		w.window->render();
		CHECK(w.window->wiresLayer() == nullptr);
		w.press({300.0f, 250.0f}, affresco::Action::Release);
		CHECK(w.asked.empty());
	}
	SUBCASE("a menu with no option") {
		w.window->setWiring(
		    {.offers = [](const affresco::Panel&, const affresco::Panel&) { return affresco::WireMenu{}; },
			 .wires = {}});
		w.drag();
		CHECK_FALSE(w.window->choosing());
	}
}

TEST_CASE("wires: in Sculpt and Wire the wires there are are drawn; in Use, Ask and Lens they aren't") {
	WireWindow w;
	w.shown = {{.from = w.from, .to = w.to}};
	for(const affresco::Tool tool : {affresco::Tool::Sculpt, affresco::Tool::Wire}) {
		w.window->setTool(tool);
		w.window->render();
		REQUIRE(w.window->wiresLayer() != nullptr);
		CHECK(w.window->wiresLayer()->children().size() == 4u); // two segments and two ends
	}
	for(const affresco::Tool tool : {affresco::Tool::Use, affresco::Tool::Ask, affresco::Tool::Lens}) {
		w.window->setTool(tool);
		w.window->render();
		CHECK(w.window->wiresLayer() == nullptr);
	}
}
