/// @file
/// The Layers panel (apps/host/LayersWindow.cpp) and the marks it keeps on the app's window (Window::setLayerMarks()):
/// where the panel opens, its rows against the app's layers, its eye, solo, Accept and keys, and the corner mark that
/// shows only while the view isn't main's head. The cases that change the view run once the layer stack is built;
/// until then they say so and stop.

#include "../../../apps/host/Exploded.hpp"
#include "../../../apps/host/Layers.hpp"
#include "../../../apps/host/LayersWindow.hpp"
#include "Headless.hpp"
#include "window/Toolboxing.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/Accessibility.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using affresco::json;
using affresco::Screen;
using affresco::Vec2;

namespace {

/// An app whose coder's and studio's changes land, and whose agent proposes, for the person to review.
constexpr const char* appScreen = R"json({
	"format": "affrescoui-screen", "version": 2,
	"permissions": { "allow": ["studio", "coder"], "ask": ["agent"] },
	"window": { "title": "app", "width": 400, "height": 300 },
	"root": { "id": "root", "children": [
		{ "id": "title", "type": "label", "text": "One", "width": 200, "height": 30 },
		{ "id": "note", "type": "label", "text": "Note", "y": 40, "width": 200, "height": 30 } ] } })json";

/// The panel's screen file.
/// @param notation "json" or "lisp".
/// @return Its path.
std::filesystem::path panelScreen(const std::string& notation) {
	return std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / "shared" / "host" / ("layers.screen." + notation);
}

/// A screen's state.
/// @param screen The screen.
/// @return It.
json stateOf(const Screen& screen) { return json::parse(screen.stateJson()); }

/// Whether the layer stack is built: a stub refuses every view with this one sentence.
/// @param screen The app.
/// @return true if it is.
bool layersBuilt(Screen& screen) {
	const std::optional<std::string> error = screen.setLayerView(affresco::LayerView{.hidden = {"nothing"}});
	screen.setLayerView({}); // back to main's head, whatever that did
	return !(error && *error == "layers are not built yet");
}

/// A change by an author, landed on main.
/// @param screen The app.
/// @param author Who.
/// @param path What it changes.
/// @param value To what.
void land(Screen& screen, const std::string& author, const std::string& path, const std::string& value) {
	const json patch = {{{"op", "replace"}, {"path", path}, {"value", value}}};
	CHECK(screen.versions().submit({{"author", author}, {"patch", patch}}).error.empty());
}

/// The app, its window and its layers, the panel closed.
struct App {
	affresco::Application app{{nullptr, true}};          ///< Headless.
	Screen screen = Screen::fromString(appScreen, {});   ///< The app.
	affresco::Window& window = screen.createWindow(app); ///< Its window.
	std::unique_ptr<host::Layers> layers;                ///< Its layers.

	/// Makes them.
	/// @param notation The panel's notation, "json" or "lisp".
	explicit App(const std::string& notation) {
		layers = std::make_unique<host::Layers>(
		    host::Layers::Link{.application = app, .screen = screen, .main = window, .panel = panelScreen(notation)});
	}
	/// The panel.
	/// @return It.
	[[nodiscard]] host::LayersWindow& panel() const { return layers->panel(); }
	/// The panel's own screen, opened.
	/// @return It.
	[[nodiscard]] Screen& own() const {
		REQUIRE(panel().opened() != nullptr);
		return *panel().opened();
	}
	/// Runs a panel action, as its controls do.
	/// @param action The action.
	/// @param event Its event.
	void run(const std::string& action, const json& event = json::object()) const {
		own().runAction(action, panel().window()->root(), event.dump());
	}
	/// Presses and lets go of a key in the panel's window.
	/// @param pressed The key.
	/// @param mods The modifiers.
	void key(affresco::Key pressed, int mods = 0) const {
		affresco::Window& own = *panel().window();
		own.routeKey({pressed, 0, affresco::Action::Press, affresco::Mods{mods}});
		own.routeKey({pressed, 0, affresco::Action::Release, affresco::Mods{mods}});
		own.render(); // what the keys deferred
	}
	/// Selects a layer's row, as a click on its plane in the exploded view does, and lets the panel show it.
	/// @param key The layer.
	void select(std::string_view key) const {
		panel().select(key);
		panel().window()->render(); // what the host pushed
	}
	/// Clicks a node of the panel, as the person does, and lets the panel show what came of it.
	/// @param id The node's id.
	void press(std::string_view id) const { press(own().find(id)); }
	/// Clicks a node of a layer's row (its eye, solo, Accept), as the person does.
	/// @param key The layer.
	/// @param id The node's id in the row.
	void press(std::string_view key, std::string_view id) const {
		const std::vector<affresco::LayerInfo> listed = panel().rows();
		const auto row = std::ranges::find(listed, key, &affresco::LayerInfo::key);
		REQUIRE(row != listed.end());
		panel().window()->render(); // the rows the host pushed are built
		affresco::Panel* rows = own().find("rows");
		REQUIRE(rows != nullptr);
		const auto index = static_cast<std::size_t>(row - listed.begin());
		REQUIRE(index < rows->children().size());
		press(rows->children()[index]->findById(id));
	}
	/// Clicks a node of the panel and lets the panel show what came of it.
	/// @param node The node.
	void press(affresco::Panel* node) const {
		REQUIRE(node != nullptr);
		const affresco::Rect area = node->screenBounds();
		const Vec2 at{(area.left + area.right) / 2.0f, (area.top + area.bottom) / 2.0f};
		affresco::Window& clicked = *panel().window();
		clicked.routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, affresco::Mods{}, at});
		clicked.routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, affresco::Mods{}, at});
		clicked.render(); // what the click deferred
	}
};

} // namespace

TEST_CASE("layers panel: it opens beside the app, on its right, or on its left when the screen has no room") {
	const Vec2 main{100.0f, 50.0f}, size{400.0f, 300.0f}, panel{380.0f, 560.0f};
	CHECK(host::layersPanelPlace(main, size, panel, std::nullopt) == Vec2{508.0f, 50.0f});
	CHECK(host::layersPanelPlace(main, size, panel, Vec2{1440.0f, 900.0f}) == Vec2{508.0f, 50.0f});
	const Vec2 right{1000.0f, 50.0f};
	CHECK(host::layersPanelPlace(right, size, panel, Vec2{1440.0f, 900.0f}) == Vec2{612.0f, 50.0f});
	// No room on either side: on the right, over the screen's edge, rather than over the app
	CHECK(host::layersPanelPlace({300.0f, 0.0f}, size, panel, Vec2{800.0f, 600.0f}) == Vec2{708.0f, 0.0f});
}

TEST_CASE("layers panel: the corner mark says what the view hides and shows") {
	CHECK(host::layersCornerWords({}).empty());
	CHECK(host::layersCornerWords({.hidden = {"a"}}) == "1 layer hidden");
	CHECK(host::layersCornerWords({.hidden = {"a", "b"}}) == "2 layers hidden");
	CHECK(host::layersCornerWords({.shown = {4}}) == "1 proposal shown");
	CHECK(host::layersCornerWords({.hidden = {"a", "b"}, .shown = {4, 5}}) == "2 layers hidden, 2 proposals shown");
	CHECK(host::layersCornerWords({.fade = affresco::LayerFade{"a", 0.5f}}) == "A layer fades");
}

TEST_CASE("layer marks: the corner mark is a button, beside the Toolbox's, and a click on it says so") {
	const affresco::detail::ManualClock clock;
	const std::unique_ptr<affresco::Window> window = affresco::detail::createHeadlessWindow(400, 300, clock);
	int pressed = 0;
	window->onLayerMarkPressed.connect([&pressed] { ++pressed; });
	window->render();
	CHECK(window->layerMark() == nullptr);

	window->setLayerMarks({.corner = "2 layers hidden", .overlaps = {affresco::Rect{10.0f, 10.0f, 110.0f, 40.0f}}});
	window->render();
	affresco::Panel* mark = window->layerMark();
	REQUIRE(mark != nullptr);
	CHECK(window->layerOutlines() == 1u);
	const affresco::AccessibleNode node = affresco::accessibilityTree(*mark);
	CHECK(node.role == "button");
	CHECK(node.name == "2 layers hidden");
	const affresco::Rect area = mark->screenBounds();
	CHECK(area.right <= 400.0f - 24.0f); // left of the Toolbox's corner mark
	CHECK(area.bottom <= 300.0f);
	const Vec2 at{(area.left + area.right) / 2.0f, (area.top + area.bottom) / 2.0f};
	window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, affresco::Mods{}, at});
	window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, affresco::Mods{}, at});
	CHECK(pressed == 1);

	window->setLayerMarks({});
	window->render();
	CHECK(window->layerMark() == nullptr);
	CHECK(window->layerOutlines() == 0u);
	window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, affresco::Mods{}, at});
	window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, affresco::Mods{}, at});
	CHECK(pressed == 1); // nothing there any more
}

TEST_CASE("layers panel: its rows are the app's layers, top first, each a list item") {
	for(const std::string notation : {"json", "lisp"}) { // the panel in either notation
		CAPTURE(notation);
		App app(notation);
		land(app.screen, "coder", "/root/children/0/text", "Two");
		app.layers->open();
		REQUIRE(app.panel().isOpen());
		app.run("layers.refresh");
		std::vector<affresco::LayerInfo> layers = app.screen.layers();
		std::ranges::reverse(layers);
		const json rows = stateOf(app.own())["list"]["rows"];
		REQUIRE(rows.size() == layers.size());
		REQUIRE(app.panel().rows().size() == layers.size());
		for(std::size_t index = 0; index < layers.size(); ++index) {
			CHECK(rows[index]["key"] == layers[index].key);
			CHECK(rows[index]["label"] == layers[index].label);
			CHECK(rows[index]["hideable"] == layers[index].hideable);
			CHECK(app.panel().rows()[index].key == layers[index].key);
		}
		app.panel().window()->render();
		const std::vector<affresco::Panel*> items = affresco::findByRole(app.panel().window()->root(), "listitem", "");
		CHECK(items.size() == layers.size());
		const std::vector<affresco::Panel*> lists = affresco::findByRole(app.panel().window()->root(), "list", "");
		CHECK(lists.size() == 1u);

		// Escape closes it, and it opens again where it was
		app.key(affresco::Key::Escape);
		CHECK_FALSE(app.panel().isOpen());
		app.layers->open();
		CHECK(app.panel().isOpen());
	}
}

TEST_CASE("layers panel: the corner mark shows only while the view isn't main's head") {
	App app("json");
	CHECK(app.window.layerMark() == nullptr);
	land(app.screen, "coder", "/root/children/0/text", "Two");
	app.layers->open();
	app.window.render();
	CHECK(app.window.layerMark() == nullptr); // main's head: nothing to remember
	if(!layersBuilt(app.screen)) {
		MESSAGE("the layer stack isn't built yet: the view stays main's head");
		return;
	}
	const std::vector<affresco::LayerInfo> layers = app.screen.layers();
	const auto hideable = std::ranges::find_if(layers, [](const affresco::LayerInfo& layer) {
		return layer.hideable && layer.kind != affresco::LayerKind::Proposal;
	});
	REQUIRE(hideable != layers.end());
	REQUIRE_FALSE(app.layers->setHidden(hideable->key, true));
	app.panel().refresh();
	app.window.render();
	REQUIRE(app.window.layerMark() != nullptr);
	CHECK(affresco::accessibilityTree(*app.window.layerMark()).name == "1 layer hidden");
	app.layers->showAll();
	app.panel().refresh();
	app.window.render();
	CHECK(app.window.layerMark() == nullptr);
}

TEST_CASE("layers panel: the eye hides a layer and shows it again, and solo shows only one") {
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		App app(notation);
		land(app.screen, "coder", "/root/children/0/text", "Two");
		land(app.screen, "studio", "/root/children/1/text", "Seen");
		app.layers->open();
		app.run("layers.refresh");
		if(!layersBuilt(app.screen)) {
			app.key(affresco::Key::Space); // refused, and the panel says why
			CHECK(stateOf(app.own())["message"] == "layers are not built yet");
			CHECK(app.screen.layerView().empty());
			MESSAGE("the layer stack isn't built yet: the eye and solo are refused");
			continue;
		}
		const std::vector<affresco::LayerInfo> rows = app.panel().rows();
		const auto hideable = std::ranges::find_if(rows, [](const affresco::LayerInfo& layer) {
			return layer.hideable && layer.kind != affresco::LayerKind::Proposal;
		});
		REQUIRE(hideable != rows.end());
		const std::string key = hideable->key;

		app.press(key, "eye");
		CHECK(stateOf(app.own())["message"] == "");
		CHECK(std::ranges::find(app.screen.layerView().hidden, key) != app.screen.layerView().hidden.end());
		json row = app.panel().listing()["rows"][static_cast<std::size_t>(hideable - rows.begin())];
		CHECK(row["shows"] == false);
		app.press(key, "eye");
		CHECK(app.screen.layerView().empty());

		app.press(key, "solo");
		CHECK(stateOf(app.own())["message"] == "");
		for(const affresco::LayerInfo& layer : rows)
			if(layer.hideable && layer.key != key && layer.kind != affresco::LayerKind::Proposal)
				CHECK(std::ranges::find(app.screen.layerView().hidden, layer.key) !=
				      app.screen.layerView().hidden.end());
		CHECK(std::ranges::find(app.screen.layerView().hidden, key) == app.screen.layerView().hidden.end());
		app.press("showAll");
		CHECK(app.screen.layerView().empty());
	}
}

TEST_CASE("layers panel: Accept is the person's, as the reviewer, and settles the proposal") {
	App app("json");
	const json patch = {{{"op", "replace"}, {"path", "/root/children/0/text"}, {"value", "Proposed"}}};
	const affresco::RevisionResult proposed = app.screen.versions().submit({{"author", "agent"}, {"patch", patch}});
	REQUIRE(proposed.proposal > 0);
	app.layers->open();
	app.run("layers.refresh");
	// A proposal it doesn't know is refused, and nothing is settled
	CHECK(app.layers->accept(proposed.proposal + 100, proposed.commit).has_value());
	CHECK(app.screen.proposals().size() == 1u);
	if(!layersBuilt(app.screen)) {
		MESSAGE("the layer stack isn't built yet: Accept is refused");
		return;
	}
	app.press("proposal:" + std::to_string(proposed.proposal), "accept");
	CHECK(stateOf(app.own())["message"] == "");
	CHECK(app.screen.proposals().empty());
	CHECK(json::parse(app.screen.documentJson())["root"]["children"][0]["text"] == "Proposed");
}

TEST_CASE("layers panel: Accept lands the proposal as the person saw it, never what an author pushed since") {
	App app("json");
	const json patch = {{{"op", "replace"}, {"path", "/root/children/0/text"}, {"value", "Proposed"}}};
	const affresco::RevisionResult proposed = app.screen.versions().submit({{"author", "agent"}, {"patch", patch}});
	REQUIRE(proposed.proposal > 0);
	if(!layersBuilt(app.screen)) return;
	// The agent pushes to it after the person saw it: Accept at the head seen is refused, and nothing lands
	const json pushed = {{{"op", "replace"}, {"path", "/root/children/0/text"}, {"value", "Pushed later"}}};
	REQUIRE(app.screen.versions()
	            .submit({{"author", "agent"}, {"proposal", proposed.proposal}, {"patch", pushed}})
	            .error.empty());
	CHECK(app.layers->accept(proposed.proposal, proposed.commit).has_value());
	CHECK(app.screen.proposals().size() == 1u);
	CHECK(json::parse(app.screen.documentJson())["root"]["children"][0]["text"] != "Pushed later");
	// The panel lists the new head, and its Accept lands what it lists
	app.layers->open();
	app.run("layers.refresh");
	app.press("proposal:" + std::to_string(proposed.proposal), "accept");
	CHECK(app.screen.proposals().empty());
	CHECK(json::parse(app.screen.documentJson())["root"]["children"][0]["text"] == "Pushed later");
}

TEST_CASE("layers panel: the arrows move between rows, Space hides, Mod+Enter solos, Mod+E explodes") {
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		App app(notation);
		land(app.screen, "coder", "/root/children/0/text", "Two");
		land(app.screen, "studio", "/root/children/1/text", "Seen");
		app.layers->open();
		app.run("layers.refresh");
		const std::vector<affresco::LayerInfo> rows = app.panel().rows();
		app.run("layers.show", {{"list", app.panel().listing()}}); // as the host pushes it
		const std::string top = rows.empty() ? std::string() : rows.front().key;
		CHECK(stateOf(app.own())["selected"] == top);
		if(rows.size() > 1u) {
			app.key(affresco::Key::Down);
			CHECK(stateOf(app.own())["selected"] == rows[1].key);
			CHECK(app.panel().selected() == rows[1].key);
			app.key(affresco::Key::Up);
			CHECK(stateOf(app.own())["selected"] == top);
			app.key(affresco::Key::Up); // the top row stays selected
			CHECK(stateOf(app.own())["selected"] == top);
		}
		app.key(affresco::Key::E, affresco::detail::commandModifier);
		CHECK((app.layers->exploded().isOpen() || !stateOf(app.own())["message"].get<std::string>().empty()));
		if(app.layers->exploded().isOpen()) app.layers->explode(); // closed again
		if(!layersBuilt(app.screen)) {
			MESSAGE("the layer stack isn't built yet: Space and Mod+Enter are refused");
			continue;
		}
		const auto hideable = std::ranges::find_if(rows, [](const affresco::LayerInfo& layer) {
			return layer.hideable && layer.kind != affresco::LayerKind::Proposal;
		});
		REQUIRE(hideable != rows.end());
		app.select(hideable->key);
		app.key(affresco::Key::Space);
		CHECK(std::ranges::find(app.screen.layerView().hidden, hideable->key) != app.screen.layerView().hidden.end());
		app.key(affresco::Key::Space);
		CHECK(app.screen.layerView().empty());
		app.key(affresco::Key::Enter, affresco::detail::commandModifier);
		CHECK_FALSE(app.screen.layerView().empty());
		app.layers->showAll();
	}
}
