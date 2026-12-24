/// @file
/// Style's other keys as revisions (Screen::sculpt()): a part's corners, padding, gap, opacity, font and text colour
/// set and taken off in either notation, a token written as one in a program, Reset taking off every key of style a
/// part has of its own, and values out of their kinds refused.

#include <affresco/affresco.hpp>
#include <affresco/lisp/Document.hpp>

#include "Picks.hpp"

#include <doctest/doctest.h>

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using affresco::Gesture;
using affresco::GestureKind;
using affresco::json;
using affresco::SculptOutcome;
using affresco::SculptResult;

namespace {

/// A screen in JSON: a bar of a literal colour with text, and a row of children with a gap.
constexpr std::string_view keyedJson = R"({
	"format": "affrescoui-screen", "version": 2,
	"colors": { "accent": "#ff5500" },
	"root": { "id": "root", "type": "column", "children": [
		{ "id": "bar", "type": "label", "text": "Bar", "height": 24, "color": "#336699" },
		{ "id": "list", "type": "row", "height": 40, "gap": 4, "children": [ { "type": "label", "text": "One" } ] }
	] }
})";

/// The same screen as a program.
constexpr std::string_view keyedLisp = R"((ns keyed.index)

(defscreen main "A bar, a list."
  (column#root
    ;; the bar
    (label#bar :text "Bar" :height 24 :color "#336699")
    (row#list :height 40 :gap 4 (label :text "One"))))
)";

/// The screen in a notation.
/// @param lisp Whether the program's.
/// @return The screen, not built.
affresco::Screen keyedScreen(bool lisp) {
	if(!lisp) return affresco::Screen::fromString(keyedJson);
	std::string text(keyedLisp);
	text.insert(text.find("(defscreen"), "(deftokens tokens \"Tokens.\" {:accent \"#ff5500\"})\n\n");
	return affresco::Screen::fromString(affresco::lisp::jsonText(text, "index.screen.lisp"));
}

/// A node of the document as built, by its id.
/// @param screen The screen.
/// @param id The id.
/// @return The node.
json nodeOf(affresco::Screen& screen, std::string_view id) {
	const json& document = screen.versions().document();
	const std::optional<std::string> pointer = affresco::format::nodePointer(document, id);
	REQUIRE(pointer.has_value());
	return document.at(json::json_pointer(pointer.value_or(std::string())));
}

/// The program's text of its main definition.
/// @param screen The screen, a program.
/// @return The text.
std::string mainText(affresco::Screen& screen) {
	return screen.versions().sourceDocument()["program"]["index.screen.lisp"]["main"].get<std::string>();
}

/// A Style gesture on one part.
/// @param address The part.
/// @param style What it changes.
/// @return The gesture.
Gesture styled(std::string address, affresco::GestureStyle style) {
	return {.kind = GestureKind::Style, .addresses = {std::move(address)}, .style = std::move(style)};
}

/// Makes a gesture, which must land as the person's revision with a message.
/// @param screen The screen.
/// @param gesture The gesture.
/// @param message The revision's message.
void lands(affresco::Screen& screen, const Gesture& gesture, const std::string& message) {
	const int revision = screen.revision();
	const SculptResult result = screen.sculpt(gesture);
	INFO("reason: ", result.reason, ", request: ", result.request);
	REQUIRE(result.outcome == SculptOutcome::Landed);
	CHECK(result.revision == revision + 1);
	CHECK(screen.versions().head().author == "user");
	CHECK(screen.versions().head().message == message);
}

/// Makes a gesture, which must be refused with nothing changed.
/// @param screen The screen.
/// @param gesture The gesture.
/// @return Why it was refused.
std::string refused(affresco::Screen& screen, const Gesture& gesture) {
	const std::string before = screen.versions().sourceDocument().dump();
	const SculptResult result = screen.sculpt(gesture);
	CHECK(result.outcome == SculptOutcome::Refused);
	CHECK(screen.versions().sourceDocument().dump() == before);
	return result.reason;
}

} // namespace

TEST_CASE("style keys: corners and a text colour token land as one revision, in either notation, and undo") {
	for(const bool lisp : {false, true}) {
		INFO((lisp ? "lisp" : "json"));
		affresco::Screen screen = keyedScreen(lisp);
		const std::string before = screen.versions().sourceDocument().dump();
		lands(screen, styled("#bar", {.keys = {{"radius", 8}, {"textColor", "@accent"}}}),
		      "Style: set bar's radius to 8 and set bar's text colour to @accent");
		CHECK(nodeOf(screen, "bar")["radius"] == 8);
		CHECK(nodeOf(screen, "bar")["textColor"] == "@accent");
		if(lisp) {
			CHECK(mainText(screen).contains(":radius 8"));
			CHECK(mainText(screen).contains(":textColor @accent")); // a token, written as one
			CHECK(mainText(screen).contains(";; the bar"));
		}
		std::string error;
		REQUIRE(screen.undo(&error));
		CHECK(screen.versions().sourceDocument().dump() == before);
	}
}

TEST_CASE("style keys: a gap, padding and opacity change and come off; Reset takes off a part's own style") {
	for(const bool lisp : {false, true}) {
		INFO((lisp ? "lisp" : "json"));
		affresco::Screen screen = keyedScreen(lisp);
		lands(screen, styled("#list", {.keys = {{"gap", 8}, {"opacity", 0.5}, {"padding", json::array({4, 8})}}}),
		      "Style: set list's gap to 8, set list's opacity to 0.5 and set list's padding to [4,8]");
		CHECK(nodeOf(screen, "list")["padding"] == json::array({4, 8}));
		lands(screen, styled("#list", {.keys = {{"opacity", nullptr}}}), "Style: took the opacity off list");
		CHECK_FALSE(nodeOf(screen, "list").contains("opacity"));
		lands(screen, styled("#list", {.elevation = 8.0}), "Style: raised list to 8");
		lands(screen, styled("#list", {.reset = true}), "Style: reset list's style");
		for(const char* const key : {"gap", "padding", "elevation", "opacity"})
			CHECK_FALSE(nodeOf(screen, "list").contains(key));
		CHECK(nodeOf(screen, "list")["height"] == 40); // not a key of style: kept
		if(lisp) CHECK_FALSE(mainText(screen).contains(":gap"));
		CHECK(refused(screen, styled("#list", {.reset = true})) == "It has no style of its own.");
	}
}

TEST_CASE("style keys: values out of their kinds, and keys that aren't style's, are refused") {
	affresco::Screen screen = keyedScreen(false);
	CHECK(refused(screen, styled("#bar", {.keys = {{"opacity", 2}}})) == "An opacity is from 0 to 1.");
	CHECK(refused(screen, styled("#bar", {.keys = {{"radius", -1}}})) == "That isn't a value radius takes.");
	CHECK(refused(screen, styled("#bar", {.keys = {{"padding", json::array({1, 2, 3})}}})) ==
	      "That isn't a value padding takes.");
	CHECK(refused(screen, styled("#bar", {.keys = {{"width", 10}}})) == "Style doesn't set width.");
	CHECK(refused(screen, styled("#bar", {.keys = {{"font", ""}}})) == "That isn't a value font takes.");
}

TEST_CASE("style keys: a view the screen and a form both build takes the style in both; an id written twice asks") {
	constexpr std::string_view shared = R"((ns shared.index)

(defview bar "The bar, on the screen and in the narrow form." []
  `(label#bar :text "Bar" :height 24 :color "#336699"))

(defform narrow "The bar, and a title of the form's own."
  :when (<= window.width 400)
  (column#root ~(bar) (label#title :text "Narrow")))

(defscreen main "The bar, and a title of its own."
  (column#root ~(bar) (label#title :text "Wide")))
)";
	affresco::Screen screen = affresco::Screen::fromString(affresco::lisp::jsonText(shared, "index.screen.lisp"));
	lands(screen, styled("#bar", {.keys = {{"radius", 8}}}), "Style: set bar's radius to 8");
	CHECK(nodeOf(screen, "bar")["radius"] == 8);
	const json& forms = screen.versions().document().at("forms");
	CHECK(forms.dump().contains(R"("radius":8)")); // the form's bar is the same definition's
	const std::string before = screen.versions().sourceDocument().dump();
	const SculptResult title = screen.sculpt(styled("#title", {.keys = {{"opacity", 0.5}}})); // the form's is first
	CHECK(title.outcome == SculptOutcome::Ask);
	CHECK(title.request.contains("a form writes the same id in another place, and the edit took that one"));
	CHECK(screen.versions().sourceDocument().dump() == before);
}

TEST_CASE("style keys: undoing a Reset puts back every key it took, the program's text exactly") {
	for(const bool lisp : {false, true}) {
		INFO((lisp ? "lisp" : "json"));
		affresco::Screen screen = keyedScreen(lisp);
		lands(screen, styled("#bar", {.elevation = 4.0, .keys = {{"radius", 8}, {"opacity", 0.5}}}),
		      "Style: raised bar to 4, set bar's opacity to 0.5 and set bar's radius to 8");
		const std::string before = screen.versions().sourceDocument().dump();
		lands(screen, styled("#bar", {.reset = true}), "Style: reset bar's style");
		CHECK_FALSE(nodeOf(screen, "bar").contains("radius"));
		CHECK(nodeOf(screen, "bar")["height"] == 24); // not a key of style: kept
		std::string error;
		REQUIRE(screen.undo(&error));
		CHECK(screen.versions().sourceDocument().dump() == before);
	}
}
