/// @file
/// The seams of shapes and lenses, before either does anything: the node key `shape` read in JSON and in a program
/// and refused when wrong, and the API that answers empty (Window::choose(), Screen::setLens()), with
/// MorphCause::Lens, which always animates. The shapes Runtime::collections() finds are tested in shapes.cpp.

#include "Checker.hpp"
#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/format/Shapes.hpp>
#include <affresco/lisp/Document.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// A screen whose list of cards, filled by a repeat, says its shape.
/// @param shape The value of "shape", as JSON text.
/// @param repeated Whether the shape is said on the repeated node (else on the node the repeat fills).
/// @return The document.
json cardsScreen(const std::string& shape, bool repeated = false) {
	const std::string own = repeated ? "" : R"("shape": )" + shape + ", ";
	const std::string item = repeated ? R"("shape": )" + shape + ", " : "";
	return json::parse(R"({
		"format": "affrescoui-screen", "version": 2,
		"state": { "cards": [ { "name": "One", "due": "2026-12-01", "id": "a" },
		                      { "name": "Two", "due": "2026-12-02", "id": "b" } ] },
		"root": { "id": "root", "children": [
			{ "id": "cards", "type": "column", )" +
	                   own + R"("children": [
				{ )" + item +
	                   R"("repeat": { "for": "card", "in": "state.cards", "key": "id" },
				  "type": "label", "text": "{{card.name}}", "height": 20 }
			] }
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

/// A program's screen: a column of cards, from a repeat, whose shape the program says.
constexpr std::string_view cardsProgram = R"((ns cards.index)

(defstate cards [{:name "One" :due "2026-12-01" :id "a"}])

(defscreen main "A column of cards."
  (column#cards :shape {:title "name" :date "due" :image ~(str "covers/" it.id ".svg")}
    ~(repeat [card state.cards :key card.id]
      `(label :text ~card.name :height 20))))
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

TEST_CASE("shapes: the format's roles, and the value of \"shape\" checked") {
	CHECK(affresco::format::isShapeRole("title"));
	CHECK(affresco::format::isShapeRole("reference"));
	CHECK_FALSE(affresco::format::isShapeRole("group"));
	CHECK_FALSE(affresco::format::shapeProblem(false));
	CHECK_FALSE(affresco::format::shapeProblem(json::object()));
	CHECK_FALSE(affresco::format::shapeProblem({{"title", "name"}, {"image", "{{'covers/' + it.id}}"}}));
	CHECK(affresco::format::shapeProblem(true));
	CHECK(affresco::format::shapeProblem("title"));
	CHECK(affresco::format::shapeProblem(json::array()));
	const auto unknown = affresco::format::shapeProblem({{"colour", "name"}});
	REQUIRE(unknown);
	CHECK(unknown.value_or(std::pair<std::string, std::string>()).first == ".colour");
	CHECK(affresco::format::shapeProblem({{"title", 3}}));
	CHECK(affresco::format::shapeProblem({{"title", ""}}));

	affresco::format::Shapes shapes;
	CHECK(shapes.roleNames().size() == affresco::format::shapeRoles.size());
	CHECK(shapes.matcherOf("title") != nullptr); // the inference gives the format's roles their matchers
	shapes.registerRole("isbn", [](const affresco::format::ShapeField& field) { return field.name == "isbn"; });
	CHECK(shapes.roleNames().back() == "isbn");
	const affresco::format::RoleMatcher* isbn = shapes.matcherOf("isbn");
	REQUIRE(isbn);
	CHECK((*isbn)(affresco::format::ShapeField{.name = "isbn"}));
}

TEST_CASE("shapes: the checker reads \"shape\" on a collection, and refuses it wrong or elsewhere") {
	CHECK(findings(cardsScreen(R"({"title": "name", "date": "due"})")).empty());
	CHECK(findings(cardsScreen(R"({"title": "name"})", true)).empty());
	CHECK(findings(cardsScreen("false")).empty());
	CHECK(findings(cardsScreen(R"({"image": "{{'covers/' + it.id + '.svg'}}"})")).empty());

	const std::vector<std::string> unknown = findings(cardsScreen(R"({"colour": "name"})"));
	REQUIRE(unknown.size() == 1u);
	CHECK(unknown.front().starts_with("root.children[0].shape.colour: unknown role"));
	const std::vector<std::string> scalar = findings(cardsScreen(R"("name")"));
	REQUIRE(scalar.size() == 1u);
	CHECK(scalar.front().starts_with("root.children[0].shape: expected false, or an object of roles"));
	const std::vector<std::string> variable = findings(cardsScreen(R"({"title": "{{nothing.name}}"})"));
	REQUIRE(variable.size() == 1u);
	CHECK(variable.front().find("unknown variable 'nothing'") != std::string::npos);

	json alone = cardsScreen("false");
	alone["root"]["shape"] = json::object();
	const std::vector<std::string> elsewhere = findings(alone);
	REQUIRE(elsewhere.size() == 1u);
	CHECK(elsewhere.front().starts_with("root.shape: only a collection has a shape"));
}

TEST_CASE("shapes: \"shape\" builds as written and changes nothing but the shape the runtime finds") {
	Built plain(cardsScreen("false"));
	Built shaped(cardsScreen(R"({"title": "name", "image": "{{'covers/' + it.id}}"})"));
	const affresco::Panel* cards = shaped.runtime.find("cards");
	REQUIRE(cards);
	CHECK(cards->children().size() == 2u);
	CHECK(cards->itemKey() == 0u);
	CHECK(plain.runtime.collections().empty()); // "shape": false
	REQUIRE(shaped.runtime.collections().size() == 1u);
	CHECK(shaped.runtime.collectionAt(*cards));
	CHECK(shaped.runtime.shapeOf("/root/children/0/children/0").value_or(affresco::format::Shape()).roles.at("image") ==
	      "{{'covers/' + it.id}}");
	CHECK(shaped.runtime.shapes().roleNames().size() == affresco::format::shapeRoles.size());
	CHECK_THROWS_AS(Built(cardsScreen(R"({"colour": "name"})")), affresco::DocumentError);
	const affresco::Panel* same = plain.runtime.find("cards");
	REQUIRE(same);
	CHECK(same->frame() == cards->frame());
}

TEST_CASE("shapes: a program's :shape lowers to the key, a form to an expression") {
	const json document =
	    affresco::lisp::buildDocument(affresco::lisp::readDocument(cardsProgram, "index.screen.lisp"));
	const json* cards = nodeWith(document["root"], "shape");
	REQUIRE(cards);
	const json& shape = (*cards)["shape"];
	CHECK(shape["title"] == "name");
	CHECK(shape["date"] == "due");
	CHECK(shape["image"] == "covers/{{it.id}}.svg"); // the form, as an expression over the item
	CHECK_FALSE(affresco::format::shapeProblem(shape));
	CHECK(findings(document).empty());
}

TEST_CASE("shapes: a window's choice stays until it ends, a screen takes no lens, and a lens always animates") {
	const ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock);
	std::vector<affresco::ChooseResult> results;
	affresco::ChooseOptions options;
	options.options.push_back({.id = "board", .label = "Board"});
	options.chips.push_back({.role = "status", .label = "Columns", .choices = {"status"}});
	const std::uint64_t choice =
	    window->choose(options, [&](affresco::ChooseResult result) { results.push_back(std::move(result)); });
	CHECK(choice != 0u);
	CHECK(results.empty());           // open until the person answers or it is cancelled
	window->cancelChoose(choice + 1); // unknown: ignored
	CHECK(results.empty());
	CHECK(window->choosing());
	window->cancelChoose(choice); // ended by its caller: no callback
	CHECK_FALSE(window->choosing());
	window->render();
	CHECK(results.empty());

	affresco::Screen screen = affresco::Screen::fromString(cardsScreen(R"({"title": "name"})").dump());
	int changes = 0;
	screen.onLensesChanged([&] { ++changes; });
	CHECK_FALSE(screen.setLens("state.cards", "board"));
	CHECK_FALSE(screen.setLens("state.cards", ""));
	CHECK(screen.lenses().empty());
	CHECK(changes == 0);

	// A part that animates the document's changes only: the app's own state doesn't move it, a lens does
	for(const affresco::MorphCause cause : {affresco::MorphCause::State, affresco::MorphCause::Lens}) {
		window->root().setMorphKey(1);
		window->morph().setEnabled(true);
		window->root().setMorphPolicy(affresco::MorphPolicy::Changes);
		const std::size_t at = window->root().children().size();
		auto made = std::make_unique<affresco::Panel>();
		made->setMorphKey(10);
		made->setPosition(affresco::px(10.0f), affresco::px(10.0f));
		made->setSize(affresco::px(40.0f), affresco::px(40.0f));
		affresco::Panel& part = window->root().addChild(std::move(made));
		window->render();
		const std::uint64_t movers = window->morph().statistics().movers;
		window->morph().capture(cause);
		part.setPosition(affresco::px(100.0f), affresco::px(10.0f));
		window->render();
		CHECK(window->morph().statistics().movers - movers == (cause == affresco::MorphCause::Lens ? 1u : 0u));
		window->morph().setEnabled(false);
		window->root().removeChildren(at);
	}
}
