/// @file
/// Layers are a view, in pixels: an app with a history by several authors (the person, an agent, the template's own
/// author and a proposal left open), shown in a hidden window, draws at main's head exactly the pixels it draws once
/// every layer was hidden and shown again, faded and the fade ended, back on the empty view: Window::renderToImage()
/// of its root, at scales 1 and 2. A screen written here, and the Kanban template as JSON.
/// And the picture an agent asks for (`render_screen`, detail::OffscreenImages), with the outline and the document it
/// reads, is the same with a layer hidden as with none, and drawing it leaves the person's view as it was.

#include "Headless.hpp"
#include "MorphTwins.hpp"
#include "pictures/OffscreenImages.hpp" // modules/screen/src

#include <affresco/affresco.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/intelligence/ScreenQueries.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace {

/// A screen whose parts each author changes: a title the person renames, a card an agent recolours and resizes, a
/// note the template's own author rewrites, and a badge a proposal would change.
constexpr const char* storyScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"window": { "title": "layer pixels", "width": 360, "height": 260 },
	"permissions": { "allow": ["user", "agent", "studio"], "reviewers": ["user"] },
	"root": { "id": "root", "color": "#f1f5f9", "children": [ { "id": "page", "type": "column", "fill": true, "padding": 8, "gap": 8, "children": [
		{ "type": "label", "id": "title", "text": "Story", "width": 200, "height": 24 },
		{ "id": "card", "type": "panel", "width": 168, "height": 60, "radius": 8, "color": "#1e293b",
		  "borderWidth": 2, "borderColor": "#38bdf8", "children": [
			{ "type": "label", "id": "cardTitle", "text": "Card", "x": 12, "y": 10, "width": 140, "height": 20 }
		] },
		{ "type": "label", "id": "note", "text": "A note", "width": 200, "height": 20 },
		{ "id": "badge", "type": "panel", "width": 120, "height": 28, "radius": 6, "color": "#0ea5e9" }
	] } ] }
})json";

/// A revision by an author: one property set.
/// @param author Who.
/// @param property E.g. "#title/text".
/// @param value Its new value.
/// @return The revision.
affresco::json change(const char* author, const char* property, affresco::json value) {
	return {
	    {"author", author}, {"message", "Change " + std::string(property)}, {"set", {{property, std::move(value)}}}};
}

/// The story's history: the person's renames, an agent's two runs, the template author's notes, then a proposal by the
/// agent left open, so every kind of layer the history has is there to hide and show.
/// @return Its revisions in order; the last is proposed, the others committed.
std::vector<affresco::json> storyHistory() {
	return {
	    change("user", "#title/text", "Story, renamed"),          change("agent", "#card/color", "#7c3aed"),
	    change("agent", "#cardTitle/text", "Card, by the agent"), change("studio", "#note/text", "A note, rewritten"),
	    change("user", "#title/text", "Story, renamed again"),    change("agent", "#card/width", 200),
	    change("studio", "#note/text", "A note, last"),           change("agent", "#badge/color", "#f59e0b")};
}

/// The Kanban template's history: the same kinds of commit on its parts (the logo, the search's placeholder), then a
/// proposal by the agent left open.
/// @return Its revisions in order; the last is proposed, the others committed.
std::vector<affresco::json> boardHistory() {
	return {
	    change("user", "#search/placeholder", "Find a card"),   change("agent", "#logo/textColor", "#d946ef"),
	    change("agent", "#logo/textColor", "#0ea5e9"),          change("studio", "#logo/text", "Flow, renamed"),
	    change("user", "#search/placeholder", "Find any card"), change("agent", "#logo/textColor", "#7c3aed"),
	    change("studio", "#logo/text", "Flow, renamed again"),  change("agent", "#logo/text", "Flow, by the agent")};
}

/// Commits a history on a screen, its last revision proposed and left open.
/// @param screen The screen.
/// @param history Its revisions (storyHistory(), boardHistory()).
void commitHistory(affresco::Screen& screen, const std::vector<affresco::json>& history) {
	for(std::size_t i = 0; i + 1u < history.size(); ++i) {
		const std::optional<std::string> error = screen.versions().commit(history[i]);
		INFO(error.value_or(""));
		REQUIRE_FALSE(error);
	}
	const affresco::RevisionResult proposed = screen.versions().propose(history.back());
	INFO(proposed.error);
	REQUIRE(proposed.status == affresco::RevisionStatus::Proposed);
}

/// The number of pixels that differ between two pictures (their colour, not their alpha).
/// @param a A picture.
/// @param b Another.
/// @return How many differ; -1 if their sizes differ.
long differentPixels(const affresco::Bitmap& a, const affresco::Bitmap& b) {
	if(a.width() != b.width() || a.height() != b.height()) return -1;
	const auto one = a.pixels();
	const auto other = b.pixels();
	long different = 0;
	for(std::size_t at = 0; at + 3u < one.size(); at += 4u)
		if(one[at] != other[at] || one[at + 1u] != other[at + 1u] || one[at + 2u] != other[at + 2u]) ++different;
	return different;
}

/// The app's picture at each scale, drawn once its updates ran and its morph settled.
/// @param clock The window's clock.
/// @param window The window.
/// @return Its root's pictures at scales 1 and 2.
std::vector<std::shared_ptr<const affresco::Bitmap>> picturesOf(affresco::detail::ManualClock& clock,
                                                                affresco::Window& window) {
	REQUIRE(affresco::test::runOutMorph(clock, window));
	const std::vector<std::shared_ptr<const affresco::Bitmap>> pictures{window.renderToImage(window.root(), 1.0f),
	                                                                    window.renderToImage(window.root(), 2.0f)};
	for(const auto& picture : pictures) REQUIRE(picture);
	return pictures;
}

/// Shows a view and settles it.
/// @param clock The window's clock.
/// @param screen The screen.
/// @param window Its window.
/// @param view The view.
void show(affresco::detail::ManualClock& clock, affresco::Screen& screen, affresco::Window& window,
          const affresco::LayerView& view) {
	const std::optional<std::string> error = screen.setLayerView(view);
	INFO(error.value_or(""));
	REQUIRE_FALSE(error);
	REQUIRE(affresco::test::runOutMorph(clock, window));
}

/// Hides every layer that can be hidden and shows it again, one at a time; then all at once with the open proposals
/// shown; then fades each one halfway and ends the fade; and goes back to the empty view. At main's head again, the
/// app draws the pixels it drew before, at scales 1 and 2.
/// @param clock The window's clock.
/// @param screen The screen.
/// @param window Its window.
void checkEveryLayerShownAgain(affresco::detail::ManualClock& clock, affresco::Screen& screen,
                               affresco::Window& window) {
	const std::vector<std::shared_ptr<const affresco::Bitmap>> head = picturesOf(clock, window);
	const std::vector<affresco::LayerInfo> layers = screen.layers();
	REQUIRE(layers.size() >= 3u); // the base, and the layers above it to hide
	affresco::LayerView all;
	for(const affresco::LayerInfo& layer : layers) {
		CAPTURE(layer.key);
		if(layer.kind == affresco::LayerKind::Proposal) all.shown.push_back(layer.proposal);
		if(!layer.hideable || layer.kind == affresco::LayerKind::Proposal) continue; // a proposal is shown, not hidden
		all.hidden.push_back(layer.key);
		affresco::LayerView hiding;
		hiding.hidden.push_back(layer.key);
		show(clock, screen, window, hiding);
		show(clock, screen, window, {});
	}
	REQUIRE_FALSE(all.hidden.empty());
	show(clock, screen, window, all);
	show(clock, screen, window, {});
	for(const affresco::LayerInfo& layer : layers) {
		if(!layer.hideable || layer.kind == affresco::LayerKind::Proposal) continue; // a proposal is shown, not hidden
		CAPTURE(layer.key);
		CHECK(screen.fadeLayer(layer.key, 0.5f));
		window.render();
		screen.endFade();
		show(clock, screen, window, {});
	}
	CHECK(screen.layerView().empty());

	const std::vector<std::shared_ptr<const affresco::Bitmap>> again = picturesOf(clock, window);
	for(std::size_t i = 0; i < head.size(); ++i) {
		CAPTURE(i + 1u); // the scale
		CHECK(again[i]->width() == head[i]->width());
		CHECK(again[i]->height() == head[i]->height());
		CHECK(differentPixels(*again[i], *head[i]) == 0);
	}
}

} // namespace

TEST_CASE("layer pixels: with every layer shown again, a story's app draws the pixels of main's head") {
	affresco::detail::ManualClock clock;
	affresco::Application app({&clock, true}); // hidden windows
	affresco::Screen screen = affresco::Screen::fromString(storyScreen);
	affresco::Window& window = screen.createWindow(app);
	window.morph().setEnabled(true);
	commitHistory(screen, storyHistory());
	checkEveryLayerShownAgain(clock, screen, window);
}

TEST_CASE("layer pixels: with every layer shown again, the Kanban template draws the pixels of main's head") {
	const std::filesystem::path noHost =
	    std::filesystem::temp_directory_path() / ("affrescoui-layer-pixels-" + std::to_string(std::random_device{}()));
	affresco::detail::ManualClock clock;
	bool found = false;
	for(const affresco::test::TemplateNotation& notation :
	    affresco::test::templateNotations(AFFRESCOUI_EXAMPLES_DIRECTORY)) {
		// In JSON: the Lisp twin's program builds the parts the history sets, so its revisions change the program
		if(notation.name != "kanban" || notation.notation != "json") continue;
		found = true;
		CAPTURE(notation.notation);
		affresco::Application app({&clock, true}); // hidden windows
		affresco::test::awayFromMinuteTurn();      // the commits' times show as one minute
		affresco::Screen screen = affresco::test::loadTemplate(notation.folder);
		screen.setPlaceholderTypes(true);
		screen.setSocketDirectory(noHost);
		affresco::Window& window = screen.createWindow(app);
		window.morph().setEnabled(true);
		commitHistory(screen, boardHistory());
		checkEveryLayerShownAgain(clock, screen, window);
	}
	CHECK(found);
}

// Layers are the person's view: an agent reads the document, its outline and a picture of the main window, and none
// of them shows a hidden layer
TEST_CASE("layer pixels: an agent's picture and outline are the same with a layer hidden as with none") {
	affresco::Application app({nullptr, true}); // hidden windows
	const affresco::format::Rules rules;
	affresco::vcs::Repository repository(rules, affresco::json::parse(storyScreen));
	const std::vector<affresco::json> history = storyHistory();
	for(std::size_t i = 0; i + 1u < history.size(); ++i) REQUIRE_FALSE(repository.commit(history[i]).has_value());
	REQUIRE(repository.propose(history.back()).status == affresco::RevisionStatus::Proposed);
	affresco::format::Runtime runtime(repository, ".");
	affresco::Window& main = app.createWindow("agents", 360, 260);
	runtime.build(main);
	main.render();
	affresco::detail::OffscreenImages images(repository, runtime);

	const std::string outline = affresco::intelligence::outline(repository.document());
	const std::string document = repository.document().dump();
	affresco::Image before;
	REQUIRE_FALSE(images.render({}, before).has_value());
	const auto shownBefore = main.renderToImage(main.root(), 1.0f);
	REQUIRE(shownBefore);

	// The agent's layer: its card's colour and width show without a font, which a bare runtime draws text without
	affresco::LayerView view;
	for(const affresco::LayerInfo& layer : runtime.layers())
		if(layer.hideable && layer.kind == affresco::LayerKind::Author && layer.key == "agent")
			view.hidden.assign(1u, layer.key);
	REQUIRE(view.hidden.size() == 1u);
	const std::optional<std::string> refused = runtime.setLayerView(view);
	INFO(refused.value_or(""));
	REQUIRE_FALSE(refused);
	main.render();
	const auto shownHidden = main.renderToImage(main.root(), 1.0f);
	REQUIRE(shownHidden);
	CHECK(differentPixels(*shownHidden, *shownBefore) > 0); // the person sees the layer hidden

	// What an agent reads is the real document: the same outline, the same document, the same picture
	affresco::Image after;
	REQUIRE_FALSE(images.render({}, after).has_value());
	CHECK(after.width == before.width);
	CHECK(after.height == before.height);
	CHECK(after.png == before.png);
	CHECK(affresco::intelligence::outline(repository.document()) == outline);
	CHECK(repository.document().dump() == document);
	CHECK(outline.find("layer") == std::string::npos);

	// Drawing the agent's picture leaves the person's view as it was
	CHECK(runtime.layerView() == view);
	main.render();
	const auto shownAfter = main.renderToImage(main.root(), 1.0f);
	REQUIRE(shownAfter);
	CHECK(differentPixels(*shownAfter, *shownHidden) == 0);
	REQUIRE_FALSE(runtime.setLayerView({}).has_value());
}
