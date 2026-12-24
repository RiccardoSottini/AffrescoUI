/// @file
/// Sculpt and Style's gestures as revisions (Screen::sculpt()): a part moved among its siblings, parts tucked and
/// brought back, parts made translucent, raised or given momentum, each one revision by the person, in a JSON document
/// as compact operations and in a program as its definitions' text; a part neither writes literally is a request for
/// the assistant; and undo gives the document back byte for byte. Over test screens in both notations and over Flow.

#include <affresco/affresco.hpp>
#include <affresco/lisp/Document.hpp>

#include "Picks.hpp"
#include "SculptEdits.hpp"
#include "SculptStyle.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// NOLINTBEGIN(bugprone-unchecked-optional-access): REQUIRE checks each optional first, and a missed one
// fails the test rather than reading an empty value

using affresco::Gesture;
using affresco::GestureKind;
using affresco::json;
using affresco::SculptOutcome;
using affresco::SculptResult;

namespace {

/// The test screen in JSON: a row of three buttons, a row whose middle button is like the others, a search field
/// that writes nothing, and a column of cards a repeat makes.
constexpr std::string_view cardsJson = R"({
	"format": "affrescoui-screen", "version": 2,
	"state": { "search": "", "cards": [ { "name": "One", "id": "a" }, { "name": "Two", "id": "b" } ] },
	"root": { "id": "root", "type": "column", "children": [
		{ "id": "buttons", "type": "row", "height": 24, "children": [
			{ "id": "a", "type": "label", "text": "A" },
			{ "id": "b", "type": "label", "text": "B" },
			{ "id": "c", "type": "label", "text": "C" }
		] },
		{ "id": "tools", "type": "row", "height": 24, "children": [
			{ "id": "first", "type": "label", "text": "First" },
			{ "id": "middle", "type": "label", "text": "Middle" },
			{ "id": "last", "type": "label", "text": "Last" }
		] },
		{ "id": "search", "type": "textarea", "height": 24 },
		{ "id": "cards", "type": "column", "children": [
			{ "id": "card", "repeat": { "for": "card", "in": "state.cards", "key": "id" },
			  "type": "label", "text": "{{card.name}}", "height": 20 }
		] }
	] }
})";

/// The same screen as a program, but for the tools' middle button, which a view's call makes.
constexpr std::string_view cardsLisp = R"((ns cards.index)

(defstate search "")
(defstate cards [{:name "One" :id "a"} {:name "Two" :id "b"}])

(defview middle-button "The middle tool." []
  `(label#middle :text "Middle"))

(defview tools "A row of tools; a view's call makes the middle one." []
  `(row#tools :height 24
     (label#first :text "First")
     ~(middle-button)
     (label#last :text "Last")))

(defscreen main "A row of buttons, the tools, a search field and a column of cards."
  (column#root
    (row#buttons :height 24
      ;; the first button
      (label#a :text "A")
      (label#b :text "B")
      (label#c :text "C"))
    ~(tools)
    (textarea#search :height 24)
    (column#cards
      ~(repeat [card state.cards :key card.id]
        `(label#card :text ~card.name :height 20)))))
)";

/// A screen of the test in a notation.
/// @param lisp Whether the program's.
/// @return The screen, not built.
affresco::Screen cardsScreen(bool lisp) {
	if(!lisp) return affresco::Screen::fromString(cardsJson);
	return affresco::Screen::fromString(affresco::lisp::jsonText(cardsLisp, "index.screen.lisp"));
}

/// An example app, loaded as the host opens it.
/// @param notation "json" or "lisp".
/// @return Flow, not built.
affresco::Screen flowScreen(const std::string& notation) {
	const std::filesystem::path folder = std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / "flow" / notation;
	return affresco::Screen::fromApp(folder, {}, affresco::Screen::History::InMemory);
}

/// A node of the document as built.
/// @param screen The screen.
/// @param id Its id.
/// @return It.
json nodeOf(affresco::Screen& screen, std::string_view id) {
	const json& document = screen.versions().document();
	const std::optional<std::string> pointer = affresco::format::nodePointer(document, id);
	REQUIRE(pointer.has_value());
	return document.at(json::json_pointer(pointer.value_or(std::string())));
}

/// The ids of a node's children in the document as built.
/// @param screen The screen.
/// @param id The node's id.
/// @return The ids, in order ("" for one without).
std::vector<std::string> childIds(affresco::Screen& screen, std::string_view id) {
	std::vector<std::string> ids;
	const json node = nodeOf(screen, id); // held: a loop over a temporary's member would read freed memory
	for(const json& child : node.at("children")) ids.push_back(child.value("id", std::string()));
	return ids;
}

/// Checks a gesture lands as the person's revision with a message, then undoes it and checks the document is back,
/// byte for byte.
/// @param screen The screen.
/// @param gesture The gesture.
/// @param message The revision's message.
/// @param check Checks the document after the gesture.
template <typename Check>
void landsAndUndoes(affresco::Screen& screen, const Gesture& gesture, const std::string& message, Check check) {
	const std::string before = screen.versions().sourceDocument().dump();
	const std::string built = screen.versions().document().dump();
	const int revision = screen.revision();
	const SculptResult result = screen.sculpt(gesture);
	if(result.outcome != SculptOutcome::Landed)
		MESSAGE(std::string("reason: " + result.reason + ", request: " + result.request));
	REQUIRE(result.outcome == SculptOutcome::Landed);
	CHECK(result.revision == revision + 1);
	CHECK(result.proposal == 0);
	CHECK(screen.versions().head().author == "user");
	CHECK(screen.versions().head().message == message);
	check();
	std::string error;
	REQUIRE(screen.undo(&error));
	CHECK(screen.versions().sourceDocument().dump() == before);
	CHECK(screen.versions().document().dump() == built);
}

/// Checks a gesture is refused, and nothing changed.
/// @param screen The screen.
/// @param gesture The gesture.
void refused(affresco::Screen& screen, const Gesture& gesture) {
	const std::string before = screen.versions().sourceDocument().dump();
	const int revision = screen.revision();
	const SculptResult result = screen.sculpt(gesture);
	CHECK(result.outcome == SculptOutcome::Refused);
	CHECK_FALSE(result.reason.empty());
	CHECK(screen.revision() == revision);
	CHECK(screen.versions().sourceDocument().dump() == before);
}

/// Checks a gesture is a request for the assistant naming its parts, and nothing changed.
/// @param screen The screen.
/// @param gesture The gesture.
/// @param parts The parts' addresses the request's picks name.
/// @return The request.
std::string asked(affresco::Screen& screen, const Gesture& gesture, const std::vector<std::string>& parts) {
	const std::string before = screen.versions().sourceDocument().dump();
	const int revision = screen.revision();
	const SculptResult result = screen.sculpt(gesture);
	INFO(result.reason);
	CHECK(result.outcome == SculptOutcome::Ask);
	CHECK_FALSE(result.request.empty());
	REQUIRE(result.picks.size() == parts.size());
	for(std::size_t i = 0; i < parts.size(); ++i) CHECK(result.picks[i]["node"] == parts[i]);
	CHECK(screen.revision() == revision);
	CHECK(screen.versions().sourceDocument().dump() == before);
	return result.request;
}

} // namespace

TEST_CASE("sculpt edits: a move lands as one revision by the person, in either notation, and undo gives it back") {
	for(const bool lisp : {false, true}) {
		INFO((lisp ? "lisp" : "json"));
		affresco::Screen screen = cardsScreen(lisp);
		landsAndUndoes(screen, {.kind = GestureKind::Move, .addresses = {"#c"}, .toIndex = 0},
		               "Sculpt: moved c to place 1 of its row",
		               [&] { CHECK(childIds(screen, "buttons") == std::vector<std::string>{"c", "a", "b"}); });
		landsAndUndoes(screen, {.kind = GestureKind::Move, .addresses = {"#a"}, .toIndex = 2},
		               "Sculpt: moved a to place 3 of its row",
		               [&] { CHECK(childIds(screen, "buttons") == std::vector<std::string>{"b", "c", "a"}); });
		landsAndUndoes(screen, {.kind = GestureKind::Move, .addresses = {"/root/children/0/children/1"}, .toIndex = 0},
		               "Sculpt: moved b to place 1 of its row",
		               [&] { CHECK(childIds(screen, "buttons") == std::vector<std::string>{"b", "a", "c"}); });
	}
}

TEST_CASE("sculpt edits: a JSON move is one RFC 6902 move; a program's keeps the comment with its form") {
	affresco::Screen document = cardsScreen(false);
	REQUIRE(document.sculpt({.kind = GestureKind::Move, .addresses = {"#c"}, .toIndex = 0}).outcome ==
	        SculptOutcome::Landed);
	CHECK(childIds(document, "buttons") == std::vector<std::string>{"c", "a", "b"});
	const affresco::format::SculptPlan plan = affresco::format::planMove(
	    {.built = &document.versions().document(), .source = &document.versions().sourceDocument()}, "#c", 2);
	REQUIRE(plan.step == affresco::format::SculptStep::Edit);
	CHECK(plan.patch == json::parse(R"([{"op": "move", "from": "/root/children/0/children/0",
		"path": "/root/children/0/children/2"}])"));

	affresco::Screen program = cardsScreen(true);
	REQUIRE(program.sculpt({.kind = GestureKind::Move, .addresses = {"#a"}, .toIndex = 2}).outcome ==
	        SculptOutcome::Landed);
	const std::string text = program.versions().sourceDocument()["program"]["index.screen.lisp"]["main"];
	const std::size_t comment = text.find(";; the first button");
	const std::size_t a = text.find("(label#a");
	REQUIRE(comment != std::string::npos);
	CHECK(text.find("(label#c") < comment);
	CHECK(comment < a);
	const affresco::format::SculptPlan edit = affresco::format::planMove(
	    {.built = &program.versions().document(), .source = &program.versions().sourceDocument()}, "#c",
	    0); // b, c, a: c to the front
	INFO(edit.text);
	REQUIRE(edit.step == affresco::format::SculptStep::Edit);
	REQUIRE(edit.patch.size() == 1);
	CHECK(edit.patch[0]["op"] == "replace");
	CHECK(edit.patch[0]["path"] == "/program/index.screen.lisp/main");
}

TEST_CASE("sculpt edits: tuck and untuck set and remove the key, in either notation") {
	for(const bool lisp : {false, true}) {
		INFO((lisp ? "lisp" : "json"));
		affresco::Screen screen = cardsScreen(lisp);
		landsAndUndoes(screen, {.kind = GestureKind::Tuck, .addresses = {"#a", "#c", "#a", "#middle"}},
		               "Sculpt: tucked a, c, middle", [&] {
			               CHECK(nodeOf(screen, "a")["tucked"] == true);
			               CHECK(nodeOf(screen, "c")["tucked"] == true);
			               CHECK(nodeOf(screen, "middle")["tucked"] == true);
			               CHECK_FALSE(nodeOf(screen, "b").contains("tucked"));
		               });
		REQUIRE(screen.sculpt({.kind = GestureKind::Tuck, .addresses = {"#b"}}).outcome == SculptOutcome::Landed);
		refused(screen, {.kind = GestureKind::Tuck, .addresses = {"#b"}});   // tucked already
		refused(screen, {.kind = GestureKind::Untuck, .addresses = {"#a"}}); // not tucked
		landsAndUndoes(screen, {.kind = GestureKind::Untuck, .addresses = {"#b"}}, "Sculpt: untucked b",
		               [&] { CHECK_FALSE(nodeOf(screen, "b").contains("tucked")); });
	}
}

TEST_CASE("sculpt edits: a part not written literally is a request for the assistant, with its pick") {
	for(const bool lisp : {false, true}) {
		INFO((lisp ? "lisp" : "json"));
		affresco::Screen screen = cardsScreen(lisp);
		CHECK(asked(screen, {.kind = GestureKind::Move, .addresses = {"#card"}, .toIndex = 0}, {"#card"})
		          .starts_with("Move this part to place 1"));
		asked(screen, {.kind = GestureKind::Tuck, .addresses = {"#a", "#card"}}, {"#card"});
		asked(screen, {.kind = GestureKind::Move, .addresses = {"#made-at-run-time"}, .toIndex = 0},
		      {"#made-at-run-time"});
	}
	// In the program, a view's call makes the tools' middle button: its siblings can't be moved around it as written.
	affresco::Screen program = cardsScreen(true);
	const std::string request =
	    asked(program, {.kind = GestureKind::Move, .addresses = {"#last"}, .toIndex = 0}, {"#last"});
	CHECK(request.find("siblings") != std::string::npos);
	affresco::Screen document = cardsScreen(false);
	CHECK(document.sculpt({.kind = GestureKind::Move, .addresses = {"#last"}, .toIndex = 0}).outcome ==
	      SculptOutcome::Landed);
}

TEST_CASE("sculpt edits: what isn't a gesture on a part is refused, and changes nothing") {
	affresco::Screen screen = cardsScreen(false);
	refused(screen, {.kind = GestureKind::Move, .addresses = {"#a"}, .toIndex = 0});    // already there
	refused(screen, {.kind = GestureKind::Move, .addresses = {"#a"}, .toIndex = 3});    // no such place
	refused(screen, {.kind = GestureKind::Move, .addresses = {"#a", "#b"}});            // two parts
	refused(screen, {.kind = GestureKind::Move, .addresses = {"#root"}, .toIndex = 0}); // no siblings
	refused(screen, {.kind = GestureKind::Move, .addresses = {"/program/x/y"}});
	refused(screen, {.kind = GestureKind::Move, .addresses = {"/nowhere"}});
	refused(screen, {.kind = GestureKind::Move, .addresses = {std::string(600, 'x')}});
	refused(screen, {.kind = GestureKind::Tuck});
	refused(screen, {.kind = GestureKind::Tuck, .addresses = std::vector<std::string>(300, "#a")});
	refused(screen, {.kind = GestureKind::Tuck, .addresses = {"#root"}});
}

TEST_CASE("sculpt edits: the person's gesture skips review, but a deny rule refuses it with its reason") {
	json document = json::parse(cardsJson);
	document["permissions"] = {{"allow", {"studio"}}, {"reviewers", {"studio"}}, {"deny", {"*(#c)", "user(#tools)"}}};
	affresco::Screen screen = affresco::Screen::fromString(document.dump());
	// No rule allows `user`, but the person reviews their own hand edits: it lands on main, not as a proposal.
	landsAndUndoes(screen, {.kind = GestureKind::Tuck, .addresses = {"#a"}}, "Sculpt: tucked a",
	               [&] { CHECK(screen.proposals().empty()); });
	for(const Gesture& gesture : {Gesture{.kind = GestureKind::Tuck, .addresses = {"#c"}},
	                              Gesture{.kind = GestureKind::Move, .addresses = {"#last"}, .toIndex = 0}}) {
		const int revision = screen.revision();
		const SculptResult result = screen.sculpt(gesture);
		INFO(result.reason);
		CHECK(result.outcome == SculptOutcome::Refused);
		CHECK(result.reason.find("permission denied") != std::string::npos);
		CHECK(screen.revision() == revision);
		CHECK(screen.proposals().empty());
	}
}

TEST_CASE("sculpt edits: in the Plan mode a gesture waits as a proposal, and main is unchanged") {
	affresco::Screen screen = cardsScreen(false);
	screen.setMode(affresco::Mode::Plan);
	const std::string before = screen.versions().sourceDocument().dump();
	const SculptResult result = screen.sculpt({.kind = GestureKind::Tuck, .addresses = {"#a"}});
	CHECK(result.outcome == SculptOutcome::Landed);
	CHECK(result.proposal != 0);
	CHECK(screen.proposals().size() == 1);
	CHECK(screen.revision() == 0);
	CHECK(screen.versions().sourceDocument().dump() == before);
}

TEST_CASE("sculpt edits: Flow, in both notations: move and tuck a detail action, and undo") {
	for(const std::string notation : {"json", "lisp"}) {
		INFO(notation);
		affresco::Screen screen = flowScreen(notation);
		landsAndUndoes(screen, {.kind = GestureKind::Tuck, .addresses = {"#detailEdit", "#detailNotesEdit"}},
		               "Sculpt: tucked detailEdit, detailNotesEdit",
		               [&] { CHECK(nodeOf(screen, "detailEdit")["tucked"] == true); });
		const Gesture move{.kind = GestureKind::Move, .addresses = {"#detailMore"}, .toIndex = 0};
		if(notation == "json") {
			landsAndUndoes(screen, move, "Sculpt: moved detailMore to place 1 of its row",
			               [&] { CHECK(childIds(screen, "detailActions").front() == "detailMore"); });
		} else {
			asked(screen, move, {"#detailMore"}); // views' calls make some of its siblings
		}
	}
}

namespace {

/// Rewrites the program's main definition as an author: the third button's text changes, so the definition is theirs.
/// @param screen The screen, on the program.
/// @param author Who writes it.
/// @param name The third button's new text.
void writeMain(affresco::Screen& screen, const std::string& author, const std::string& name) {
	std::string text = screen.versions().sourceDocument()["program"]["index.screen.lisp"]["main"];
	const std::string from = "(label#c :text \"";
	const std::size_t at = text.find(from);
	REQUIRE(at != std::string::npos);
	const std::size_t start = at + from.size();
	text.replace(start, text.find('"', start) - start, name);
	const json revision = {
	    {"author", author}, {"message", "Rename C"}, {"set", {{"/program/index.screen.lisp/main", text}}}};
	REQUIRE(screen.versions().commit(revision) == std::nullopt);
}

/// Who the program's main definition runs as.
/// @param screen The screen, on the program.
/// @return Its author, as the program is credited (VersionControl::programAuthors()).
std::string mainAuthor(affresco::Screen& screen) {
	return screen.versions().programAuthors()["index.screen.lisp"]["main"].get<std::string>();
}

} // namespace

TEST_CASE("sculpt edits: a gesture on an agent's definition leaves its code the agent's, though the person made it") {
	affresco::Screen screen = cardsScreen(true);
	writeMain(screen, "agent/x", "Sea");
	REQUIRE(mainAuthor(screen) == "agent/x");
	REQUIRE(screen.sculpt({.kind = GestureKind::Tuck, .addresses = {"#a"}}).outcome == SculptOutcome::Landed);
	CHECK(nodeOf(screen, "a")["tucked"] == true);
	CHECK(screen.versions().head().author == "user"); // the history says who did it
	CHECK(mainAuthor(screen) == "agent/x");           // the code runs as who wrote it
	REQUIRE(screen.sculpt({.kind = GestureKind::Move, .addresses = {"#b"}, .toIndex = 0}).outcome ==
	        SculptOutcome::Landed);
	CHECK(mainAuthor(screen) == "agent/x");
	REQUIRE(screen.sculpt({.kind = GestureKind::Untuck, .addresses = {"#a"}}).outcome == SculptOutcome::Landed);
	CHECK(mainAuthor(screen) == "agent/x");
	// The person's own rewrite, not a gesture, makes it theirs, as before
	writeMain(screen, "user", "See");
	CHECK(mainAuthor(screen) == "user");
}

TEST_CASE("sculpt edits: a gesture keeps a person's or the file's definition as it was credited") {
	affresco::Screen screen = cardsScreen(true);
	REQUIRE(screen.sculpt({.kind = GestureKind::Tuck, .addresses = {"#a"}}).outcome == SculptOutcome::Landed);
	CHECK(mainAuthor(screen) == "file");
	writeMain(screen, "user", "See");
	REQUIRE(screen.sculpt({.kind = GestureKind::Tuck, .addresses = {"#b"}}).outcome == SculptOutcome::Landed);
	CHECK(mainAuthor(screen) == "user");
}

TEST_CASE("sculpt edits: in the Plan mode, a gesture's preview and merge keep an agent's definition the agent's") {
	affresco::Screen screen = cardsScreen(true);
	writeMain(screen, "agent/x", "Sea");
	screen.setMode(affresco::Mode::Plan);
	const SculptResult result = screen.sculpt({.kind = GestureKind::Tuck, .addresses = {"#a"}});
	REQUIRE(result.outcome == SculptOutcome::Landed);
	REQUIRE(result.proposal != 0);
	REQUIRE(screen.versions().preview(result.proposal) == std::nullopt);
	CHECK(mainAuthor(screen) == "agent/x");
	screen.versions().endPreview();
	const affresco::ProposalInfo proposal = screen.proposals().front();
	const std::optional<std::string> refused =
	    screen.versions().accept(proposal.id, {.reviewer = "studio", .head = proposal.head});
	INFO(refused.value_or(""));
	REQUIRE_FALSE(refused.has_value());
	CHECK(nodeOf(screen, "a")["tucked"] == true);
	CHECK(mainAuthor(screen) == "agent/x");
}

namespace {

/// The Style test screen in JSON: a bar of a literal colour, a tile that can be dragged, and a chip of a named colour.
constexpr std::string_view styledJson = R"({
	"format": "affrescoui-screen", "version": 2,
	"colors": { "accent": "#ff5500" },
	"root": { "id": "root", "type": "column", "children": [
		{ "id": "bar", "type": "panel", "height": 24, "color": "#336699" },
		{ "id": "tile", "type": "panel", "height": 40, "drag": { "data": { "at": 1 } } },
		{ "id": "chip", "type": "panel", "height": 20, "color": "@accent" }
	] }
})";

/// The same screen as a program, but for the chip.
constexpr std::string_view styledLisp = R"((ns styled.index)

(defscreen main "A bar, a tile to drag."
  (column#root
    ;; the bar
    (panel#bar :height 24 :color "#336699")
    (panel#tile :height 40 :drag {:data {:at 1}})))
)";

/// The Style test screen in a notation.
/// @param lisp Whether the program's.
/// @return The screen, not built.
affresco::Screen styledScreen(bool lisp) {
	if(!lisp) return affresco::Screen::fromString(styledJson);
	return affresco::Screen::fromString(affresco::lisp::jsonText(styledLisp, "index.screen.lisp"));
}

/// The program's text of the Style test screen.
/// @param screen The screen, a program.
/// @return Its main definition's text.
std::string styledText(affresco::Screen& screen) {
	return screen.versions().sourceDocument()["program"]["index.screen.lisp"]["main"].get<std::string>();
}

/// A Style gesture on parts.
/// @param addresses The parts.
/// @param style What it changes.
/// @return The gesture.
Gesture styled(std::vector<std::string> addresses, affresco::GestureStyle style) {
	return {.kind = GestureKind::Style, .addresses = std::move(addresses), .style = std::move(style)};
}

} // namespace

TEST_CASE("style edits: translucent writes the backdrop and a see-through colour, in either notation, and undoes") {
	for(const bool lisp : {false, true}) {
		INFO((lisp ? "lisp" : "json"));
		affresco::Screen screen = styledScreen(lisp);
		const json frosted = {{"blur", 20}};
		landsAndUndoes(screen, styled({"#bar"}, {.backdrop = frosted}), "Style: made bar translucent", [&] {
			CHECK(nodeOf(screen, "bar")["backdrop"] == frosted);
			CHECK(nodeOf(screen, "bar")["color"] == "#336699cc");
			if(lisp) {
				CHECK(styledText(screen).contains(":backdrop {:blur 20}"));
				CHECK(styledText(screen).contains(":color \"#336699cc\""));
				CHECK(styledText(screen).contains(";; the bar"));
			}
		});
		// Off takes it off, and the colour it made see-through is opaque again
		REQUIRE(screen.sculpt(styled({"#bar"}, {.backdrop = frosted})).outcome == SculptOutcome::Landed);
		refused(screen, styled({"#bar"}, {.backdrop = frosted})); // so already
		landsAndUndoes(screen, styled({"#bar"}, {.backdrop = nullptr}), "Style: made bar opaque", [&] {
			CHECK_FALSE(nodeOf(screen, "bar").contains("backdrop"));
			CHECK(nodeOf(screen, "bar")["color"] == "#336699");
		});
		// A part with no colour lets what is behind show as it is: only the backdrop is written
		landsAndUndoes(screen, styled({"#tile"}, {.backdrop = frosted}), "Style: made tile translucent", [&] {
			CHECK(nodeOf(screen, "tile")["backdrop"] == frosted);
			CHECK_FALSE(nodeOf(screen, "tile").contains("color"));
		});
	}
}

TEST_CASE("style edits: JSON writes compact operations; a colour from a theme or a binding is a request") {
	affresco::Screen screen = styledScreen(false);
	const affresco::format::SculptDocuments documents{.built = &screen.versions().document(),
	                                                  .source = &screen.versions().sourceDocument()};
	const std::vector<std::string> bar{"#bar"};
	const affresco::format::SculptPlan plan =
	    affresco::format::planStyle(documents, bar, {.backdrop = json{{"blur", 8}}, .elevation = 8.0});
	REQUIRE(plan.step == affresco::format::SculptStep::Edit);
	CHECK(plan.patch == json::parse(R"([
		{"op": "add", "path": "/root/children/0/backdrop", "value": {"blur": 8}},
		{"op": "add", "path": "/root/children/0/color", "value": "#336699cc"},
		{"op": "add", "path": "/root/children/0/elevation", "value": 8}])"));
	CHECK(plan.text == "made bar translucent and raised bar to 8");

	const std::string request = asked(screen, styled({"#chip"}, {.backdrop = json{{"blur", 20}}}), {"#chip"});
	CHECK(request.starts_with("Make this part translucent ("));
	CHECK(request.contains("see-through colour of its own"));
}

TEST_CASE("style edits: elevation raises and lowers a part, in either notation") {
	for(const bool lisp : {false, true}) {
		INFO((lisp ? "lisp" : "json"));
		affresco::Screen screen = styledScreen(lisp);
		landsAndUndoes(screen, styled({"#bar"}, {.elevation = 8.0}), "Style: raised bar to 8", [&] {
			CHECK(nodeOf(screen, "bar")["elevation"] == 8);
			if(lisp) CHECK(styledText(screen).contains(":elevation 8"));
		});
		REQUIRE(screen.sculpt(styled({"#bar"}, {.elevation = 16.0})).outcome == SculptOutcome::Landed);
		landsAndUndoes(screen, styled({"#bar"}, {.elevation = 0.0}), "Style: lowered bar flat",
		               [&] { CHECK_FALSE(nodeOf(screen, "bar").contains("elevation")); });
		refused(screen, styled({"#tile"}, {.elevation = 0.0})); // flat already
	}
}

TEST_CASE("style edits: momentum is written in the drag, which keeps its data, in either notation") {
	for(const bool lisp : {false, true}) {
		INFO((lisp ? "lisp" : "json"));
		affresco::Screen screen = styledScreen(lisp);
		landsAndUndoes(screen, styled({"#tile"}, {.momentum = "gentle"}), "Style: gave tile gentle momentum", [&] {
			CHECK(nodeOf(screen, "tile")["drag"] ==
			      json{{"data", {{"at", 1}}}, {"momentum", true}, {"spring", "gentle"}});
			if(lisp) CHECK(styledText(screen).contains(":drag {:data {:at 1} :momentum true :spring gentle}"));
		});
		landsAndUndoes(screen, styled({"#tile"}, {.momentum = "smooth"}), "Style: gave tile smooth momentum", [&] {
			CHECK(nodeOf(screen, "tile")["drag"] == json{{"data", {{"at", 1}}}, {"momentum", true}});
		});
		REQUIRE(screen.sculpt(styled({"#tile"}, {.momentum = "bouncy"})).outcome == SculptOutcome::Landed);
		landsAndUndoes(screen, styled({"#tile"}, {.momentum = ""}), "Style: took the momentum off tile",
		               [&] { CHECK(nodeOf(screen, "tile")["drag"] == json{{"data", {{"at", 1}}}}); });
		refused(screen, styled({"#bar"}, {.momentum = "gentle"})); // it can't be dragged
	}
}

TEST_CASE("style edits: a repeat's node takes a style for every item; a part made at run time is a request") {
	affresco::Screen document = cardsScreen(false);
	landsAndUndoes(document, styled({"#card"}, {.elevation = 2.0}), "Style: raised card to 2",
	               [&] { CHECK(nodeOf(document, "card")["elevation"] == 2); });
	for(const bool lisp : {false, true}) {
		INFO((lisp ? "lisp" : "json"));
		affresco::Screen screen = cardsScreen(lisp);
		const std::string request =
		    asked(screen, styled({"#made-at-run-time"}, {.elevation = 8.0}), {"#made-at-run-time"});
		CHECK(request.starts_with("Raise this part to 8"));
	}
	// In the program, a view's call makes the tools' middle button: its form is written in the view, which takes it
	affresco::Screen program = cardsScreen(true);
	landsAndUndoes(program, styled({"#middle"}, {.elevation = 4.0}), "Style: raised middle to 4", [&] {
		const std::string text = program.versions().sourceDocument()["program"]["index.screen.lisp"]["middle-button"];
		CHECK(text.contains(":elevation 4"));
	});
}

TEST_CASE("style edits: what isn't a style is refused, and changes nothing") {
	affresco::Screen screen = styledScreen(false);
	refused(screen, styled({}, {.elevation = 8.0}));
	refused(screen, styled({"#bar"}, {}));
	refused(screen, styled({"#bar"}, {.backdrop = json{{"blur", 80}}}));
	refused(screen, styled({"#bar"}, {.backdrop = json{{"tint", "#fff"}}}));
	refused(screen, styled({"#bar"}, {.backdrop = json("glass")}));
	refused(screen, styled({"#bar"}, {.elevation = 40.0}));
	refused(screen, styled({"#bar"}, {.elevation = -1.0}));
	refused(screen, styled({"#tile"}, {.momentum = "heavy"}));
	refused(screen, styled({"/nowhere"}, {.elevation = 8.0}));
	refused(screen, styled(std::vector<std::string>(300, "#bar"), {.elevation = 8.0}));
}

// NOLINTEND(bugprone-unchecked-optional-access)
