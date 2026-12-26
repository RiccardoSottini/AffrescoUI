/// @file
/// `"pick": "sketch"` and the sketch record (format's draw/Sketches): the step starts a drawing only from the
/// person's own press, in either notation; the record names marks, places and parts and keeps the ink apart, within
/// its caps; "ask" sends one drawing without its ink; a reply's proposals say whether they landed where the person
/// drew ("drawn"); and a host keeps its own picks (keepPick()) and finds a request's drawing (sketchFor()).
/// The window's draw mode is its own package's: the cases that draw with the pointer run once it draws.

#include "Headless.hpp"
#include "Helpers.hpp"
#include "draw/Sketches.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/Sketch.hpp>

#include <doctest/doctest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using affresco::Action;
using affresco::json;
using affresco::Key;
using affresco::Mark;
using affresco::MarkShape;
using affresco::Mods;
using affresco::MouseButton;
using affresco::Rect;
using affresco::Sketch;
using affresco::Vec2;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using affresco::format::SketchReader;

namespace {

/// A screen whose person draws: a sidebar of three parts, a board beside it, and the buttons that draw and ask.
constexpr const char* drawingScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"state": { "drawn": null, "last": null, "cancelled": 0, "asked": "", "replies": [] },
	"permissions": { "allow": ["studio"], "reviewers": ["studio"] },
	"actions": {
		"draw": [{ "pick": "sketch", "hint": "Draw where it goes", "into": "state.drawn",
		           "onDone": [{ "set": "state.last", "to": "{{result}}" }],
		           "onCancel": [{ "increment": "state.cancelled" }] }],
		"send": [{ "ask": "Put it here", "picks": ["{{state.drawn.id}}"], "into": "state.asked" }],
		"ask:reply": [{ "push": "state.replies", "value": "{{event}}" }]
	},
	"root": { "id": "root", "children": [{ "type": "row", "id": "page", "width": 400, "height": 300, "children": [
		{ "type": "column", "id": "sidebar", "width": 150, "height": 300, "children": [
			{ "type": "label", "id": "draw", "text": "Draw", "width": 120, "height": 24, "onClick": [{ "run": "draw" }] },
			{ "type": "label", "id": "inbox", "text": "Inbox", "width": 120, "height": 24 },
			{ "type": "label", "id": "archive", "text": "Archive", "width": 120, "height": 24 },
			{ "type": "label", "id": "drawLater", "text": "Later", "width": 120, "height": 24,
			  "onClick": [{ "after": 10, "do": [{ "run": "draw" }] }] }
		] },
		{ "type": "column", "id": "board", "width": 250, "height": 300, "children": [
			{ "type": "label", "id": "title", "text": "Board", "width": 200, "height": 24 }
		] }
	] }] }
})json";

/// The same drawing step, written as a program.
constexpr const char* drawingProgram = R"lisp((defstate drawn nil)
(defstate cancelled 0)
(defstate x 0)

(defn draw "Lets the person draw." []
  (pick "sketch" :hint "Draw where it goes" :into "state.drawn" :onDone drawn :onCancel cancelled))
(defn drawn "Keeps what was drawn." [result] (set "state.x" 1))
(defn cancelled "Counts a cancel." [] (set "state.cancelled" (+ state.cancelled 1)))
(defn other "Does something else." [] (set "state.x" 2))

(defscreen main
  :permissions {:allow [studio agent]}
  (panel#root (column#main :width 200 :height 300
    (label#draw :text "Draw" :width 120 :height 24 :onClick draw)
    (label#otherButton :text "Other" :width 120 :height 24 :onClick other))))
)lisp";

/// A screen in a headless window that the person draws on, the agent's channel first: it outlives the screen.
struct Drawing {
	affresco::test::MemoryChannel agent;                                              ///< What the agent is sent.
	ManualClock clock;                                                                ///< The window's time.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock); ///< Outlives the screen.
	affresco::Screen screen;                                                          ///< The screen.
	std::vector<std::string> errors;                                                  ///< What onError reported.

	/// Builds a screen.
	/// @param made The screen, loaded.
	explicit Drawing(affresco::Screen made = affresco::Screen::fromString(drawingScreen)) : screen(std::move(made)) {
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

	/// The middle of a panel.
	/// @param id Its id.
	/// @return The point.
	[[nodiscard]] Vec2 middleOf(const std::string& id) {
		const Rect frame = screen.get(id).screenBounds();
		return {(frame.left + frame.right) / 2.0f, (frame.top + frame.bottom) / 2.0f};
	}

	/// Clicks a panel's middle, the person's own press.
	/// @param id The panel's id.
	void click(const std::string& id) {
		const Vec2 at = middleOf(id);
		window->routeMouseButton({MouseButton::Left, Action::Press, Mods{}, at});
		window->routeMouseButton({MouseButton::Left, Action::Release, Mods{}, at});
		settle();
	}

	/// Draws one stroke through points, a press to a release.
	/// @param points The points.
	void stroke(const std::vector<Vec2>& points) {
		window->routeMouseButton({MouseButton::Left, Action::Press, Mods{}, points.front()});
		for(const Vec2 point : points) window->routeMouseMove(point);
		window->routeMouseButton({MouseButton::Left, Action::Release, Mods{}, points.back()});
		settle();
	}

	/// Draws a box around a region, in steps of 4 units.
	/// @param region The region.
	void box(Rect region) {
		std::vector<Vec2> points;
		const auto line = [&points](Vec2 from, Vec2 to) {
			for(int i = 0; i <= 20; ++i)
				points.push_back({from.x + (to.x - from.x) * static_cast<float>(i) / 20.0f,
				                  from.y + (to.y - from.y) * static_cast<float>(i) / 20.0f});
		};
		line({region.left, region.top}, {region.right, region.top});
		line({region.right, region.top}, {region.right, region.bottom});
		line({region.right, region.bottom}, {region.left, region.bottom});
		line({region.left, region.bottom}, {region.left, region.top});
		stroke(points);
	}

	/// Presses and lets go of a key.
	/// @param key The key.
	void type(Key key) {
		window->routeKey({key, 0, Action::Press, Mods{}});
		window->routeKey({key, 0, Action::Release, Mods{}});
		settle();
	}

	/// Starts a drawing from the "draw" button, boxes the sidebar's archive, and ends it with Enter.
	/// @return false if the window didn't start a drawing.
	bool drawAroundArchive() {
		click("draw");
		if(!window->sketching()) return false;
		const Rect archive = screen.get("archive").screenBounds();
		box({archive.left - 6.0f, archive.top - 6.0f, archive.right + 6.0f, archive.bottom + 6.0f});
		type(Key::Enter);
		return true;
	}

	/// Whether the last error reported says something.
	/// @param text What it should contain.
	/// @return true if there is one and it does.
	[[nodiscard]] bool lastSays(const std::string& text) const {
		return !errors.empty() && errors.back().contains(text);
	}

	/// The screen's state.
	/// @return It.
	[[nodiscard]] const json& state() { return screen.versions().state(); }

	/// The requests the agent was sent.
	/// @return Them, oldest first.
	[[nodiscard]] std::vector<json> requests() const {
		std::vector<json> found;
		for(const json& message : agent.sent)
			if(message.value("type", "") == "request") found.push_back(message);
		return found;
	}

	/// Plays a reply from the agent.
	/// @param reply The reply's fields besides its type.
	void reply(json reply) {
		reply["type"] = "reply";
		agent.receive(reply.dump());
		settle();
	}
};

/// A folder of files for a program, removed when it goes.
struct Folder {
	Folder() = default;                        ///< A folder named after this object, made by the first write.
	Folder(const Folder&) = delete;            ///< One folder, removed once.
	Folder& operator=(const Folder&) = delete; ///< One folder, removed once.
	Folder(Folder&&) = delete;                 ///< It stays where its path names it.
	Folder& operator=(Folder&&) = delete;      ///< It stays where its path names it.

	std::filesystem::path path = affresco::test::uniqueTemporaryPath("affrescoui-sketch-"); ///< It.

	/// Writes a file.
	/// @param name Its path inside the folder.
	/// @param text Its text.
	/// @return Its path.
	[[nodiscard]] std::filesystem::path write(const std::string& name, const std::string& text) const {
		const std::filesystem::path file = path / name;
		std::filesystem::create_directories(file.parent_path());
		std::ofstream(file) << text;
		return file;
	}

	/// Removes it.
	~Folder() {
		std::error_code ignored;
		std::filesystem::remove_all(path, ignored);
	}
};

/// A place in a container, as the places give it.
/// @param container The container's node.
/// @param relation Where in it.
/// @return The place, its container with bindings and an id a part never keeps.
json placeIn(const std::string& container, const std::string& relation) {
	return {{"relation", relation},
	        {"axis", "column"},
	        {"index", 2},
	        {"of", 2},
	        {"after", "#inbox"},
	        {"container",
	         {{"node", container},
	          {"type", "column"},
	          {"id", "pick-77"},
	          {"revision", 3},
	          {"bindings", {{"children", "state.items"}}}}}};
}

/// A reader that answers as a small tree does: three places under any region, a part under a wide one, and
/// "#total" under any point.
/// @return The reader.
SketchReader fakeReader() {
	SketchReader reader;
	reader.places = [](Rect) {
		return json::array({placeIn("#sidebar", "end"), placeIn("#board", "start"), placeIn("#page", "anchor")});
	};
	reader.parts = [](Rect region) {
		if(region.right - region.left < 100.0f) return json::array();
		return json::array({{{"node", "#title"}, {"type", "label"}, {"id", "pick-8"}, {"bindings", {{"text", "x"}}}}});
	};
	reader.partAt = [](Vec2) { return json{{"node", "#total"}, {"type", "label"}, {"revision", 4}}; };
	reader.containerOf = [](const Mark& mark) { return mark.shape == MarkShape::Place ? "#board" : ""; };
	reader.revision = {{"revision", 12}};
	return reader;
}

/// A mark.
/// @param shape Its shape.
/// @param bounds Its box.
/// @param from An arrow's or a line's start.
/// @param to An arrow's or a line's end.
/// @return It.
Mark markOf(MarkShape shape, Rect bounds, Vec2 from = {}, Vec2 to = {}) {
	Mark mark;
	mark.shape = shape;
	mark.bounds = bounds;
	mark.from = from;
	mark.to = to;
	return mark;
}

/// Whether a record fits, the id the table gives it included.
/// @param record The record.
/// @return Whether it does.
bool fits(const json& record) {
	json kept = record;
	kept["id"] = "pick-9999";
	return kept.dump().size() <= affresco::format::maxSketchRecordBytes;
}

} // namespace

TEST_CASE("sketch step: every field of the record, the ink kept apart") {
	Sketch drawn;
	drawn.window = {400.4f, 299.6f};
	drawn.marks = {markOf(MarkShape::Box, {40, 100, 240, 180}),
	               markOf(MarkShape::Arrow, {300, 40, 320, 160}, {310, 40}, {100, 150}),
	               markOf(MarkShape::Cross, {300, 200, 340, 240}),
	               markOf(MarkShape::Ink, {250, 250, 390, 270}),
	               markOf(MarkShape::Line, {10, 10, 10, 290}, {10, 10}, {10, 290}),
	               markOf(MarkShape::Place, {0, 0, 0, 0}),
	               markOf(MarkShape::Arrow, {300, 40, 320, 160}, {310, 40}, {390, 10}),
	               markOf(MarkShape::Tick, {300, 200, 340, 240}, {310, 240}, {340, 200})};
	const json record = affresco::format::sketchRecord(drawn, fakeReader());
	REQUIRE(record.is_object());
	CHECK(record["kind"] == "sketch");
	CHECK(record["revision"] == 12);
	CHECK(record["window"] == json::array({400, 300}));
	CHECK(record["words"] == false);
	CHECK(record["ink"].is_string());
	CHECK(affresco::format::isSketch(record));
	const json& marks = record["marks"];
	REQUIRE(marks.size() == 8);

	// A box: where it lands, every reading, and what it covers, as parts (no id, revision or proposal of their own)
	CHECK(marks[0]["shape"] == "box");
	CHECK(marks[0]["bounds"] == json::array({40, 100, 200, 80}));
	REQUIRE(marks[0]["places"].size() == 3);
	CHECK(marks[0]["places"][0]["container"]["node"] == "#sidebar");
	CHECK_FALSE(marks[0]["places"][0]["container"].contains("id"));
	CHECK_FALSE(marks[0]["places"][0]["container"].contains("revision"));
	CHECK(marks[0]["parts"] == json::array({{{"node", "#title"}, {"type", "label"}, {"bindings", {{"text", "x"}}}}}));
	// An arrow: from the part under its tail to the box its head is in
	CHECK(marks[1]["from"] == json({{"node", "#total"}, {"type", "label"}}));
	CHECK(marks[1]["to"] == json({{"mark", 0}}));
	CHECK_FALSE(marks[1].contains("places"));
	// A cross over nothing wide enough strikes the part under its middle
	CHECK(marks[2]["parts"] == json::array({{{"node", "#total"}, {"type", "label"}}}));
	// Ink says only what it is near: handwriting is never read
	CHECK(marks[3]["near"] == "#title");
	CHECK_FALSE(marks[3].contains("parts"));
	// A line: its places, and its ends
	CHECK(marks[4]["places"].size() == 3);
	CHECK(marks[4]["from"]["node"] == "#total");
	// A place marked with the keys: the place in its container first
	CHECK(marks[5]["places"][0]["container"]["node"] == "#board");
	CHECK(marks[5]["places"].size() == 3);
	// An arrow to no mark: where its head lands
	CHECK(marks[6]["to"]["node"] == "#total");
	CHECK(marks[6]["places"].size() == 3);
	// A tick over nothing wide enough marks the part under its corner, to keep
	CHECK(marks[7]["shape"] == "tick");
	CHECK(marks[7]["parts"] == json::array({{{"node", "#total"}, {"type", "label"}}}));

	const json shared = affresco::format::withoutInk(record);
	CHECK_FALSE(shared.contains("ink"));
	CHECK(shared["marks"] == marks);
}

TEST_CASE("sketch step: the caps: 8 marks, 8 KiB with alternatives then bindings dropped, and the ink's 4 KiB") {
	SUBCASE("8 marks") {
		Sketch drawn;
		for(int i = 0; i < 10; ++i) drawn.marks.push_back(markOf(MarkShape::Cross, {0, 0, 10, 10}));
		const json record = affresco::format::sketchRecord(drawn, fakeReader());
		CHECK(record["marks"].size() == affresco::maxSketchMarks);
	}
	SUBCASE("alternatives go first, then bindings") {
		SketchReader reader = fakeReader();
		reader.places = [](Rect) {
			json places = json::array();
			for(const char* node : {"#sidebar", "#board", "#page"}) {
				json place = placeIn(node, "end");
				place["container"]["bindings"] = {{"children", std::string(1200, 'b')}};
				places.push_back(place);
			}
			return places;
		};
		Sketch drawn;
		for(int i = 0; i < 8; ++i) drawn.marks.push_back(markOf(MarkShape::Box, {0, 0, 50, 50}));
		const json record = affresco::format::sketchRecord(drawn, reader);
		REQUIRE(record.is_object());
		CHECK(fits(record));
		CHECK(record["marks"].size() == 8);
		for(const json& mark : record["marks"]) {
			CHECK(mark["places"].size() == 1);
			CHECK_FALSE(mark["places"][0]["container"].contains("bindings"));
		}
	}
	SUBCASE("then the last marks, and the ends that pointed at them") {
		SketchReader reader = fakeReader();
		reader.places = [](Rect) {
			json place = placeIn("#sidebar", "end");
			place["container"]["source"] = {{"address", "/program/app.lisp/" + std::string(2000, 'a')}};
			return json::array({place});
		};
		Sketch drawn;
		drawn.marks.push_back(markOf(MarkShape::Arrow, {0, 0, 10, 10}, {5, 5}, {300, 300}));
		for(int i = 0; i < 7; ++i) drawn.marks.push_back(markOf(MarkShape::Box, {290, 290, 310, 310}));
		const json record = affresco::format::sketchRecord(drawn, reader);
		REQUIRE(record.is_object());
		CHECK(fits(record));
		CHECK(record["marks"].size() < 8);
		CHECK(record["marks"][0]["to"] == json({{"mark", 1}}));
	}
	SUBCASE("the ink") {
		Sketch drawn;
		for(int s = 0; s < 32; ++s) {
			affresco::Stroke stroke;
			for(int i = 0; i < 200; ++i)
				stroke.points.push_back({static_cast<float>(i), static_cast<float>(s * 9 + i % 7)});
			drawn.strokes.push_back(stroke);
		}
		const json record = affresco::format::sketchRecord(drawn, fakeReader());
		REQUIRE(record.is_object());
		CHECK(record["ink"].get<std::string>().size() <= affresco::maxInkBytes);
		CHECK(fits(record));
	}
}

TEST_CASE("sketch step: a place's caption names its container and where in it") {
	using affresco::format::placeCaption;
	json place = {{"relation", "end"},   {"axis", "column"},
	              {"index", 4},          {"of", 4},
	              {"after", "#archive"}, {"container", {{"node", "#sidebar"}, {"type", "column"}}}};
	CHECK(placeCaption(place) == "In Sidebar · after Archive (5 of 5)");
	place = {{"relation", "between"},  {"index", 1},         {"of", 3},
	         {"after", "#doneColumn"}, {"before", "#to-do"}, {"container", {{"node", "#board"}}}};
	CHECK(placeCaption(place) == "In Board · after Done column, before To do (2 of 4)");
	// A new item of a list names no part before or after it (a regression: it read "after the screen, before the
	// screen")
	place = {{"relation", "between"},
	         {"axis", "column"},
	         {"list", "/root/children/0"},
	         {"container", {{"node", "#cards"}, {"type", "stack"}}}};
	CHECK(placeCaption(place) == "In Cards · between two items");
	place = {{"relation", "start"}, {"container", {{"type", "row"}}}};
	CHECK(placeCaption(place) == "In Row · at the start");
	place = {{"relation", "cell"}, {"row", 1}, {"column", 2}, {"container", {{"node", "#grid"}, {"type", "grid"}}}};
	CHECK(placeCaption(place) == "In Grid · row 2, column 3");
	CHECK(placeCaption(json::object()).empty());
}

TEST_CASE("sketch step: a proposal lands inside what the drawing named, or outside it") {
	const json record = {
	    {"kind", "sketch"},
	    {"marks",
		 {{{"shape", "box"},
		   {"places",
		    {{{"relation", "end"},
		      {"container", {{"node", "#sidebar"}, {"source", {{"address", "/program/app.lisp/sidebar-view"}}}}}}}},
		   {"parts", {{{"node", "#title"}}}}},
		  {{"shape", "arrow"}, {"from", {{"node", "#total"}}}, {"to", {{"mark", 0}}}},
		  {{"shape", "ink"}, {"near", "#chart"}}}}};
	affresco::format::BuiltTree tree;
	tree.inside = [](std::string_view node, std::string_view container) {
		return node == "#archive" && container == "#sidebar";
	};
	tree.holder = [](std::string_view node) -> std::string {
		if(node == "#title") return "#header";
		if(node == "#sidebar") return "#page";
		if(node == "#archive") return "#sidebar";
		if(node == "#deep") return "#archive";
		return {};
	};
	const auto landed = [&](std::vector<std::string> touches) {
		return affresco::format::landed(record, touches, tree);
	};
	CHECK(landed({"#sidebar"}) == json({{"inside", true}, {"outside", 0}}));
	CHECK(landed({"#archive"}) == json({{"inside", true}, {"outside", 0}}));
	CHECK(landed({"#deep"}) == json({{"inside", false}, {"outside", 1}})); // a place holds its own children only
	CHECK(landed({"/program/app.lisp/sidebar-view"}) == json({{"inside", true}, {"outside", 0}}));
	CHECK(landed({"#total", "#board"}) == json({{"inside", true}, {"outside", 1}}));
	CHECK(landed({"#header"}) == json({{"inside", true}, {"outside", 0}})); // a named part's holder
	CHECK(landed({"#page"}) == json({{"inside", false}, {"outside", 1}}));  // a container's holder is not
	CHECK(landed({"#chart"}) == json({{"inside", false}, {"outside", 1}})); // ink names nothing
	CHECK(landed({"/state/cards"}) == json({{"inside", false}, {"outside", 0}}));
	CHECK(landed({}) == json({{"inside", false}, {"outside", 0}}));
	CHECK(affresco::format::landed(record, std::vector<std::string>{"#archive"}, {}) ==
	      json({{"inside", false}, {"outside", 1}}));
}

TEST_CASE("sketch step: the step in both notations reaches the window; a timer and a revision's code can't start it") {
	SUBCASE("JSON") {
		Drawing drawing;
		drawing.click("draw");
		CHECK((drawing.window->sketching() || drawing.lastSays("a pick or a drawing is already in progress")));
		if(drawing.window->sketching()) drawing.type(Key::Escape);
		drawing.errors.clear();
		drawing.click("drawLater");
		CHECK(drawing.lastSays("a pick starts from the person's own input"));
		CHECK_FALSE(drawing.window->sketching());
	}
	SUBCASE("a program") {
		const Folder folder;
		Drawing drawing(affresco::Screen::fromFile(folder.write("app/index.screen.lisp", drawingProgram)));
		drawing.click("draw");
		CHECK((drawing.window->sketching() || drawing.lastSays("a pick or a drawing is already in progress")));
		if(drawing.window->sketching()) drawing.type(Key::Escape);

		// Code a revision wrote can't start one: whether the revision lands or not, its step is refused
		drawing.errors.clear();
		const json revision = {
		    {"author", "agent"},
		    {"message", "Draw from the other button"},
		    {"set", {{"/program/index.screen.lisp/other", R"((defn other "Draws." [] (pick "sketch")))"}}}};
		const affresco::RevisionResult result = drawing.screen.submitRevision(revision.dump());
		drawing.settle();
		drawing.click("otherButton");
		CHECK_FALSE(drawing.window->sketching());
		if(result.status == affresco::RevisionStatus::Applied) CHECK(drawing.lastSays("pick"));
		CHECK(drawing.screen.picks().empty());
	}
	SUBCASE("a pick of another kind is refused") {
		json screen = json::parse(drawingScreen);
		screen["actions"]["draw"] = json::array({{{"pick", "circle"}}});
		Drawing drawing(affresco::Screen::fromString(screen.dump()));
		drawing.click("draw");
		CHECK(drawing.lastSays(R"(expected "node" or "sketch")"));
	}
}

TEST_CASE("sketch step: keepPick keeps a host's part, sent as a pick is; sketchFor knows no proposal without one") {
	json screen = json::parse(drawingScreen);
	screen["actions"]["send"] = json::array({{{"ask", "Change it"}, {"picks", json::array({"pick-1"})}}});
	Drawing drawing(affresco::Screen::fromString(screen.dump()));
	drawing.screen.connect(drawing.agent, "agent");
	const std::optional<std::string> kept = drawing.screen.keepPick(drawing.screen.get("archive"));
	REQUIRE(kept.has_value());
	CHECK(kept == std::optional<std::string>("pick-1"));
	const json picks = drawing.screen.picks();
	REQUIRE(picks.size() == 1);
	CHECK(picks[0]["id"] == kept.value_or(""));
	CHECK(picks[0]["node"] == "#archive");

	drawing.screen.runAction("send", drawing.window->root(), "{}");
	drawing.settle();
	const std::vector<json> requests = drawing.requests();
	REQUIRE(requests.size() == 1);
	CHECK(requests[0]["picks"] == picks);
	CHECK(drawing.screen.picks().empty());
	CHECK_FALSE(drawing.screen.sketchFor(1).has_value());
	CHECK_FALSE(drawing.screen.sketchFor(-1).has_value());
}

TEST_CASE("sketch step: a drawing goes into the state and with a request without its ink; drawn says where it landed") {
	Drawing drawing;
	drawing.screen.connect(drawing.agent, "agent");
	REQUIRE(drawing.drawAroundArchive());
	const json into = drawing.state()["drawn"];
	REQUIRE(affresco::format::isSketch(into));
	CHECK_FALSE(into.contains("ink"));
	CHECK(drawing.state()["last"] == into);
	const json kept = drawing.screen.picks();
	REQUIRE(kept.size() == 1);
	CHECK(kept[0].contains("ink"));
	CHECK(affresco::format::withoutInk(kept[0]) == into);

	// The request carries it without its ink, and the table forgets it
	drawing.screen.runAction("send", drawing.window->root(), "{}");
	drawing.settle();
	const std::vector<json> requests = drawing.requests();
	REQUIRE(requests.size() == 1);
	REQUIRE(requests[0]["picks"].size() == 1);
	CHECK(requests[0]["picks"][0] == into);
	CHECK(requests[0].dump().find("\"ink\"") == std::string::npos);
	CHECK(drawing.screen.picks().empty());

	// The agent proposes inside the sidebar, and on the board
	const affresco::RevisionResult inside = drawing.screen.submitRevision(
	    R"({"author": "agent/helper", "message": "A new entry", "set": {"#archive/text": "Old"}})");
	const affresco::RevisionResult outside = drawing.screen.submitRevision(
	    R"({"author": "agent/helper", "message": "A new title", "set": {"#title/text": "Plans"}})");
	REQUIRE(inside.status == affresco::RevisionStatus::Proposed);
	REQUIRE(outside.status == affresco::RevisionStatus::Proposed);
	drawing.reply({{"request", requests[0]["id"]}, {"text", "Done"}});
	const json& replies = drawing.state()["replies"];
	REQUIRE(replies.size() == 1);
	const json& drawn = replies[0]["drawn"];
	CHECK(drawn[std::to_string(inside.proposal)]["inside"] == true);
	CHECK(drawn[std::to_string(outside.proposal)] == json({{"inside", false}, {"outside", 1}}));

	// The host finds the drawing, with its ink, for either proposal
	const json found = drawing.screen.sketchFor(inside.proposal).value_or(json());
	REQUIRE(found.is_object());
	CHECK(found.contains("ink"));
	CHECK(json(found.value("id", "")) == into["id"]);
	CHECK(drawing.screen.sketchFor(outside.proposal).has_value());
}

TEST_CASE("sketch step: ask sends one drawing at most, and never one the document made up") {
	json screen = json::parse(drawingScreen);
	screen["actions"]["two"] = json::array({{{"ask", "Here"}, {"picks", {"pick-1", "pick-2"}}}});
	screen["actions"]["forged"] =
	    json::array({{{"ask", "Here"}, {"picks", {{{"id", "pick-99"}, {"kind", "sketch"}, {"ink", "M0 0"}}}}}});
	Drawing drawing(affresco::Screen::fromString(screen.dump()));
	drawing.screen.connect(drawing.agent, "agent");
	REQUIRE(drawing.drawAroundArchive());
	REQUIRE(drawing.drawAroundArchive());
	REQUIRE(drawing.screen.picks().size() == 2);
	drawing.screen.runAction("two", drawing.window->root(), "{}");
	drawing.settle();
	CHECK(drawing.lastSays("a request carries at most one drawing"));
	drawing.screen.runAction("forged", drawing.window->root(), "{}");
	drawing.settle();
	CHECK(drawing.lastSays("no pick 'pick-99'"));
	CHECK(drawing.requests().empty());
	CHECK(drawing.screen.picks().size() == 2); // nothing sent, nothing forgotten
}
