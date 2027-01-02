/// @file
/// Places: where a region drawn on the window lands in the built tree. Stack::indexAt() and Grid::cellAt() on panels
/// laid out by hand (wrapping, right to left, gaps), then the screens of tests/unit/sketch_places/, each written as
/// JSON and as a program, with every region's expected first place beside it (places.json): a column, a wrapping row,
/// a grid, a free panel, a list from a repeat, a lens and a form. Then the parts a region covers and an arrow's ends.

#include "Headless.hpp"
#include "HistoryFiles.hpp"
#include "ScreenImpl.hpp"
#include "draw/Places.hpp"
#include "draw/Sketches.hpp"
#include "layout/Grid.hpp"

#include <affresco/affresco.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/lisp/Document.hpp>
#include <affresco/render/Sketch.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

using affresco::Direction;
using affresco::json;
using affresco::Panel;
using affresco::Rect;
using affresco::Track;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using namespace affresco::literals;

namespace {

/// The engine of a runtime, which its header keeps to the runtime's own files: what Places reads.
/// @param runtime The runtime.
/// @return Its engine.
affresco::format::ViewEngine& engineOf(const affresco::format::Runtime& runtime);

/// Reaches Runtime::engine(): an explicit instantiation may name a private member, and its friend calls it.
/// @tparam Member The member function.
template <affresco::format::ViewEngine& (affresco::format::Runtime::*Member)() const noexcept> struct EngineAccess {
	/// The engine of a runtime.
	/// @param runtime The runtime.
	/// @return Its engine.
	friend affresco::format::ViewEngine& engineOf(const affresco::format::Runtime& runtime) {
		return (runtime.*Member)();
	}
};
template struct EngineAccess<&affresco::format::Runtime::engine>;

/// The runtime of a screen loaded as the host loads it.
/// @param screen The screen.
/// @return Its runtime.
affresco::format::Runtime& runtimeOf(affresco::Screen& screen);

/// Reaches a Screen's modules, as EngineAccess reaches the engine.
/// @tparam Member The screen's `impl_`.
template <auto Member> struct RuntimeAccess {
	/// The runtime of a screen.
	/// @param screen The screen.
	/// @return Its runtime.
	friend affresco::format::Runtime& runtimeOf(affresco::Screen& screen) { return (screen.*Member)->runtime; }
};
template struct RuntimeAccess<&affresco::Screen::impl_>;

/// A child of a fixed size.
/// @param parent Where it goes.
/// @param width Its width.
/// @param height Its height.
/// @return It.
Panel& sized(Panel& parent, float width, float height) {
	Panel& child = parent.add<Panel>();
	child.setSize(affresco::px(width), affresco::px(height));
	return child;
}

/// The folder of the fixtures.
/// @return Its path.
std::filesystem::path fixtures() {
	return std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / ".." / "tests" / "unit" / "sketch_places";
}

/// A file's text.
/// @param path The file.
/// @return Its text.
std::string textOf(const std::filesystem::path& path) {
	const std::ifstream file(path, std::ios::binary);
	std::ostringstream text;
	text << file.rdbuf();
	return text.str();
}

/// A screen's document as a screen file's is read: its `include` files merged in, its own entries winning.
/// @param file The screen, JSON or a program.
/// @return The document.
json documentOf(const std::filesystem::path& file) {
	json screen = affresco::lisp::readDocument(textOf(file), file);
	const json included = screen.value("include", json::array());
	for(const json& name : included) {
		const std::filesystem::path path = file.parent_path() / name.get<std::string>();
		const json part = affresco::lisp::readDocument(textOf(path), path);
		for(const auto& [key, value] : part.items()) {
			if(key == "$schema") continue;
			if(!screen.contains(key)) screen[key] = value;
			else if(value.is_object() && screen[key].is_object())
				for(const auto& [entry, definition] : value.items())
					if(!screen[key].contains(entry)) screen[key][entry] = definition;
		}
	}
	screen.erase("include");
	return screen;
}

/// A document with more components.
/// @param document The document.
/// @param components Components by name.
/// @return The document with them.
json withComponents(json document, const json& components) {
	for(const auto& [name, component] : components.items()) document["components"][name] = component;
	return document;
}

/// A fixture screen built in a headless window.
struct Built {
	ManualClock clock;                                                                ///< The window's time.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock); ///< Outlives the runtime.
	affresco::format::Rules rules;                                                    ///< The format's rules.
	affresco::vcs::Repository repository;                                             ///< The document.
	affresco::format::Runtime runtime;                                                ///< The panels.
	std::vector<std::string> errors;                                                  ///< What it reported.

	/// Reads a screen, builds it and draws it until it settles.
	/// @param file The screen, JSON or a program.
	/// @param components Components added to the document's, by name: the lens a test views it through.
	explicit Built(const std::filesystem::path& file, const json& components = json::object())
	    : repository(rules, withComponents(documentOf(file), components)), runtime(repository, file.parent_path()) {
		runtime.onError.connect([this](const std::string& message) { errors.push_back(message); });
		runtime.build(*window);
		settle();
	}

	/// Draws a few frames, timers run.
	void settle() {
		for(int i = 0; i < 3; ++i) {
			clock.advance(20.0);
			window->runDeferredTasks();
			window->render();
		}
	}

	/// The engine.
	/// @return It.
	[[nodiscard]] affresco::format::ViewEngine& engine() const { return engineOf(runtime); }
};

/// A region written as `[x, y, width, height]`.
/// @param written It.
/// @return The region.
Rect regionOf(const json& written) {
	const auto x = written[0].get<float>(), y = written[1].get<float>();
	return {x, y, x + written[2].get<float>(), y + written[3].get<float>()};
}

/// Whether what was found has every key expected, equal; a container compared by its node and type, and a value
/// written `{"json": ..., "lisp": ...}` taken for the notation.
/// @param expected What places.json says.
/// @param found What was found.
/// @param notation "json" or "lisp".
/// @return true if it matches.
bool matches(const json& expected, const json& found, const std::string& notation) {
	if(!found.is_object()) return false;
	return std::ranges::all_of(expected.items(), [&](const auto& entry) {
		const json& value = entry.value();
		const json& wanted = value.is_object() && value.contains(notation) ? value[notation] : value;
		if(!found.contains(entry.key())) return false;
		return wanted.is_object() ? matches(wanted, found[entry.key()], notation) : found[entry.key()] == wanted;
	});
}

/// The nodes of parts, in order.
/// @param parts Their records.
/// @return `["#node", ...]`.
json nodesOf(const json& parts) {
	json nodes = json::array();
	for(const json& part : parts) nodes.push_back(part.value("node", json()));
	return nodes;
}

/// The cell of a grid under a point, which must be one.
/// @param grid The grid, laid out.
/// @param point In window units.
/// @return The cell.
affresco::Grid::Cell cellUnder(const affresco::Grid& grid, affresco::Vec2 point) {
	const std::optional<affresco::Grid::Cell> cell = grid.cellAt(point);
	REQUIRE(cell);
	return cell.value_or(affresco::Grid::Cell{});
}

/// Whether a region of places.json lands as written: its first place, its second if written, and its parts.
/// @param engine The screen's engine.
/// @param one The region and what is expected of it.
/// @param places Its places.
/// @param notation "json" or "lisp".
/// @return true if every one matches.
bool landsAsWritten(affresco::format::ViewEngine& engine, const json& one, const json& places,
                    const std::string& notation) {
	if(places.empty() || !matches(one["place"], places[0], notation)) return false;
	if(one.contains("second") && (places.size() < 2U || !matches(one["second"], places[1], notation))) return false;
	return !one.contains("parts") ||
	       nodesOf(affresco::format::partsUnder(engine, regionOf(one["region"]))) == one["parts"];
}

} // namespace

TEST_CASE("places: indexAt counts the shown children before a point, along a column and along a row") {
	const ManualClock clock;
	const auto window = createHeadlessWindow(300, 200, clock);
	auto& column = window->add<affresco::Stack>();
	column.setSize(100_px, 200_px);
	column.setGap(10.0f);
	for(int i = 0; i < 3; ++i) static_cast<void>(sized(column, 100.0f, 20.0f)); // 0-20, 30-50, 60-80
	Panel& hidden = sized(column, 100.0f, 20.0f);
	hidden.setVisible(false);
	auto& row = window->add<affresco::Stack>();
	row.setDirection(Direction::Row);
	row.setPosition(0_px, 100_px);
	row.setSize(300_px, 40_px);
	row.setGap(10.0f);
	for(int i = 0; i < 3; ++i) static_cast<void>(sized(row, 50.0f, 40.0f)); // 0-50, 60-110, 120-170
	window->render();

	CHECK(column.indexAt({50.0f, 0.0f}) == 0);
	CHECK(column.indexAt({50.0f, 25.0f}) == 1);  // in the gap
	CHECK(column.indexAt({50.0f, 41.0f}) == 2);  // past the middle of the second
	CHECK(column.indexAt({50.0f, 190.0f}) == 3); // the hidden child isn't counted
	CHECK(row.indexAt({10.0f, 120.0f}) == 0);
	CHECK(row.indexAt({90.0f, 120.0f}) == 2);
	CHECK(row.indexAt({290.0f, 120.0f}) == 3);
	CHECK(row.indexAt({290.0f, 10.0f}) == 3); // off the row, read along its direction only

	row.setWritingDirection(affresco::WritingDirection::RightToLeft); // children from the right: 250-300, 190-240...
	window->render();
	CHECK(row.indexAt({295.0f, 120.0f}) == 0);
	CHECK(row.indexAt({180.0f, 120.0f}) == 2);
	CHECK(row.indexAt({5.0f, 120.0f}) == 3);
}

TEST_CASE("places: indexAt in a wrapping stack counts every child of an earlier line") {
	const ManualClock clock;
	const auto window = createHeadlessWindow(300, 200, clock);
	auto& row = window->add<affresco::Stack>();
	row.setDirection(Direction::Row);
	row.setSize(130_px, 100_px);
	row.setGap(10.0f);
	row.setWrap(true);
	for(int i = 0; i < 5; ++i) static_cast<void>(sized(row, 60.0f, 20.0f)); // lines of 2 at y 0, 30, 60
	window->render();

	CHECK(row.indexAt({10.0f, 10.0f}) == 0);
	CHECK(row.indexAt({100.0f, 10.0f}) == 1);
	CHECK(row.indexAt({10.0f, 40.0f}) == 2);
	CHECK(row.indexAt({100.0f, 40.0f}) == 3);
	CHECK(row.indexAt({10.0f, 25.0f}) == 2); // between two lines: after the first
	CHECK(row.indexAt({10.0f, 95.0f}) == 5);

	auto& column = window->add<affresco::Stack>();
	column.setPosition(150_px, 0_px);
	column.setSize(150_px, 50_px);
	column.setGap(10.0f);
	column.setWrap(true);
	for(int i = 0; i < 4; ++i) static_cast<void>(sized(column, 60.0f, 20.0f)); // columns of 2 at x 150, 220
	window->render();
	CHECK(column.indexAt({160.0f, 5.0f}) == 0);
	CHECK(column.indexAt({160.0f, 45.0f}) == 2);
	CHECK(column.indexAt({230.0f, 5.0f}) == 2);
	CHECK(column.indexAt({290.0f, 45.0f}) == 4);
}

TEST_CASE("places: trackAt and cellAt find the track under a coordinate, a gap going to the nearer") {
	const std::vector<float> starts{0.0f, 70.0f, 140.0f}, sizes{60.0f, 60.0f, 60.0f};
	CHECK(affresco::detail::trackAt(starts, sizes, 0.0f) == 0U);
	CHECK(affresco::detail::trackAt(starts, sizes, 64.0f) == 0U);
	CHECK(affresco::detail::trackAt(starts, sizes, 65.0f) == 0U); // a tie goes to the earlier
	CHECK(affresco::detail::trackAt(starts, sizes, 66.0f) == 1U);
	CHECK(affresco::detail::trackAt(starts, sizes, 200.0f) == 2U);
	CHECK_FALSE(affresco::detail::trackAt(starts, sizes, 200.5f));
	CHECK_FALSE(affresco::detail::trackAt(starts, sizes, -1.0f));
	CHECK_FALSE(affresco::detail::trackAt({}, {}, 0.0f));

	const ManualClock clock;
	const auto window = createHeadlessWindow(300, 200, clock);
	auto& grid = window->add<affresco::Grid>();
	grid.setPosition(10_px, 10_px);
	grid.setSize(200_px, 150_px);
	CHECK_FALSE(grid.cellAt({20.0f, 20.0f})); // before a layout
	grid.setColumns({Track::pixels(60.0f), Track::pixels(60.0f), Track::pixels(60.0f)});
	grid.setRows({Track::pixels(40.0f), Track::pixels(40.0f)});
	grid.setGap(10.0f);
	std::vector<Panel*> cells;
	cells.reserve(5U);
	for(int i = 0; i < 5; ++i) cells.push_back(&sized(grid, 60.0f, 40.0f));
	window->render();

	const affresco::Grid::Cell first = cellUnder(grid, {20.0f, 20.0f});
	CHECK(first.row == 0);
	CHECK(first.column == 0);
	CHECK(first.child == cells[0]);
	const affresco::Grid::Cell last = cellUnder(grid, {180.0f, 80.0f});
	CHECK(last.row == 1);
	CHECK(last.column == 2);
	CHECK(last.child == nullptr);              // the empty cell
	CHECK_FALSE(grid.cellAt({20.0f, 140.0f})); // below the last row

	grid.setWritingDirection(affresco::WritingDirection::RightToLeft); // the first column at the right
	window->render();
	const affresco::Grid::Cell mirrored = cellUnder(grid, {200.0f, 20.0f});
	CHECK(mirrored.column == 0);
	CHECK(mirrored.child == cells[0]);
}

TEST_CASE("places: every region of the fixtures lands where places.json says, in both notations") {
	const json expected = json::parse(textOf(fixtures() / "places.json"));
	std::size_t regions = 0, exact = 0;
	for(const auto& [screen, cases] : expected.items())
		for(const std::string notation : {"json", "lisp"}) {
			const json components =
			    screen == "lens" ? json::parse(textOf(fixtures() / "lens.component.json")) : json::object();
			Built built(fixtures() / std::format("{}.screen.{}", screen, notation), components);
			CHECK_MESSAGE(built.errors.empty(), screen, ".", notation, ": ", json(built.errors).dump());
			if(screen == "lens") {
				const std::vector<affresco::format::Collection> collections = built.runtime.collections();
				REQUIRE_FALSE(collections.empty());
				REQUIRE(built.runtime.setLens(collections.front().address, "lens.list"));
				built.settle();
			}
			for(const json& one : cases) {
				const json places = affresco::format::placesFor(built.engine(), regionOf(one["region"]));
				const bool right = landsAsWritten(built.engine(), one, places, notation);
				CHECK_MESSAGE(right, screen, ".", notation, " ", one["region"].dump(), ": ", places.dump());
				++regions;
				if(right) ++exact;
			}
		}
	CHECK(regions >= 60U);
	CHECK(exact == regions);
}

TEST_CASE("places: the parts a region covers, none inside another, the most covered first") {
	const Built built(fixtures() / "column.screen.json");
	affresco::format::ViewEngine& engine = built.engine();
	CHECK(nodesOf(affresco::format::partsUnder(engine, {10.0f, 10.0f, 140.0f, 80.0f})) ==
	      json::array({"#name", "#email"})); // the phone label's top only
	CHECK(nodesOf(affresco::format::partsUnder(engine, {0.0f, 0.0f, 400.0f, 300.0f})).size() == 1U);
	CHECK(affresco::format::partsUnder(engine, {380.0f, 280.0f, 390.0f, 290.0f}).empty());
	const json email = affresco::format::partsUnder(engine, {14.0f, 46.0f, 140.0f, 74.0f});
	REQUIRE(email.size() == 1U);
	CHECK(email[0]["type"] == "label");
	CHECK_FALSE(email[0].contains("id"));
	CHECK(email[0].contains("source"));
	CHECK(affresco::format::placesFor(engine, {20.0f, 42.0f, 120.0f, 46.0f}, 1U).size() == 1U);
	CHECK(affresco::format::placesFor(engine, {20.0f, 42.0f, 120.0f, 46.0f}).size() <=
	      affresco::format::maxPlacesPerMark);
}

TEST_CASE("places: an arrow starts at a part and ends at another mark or at a place") {
	Built built(fixtures() / "column.screen.json");
	affresco::format::ViewEngine& engine = built.engine();
	const json tail = affresco::format::arrowTail(engine, {40.0f, 28.0f});
	CHECK(tail.value("node", json()) == "#name");
	CHECK(affresco::format::arrowTail(engine, {60.0f, 180.0f}).value("relation", json()) == "end");
	CHECK(affresco::format::arrowTail(engine, {180.0f, 180.0f}).value("relation", json()) == "beside");

	affresco::Sketch sketch;
	affresco::Mark box;
	box.shape = affresco::MarkShape::Box;
	box.bounds = {250.0f, 100.0f, 350.0f, 200.0f};
	affresco::Mark arrow;
	arrow.shape = affresco::MarkShape::Arrow;
	arrow.from = {40.0f, 28.0f};
	arrow.to = {300.0f, 150.0f};
	sketch.marks = {box, arrow};
	CHECK(affresco::format::arrowHead(engine, sketch, 1U) == json{{"mark", 0}});
	sketch.marks[1].to = {60.0f, 44.0f};
	const json head = affresco::format::arrowHead(engine, sketch, 1U);
	CHECK(head.value("relation", json()) == "between");
	CHECK(head.value("index", json()) == 1);
	CHECK(affresco::format::arrowHead(engine, sketch, 5U).is_null());

	// A Place mark: the container and the index the keys chose
	const affresco::Stack* column = nullptr;
	for(const auto& child : built.window->root().children())
		for(const auto& inner : child->children())
			if(const auto* stack = dynamic_cast<const affresco::Stack*>(inner.get())) column = stack;
	if(!column) // the screen's root may be the window's own
		for(const auto& child : built.window->root().children())
			if(const auto* stack = dynamic_cast<const affresco::Stack*>(child.get())) column = stack;
	REQUIRE(column != nullptr);
	const json place = affresco::format::placeIn(engine, *column, 1U);
	CHECK(place.value("after", json()) == "#name");
	CHECK(place.value("before", json()) == "#email");
	CHECK(place["container"].value("node", json()) == "#form");
	CHECK(affresco::format::placeIn(engine, *column, 9U).value("relation", json()) == "end");
}

TEST_CASE("places: a mark under way says what it resolved to: the part it strikes, starts from or covers") {
	const Built built(fixtures() / "column.screen.json");
	affresco::format::ViewEngine& engine = built.engine();
	const auto mark = [](affresco::MarkShape shape, affresco::Rect bounds, affresco::Vec2 from = {},
	                     affresco::Vec2 to = {}) {
		affresco::Mark made;
		made.shape = shape;
		made.bounds = bounds;
		made.from = from;
		made.to = to;
		return made;
	};
	const auto caption = [&engine](const affresco::Mark& drawn) {
		return affresco::format::previewOf(engine, drawn)
		    .transform([](const auto& look) { return look.caption; })
		    .value_or("");
	};
	const affresco::Rect email{14.0f, 46.0f, 140.0f, 74.0f};
	CHECK(caption(mark(affresco::MarkShape::Cross, email)) == "Not this: Email");
	CHECK(caption(mark(affresco::MarkShape::Tick, email, {40.0f, 74.0f}, {140.0f, 46.0f})) == "Keep this: Email");
	const std::optional<affresco::PlacePreview> struck =
	    affresco::format::previewOf(engine, mark(affresco::MarkShape::Cross, email));
	REQUIRE(struck.has_value());
	CHECK(struck.transform([](const auto& look) { return look.outline.top < 74.0f && look.outline.bottom > 46.0f; })
	          .value_or(false)); // the email's own frame
	CHECK(caption(mark(affresco::MarkShape::Box, {10.0f, 10.0f, 140.0f, 80.0f}))
	          .starts_with("Around Name and 1 more · In "));
	CHECK(caption(mark(affresco::MarkShape::Arrow, {}, {40.0f, 28.0f}, {60.0f, 44.0f})).starts_with("From Name · In "));
	CHECK(caption(mark(affresco::MarkShape::Ink, email)).empty()); // ink is never read
}

TEST_CASE("places: a region on the largest example screen, and how long it takes") {
	const affresco::test::TemporaryFolder data;
	const ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(1280, 800, clock); // outlives the screen
	affresco::Screen screen = affresco::Screen::fromFile(std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) /
	                                                         "forge" / "lisp" / "index.screen.lisp",
	                                                     data.path(), affresco::Screen::History::InMemory);
	screen.build(*window);
	window->render();
	affresco::format::ViewEngine& engine = engineOf(runtimeOf(screen));
	const Rect region{600.0f, 300.0f, 700.0f, 360.0f}; // over the editor
	std::vector<double> times;
	json places;
	for(int i = 0; i < 51; ++i) {
		const auto start = std::chrono::steady_clock::now();
		places = affresco::format::placesFor(engine, region);
		times.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
	}
	std::ranges::sort(times);
	MESSAGE("placesFor on Forge, median of 51: ", times[times.size() / 2U], " ms");
	REQUIRE_FALSE(places.empty());
	CHECK(places[0].contains("container"));
	CHECK(places[0].contains("relation"));
}
