/// @file
/// Portals (Runtime::openPortal()): a part of the screen built live into another window, in JSON and in Lisp. It
/// updates as the part does, follows a row through a sort, an insert above it and a move to another list, shows that
/// it is gone and comes back on an undo, keeps a component's parameters, is found again after a revision wraps it,
/// and is refused, saying why, when it can't be opened.

#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/lisp/Document.hpp>

#include <doctest/doctest.h>

#include <cstddef>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using affresco::format::PortalId;
using affresco::format::PortalSpec;

namespace {

/// What the gone view says, in English.
constexpr std::string_view goneText = "This part is no longer in the app";

/// A JSON screen: a count, a board of lists of cards with an identity, a list of plain words, a component used with a
/// parameter, and the actions that change them.
constexpr const char* jsonScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"state": {
		"n": 1,
		"lists": [{ "id": "todo", "cards": [{ "id": "a", "title": "A" }, { "id": "b", "title": "B" }] }, { "id": "done", "cards": [] }],
		"words": ["x", "y"]
	},
	"components": {
		"chip": { "params": { "label": "none" }, "node": { "type": "label", "text": "{{label}}" } }
	},
	"actions": {
		"count-up": [{ "set": "state.n", "to": "{{state.n + 1}}" }],
		"sort-todo": [{ "set": "state.lists",
			"to": [{ "id": "todo", "cards": [{ "id": "b", "title": "B" }, { "id": "a", "title": "A" }] }, { "id": "done", "cards": [] }] }],
		"add-above": [{ "set": "state.lists",
			"to": [{ "id": "todo", "cards": [{ "id": "c", "title": "C" }, { "id": "b", "title": "B" }, { "id": "a", "title": "A" }] }, { "id": "done", "cards": [] }] }],
		"finish": [{ "set": "state.lists",
			"to": [{ "id": "todo", "cards": [{ "id": "c", "title": "C" }, { "id": "a", "title": "A" }] }, { "id": "done", "cards": [{ "id": "b", "title": "B done" }] }] }],
		"clear-done": [{ "set": "state.lists",
			"to": [{ "id": "todo", "cards": [{ "id": "c", "title": "C" }, { "id": "a", "title": "A" }] }, { "id": "done", "cards": [] }] }],
		"restore-done": [{ "set": "state.lists",
			"to": [{ "id": "todo", "cards": [{ "id": "c", "title": "C" }, { "id": "a", "title": "A" }] }, { "id": "done", "cards": [{ "id": "b", "title": "B again" }] }] }]
	},
	"root": { "type": "column", "id": "root", "children": [
		{ "type": "label", "id": "count", "text": "{{state.n}}", "width": 80, "height": 20 },
		{ "type": "column", "id": "board", "children": [
			{ "type": "column", "repeat": { "for": "list", "in": "state.lists" }, "children": [
				{ "type": "label", "id": "card", "repeat": { "for": "card", "in": "list.cards" }, "text": "{{card.title}}",
				  "height": 20 }
			] }
		] },
		{ "type": "column", "id": "words", "children": [
			{ "type": "label", "id": "word", "repeat": { "for": "w", "in": "state.words" }, "text": "{{w}}" }
		] },
		{ "use": "chip", "id": "chip", "with": { "label": "Hello" } }
	] }
})json";

/// The same screen as a Lisp program.
constexpr const char* lispProgram = R"lisp(
(defstate n 1 "The count.")
(defstate lists [{:id "todo" :cards [{:id "a" :title "A"} {:id "b" :title "B"}]} {:id "done" :cards []}] "The board's lists of cards.")
(defstate words ["x" "y"] "Plain words, with no identity.")
(defcomponent chip "A chip." {:label "none"}
  `(label :text ~label))
(defn count-up "Counts one more." [] (set "state.n" (+ state.n 1)))
(defn sort-todo "Puts b first." [] (set "state.lists" [{:id "todo" :cards [{:id "b" :title "B"} {:id "a" :title "A"}]} {:id "done" :cards []}]))
(defn add-above "Adds c above." [] (set "state.lists" [{:id "todo" :cards [{:id "c" :title "C"} {:id "b" :title "B"} {:id "a" :title "A"}]} {:id "done" :cards []}]))
(defn finish "Moves b to done." [] (set "state.lists" [{:id "todo" :cards [{:id "c" :title "C"} {:id "a" :title "A"}]} {:id "done" :cards [{:id "b" :title "B done"}]}]))
(defn clear-done "Empties done." [] (set "state.lists" [{:id "todo" :cards [{:id "c" :title "C"} {:id "a" :title "A"}]} {:id "done" :cards []}]))
(defn restore-done "Puts b back in done." [] (set "state.lists" [{:id "todo" :cards [{:id "c" :title "C"} {:id "a" :title "A"}]} {:id "done" :cards [{:id "b" :title "B again"}]}]))
(defview counter "The count." [] `(label#count :text ~state.n :width 80 :height 20))
(defview card-row "A card." [card] `(label#card :text ~card.title :height 20))
(defview list-column "A list of cards." [list] `(column ~(repeat [card list.cards] (card-row card))))
(defview word-row "A word." [w] `(label#word :text ~w))
(defscreen main
  (column#root
    ~(counter)
    (column#board ~(repeat [list state.lists] (list-column list)))
    (column#words ~(repeat [w state.words] (word-row w)))
    (node#chip :use chip :with {:label "Hello"})))
)lisp";

/// The screen in either notation.
/// @param lisp Whether the Lisp program.
/// @return It, not built.
affresco::Screen screenIn(bool lisp) {
	if(!lisp) return affresco::Screen::fromString(jsonScreen);
	return affresco::Screen::fromString(affresco::lisp::sourceDocument(lispProgram, "app.lisp").dump());
}

/// A screen in a headless window, and a second window for its portals.
struct Built {
	ManualClock clock;                                                                ///< The windows' time.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock); ///< The screen's.
	std::unique_ptr<affresco::Window> other = createHeadlessWindow(200, 150, clock);  ///< The portals'.
	affresco::Screen screen;                                                          ///< The screen.
	std::vector<std::string> errors;                                                  ///< What onError reported.

	/// Builds a screen and shows its first frame.
	/// @param lisp Whether in Lisp.
	explicit Built(bool lisp) : screen(screenIn(lisp)) {
		static_cast<void>(screen.onError([this](const std::string& message) { errors.push_back(message); }));
		screen.build(*window);
		settle();
	}
	Built(const Built&) = delete;
	Built& operator=(const Built&) = delete;
	Built(Built&&) = delete;
	Built& operator=(Built&&) = delete;
	/// Closes the portals before the windows go.
	~Built() {
		for(const affresco::format::PortalInfo& open : screen.portals()) screen.closePortal(open.id);
	}

	/// Lets what was deferred happen, and draws both windows.
	void settle() {
		for(int i = 0; i < 2; ++i) {
			clock.advance(20.0);
			window->runDeferredTasks();
			window->render();
			other->runDeferredTasks();
			other->render();
		}
	}

	/// Opens a portal, which must open.
	/// @param address Its address.
	/// @param item The item's identity, or null.
	/// @return Its id.
	PortalId open(const std::string& address, json item = nullptr) {
		const std::optional<PortalId> id = screen.openPortal({address, std::move(item), {120.0f, 40.0f}}, *other);
		INFO(screen.portalError());
		REQUIRE(id.has_value());
		settle();
		return id.value_or(0);
	}

	/// Runs an action, or a function of the program, and settles.
	/// @param action Its name.
	void run(std::string_view action) {
		screen.runAction(action, window->root());
		settle();
	}

	/// Applies a revision, which must apply, and settles.
	/// @param revision The revision, as JSON text.
	void revise(std::string_view revision) {
		std::string error;
		CHECK_MESSAGE(screen.applyRevision(revision, &error), error);
		settle();
	}

	/// Undoes the latest revision, and settles.
	void undo() {
		CHECK(screen.undo());
		settle();
	}

	/// The texts of the labels in the portals' window, in the order of the tree.
	/// @return They.
	[[nodiscard]] std::vector<std::string> shown() const {
		std::vector<std::string> texts;
		std::vector<const affresco::Panel*> pending{&other->root()};
		while(!pending.empty()) {
			const affresco::Panel* panel = pending.back();
			pending.pop_back();
			if(const auto* label = dynamic_cast<const affresco::Label*>(panel)) texts.push_back(label->text());
			for(const auto& child : std::views::reverse(panel->children())) pending.push_back(child.get());
		}
		return texts;
	}

	/// Whether the one portal open is gone.
	/// @return true if it is.
	[[nodiscard]] bool gone() const {
		const std::vector<affresco::format::PortalInfo> open = screen.portals();
		REQUIRE(open.size() == 1);
		return open.front().gone;
	}
};

/// The texts a list of them would be, for comparing.
/// @param texts They.
/// @return They.
std::vector<std::string> texts(std::initializer_list<std::string_view> texts) { return {texts.begin(), texts.end()}; }

} // namespace

TEST_CASE("portals: a part shows in another window and changes with the state") {
	for(const bool lisp : {false, true}) {
		INFO((lisp ? "lisp" : "json"));
		Built built(lisp);
		built.open("#count");
		CHECK(built.shown() == texts({"1"}));
		built.run("count-up");
		CHECK(built.shown() == texts({"2"}));
		CHECK(dynamic_cast<affresco::Label&>(*built.screen.find("count")).text() == "2"); // the main tree too
		CHECK(built.errors.empty());
	}
}

TEST_CASE("portals: a row follows its record through a sort, an insert above it and a move to another list") {
	for(const bool lisp : {false, true}) {
		INFO((lisp ? "lisp" : "json"));
		Built built(lisp);
		built.open("#card", "b");
		CHECK(built.shown() == texts({"B"}));
		built.run("sort-todo");
		CHECK(built.shown() == texts({"B"}));
		built.run("add-above");
		CHECK(built.shown() == texts({"B"}));
		built.run("finish"); // to the other list, with another title
		CHECK(built.shown() == texts({"B done"}));
		CHECK_FALSE(built.gone());
		CHECK(built.errors.empty());
	}
}

TEST_CASE("portals: a part removed shows it is gone, and comes back on an undo or when its record does") {
	for(const bool lisp : {false, true}) {
		INFO((lisp ? "lisp" : "json"));
		Built built(lisp);
		built.open("#count");
		if(lisp)
			built.revise(
			    R"rev({"set": {"/program/app.lisp/counter": "(defview counter \"The count.\" [] `(node))"}})rev");
		else built.revise(R"rev({"remove": ["#count"]})rev");
		CHECK(built.gone());
		CHECK(built.shown() == texts({goneText}));
		built.undo();
		CHECK_FALSE(built.gone());
		CHECK(built.shown() == texts({"1"}));
		built.run("count-up"); // and follows the part again
		CHECK(built.shown() == texts({"2"}));

		built.run("finish");
		built.open("#card", "b"); // a second portal, on a row
		built.run("clear-done");
		const std::vector<affresco::format::PortalInfo> open = built.screen.portals();
		REQUIRE(open.size() == 2);
		CHECK_FALSE(open[0].gone);
		CHECK(open[1].gone);
		built.run("restore-done");
		CHECK_FALSE(built.screen.portals()[1].gone);
		CHECK(built.shown() == texts({"2", "B again"}));
		CHECK(built.errors.empty());
	}
}

TEST_CASE("portals: a component keeps its parameters") {
	for(const bool lisp : {false, true}) {
		INFO((lisp ? "lisp" : "json"));
		Built built(lisp);
		built.open("#chip");
		CHECK(built.shown() == texts({"Hello"}));
	}
}

TEST_CASE("portals: a revision that wraps the part finds it again") {
	for(const bool lisp : {false, true}) {
		INFO((lisp ? "lisp" : "json"));
		Built built(lisp);
		built.open("#count");
		if(lisp)
			built.revise(R"rev({"set": {"/program/app.lisp/counter":
				"(defview counter \"The count.\" [] `(row#wrap (label#count :text ~state.n)))"}})rev");
		else
			built.revise(R"rev({"set": {"/root/children/0": {"type": "row", "id": "wrap", "children": [
				{"type": "label", "id": "count", "text": "{{state.n}}", "width": 80, "height": 20}]}}})rev");
		REQUIRE(built.screen.find("wrap") != nullptr);
		CHECK_FALSE(built.gone());
		built.run("count-up");
		CHECK(built.shown() == texts({"2"}));
		CHECK(built.errors.empty());
	}
}

TEST_CASE("portals: a part put away in the app is still the whole of its portal, open before or after") {
	for(const bool lisp : {false, true}) {
		INFO((lisp ? "lisp" : "json"));
		Built built(lisp);
		const PortalId before = built.open("#count");
		const affresco::SculptResult tucked =
		    built.screen.sculpt({.kind = affresco::GestureKind::Tuck, .addresses = {"#count"}});
		REQUIRE(tucked.outcome == affresco::SculptOutcome::Landed);
		built.settle();
		built.screen.closePortal(before);
		built.open("#count"); // built afresh from a node with `tucked`
		const affresco::Panel* part = built.other->root().children().front()->children().front().get();
		CHECK_FALSE(part->isTucked());
		CHECK(part->screenBounds().height() > 0.0f);
		CHECK(built.shown() == texts({"1"}));
		CHECK(built.errors.empty());
	}
}

TEST_CASE("portals: a definition's program address opens the part it builds") {
	Built built(true);
	built.open("/program/app.lisp/counter");
	CHECK(built.shown() == texts({"1"}));
}

TEST_CASE("portals: refused, saying why") {
	for(const bool lisp : {false, true}) {
		INFO((lisp ? "lisp" : "json"));
		Built built(lisp);
		const auto refused = [&built](const PortalSpec& spec, affresco::Window& window, std::string_view why) {
			CHECK_FALSE(built.screen.openPortal(spec, window));
			INFO(built.screen.portalError());
			CHECK(built.screen.portalError().contains(why));
		};
		refused({"#nothere", nullptr, {}}, *built.other, "no part at #nothere");
		refused({"#card", "z", {}}, *built.other, "no part at #card");
		refused({"#word", "x", {}}, *built.other, "this list's items have no identity");
		refused({"#count", nullptr, {}}, *built.window, "a window other than the app's");
		refused({std::string(300, 'a'), nullptr, {}}, *built.other, "longer than 256 bytes");
		for(int i = 0; i < 8; ++i) built.open("#count");
		refused({"#count", nullptr, {}}, *built.other, "at most 8 portals per app");
		CHECK(built.screen.portals().size() == 8);
		built.screen.closePortal(built.screen.portals().front().id);
		CHECK(built.screen.openPortal({"#count", nullptr, {}}, *built.other)); // room again
		CHECK(built.screen.portalError().empty());
	}
}

TEST_CASE("portals: closing frees the part, and the main tree updates as it did") {
	Built built(false);
	const PortalId id = built.open("#board");
	CHECK(built.shown() == texts({"A", "B"}));
	built.screen.closePortal(id);
	built.settle();
	CHECK(built.shown().empty());
	CHECK(built.other->root().children().empty());
	built.run("add-above");
	CHECK(built.screen.find("board")->children().front()->children().size() == 3);
	CHECK(built.errors.empty());
}
