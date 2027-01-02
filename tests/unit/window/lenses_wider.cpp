/// @file
/// Lenses where people see lists: a lens is offered only on a collection the person sees under the pointer, never on
/// a part beside or around one, a hidden repeat or a list drawn into an image; and on the lists an app shows without
/// naming their fields (the roles its rows draw) or writes out one by one (written collections). Every lens filters
/// and sorts in its header, and a table changes a cell where the lens may write, by the app's own rules.

#include "../../../apps/ui/launcher/Lenses.hpp"
#include "Headless.hpp"
#include "Helpers.hpp"

#include <affresco/affresco.hpp>
#include <affresco/data/Store.hpp>
#include <affresco/render/TableView.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

using affresco::json;
using affresco::Panel;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// A screen built in a headless window, laid out and drawn.
struct Shown {
	ManualClock clock;                                                                 ///< The window's time.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(1280, 800, clock); ///< Outlives the screen.
	affresco::Screen screen;                                                           ///< The screen.

	/// Builds a screen and lets it settle.
	/// @param made The screen, loaded.
	explicit Shown(affresco::Screen made) : screen(std::move(made)) {
		screen.build(*window);
		settle();
	}

	/// Lets the screen draw a few frames.
	void settle() {
		for(int i = 0; i < 3; ++i) {
			clock.advance(20.0);
			window->runDeferredTasks();
			window->render();
		}
	}

	/// The panels with an id, in the order of the tree.
	/// @param id The id.
	/// @return Them.
	[[nodiscard]] std::vector<Panel*> panels(std::string_view id) const {
		std::vector<Panel*> found;
		std::vector<Panel*> pending{&window->root()};
		while(!pending.empty()) {
			Panel* at = pending.back();
			pending.pop_back();
			if(at->id() == id) found.push_back(at);
			for(const std::unique_ptr<Panel>& child : std::views::reverse(at->children()))
				pending.push_back(child.get());
		}
		return found;
	}

	/// The widgets of a kind, in the order of the tree.
	/// @tparam Kind The widget's class.
	/// @return Them.
	template <typename Kind> [[nodiscard]] std::vector<Kind*> all() const {
		std::vector<Kind*> found;
		std::vector<Panel*> pending{&window->root()};
		while(!pending.empty()) {
			Panel* at = pending.back();
			pending.pop_back();
			if(auto* kind = dynamic_cast<Kind*>(at)) found.push_back(kind);
			for(const std::unique_ptr<Panel>& child : std::views::reverse(at->children()))
				pending.push_back(child.get());
		}
		return found;
	}

	/// The first label, a field or a chip, that shows a text or is named by it.
	/// @param text The text, or its accessible name.
	/// @return It, or nullptr.
	[[nodiscard]] affresco::Label* labelled(std::string_view text) const {
		for(affresco::Label* label : all<affresco::Label>())
			if(label->text() == text || label->accessibleLabel() == text) return label;
		return nullptr;
	}

	/// Clicks the middle of a panel, as the person would, and lets the screen draw.
	/// @param panel The panel.
	void click(const Panel& panel) {
		const affresco::Rect& frame = panel.frame();
		clickAt({(frame.left + frame.right) / 2.0f, (frame.top + frame.bottom) / 2.0f});
	}

	/// Clicks a point of the window, as the person would, and lets the screen draw.
	/// @param at The point.
	void clickAt(affresco::Vec2 at) {
		for(const affresco::Action action : {affresco::Action::Press, affresco::Action::Release})
			window->routeMouseButton({affresco::MouseButton::Left, action, {}, at});
		settle();
	}

	/// Presses and lets go of a key.
	/// @param key The key.
	void press(affresco::Key key) const {
		window->routeKey({key, 0, affresco::Action::Press, {0}});
		window->routeKey({key, 0, affresco::Action::Release, {0}});
	}

	/// Types into the field the person clicks, after taking its text away, and lets the screen draw.
	/// @param field The field.
	/// @param typed The text.
	/// @param enter Whether Enter ends it.
	void type(const Panel& field, std::string_view typed, bool enter) {
		click(field);
		press(affresco::Key::End);
		for(int i = 0; i < 12; ++i) press(affresco::Key::Backspace);
		for(const char c : typed) window->routeChar({static_cast<char32_t>(c)});
		if(enter) press(affresco::Key::Enter);
		settle();
	}

	/// The one panel with an id.
	/// @param id The id.
	/// @return It.
	[[nodiscard]] Panel& panel(std::string_view id) const {
		const std::vector<Panel*> found = panels(id);
		REQUIRE(found.size() == 1u);
		return *found.front();
	}
};

/// An example app, loaded from its JSON or its Lisp notation.
/// @param app Its folder in the examples.
/// @param notation "json" or "lisp".
/// @return The screen.
affresco::Screen example(std::string_view app, const std::string& notation) {
	const std::filesystem::path path =
	    std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / app / notation / ("index.screen." + notation);
	return affresco::Screen::fromFile(path, {}, affresco::Screen::History::InMemory);
}

/// The slides sidebar of a presentations app: one row per slide.
constexpr std::string_view slideList = "/root/children/0/children/3/children/0/children/1";

} // namespace

TEST_CASE("lenses wider: the root of a presentations app, and the slides it draws into images, offer no lens") {
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		Shown shown(example("sinopia", notation));
		// The root holds a repeat of the slides drawn into images (for the thumbnails and the export): never seen
		CHECK_FALSE(shown.screen.collectionAt(shown.window->root()));
		CHECK_FALSE(shown.screen.collectionAt(shown.panel("window")));
		const std::vector<Panel*> pages = shown.panels("page-s1");
		REQUIRE_FALSE(pages.empty());
		for(const Panel* page : pages) CHECK_FALSE(shown.screen.collectionAt(*page));
		// A slide in the sidebar is in the slide list
		const std::optional<affresco::format::Collection> slides =
		    shown.screen.collectionAt(shown.panel("thumb-s1-row"));
		REQUIRE(slides);
		CHECK(slides.value_or(affresco::format::Collection{}).address == slideList);
	}
}

// NOLINTBEGIN(bugprone-unchecked-optional-access): REQUIRE checks each optional first, and a missed one
// throws, failing the test
TEST_CASE("lenses wider: a presentations app's slide list offers a gallery and a table, titled and pictured as its "
          "rows draw") {
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		Shown shown(example("sinopia", notation));
		const std::optional<affresco::format::Collection> slides =
		    shown.screen.collectionAt(shown.panel("thumb-s1-row"));
		REQUIRE(slides);
		// Its records name no title and no image: the rows' label and thumbnail give them
		const affresco::format::Shape& shape = slides->shape;
		CHECK(std::ranges::contains(shape.fromView, "title"));
		CHECK(std::ranges::contains(shape.fromView, "image"));
		REQUIRE(shape.roles.contains("title"));
		REQUIRE(shape.roles.contains("image"));
		REQUIRE_FALSE(slides->items.empty());
		CHECK(slides->items[0][shape.roles.at("title")] == "Slide 1");
		CHECK(slides->items[0][shape.roles.at("image")] == json{{"source", "slide-s1"}});

		const host::LensOffer offer = host::offerFor(*slides, {});
		CHECK(std::ranges::contains(offer.lenses, "lens.table"));
		const auto gallery = std::ranges::find(offer.lenses, "lens.gallery");
		REQUIRE(gallery != offer.lenses.end());
		const auto chip = [&](const std::string& role) {
			const auto at = std::ranges::find(offer.roles, role);
			REQUIRE(at != offer.roles.end());
			return offer.options.chips[static_cast<std::size_t>(std::distance(offer.roles.begin(), at))].choices;
		};
		CHECK(chip("title").front() == "as the app shows it");
		CHECK(chip("image") == std::vector<std::string>{"as the app shows it", "the app's own row"});
		CHECK(offer.options.caption.contains("7 items"));

		// Shown as a gallery, then a table: each item titled and pictured as its row draws it
		const std::vector<std::size_t> first(offer.roles.size(), 0U);
		const auto index = static_cast<std::size_t>(std::distance(offer.lenses.begin(), gallery));
		const affresco::format::LensChoice choice = host::choiceOf(offer, affresco::ChooseResult{false, index, first});
		REQUIRE(shown.screen.setLens(slideList, choice.lens, choice.mapping));
		shown.settle();
		const auto lensed = [&] {
			const std::vector<affresco::format::Collection> all = shown.screen.collections();
			const auto at = std::ranges::find(all, slideList, &affresco::format::Collection::address);
			REQUIRE(at != all.end());
			return *at;
		};
		affresco::format::Collection seen = lensed();
		REQUIRE_FALSE(seen.items.empty());
		CHECK(seen.items[0].value("__title", json()) == "Slide 1");
		CHECK(seen.items[0].value("__image", json()) == json{{"source", "slide-s1"}});
		CHECK(std::ranges::contains(seen.shape.fromView, "title"));
		REQUIRE(shown.screen.setLens(slideList, "lens.table", json::object()));
		shown.settle();
		seen = lensed();
		REQUIRE_FALSE(seen.items.empty());
		CHECK(seen.items[0].value("__title", json()) == "Slide 1");
	}
}
// NOLINTEND(bugprone-unchecked-optional-access)

TEST_CASE("lenses wider: a gallery can picture each item as the app's own row, drawn into an image") {
	Shown shown(example("sinopia", "json"));
	const auto snapshots = [&] {
		std::size_t count = 0;
		std::vector<Panel*> pending{&shown.window->root()};
		while(!pending.empty()) {
			const Panel* at = pending.back();
			pending.pop_back();
			if(at->isSnapshot()) ++count;
			for(const std::unique_ptr<Panel>& child : at->children()) pending.push_back(child.get());
		}
		return count;
	};
	const std::size_t before = snapshots();
	REQUIRE(shown.screen.setLens(slideList, "lens.gallery", json{{"image", "__row"}}));
	shown.settle();
	const std::vector<affresco::format::Collection> all = shown.screen.collections();
	const auto lensed = std::ranges::find(all, slideList, &affresco::format::Collection::address);
	REQUIRE(lensed != all.end());
	REQUIRE(lensed->items.size() == 7U);
	const json row = lensed->items[0].value("__row", json());
	REQUIRE(row.is_object());
	CHECK(row.value("source", "").starts_with("lens-row-"));
	CHECK(snapshots() >= before + 7U);           // each slide's row, drawn into its image, never on screen
	CHECK(shown.panels("thumb-s1-row").empty()); // the rows drawn for the pictures hold no id of the app's
}

namespace {

/// A screen with a row of written-out parts beside a list, a menu and a hidden repeat.
/// @param cards The row's children.
/// @return The screen's text.
std::string writtenScreen(const std::string& cards) {
	return R"({
	  "format": "affrescoui-screen", "version": 2,
	  "window": { "title": "Written", "width": 800, "height": 600 },
	  "fonts": { "default": { "file": ")" +
	       std::string(AFFRESCOUI_EXAMPLES_DIRECTORY) + R"(/shared/fonts/Roboto-Regular.ttf", "size": 14 } },
	  "state": { "tasks": [ { "id": "a", "title": "One" }, { "id": "b", "title": "Two" } ] },
	  "actions": { "open": [] },
	  "components": {
	    "card": { "params": { "title": "", "summary": "", "points": 0 },
	              "node": { "type": "column", "height": 80, "grow": 1,
	                        "children": [ { "type": "label", "text": "{{title}}" },
	                                      { "type": "label", "text": "{{summary}}" } ] } }
	  },
	  "root": { "type": "column", "children": [
	    { "id": "cards", "type": "row", "height": 90, "children": )" +
	       cards + R"( },
	    { "id": "menu", "type": "row", "height": 30, "children": [
	      { "id": "m1", "type": "label", "text": "File", "width": 60, "onClick": "open" },
	      { "id": "m2", "type": "label", "text": "Edit", "width": 60, "onClick": "open" },
	      { "id": "m3", "type": "label", "text": "View", "width": 60, "onClick": "open" } ] },
	    { "id": "hidden", "type": "column", "height": 60, "visible": false, "children": [
	      { "repeat": { "for": "task", "in": "state.tasks", "key": "{{task.id}}" },
	        "type": "label", "id": "{{'task-' + task.id}}", "height": 20, "text": "{{task.title}}" } ] }
	  ] }
	})";
}

/// Four cards written out one by one: uses of one component, each its own values.
constexpr std::string_view fourCards = R"([
  { "id": "c1", "use": "card", "with": { "title": "Fast", "summary": "Draws in a frame", "points": 3 } },
  { "id": "c2", "use": "card", "with": { "title": "Small", "summary": "One library", "points": 5 } },
  { "id": "c3", "use": "card", "with": { "title": "Live", "summary": "Peers change it", "points": 8 } },
  { "id": "c4", "use": "card", "with": { "title": "Open", "summary": "Apache-2.0", "points": 2 } } ])";

/// Where the first card is written.
constexpr std::string_view firstCard = "/root/children/0/children/0";

} // namespace

TEST_CASE("lenses wider: four cards written out one by one are a collection; a menu and a hidden repeat are not") {
	const Shown shown(affresco::Screen::fromString(writtenScreen(std::string(fourCards)), {}));
	const std::optional<affresco::format::Collection> found = shown.screen.collectionAt(shown.panel("c2"));
	REQUIRE(found);
	const affresco::format::Collection cards = found.value_or(affresco::format::Collection{});
	CHECK(cards.address == firstCard);
	CHECK(cards.shape.written);
	REQUIRE(cards.items.size() == 4U);
	CHECK(cards.items[0] == json{{"title", "Fast"}, {"summary", "Draws in a frame"}, {"points", 3}});
	CHECK(cards.shape.roles.at("title") == "title");
	const std::optional<affresco::format::Collection> around = shown.screen.collectionAt(shown.panel("cards"));
	REQUIRE(around); // the row that holds them, too
	CHECK(around.value_or(affresco::format::Collection{}).address == firstCard);

	CHECK_FALSE(shown.screen.collectionAt(shown.panel("m2")));   // the app's commands
	CHECK_FALSE(shown.screen.collectionAt(shown.panel("menu"))); // and the bar that holds them
	CHECK_FALSE(shown.screen.collectionAt(shown.panel("hidden")));
	CHECK_FALSE(shown.screen.collectionAt(shown.panel("task-a"))); // a row of a repeat no one sees

	// Two cards, or cards alike but for their look, are no list
	const std::string two = R"([ { "id": "c1", "use": "card", "with": { "title": "Fast" } },
	                             { "id": "c2", "use": "card", "with": { "title": "Small" } } ])";
	const Shown fewer(affresco::Screen::fromString(writtenScreen(two), {}));
	CHECK_FALSE(fewer.screen.collectionAt(fewer.panel("c2")));
}

TEST_CASE("lenses wider: a table shows cards written out one by one, read-only, in the place of them all") {
	Shown shown(affresco::Screen::fromString(writtenScreen(std::string(fourCards)), {}));
	REQUIRE(shown.screen.setLens(firstCard, "lens.table", json::object()));
	shown.settle();
	for(const char* id : {"c2", "c3", "c4"}) CHECK(shown.panels(id).empty()); // the lens is in their place
	CHECK(shown.panel("c1").children().size() != 0U);                         // the lens, with the first one's id
	const std::vector<affresco::format::Collection> all = shown.screen.collections();
	const auto lensed = std::ranges::find(all, firstCard, &affresco::format::Collection::address);
	REQUIRE(lensed != all.end());
	CHECK(lensed->shape.written);
	REQUIRE(lensed->items.size() == 4U);
	CHECK(lensed->items[2].value("title", json()) == "Live");
	CHECK(lensed->items[2].value("__writable", json()) == false);
	// Back as written: the four cards again
	REQUIRE(shown.screen.setLens(firstCard, "", json::object()));
	shown.settle();
	for(const char* id : {"c1", "c2", "c3", "c4"}) CHECK(shown.panels(id).size() == 1U);
}

namespace {

/// Records of a model, written by the app's own rules (points are a whole number), listed as rows; and the same
/// records as values the app computes. All four are to do, in one column of a board. Generated test data only.
/// @return The screen's document.
std::string recordsScreen() {
	return R"({
	  "format": "affrescoui-screen", "version": 2,
	  "window": { "title": "Records", "width": 1280, "height": 800 },
	  "fonts": { "default": { "file": ")" +
	       std::string(AFFRESCOUI_EXAMPLES_DIRECTORY) + R"(/shared/fonts/Roboto-Regular.ttf", "size": 14 } },
	  "models": { "tasks": { "version": 1,
	    "fields": { "title": { "type": "string", "required": true }, "points": { "type": "integer" },
	                "status": { "type": "string" }, "due": { "type": "date" } },
	    "seed": [ { "id": "t1", "title": "Fast", "points": 3, "status": "todo", "due": "2026-12-01" },
	              { "id": "t2", "title": "Small", "points": 5, "status": "todo", "due": "2026-12-02" },
	              { "id": "t3", "title": "Live", "points": 8, "status": "todo", "due": "2026-12-03" },
	              { "id": "t4", "title": "Open", "points": 2, "status": "todo", "due": "2026-12-04" } ] } },
	  "root": { "children": [ { "type": "column", "fill": true, "children": [
	    { "id": "tasks", "type": "column", "height": 360, "alignSelf": "stretch", "children": [
	      { "repeat": { "for": "task", "in": "data.tasks", "key": "id" }, "type": "label", "id": "task",
	        "height": 20, "width": 200, "text": "{{task.title}}" } ] },
	    { "id": "made", "type": "column", "height": 360, "alignSelf": "stretch", "children": [
	      { "repeat": { "for": "task", "in": "{{map(data.tasks, {title: it.title + '!', points: it.points})}}" },
	        "type": "label", "id": "madeTask", "height": 20, "width": 200, "text": "{{task.title}}" } ] }
	  ] } ] }
	})";
}

constexpr std::string_view records = "/root/children/0/children/0/children/0"; ///< The records, as rows.
constexpr std::string_view computed =
    "/root/children/0/children/1/children/0"; ///< The values the app computes from them.

/// The record's points, as the app keeps them.
/// @param screen The screen.
/// @param id The record's id.
/// @return Its points.
json pointsOf(affresco::Screen& screen, const std::string& id) {
	const std::optional<affresco::data::Record> record = screen.data().get("tasks", id);
	REQUIRE(record);
	return record.value_or(affresco::data::Record{}).fields.value("points", json());
}

/// The titles a table shows, in its order.
/// @param table The table.
/// @return Them, its first column.
std::vector<std::string> titlesOf(const affresco::TableView& table) {
	std::vector<std::string> titles;
	const std::shared_ptr<const affresco::ItemModel>& model = table.model();
	REQUIRE(model != nullptr);
	titles.reserve(model->size());
	for(std::size_t i = 0; i < model->size(); ++i) titles.push_back(model->item(i).cells.at(0));
	return titles;
}

} // namespace

TEST_CASE("lenses wider: every lens filters by what is typed in its header, and keeps it in its own view state") {
	for(const std::string lens : {"lens.table", "lens.board", "lens.calendar"}) {
		CAPTURE(lens);
		Shown shown(affresco::Screen::fromString(recordsScreen(), {}));
		REQUIRE(shown.screen.setLens(records, lens, json::object()));
		shown.settle();
		affresco::Label* filter = shown.labelled("Filter");
		REQUIRE(filter != nullptr);
		CHECK(shown.labelled("4 of 4") == nullptr); // nothing filtered, nothing said
		shown.type(*filter, "L", false);            // Small, Live: an "l" whatever its case
		CHECK(shown.labelled("2 of 4") != nullptr);
		const json state = json::parse(shown.screen.stateJson());
		const std::string name = lens == "lens.table"   ? "lensTable"
		                         : lens == "lens.board" ? "lensBoard"
		                                                : "lensCalendar";
		CHECK(state.value(name, json::object()).value("filter", json()) == "L");
		if(lens == "lens.table") {
			const std::vector<affresco::TableView*> tables = shown.all<affresco::TableView>();
			REQUIRE(tables.size() == 1U);
			CHECK(titlesOf(*tables.front()) == std::vector<std::string>{"Small", "Live"});
		}
		if(lens == "lens.board") {
			CHECK(shown.labelled("Small") != nullptr);
			CHECK(shown.labelled("Fast") == nullptr); // filtered out
		}
		CHECK(pointsOf(shown.screen, "t1") == 3); // a view: the records stay as they are
	}
}

TEST_CASE("lenses wider: a lens in a room written under 120 pixels high leaves its header out, and filters nothing") {
	for(const std::string lens : {"lens.table", "lens.board", "lens.calendar"}) { // a gallery needs pictures
		CAPTURE(lens);
		json document = json::parse(recordsScreen());
		document["root"]["children"][0]["children"][0]["height"] = 56; // the records' column, a strip
		document["state"] = {{"lensTable", {{"filter", "L"}}},
		                     {"lensBoard", {{"filter", "L"}}},
		                     {"lensCalendar", {{"filter", "L"}}}}; // typed when it had the room
		Shown shown(affresco::Screen::fromString(document.dump(), {}));
		REQUIRE(shown.screen.setLens(records, lens, json::object()));
		shown.settle();
		CHECK(shown.labelled("Filter") == nullptr);
		CHECK(shown.labelled("2 of 4") == nullptr); // no filter it doesn't show
		if(lens == "lens.table") {
			const std::vector<affresco::TableView*> tables = shown.all<affresco::TableView>();
			REQUIRE(tables.size() == 1U);
			CHECK(titlesOf(*tables.front()).size() == 4U);
		}
	}
	Shown roomy(affresco::Screen::fromString(recordsScreen(), {}));
	REQUIRE(roomy.screen.setLens(records, "lens.board", json::object()));
	roomy.settle();
	CHECK(roomy.labelled("Filter") != nullptr); // 360 pixels: the header is there
}

TEST_CASE("lenses wider: a lens sorts by any field, rising then falling, from its header") {
	Shown shown(affresco::Screen::fromString(recordsScreen(), {}));
	REQUIRE(shown.screen.setLens(records, "lens.board", json::object()));
	shown.settle();
	// The chip moves to the next field at each click, from the order they come in
	for(int i = 0; i < 12 && shown.labelled("Sort: points") == nullptr; ++i) {
		affresco::Label* chip = nullptr;
		for(affresco::Label* label : shown.all<affresco::Label>())
			if(label->text().starts_with("Sort: ")) chip = label;
		REQUIRE(chip != nullptr);
		shown.click(*chip);
	}
	REQUIRE(shown.labelled("Sort: points") != nullptr);
	const auto above = [&shown](std::string_view title) {
		const affresco::Label* label = shown.labelled(title);
		REQUIRE(label != nullptr);
		return label->frame().top; // one column: from the top
	};
	CHECK(above("Open") < above("Fast")); // 2, 3, 5, 8
	CHECK(above("Fast") < above("Small"));
	CHECK(above("Small") < above("Live"));
	affresco::Label* direction = shown.labelled("Rising");
	REQUIRE(direction != nullptr);
	shown.click(*direction);
	CHECK(shown.labelled("Falling") != nullptr);
	CHECK(above("Live") < above("Small")); // 8, 5, 3, 2
	CHECK(above("Fast") < above("Open"));
	const json state = json::parse(shown.screen.stateJson());
	CHECK(state.value("lensBoard", json::object()).value("sort", json()) ==
	      json{{"column", "points"}, {"descending", true}});
}

TEST_CASE("lenses wider: a table changes a cell by the app's own rules where the lens may write, and only there") {
	Shown shown(affresco::Screen::fromString(recordsScreen(), {}));
	REQUIRE(shown.screen.setLens(records, "lens.table", json::object()));
	shown.settle();
	std::vector<affresco::TableView*> tables = shown.all<affresco::TableView>();
	REQUIRE(tables.size() == 1U);
	const affresco::Rect& frame = tables.front()->frame();
	constexpr float rowHeight = 28.0f;
	shown.clickAt({frame.left + 60.0f, frame.top + affresco::TableView::headerSize() + rowHeight * 1.5f}); // Small
	CHECK(json::parse(shown.screen.stateJson()).value("lensTable", json::object()).value("selected", json()) == "t2");
	affresco::Label* points = shown.labelled("points");
	for(affresco::TextArea* field : shown.all<affresco::TextArea>())
		if(field->accessibleLabel() == "points") points = field;
	REQUIRE(dynamic_cast<affresco::TextArea*>(points) != nullptr);
	shown.type(*points, "13", true);
	CHECK(pointsOf(shown.screen, "t2") == 13); // a number for a number
	tables = shown.all<affresco::TableView>();
	REQUIRE(tables.size() == 1U);
	REQUIRE(tables.front()->model() != nullptr);
	CHECK(tables.front()->model()->item(1).cells.at(3) == "13"); // title, due, status, points

	// The model takes whole numbers: a text is refused, and the record stays as it was
	std::vector<std::string> errors;
	shown.screen.onError([&errors](const std::string& message) { errors.push_back(message); });
	for(affresco::TextArea* field : shown.all<affresco::TextArea>())
		if(field->accessibleLabel() == "points") points = field;
	shown.type(*points, "many", true);
	CHECK(pointsOf(shown.screen, "t2") == 13);
	CHECK_FALSE(errors.empty());

	// Values the app computes: the table says it can't change them, and has no field to try
	REQUIRE(shown.screen.setLens(records, "", json::object()));
	REQUIRE(shown.screen.setLens(computed, "lens.table", json::object()));
	shown.settle();
	tables = shown.all<affresco::TableView>();
	REQUIRE(tables.size() == 1U);
	const affresco::Rect& made = tables.front()->frame();
	shown.clickAt({made.left + 60.0f, made.top + affresco::TableView::headerSize() + rowHeight * 0.5f});
	CHECK(shown.labelled("This one is written by the app: the lens can't change it") != nullptr);
	for(const affresco::TextArea* field : shown.all<affresco::TextArea>()) CHECK(field->accessibleLabel() != "points");
}

TEST_CASE("lenses wider: a table hides and shows its columns from its Columns chip") {
	Shown shown(affresco::Screen::fromString(recordsScreen(), {}));
	REQUIRE(shown.screen.setLens(records, "lens.table", json::object()));
	shown.settle();
	const auto columns = [&shown] {
		const std::vector<affresco::TableView*> tables = shown.all<affresco::TableView>();
		REQUIRE(tables.size() == 1U);
		std::string ids;
		for(const affresco::TableColumn& column : tables.front()->columns()) ids += column.id + " ";
		return ids;
	};
	CHECK(columns() == "title due status points id created updated "); // the roles first
	affresco::Label* chip = shown.labelled("Columns");
	REQUIRE(chip != nullptr);
	shown.click(*chip);
	affresco::Label* points = nullptr;
	for(affresco::Label* label : shown.all<affresco::Label>())
		if(label->text() == "points" && label->parent() != nullptr && label->parent()->accessibleRole() == "checkbox")
			points = label; // the chip is the checkbox, its label the text
	REQUIRE(points != nullptr);
	shown.click(*points);
	CHECK(columns() == "title due status id created updated ");
	CHECK(json::parse(shown.screen.stateJson()).value("lensTable", json::object()).value("hidden", json()) ==
	      json::array({"points"}));
	shown.click(*points);
	CHECK(columns() == "title due status points id created updated "); // the roles first
}

TEST_CASE("lenses wider: a list that holds the items the app works out is offered, and a table shows them read-only") {
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		Shown shown(example("tempo", notation)); // a music player: its queue is a list of what comes up
		const std::optional<affresco::format::Collection> found = shown.screen.collectionAt(shown.panel("queue"));
		REQUIRE(found);
		const affresco::format::Collection queue = found.value_or(affresco::format::Collection{});
		REQUIRE(queue.items.size() >= 2U);
		CHECK_FALSE(queue.shape.written);
		REQUIRE(shown.screen.setLens(queue.address, "lens.table", json::object()));
		shown.settle();
		const std::vector<affresco::TableView*> tables = shown.all<affresco::TableView>();
		REQUIRE(tables.size() == 1U);
		CHECK(tables.front()->model()->size() == queue.items.size());
		const std::vector<affresco::format::Collection> all = shown.screen.collections();
		const auto lensed = std::ranges::find(all, queue.address, &affresco::format::Collection::address);
		REQUIRE(lensed != all.end());
		REQUIRE_FALSE(lensed->items.empty());
		CHECK(lensed->items.front().value("__writable", json()) == false); // what the app works out is its own
		REQUIRE(shown.screen.setLens(queue.address, "", json::object()));
		shown.settle();
		CHECK(shown.all<affresco::TableView>().empty());
		CHECK(shown.panels("queue").size() == 1U);
	}
}

TEST_CASE("lenses wider: a lens sorts texts ignoring case, and the items missing the field last either way") {
	json document = json::parse(recordsScreen());
	json& seed = document["models"]["tasks"]["seed"];
	seed[0]["title"] = "fast"; // small letters: never after every capital
	seed[1].erase("points");   // no points: last, rising or falling
	for(const bool descending : {false, true}) {
		CAPTURE(descending);
		document["state"] = {{"lensBoard", {{"sort", {{"column", "points"}, {"descending", descending}}}}}};
		Shown shown(affresco::Screen::fromString(document.dump(), {}));
		REQUIRE(shown.screen.setLens(records, "lens.board", json::object()));
		shown.settle();
		const auto above = [&shown](std::string_view title) {
			const affresco::Label* label = shown.labelled(title);
			REQUIRE(label != nullptr);
			return label->frame().top;
		};
		CHECK(above("Live") < above("Small"));
		CHECK(above("fast") < above("Small"));
		CHECK(above("Open") < above("Small"));
	}
	document["state"] = {{"lensBoard", {{"sort", {{"column", "title"}, {"descending", false}}}}}};
	Shown shown(affresco::Screen::fromString(document.dump(), {}));
	REQUIRE(shown.screen.setLens(records, "lens.board", json::object()));
	shown.settle();
	const affresco::Label* fast = shown.labelled("fast");
	const affresco::Label* live = shown.labelled("Live");
	REQUIRE(fast != nullptr);
	REQUIRE(live != nullptr);
	CHECK(fast->frame().top < live->frame().top); // f before L, whatever their case
}

TEST_CASE("lenses wider: a table over 10,000 records shows, filters and sorts them all") {
	json document = json::parse(recordsScreen());
	json seed = json::array();
	for(int i = 0; i < 10000; ++i)
		seed.push_back({{"id", "r" + std::to_string(i)},
		                {"title", "Record " + std::to_string(i)},
		                {"points", 10000 - i},
		                {"status", "todo"},
		                {"due", "2026-12-01"}});
	document["models"]["tasks"]["seed"] = std::move(seed);
	document["state"] = {{"lensTable", {{"filter", "record 999"}, {"sort", {{"column", "points"}}}}}};
	Shown shown(affresco::Screen::fromString(document.dump(), {}));
	REQUIRE(shown.screen.setLens(records, "lens.table", json::object()));
	shown.settle();
	const std::vector<affresco::TableView*> tables = shown.all<affresco::TableView>();
	REQUIRE(tables.size() == 1U);
	const std::vector<std::string> titles = titlesOf(*tables.front());
	REQUIRE(titles.size() == 11U); // 999 and 9990 to 9999
	CHECK(titles.front() == "Record 9999");
	CHECK(titles.back() == "Record 999");
}
