/// @file
/// A portal draws exactly what its part draws: a plain part, a row of a repeat and a component's use, each cut out
/// into a hidden window of its own, give the pixels Window::renderToImage() gives of the same part in the app's main
/// window, at scales 1 and 2, before and after a state change both read. And what agents read never shows a portal:
/// the outline, the document and the picture an agent asks for (`render_screen`, detail::OffscreenImages) are the
/// same with portals open as with none, and drawing that picture leaves the portals' pixels as they were.

#include "pictures/OffscreenImages.hpp" // modules/ui/screen/src

#include <affresco/affresco.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/intelligence/ScreenQueries.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace {

/// A screen with three kinds of part to cut out: a card (a plain part with a border, rounded corners and a label
/// reading the state), a row of a keyed repeat (its colour and text read its item), and a use of a component with
/// parameters. One action changes what each reads.
constexpr const char* partsScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"window": { "title": "portal pixels", "width": 360, "height": 260 },
	"state": {
		"count": 3,
		"items": [ { "id": "a", "name": "Alpha", "on": true }, { "id": "b", "name": "Beta", "on": false },
		           { "id": "c", "name": "Gamma", "on": true } ]
	},
	"components": {
		"badge": { "params": { "label": "", "tone": "#6366f1" },
		           "node": { "type": "panel", "radius": 6, "color": "{{tone}}", "children": [
				{ "type": "label", "text": "{{label}} {{state.count}}", "x": 8, "y": 4, "width": 100, "height": 20 }
			] } }
	},
	"actions": {
		"change": [
			{ "set": "state.count", "to": "{{state.count + 1}}" },
			{ "set": "state.items", "to": "{{map(state.items, index == 1 ? merge(it, { on: !it.on }) : it)}}" }
		]
	},
	"root": { "id": "root", "color": "#f1f5f9", "children": [ { "id": "page", "type": "column", "fill": true, "padding": 8, "gap": 8, "children": [
		{ "id": "card", "type": "panel", "width": 168, "height": 60, "radius": 8, "color": "#1e293b",
		  "borderWidth": 2, "borderColor": "#38bdf8", "children": [
			{ "type": "label", "id": "cardTitle", "text": "Count {{state.count}}", "x": 12, "y": 10, "width": 140,
			  "height": 20 },
			{ "type": "panel", "id": "cardBar", "x": 12, "y": 38, "width": "{{state.count * 10}}", "height": 8,
			  "radius": 4, "color": "#f59e0b" }
		] },
		{ "id": "list", "type": "column", "width": 200, "height": 80, "gap": 4, "children": [
			{ "id": "row", "type": "row", "width": 200, "height": 24, "padding": 4,
			  "color": "{{item.on ? '#dcfce7' : '#fee2e2'}}",
			  "repeat": { "for": "item", "in": "state.items", "key": "{{item.id}}" }, "children": [
				{ "type": "label", "text": "{{item.name}} {{item.on ? 'on' : 'off'}}", "width": 180, "height": 16 }
			] }
		] },
		{ "id": "badge", "use": "badge", "width": 120, "height": 28, "with": { "label": "Live", "tone": "#0ea5e9" } }
	] } ] }
})json";

/// Every panel of a subtree with an id, in order, depth first.
/// @param panel The subtree's top.
/// @param id The id.
/// @param out Gets them.
void panelsWithId(affresco::Panel& panel, const std::string& id, std::vector<affresco::Panel*>& out) {
	if(panel.id() == id) out.push_back(&panel);
	for(const auto& child : panel.children()) panelsWithId(*child, id, out);
}

/// The n-th panel of a subtree with an id.
/// @param root The subtree's top.
/// @param id The id.
/// @param index Which of them, from 0.
/// @return It, or nullptr if there are fewer.
affresco::Panel* nthWithId(affresco::Panel& root, const std::string& id, std::size_t index = 0) {
	std::vector<affresco::Panel*> found;
	panelsWithId(root, id, found);
	return index < found.size() ? found[index] : nullptr;
}

/// How many pixels of two images differ, or -1 when their sizes do.
/// @param a An image.
/// @param b Another.
/// @return The count.
long differentPixels(const affresco::Bitmap& a, const affresco::Bitmap& b) {
	if(a.width() != b.width() || a.height() != b.height()) return -1;
	const auto one = a.pixels();
	const auto other = b.pixels();
	long different = 0;
	for(std::size_t at = 0; at + 3u < one.size(); at += 4u)
		if(one[at] != other[at] || one[at + 1u] != other[at + 1u] || one[at + 2u] != other[at + 2u]) ++different;
	return different;
}

/// One part to cut out.
struct Part {
	const char* name = ""; ///< What it is, for the report.
	const char* id = "";   ///< Its id.
	std::size_t index = 0; ///< Which panel of that id in the main window (a row's position).
	affresco::json item{}; ///< Its row's item identity; null outside a repeat.
};

/// A part's portal in a hidden window of its own, sharing the main window's OpenGL context as the host's portals do.
struct Cut {
	affresco::Window* window = nullptr;             ///< The portal's window, owned by the application.
	std::optional<affresco::format::PortalId> id{}; ///< The portal.
};

/// Checks that a portal's part draws the source part's pixels at scales 1 and 2.
/// @param main The app's main window.
/// @param source The part there.
/// @param cut The portal.
/// @param id The part's id, found again in the portal's window.
void checkSamePixels(affresco::Window& main, affresco::Panel& source, const Cut& cut, const std::string& id) {
	cut.window->render();
	main.render();
	affresco::Panel* shown = nthWithId(cut.window->root(), id);
	REQUIRE(shown);
	for(const float scale : {1.0f, 2.0f}) {
		CAPTURE(scale);
		const auto expected = main.renderToImage(source, scale);
		const auto drawn = cut.window->renderToImage(*shown, scale);
		REQUIRE(expected);
		REQUIRE(drawn);
		CHECK(drawn->width() == expected->width());
		CHECK(drawn->height() == expected->height());
		CHECK(differentPixels(*drawn, *expected) == 0);
	}
}

/// Opens a part's portal in a new hidden window of its size.
/// @param app The application.
/// @param screen The screen.
/// @param main Its window.
/// @param part The part.
/// @param source The part's panel in the main window.
/// @return The portal.
Cut openCut(affresco::Application& app, affresco::Screen& screen, affresco::Window& main, const Part& part,
            const affresco::Panel& source) {
	static_cast<void>(main.panelAt({})); // laid out: a hidden window draws no frame
	const affresco::Vec2 frame = source.resolvedSize();
	Cut cut;
	cut.window = &app.createWindow(part.name, static_cast<int>(frame.x), static_cast<int>(frame.y), main,
	                               affresco::WindowOptions{.decorated = false, .focusOnShow = false});
	cut.id = screen.openPortal({std::string("#") + part.id, part.item, frame}, *cut.window);
	INFO(screen.portalError());
	REQUIRE(cut.id);
	return cut;
}

} // namespace

TEST_CASE("portal pixels: a plain part, a row and a component draw in their portal what they draw in the app") {
	affresco::Application app({nullptr, true}); // hidden windows
	affresco::Screen screen = affresco::Screen::fromString(partsScreen);
	affresco::Window& main = screen.createWindow(app);
	main.render();

	const std::vector<Part> parts = {{"plain", "card", 0}, {"row", "row", 1, "b"}, {"component", "badge", 0}};
	std::vector<Cut> cuts;
	for(const Part& part : parts) {
		CAPTURE(std::string(part.name));
		affresco::Panel* source = nthWithId(main.root(), part.id, part.index);
		REQUIRE(source);
		cuts.push_back(openCut(app, screen, main, part, *source));
		checkSamePixels(main, *source, cuts.back(), part.id);
	}
	CHECK(screen.portals().size() == parts.size());

	// A change every part reads: the portals follow it, pixel for pixel
	screen.runAction("change", main.root());
	main.render();
	for(std::size_t i = 0; i < parts.size(); ++i) {
		CAPTURE(std::string(parts[i].name));
		affresco::Panel* source = nthWithId(main.root(), parts[i].id, parts[i].index);
		REQUIRE(source);
		checkSamePixels(main, *source, cuts[i], parts[i].id);
	}

	for(const Cut& cut : cuts) {
		screen.closePortal(cut.id.value_or(0));
		app.destroyWindow(*cut.window);
	}
	CHECK(screen.portals().empty());
}

// Portals are the person's: an agent reads the document, its outline and a picture of the main window, and none of
// them changes while portals are open
TEST_CASE("portal pixels: the outline, the document and an agent's picture are the same with portals open") {
	affresco::Application app({nullptr, true}); // hidden windows
	const affresco::format::Rules rules;
	affresco::vcs::Repository repository(rules, affresco::json::parse(partsScreen));
	affresco::format::Runtime runtime(repository, ".");
	affresco::Window& main = app.createWindow("agents", 360, 260);
	runtime.build(main);
	main.render();
	affresco::detail::OffscreenImages images(repository, runtime);

	const std::string outline = affresco::intelligence::outline(repository.document());
	const std::string document = repository.document().dump();
	affresco::Image before;
	REQUIRE_FALSE(images.render({}, before).has_value());

	affresco::Window& portal = app.createWindow("portal", 168, 60, main, affresco::WindowOptions{.decorated = false});
	const std::optional<affresco::format::PortalId> id =
	    runtime.openPortal({"#card", nullptr, {168.0f, 60.0f}}, portal);
	INFO(runtime.portalError());
	REQUIRE(id);
	portal.render();
	affresco::Panel* shown = nthWithId(portal.root(), "card");
	REQUIRE(shown);
	const auto portalBefore = portal.renderToImage(*shown, 1.0f);
	REQUIRE(portalBefore);

	affresco::Image after;
	REQUIRE_FALSE(images.render({}, after).has_value());
	CHECK(after.width == before.width);
	CHECK(after.height == before.height);
	CHECK(after.png == before.png);
	CHECK(affresco::intelligence::outline(repository.document()) == outline);
	CHECK(repository.document().dump() == document);
	CHECK(outline.find("portal") == std::string::npos);

	// Drawing the agent's picture leaves the portal as it was
	portal.render();
	const auto portalAfter = portal.renderToImage(*shown, 1.0f);
	REQUIRE(portalAfter);
	CHECK(differentPixels(*portalAfter, *portalBefore) == 0);

	runtime.closePortal(id.value_or(0));
	CHECK(runtime.portals().empty());
	app.destroyWindow(portal);
}
