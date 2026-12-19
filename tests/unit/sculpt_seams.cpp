/// @file
/// The seams of Sculpt and Wire, before either does anything: the node keys `tucked` and `filter` read in JSON and in
/// a program, kept as written and refused when wrong or misplaced (what `tucked` does in a row, a column or a grid is
/// in tucked.cpp; `filter` narrows a collection: filter.cpp), and the API around them (Window::setTool() changes the
/// tool and tells once, Screen::sculpt() refuses a gesture on nothing, format::Wires offers only what is registered;
/// wires.cpp has the format's own "filter", sculpt_edits.cpp the gestures that land).

#include "Checker.hpp"
#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/format/Wires.hpp>
#include <affresco/lisp/Document.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// A screen with a search field and a column of cards filled by a repeat, with extra keys on its nodes.
/// @param column Keys for the column the repeat fills, as JSON members ending in a comma, or "".
/// @param card Keys for the repeated card, likewise.
/// @param root Keys for the root, likewise.
/// @return The document.
json cardsScreen(const std::string& column, const std::string& card = "", const std::string& root = "") {
	return json::parse(R"({
		"format": "affrescoui-screen", "version": 2,
		"state": { "search": "", "cards": [ { "name": "One", "id": "a" }, { "name": "Two", "id": "b" } ] },
		"root": { )" + root +
	                   R"("id": "root", "type": "column", "children": [
			{ "id": "search", "type": "textarea", "bind": "state.search", "height": 24 },
			{ "id": "cards", "type": "column", )" +
	                   column + R"("children": [
				{ )" + card +
	                   R"("repeat": { "for": "card", "in": "state.cards", "key": "id" },
				  "type": "label", "text": "{{card.name}}", "height": 20 }
			] },
			{ "id": "done", "type": "label", "text": "Done", "height": 24 }
		] }
	})");
}

/// The checker's findings for a document, one line each.
/// @param document The document.
/// @return The lines.
std::vector<std::string> findings(const json& document) {
	const auto found = affresco::format::check(document, document.value("state", json::object()), {});
	REQUIRE(found);
	std::vector<std::string> lines;
	if(!found) return lines; // never: REQUIRE has stopped the test, which clang-tidy can't tell
	for(const affresco::format::Finding& finding : *found) lines.push_back(finding.text());
	return lines;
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

/// A program's screen: a search field, and a column of cards from a repeat that the search narrows, beside a tucked
/// label.
constexpr std::string_view cardsProgram = R"((ns cards.index)

(defstate search "")
(defstate cards [{:name "One" :id "a"}])

(defscreen main "A search over a column of cards."
  (column
    (textarea#search :bind state.search)
    (column#cards :filter ~state.search
      ~(repeat [card state.cards :key card.id]
        `(label :text ~card.name :height 20)))
    (label#done :text "Done" :tucked true)))
)";

/// The first node of a tree that has a key, depth first.
/// @param node Where to start.
/// @param key The key.
/// @return It, or nullptr.
const json* nodeWith(const json& node, const std::string& key) {
	if(!node.is_structured()) return nullptr;
	if(node.is_object() && node.contains(key)) return &node;
	for(const json& child : node)
		if(const json* found = nodeWith(child, key)) return found;
	return nullptr;
}

} // namespace

TEST_CASE("sculpt seams: the checker takes \"tucked\" on a child and \"filter\" on a collection, nowhere else") {
	CHECK(findings(cardsScreen("")).empty());
	CHECK(findings(cardsScreen(R"("tucked": true,)")).empty());
	CHECK(findings(cardsScreen("", R"("tucked": "{{card.name == 'Two'}}",)")).empty());
	CHECK(findings(cardsScreen(R"("filter": "{{state.search}}",)")).empty()); // the node a repeat fills
	CHECK(findings(cardsScreen("", R"("filter": "on",)")).empty());           // the repeated node

	json list = cardsScreen("");
	list["root"]["children"][2] = {{"id", "list"}, {"type", "list"}, {"items", "{{state.cards}}"}, {"filter", "o"}};
	CHECK(findings(list).empty());

	const std::vector<std::string> root = findings(cardsScreen("", "", R"("tucked": true,)"));
	REQUIRE(root.size() == 1u);
	CHECK(root.front().starts_with("root.tucked: only a child of a row, a column, a grid or a stack can be tucked"));

	json label = cardsScreen("");
	label["root"]["children"][2]["filter"] = "x";
	const std::vector<std::string> elsewhere = findings(label);
	REQUIRE(elsewhere.size() == 1u);
	CHECK(elsewhere.front().starts_with("root.children[2].filter: only a collection has a filter"));

	const std::vector<std::string> unknown = findings(cardsScreen(R"("filter": "{{nothing.search}}",)"));
	REQUIRE(unknown.size() == 1u);
	CHECK(unknown.front().find("unknown variable 'nothing'") != std::string::npos);
}

TEST_CASE("sculpt seams: \"tucked\" and an empty \"filter\" build as written and change nothing drawn") {
	Built plain(cardsScreen(""));
	json marked = cardsScreen(R"("filter": "{{state.search}}",)", R"("tucked": false,)");
	marked["root"]["children"][2]["tucked"] = true;
	Built kept(marked);
	CHECK(kept.repository.document()["root"]["children"][1]["filter"] == "{{state.search}}");
	CHECK(kept.repository.document()["root"]["children"][2]["tucked"] == true);
	const auto shownChildren = [](const affresco::Panel& panel) {
		return std::ranges::count_if(panel.children(), [](const auto& child) { return child->isShown(); });
	};
	// A part tucked in the root stays where it is: the root is a panel, not a row, a column or a grid (tucked.cpp)
	for(const char* id : {"search", "cards", "done"}) {
		const affresco::Panel* before = plain.runtime.find(id);
		const affresco::Panel* after = kept.runtime.find(id);
		REQUIRE(before);
		REQUIRE(after);
		CHECK(after->frame() == before->frame());
		CHECK(after->isVisible() == before->isVisible());
		CHECK(shownChildren(*after) == shownChildren(*before)); // a drawer with nothing tucked isn't shown
	}

	json notBoolean = cardsScreen("");
	notBoolean["root"]["children"][2]["tucked"] = "yes";
	CHECK_THROWS_AS(Built{notBoolean}, affresco::DocumentError);
	CHECK_THROWS_AS(Built{cardsScreen(R"("filter": 3,)")}, affresco::DocumentError);

	json searched = cardsScreen(R"("filter": "{{state.search}}",)"); // a text narrows the cards (filter.cpp)
	searched["state"]["search"] = "TW";
	Built narrowed(searched);
	const affresco::Panel* cards = narrowed.runtime.find("cards");
	REQUIRE(cards);
	CHECK(cards->children().size() == 1u);
}

TEST_CASE("sculpt seams: a program's :tucked and :filter lower to the keys") {
	const json document =
	    affresco::lisp::buildDocument(affresco::lisp::readDocument(cardsProgram, "index.screen.lisp"));
	const json* cards = nodeWith(document["root"], "filter");
	REQUIRE(cards);
	CHECK((*cards)["filter"] == "{{state.search}}");
	const json* done = nodeWith(document["root"], "tucked");
	REQUIRE(done);
	CHECK((*done)["tucked"] == true);
	CHECK(findings(document).empty());
}

TEST_CASE("sculpt seams: the wires catalogue offers only what is registered, by name") {
	affresco::format::Wires wires;
	const affresco::format::Shape list;
	CHECK(wires.offers(nullptr, &list, "textarea", "list").empty());

	wires.registerWire({.behaviour = "filter", .label = "Filter the list"},
	                   [](const affresco::format::WireEnd& from, const affresco::format::WireEnd& to) {
		                   return from.kind == "textarea" && to.shape != nullptr;
	                   });
	wires.registerWire({.behaviour = "never", .label = "Never"}, {}); // no matcher: never applies
	const std::vector<affresco::format::WireOffer> offered = wires.offers(nullptr, &list, "textarea", "list");
	REQUIRE(offered.size() == 1u);
	CHECK(offered.front().behaviour == "filter");
	CHECK(offered.front().label == "Filter the list");
	CHECK(wires.offers(nullptr, nullptr, "textarea", "label").empty());
	CHECK(wires.offers(&list, &list, "list", "list").empty());

	wires.registerWire({.behaviour = "filter", .label = "Narrow"},
	                   [](const affresco::format::WireEnd&, const affresco::format::WireEnd&) { return true; });
	const std::vector<affresco::format::WireOffer> replaced = wires.offers(nullptr, nullptr, "row", "row");
	REQUIRE(replaced.size() == 1u); // replaced in place, not added
	CHECK(replaced.front().label == "Narrow");

	Built built(cardsScreen(""));
	CHECK(built.runtime.wires().offers(nullptr, &list, "textarea", "list").empty()); // a filter needs fields to match
}

TEST_CASE("sculpt seams: setTool changes the tool and tells once, and a gesture on nothing is refused without a "
          "change") {
	const ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock);
	CHECK(window->tool() == affresco::Tool::Use);
	std::vector<affresco::Tool> told;
	window->onToolChanged.connect([&](affresco::Tool tool) { told.push_back(tool); });
	for(const affresco::Tool tool : {affresco::Tool::Sculpt, affresco::Tool::Wire, affresco::Tool::Use}) {
		window->setTool(tool);
		CHECK(window->tool() == tool);
		window->setTool(tool); // the same tool again: no change, nothing told
	}
	CHECK(told == std::vector<affresco::Tool>{affresco::Tool::Sculpt, affresco::Tool::Wire, affresco::Tool::Use});
	told.clear();
	for(const affresco::Tool tool : {affresco::Tool::Ask, affresco::Tool::Lens}) {
		window->setTool(tool); // a pointing tool with no listener starting a pick: nothing to point with, back to Use
		CHECK(window->tool() == affresco::Tool::Use);
	}
	CHECK(told == std::vector<affresco::Tool>{affresco::Tool::Ask, affresco::Tool::Use, affresco::Tool::Lens,
	                                          affresco::Tool::Use});

	affresco::Screen screen = affresco::Screen::fromString(cardsScreen("").dump());
	const json before = screen.versions().document();
	const int revision = screen.revision();
	const std::vector<affresco::Gesture> gestures{
	    {.kind = affresco::GestureKind::Move, .toIndex = 0},
	    {.kind = affresco::GestureKind::Tuck},
	    {.kind = affresco::GestureKind::Untuck},
	    {.kind = affresco::GestureKind::Wire, .wire = {.from = "#search", .to = "#cards", .behaviour = "sort"}}};
	for(const affresco::Gesture& gesture : gestures) {
		const affresco::SculptResult result = screen.sculpt(gesture);
		CHECK(result.outcome == affresco::SculptOutcome::Refused);
		CHECK_FALSE(result.reason.empty());
		CHECK(result.revision == 0);
		CHECK(result.request.empty());
		CHECK(result.picks == json::array());
	}
	CHECK(screen.revision() == revision);
	CHECK(screen.versions().document() == before);
}
