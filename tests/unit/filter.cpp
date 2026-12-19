/// @file
/// The node key `filter` (ItemFilter.hpp): a collection's items narrowed to those whose title, description or tags
/// (their shape's roles), or with none of those their text fields, contain a text, ignoring case. Each case builds a
/// screen in verify mode, where a partial update that a full one wouldn't match is an error: the text changed, an
/// item changed, a filtered repeat inside another, a filtered list seen as a collection (what a lens shows), and a
/// program written in Lisp. Generated test data only.

#include "Headless.hpp"
#include "ItemFilter.hpp"
#include "LispApp.hpp"

#include <affresco/affresco.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/format/Shapes.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using affresco::json;
using affresco::Panel;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using affresco::format::ItemFilter;

// NOLINTBEGIN(bugprone-unchecked-optional-access): REQUIRE checks each optional first, and a missed one throws,
// failing the test

namespace {

/// Three cards with a title, notes, tags and an owner, in the state.
constexpr std::string_view cardsState = R"([
	{ "id": "a", "title": "Buy milk", "notes": "at the shop", "tags": ["home"], "owner": "Mark" },
	{ "id": "b", "title": "Write report", "notes": "for Monday", "tags": ["work"], "owner": "Ann" },
	{ "id": "c", "title": "Café meeting", "notes": "with the team", "tags": ["work", "ÉTÉ"], "owner": "Ann" }])";

/// A screen with a column of cards filled by a repeat, and actions that change the search and a card's title.
/// @param column Keys for the column the repeat fills, as JSON members ending in a comma, or "".
/// @param card Keys for the repeated card, likewise.
/// @return The document.
json cardsScreen(const std::string& column, const std::string& card = "") {
	json document = json::parse(R"({
		"format": "affrescoui-screen", "version": 2,
		"state": { "search": "" },
		"actions": {
			"search": [{ "set": "state.search", "to": "{{event.v}}" }],
			"rename": [{ "set": "state.cards[event.i].title", "to": "{{event.v}}" }],
			"add": [{ "set": "state.cards", "to": "{{concat(state.cards, [event.card])}}" }]
		},
		"root": { "id": "root", "type": "column", "children": [
			{ "id": "cards", "type": "column", )" +
	                            column + R"("children": [
				{ )" + card +
	                            R"("repeat": { "for": "card", "in": "state.cards", "key": "{{card.id}}" },
				  "type": "label", "text": "{{card.title}}", "height": 20 }
			] }
		] }
	})");
	document["state"]["cards"] = json::parse(cardsState);
	return document;
}

/// A document built on a headless window, in verify mode, with the errors it reported.
struct Filtered {
	ManualClock clock;                                                                ///< The window's time.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock); ///< Outlives the runtime.
	affresco::format::Rules rules;                                                    ///< The format's rules.
	affresco::vcs::Repository repository;                                             ///< The document.
	affresco::format::Runtime runtime;                                                ///< The panels.
	std::vector<std::string> errors;                                                  ///< What it reported.

	/// Builds a document and draws its first frame.
	/// @param document It.
	explicit Filtered(const json& document) : repository(rules, document), runtime(repository, ".") {
		runtime.setVerifyUpdates(true);
		runtime.onError.connect([this](const std::string& message) { errors.push_back(message); });
		runtime.build(*window);
		window->render();
	}

	/// Runs an action and the update that follows; in verify mode, an update that missed a read is reported.
	/// @param action Its name.
	/// @param event Its event.
	void run(const char* action, const json& event) {
		runtime.runAction(action, window->root(), event);
		window->render();
		for(const std::string& error : errors) INFO(error);
		CHECK(errors.empty());
	}

	/// The texts of a panel's labels, in order.
	/// @param id The panel's id.
	/// @return Them.
	[[nodiscard]] std::vector<std::string> texts(const char* id) {
		const Panel* panel = runtime.find(id);
		REQUIRE(panel);
		std::vector<std::string> found;
		for(const std::unique_ptr<Panel>& child : panel->children())
			if(const auto* label = dynamic_cast<const affresco::Label*>(child.get())) found.push_back(label->text());
		return found;
	}
};

/// The titles of items.
/// @param items The items, objects with a title.
/// @return Their titles.
std::vector<std::string> titles(const json& items) {
	std::vector<std::string> found;
	for(const json& item : items) found.push_back(item.value("title", ""));
	return found;
}

/// The filter of a text over the cards.
/// @param text The text.
/// @param shape The `shape` key, or nullptr.
/// @return It.
std::optional<ItemFilter> cardsFilter(const json& text, const json* shape = nullptr) {
	const affresco::format::Shapes shapes;
	return ItemFilter::of(text, json::parse(cardsState), shapes, shape);
}

/// The cards a filter shows.
/// @param text The text.
/// @return Their titles.
std::vector<std::string> shown(const json& text) {
	const std::optional<ItemFilter> filter = cardsFilter(text);
	REQUIRE(filter);
	return titles(filter->filtered(json::parse(cardsState), false));
}

using Texts = std::vector<std::string>; ///< Texts in order, as a check compares them.

} // namespace

TEST_CASE("filter: the title, description and tags roles are looked in, ignoring case") {
	const std::optional<ItemFilter> filter = cardsFilter("MILK");
	REQUIRE(filter);
	CHECK(filter->text() == "milk");
	CHECK(Texts(filter->fields().begin(), filter->fields().end()) == Texts{"title", "notes", "tags"});
	CHECK(shown("MILK") == Texts{"Buy milk"});
	CHECK(shown("monday") == Texts{"Write report"});               // the description
	CHECK(shown("Work") == Texts{"Write report", "Café meeting"}); // a tag
	CHECK(shown("ann").empty());                                   // the owner plays no searched role
	CHECK(shown("zzz").empty());
}

TEST_CASE("filter: an empty text, or none, shows everything and infers nothing") {
	CHECK_FALSE(cardsFilter(""));
	CHECK_FALSE(cardsFilter(nullptr));
	CHECK_FALSE(cardsFilter(false));
	CHECK_FALSE(cardsFilter(json::array({"milk"})));
}

TEST_CASE("filter: accented letters fold too, as the format's lower() does") {
	CHECK(shown("CAFÉ") == Texts{"Café meeting"});
	CHECK(shown("été") == Texts{"Café meeting"}); // a tag written in capitals
	CHECK(shown("cafe").empty());                 // folding keeps the accent
}

TEST_CASE("filter: with no title, description or tags, the text fields but the identity are looked in") {
	const affresco::format::Shapes shapes;
	const json people = json::parse(R"([{ "id": "p1", "who": "Ann", "city": "Rome", "age": 31 },
	                                    { "id": "p2", "who": "Bob", "city": "Oslo", "age": 40 }])");
	std::optional<ItemFilter> filter = ItemFilter::of("o", people, shapes, nullptr);
	REQUIRE(filter);
	CHECK(filter->filtered(people, false).size() == 2u);
	filter = ItemFilter::of("p1", people, shapes, nullptr);
	REQUIRE(filter);
	CHECK(filter->filtered(people, false).empty()); // the identity isn't looked in

	const json words = json::parse(R"(["Alpha", "beta", 42])");
	filter = ItemFilter::of("A", words, shapes, nullptr);
	REQUIRE(filter);
	CHECK(filter->filtered(words, false) == json::parse(R"(["Alpha", "beta"])"));
	filter = ItemFilter::of(4, words, shapes, nullptr);
	REQUIRE(filter);
	CHECK(filter->filtered(words, false) == json::parse("[42]"));
}

TEST_CASE("filter: a role the shape names by a field wins; a computed one is left to the inference") {
	const json byOwner = json::parse(R"({ "title": "owner" })");
	CHECK(titles(cardsFilter("ann", &byOwner)->filtered(json::parse(cardsState), false)) ==
	      Texts{"Write report", "Café meeting"});
	const json computed = json::parse(R"({ "title": "{{it.owner}}" })");
	CHECK(cardsFilter("ann", &computed)->fields().front() == "title");
}

TEST_CASE("filter: a tree keeps an item whose descendants match, narrowed, and a matching item whole") {
	const affresco::format::Shapes shapes;
	const json tree = json::parse(R"([
		{ "title": "src", "children": [{ "title": "main.cpp" }, { "title": "util.cpp" }, { "title": "notes.txt" }] },
		{ "title": "docs", "children": [{ "title": "guide.md" }] },
		{ "title": "cpp-notes", "children": [{ "title": "a.md" }] }])");
	const std::optional<ItemFilter> filter = ItemFilter::of(".CPP", tree, shapes, nullptr);
	REQUIRE(filter);
	const json narrowed = filter->filtered(tree, true);
	REQUIRE(narrowed.size() == 1u);
	CHECK(titles(narrowed[0]["children"]) == Texts{"main.cpp", "util.cpp"});
	const json whole = ItemFilter::of("cpp-", tree, shapes, nullptr)->filtered(tree, true);
	REQUIRE(whole.size() == 1u);
	CHECK(whole[0]["children"].size() == 1u);
	CHECK(filter->filtered(tree, false).empty()); // not nested: only the items themselves
	CHECK(filter->filtered(json("not a list"), true) == json("not a list"));

	const json folders = json::parse(R"([{ "id": "docs", "children": ["guide.md", "été.md"] }, "README.md"])");
	const json found = ItemFilter::of("ÉT", folders, shapes, nullptr)->filtered(folders, true);
	CHECK(found == json::parse(R"([{ "id": "docs", "children": ["été.md"] }])")); // not kept whole for a child
}

TEST_CASE("filter: a text longer than the limit is cut at a character's start") {
	std::string text(ItemFilter::maxText - 1, 'a');
	text += "é"; // two bytes across the limit
	const std::optional<ItemFilter> filter = cardsFilter(text);
	REQUIRE(filter);
	CHECK(filter->text().size() == ItemFilter::maxText - 1);
}

TEST_CASE("filter: a repeat's rows narrowed by its parent's filter follow the text, keeping their morph keys") {
	Filtered screen(cardsScreen(R"("filter": "{{state.search}}",)"));
	CHECK(screen.texts("cards") == Texts{"Buy milk", "Write report", "Café meeting"});
	const std::uint64_t report = screen.runtime.find("cards")->children()[1]->morphKey();
	CHECK(report != 0u);
	CHECK(report != screen.runtime.find("cards")->children().front()->morphKey()); // a key of its own
	screen.run("search", {{"v", "work"}});
	CHECK(screen.texts("cards") == Texts{"Write report", "Café meeting"});
	CHECK(screen.runtime.find("cards")->children().front()->morphKey() == report); // Morph flies the survivor
	screen.run("search", {{"v", "MONDAY"}});
	CHECK(screen.texts("cards") == Texts{"Write report"});
	for(const char* typed : {"m", "mi", "mil", "milk"}) screen.run("search", {{"v", typed}}); // as it is typed
	CHECK(screen.texts("cards") == Texts{"Buy milk"}); // none of the rows shown before
	for(const char* typed : {"w", "wo", "wor", "work"}) screen.run("search", {{"v", typed}});
	CHECK(screen.texts("cards") == Texts{"Write report", "Café meeting"});
	for(const char* typed : {"É", "ÉT"}) screen.run("search", {{"v", typed}});
	CHECK(screen.texts("cards") == Texts{"Café meeting"});
	screen.run("search", {{"v", ""}});
	CHECK(screen.texts("cards") == Texts{"Buy milk", "Write report", "Café meeting"});
}

TEST_CASE("filter: a change inside an item filters that row again, in a partial update") {
	Filtered screen(cardsScreen("", R"("filter": "{{state.search}}",)")); // on the repeated node
	screen.run("search", {{"v", "milk"}});
	CHECK(screen.texts("cards") == Texts{"Buy milk"});
	screen.run("rename", {{"i", 1}, {"v", "Milk the goats"}});
	CHECK_FALSE(screen.runtime.lastUpdate().full);
	CHECK(screen.texts("cards") == Texts{"Buy milk", "Milk the goats"});
	screen.run("rename", {{"i", 0}, {"v", "Buy bread"}});
	CHECK(screen.texts("cards") == Texts{"Milk the goats"});
	screen.run("add", {{"card", {{"id", "d"}, {"title", "More milk"}, {"notes", ""}, {"tags", json::array()}}}});
	CHECK(screen.texts("cards") == Texts{"Milk the goats", "More milk"});
	screen.run("add", {{"card", {{"id", "e"}, {"title", "Bread"}, {"notes", ""}, {"tags", json::array()}}}});
	CHECK(screen.texts("cards") == Texts{"Milk the goats", "More milk"});
}

TEST_CASE("filter: a filtered repeat inside another narrows each outer row's items") {
	json document = cardsScreen("");
	document["state"]["lanes"] = json::parse(R"(["home", "work"])");
	document["root"]["children"] = json::parse(R"([{ "id": "board", "type": "row", "children": [
		{ "type": "column", "repeat": { "for": "lane", "in": "state.lanes" }, "width": 150, "children": [
			{ "type": "label", "text": "{{card.title}}", "height": 20, "filter": "{{state.search}}",
			  "repeat": { "for": "card", "in": "{{filter(state.cards, contains(it.tags, lane))}}", "key": "{{card.id}}" } }] }] }])");
	Filtered screen(document);
	const auto lane = [&](std::size_t number) {
		Texts found;
		for(const std::unique_ptr<Panel>& child : screen.runtime.find("board")->children()[number]->children())
			found.push_back(dynamic_cast<const affresco::Label&>(*child).text());
		return found;
	};
	CHECK(lane(1) == Texts{"Write report", "Café meeting"});
	screen.run("search", {{"v", "team"}});
	CHECK(lane(0).empty());
	CHECK(lane(1) == Texts{"Café meeting"});
}

TEST_CASE("filter: a lens over a filtered collection sees only its shown items, a list's and a repeat's") {
	json document = cardsScreen(R"("filter": "{{state.search}}",)");
	document["root"]["children"].push_back(json::parse(
	    R"({ "id": "list", "type": "list", "items": "{{state.cards}}", "filter": "{{state.search}}", "height": 80 })"));
	Filtered screen(document);
	screen.run("search", {{"v", "work"}});
	const std::vector<affresco::format::Collection> found = screen.runtime.collections();
	REQUIRE(found.size() == 2u);
	for(const affresco::format::Collection& collection : found)
		CHECK(titles(collection.items) == Texts{"Write report", "Café meeting"});
}

TEST_CASE("filter: a program's :filter narrows its repeat, both notations alike") {
	lispapp::App app(R"lisp((defscreen main
  :state {:search "" :cards [{:id "a" :title "Buy milk"} {:id "b" :title "Write report"}]}
  :actions {:search [{:set "state.search" :to "{{event.v}}"}]}
  (column
    (column#cards :filter ~state.search
      ~(repeat [card state.cards :key card.id]
        `(label :text ~card.title :height 20)))))
)lisp");
	app.runtime->setVerifyUpdates(true);
	REQUIRE(app.errors.empty());
	const auto count = [&] { return app.runtime->find("cards")->children().size(); };
	CHECK(count() == 2u);
	app.runtime->runAction("search", app.window->root(), {{"v", "REPORT"}});
	app.window->render();
	CHECK(app.errors.empty());
	CHECK(count() == 1u);
}

// NOLINTEND(bugprone-unchecked-optional-access)
