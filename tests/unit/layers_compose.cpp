/// @file
/// The view of an app's layers in what the runtime builds (ComposedVersions::setLayerView()), in both notations, a
/// JSON app and a program: a toggle builds the app again and flies with Morph, with no commit and no change of the
/// live state; a hidden feature's state comes back byte for byte; a preview shows itself without the view; a form
/// composes on top; a peer's revision lands on main's head and the view follows it; and the empty view composes
/// nothing.

#include "FeatureManifest.hpp" // modules/format/src
#include "Headless.hpp"
#include "LayeredVersions.hpp"

#include <affresco/format/Runtime.hpp>
#include <affresco/lisp/Document.hpp>
#include <affresco/render/Label.hpp>
#include <affresco/render/Panel.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using affresco::json;
using affresco::LayerFade;
using affresco::LayerView;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// A feature with state and an action of its own.
/// @return Its manifest.
json counterManifest() {
	return json::parse(R"json({
		"format": "affrescoui-feature", "version": 2, "name": "counter", "release": "1.0.0", "title": "Counter",
		"requires": { "format": 2 },
		"provides": { "state": { "count": 0 },
		              "actions": { "add": { "do": [{ "increment": "state.counter.count" }] } } }
	})json");
}

/// The sections both notations write: the state, an action, a form and a feature installed.
/// @return Them.
json writtenSections() {
	json sections = json::parse(R"json({
		"format": "affrescoui-screen",
		"version": 2,
		"permissions": { "allow": ["studio", "agent"] },
		"state": { "count": 0 },
		"actions": { "add": [{ "increment": "state.count" }] },
		"forms": { "tile": { "node": { "type": "column", "id": "tile", "children": [
			{ "type": "label", "id": "tileCount", "text": "{{state.count}}" } ] } } }
	})json");
	sections["features"]["counter"] = affresco::format::recordFor(counterManifest(), "revision", "", "", 0);
	return sections;
}

/// The JSON app: a title and the agent's note, each sized (a headless window has no fonts to measure them by).
/// @return Its document.
json jsonApp() {
	json document = writtenSections();
	document["root"] = json::parse(R"json({ "type": "column", "id": "main", "children": [
		{ "type": "label", "id": "title", "text": "Title", "width": 200, "height": 24 },
		{ "type": "label", "id": "note", "text": "Agent note", "width": 200, "height": 24 } ] })json");
	return document;
}

/// The program's window, with the agent's note.
constexpr std::string_view programWithNote = R"lisp((defscreen main "The window: a title and the agent's note."
  (column#main (label#title :text "Title" :width 200 :height 24)
               (label#note :text "Agent note" :width 200 :height 24)))
)lisp";

/// The program's window without the agent's note.
constexpr std::string_view programWithoutNote = R"lisp((defscreen main "The window: a title."
  (column#main (label#title :text "Title" :width 200 :height 24)))
)lisp";

/// The same app as a program, its other sections written.
/// @return Its source.
json programApp() {
	json source = affresco::lisp::sourceDocument(programWithNote, "app.lisp");
	source.update(writtenSections());
	return source;
}

/// An app in one notation, and what hiding the agent's layer makes of its source.
struct Notation {
	std::string name{};                      ///< For the test's messages.
	json document = nullptr;                 ///< The app.
	std::function<json(json)> withoutNote{}; ///< Its source without the agent's note.
};

/// Both notations.
/// @return The JSON app, then the program.
std::vector<Notation> notations() {
	return {Notation{.name = "json",
	                 .document = jsonApp(),
	                 .withoutNote =
	                     [](json source) {
		                     json& children = source["root"]["children"];
		                     const auto note = [](const json& node) { return node.value("id", "") == "note"; };
		                     children.erase(std::ranges::remove_if(children, note).begin(), children.end());
		                     return source;
	                     }},
	        Notation{.name = "program", .document = programApp(), .withoutNote = [](json source) {
		                 source["program"] =
		                     affresco::lisp::sourceDocument(programWithoutNote, "app.lisp").at("program");
		                 return source;
	                 }}};
}

/// Whether a view hides a layer.
/// @param view The view.
/// @param key The layer.
/// @return true if it does.
bool hides(const LayerView& view, std::string_view key) {
	return std::ranges::find(view.hidden, key) != view.hidden.end();
}

/// An app built into a runtime on a headless window, its layers the test's.
struct Built {
	ManualClock clock;                                                                ///< The window's time.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock); ///< Outlives the runtime.
	affresco::test::LayeredVersions versions;                                         ///< The app's history.
	affresco::format::Runtime runtime;                                                ///< The panels.
	int layersChanged = 0;                                                            ///< onLayersChanged's calls.

	/// Builds an app.
	/// @param notation The app, and what hiding the agent's layer makes of it.
	explicit Built(const Notation& notation) : versions(notation.document), runtime(versions, ".") {
		versions.compose = [hide = notation.withoutNote](json source, const LayerView& view) {
			return hides(view, "agent") ? hide(std::move(source)) : source;
		};
		runtime.onLayersChanged.connect([this] { ++layersChanged; });
		runtime.build(*window);
		window->render();
	}

	/// Whether a part is shown.
	/// @param id Its id.
	/// @return true if it is.
	[[nodiscard]] bool has(std::string_view id) { return runtime.find(id) != nullptr; }
	/// Whether a list is drawn through a lens: its rows' node is the lens's, no longer a label.
	/// @param list The list's id; its rows' is the same with "Row".
	/// @return true if it is.
	[[nodiscard]] bool lensed(std::string_view list) {
		const affresco::Panel* rows = runtime.find(std::string(list) + "Row");
		return rows != nullptr && dynamic_cast<const affresco::Label*>(rows) == nullptr;
	}

	/// Shows a view, and draws it.
	/// @param view The view.
	/// @return Why it can't be shown, or std::nullopt.
	std::optional<std::string> show(LayerView view) {
		std::optional<std::string> error = runtime.setLayerView(std::move(view));
		window->render();
		return error;
	}
};

/// A view hiding layers.
/// @param keys The layers.
/// @return The view.
LayerView hiding(std::vector<std::string> keys) {
	LayerView view;
	view.hidden = std::move(keys);
	return view;
}

} // namespace

TEST_CASE("layers compose: a toggle builds the app again and flies with Morph, with no commit and no state change") {
	for(const Notation& notation : notations()) {
		INFO(notation.name);
		Built built(notation);
		built.window->morph().setEnabled(true);
		REQUIRE(built.has("note"));
		const std::size_t commits = built.versions.log().size();
		const std::string state = built.versions.state().dump();
		const std::string source = built.versions.sourceDocument().dump();
		const std::uint64_t captures = built.runtime.lastUpdate().morphCaptures;

		CHECK(built.show(hiding({"agent"})) == std::nullopt);
		CHECK_FALSE(built.has("note"));
		CHECK(built.has("title"));
		CHECK(built.runtime.layerView() == hiding({"agent"}));
		CHECK(built.runtime.lastUpdate().morphCaptures > captures);
		CHECK(built.runtime.lastUpdate().morphCause == affresco::MorphCause::Revision);
		CHECK(built.window->morph().statistics().exits == 1U); // the note dissolves
		CHECK(built.versions.compositions == 1);

		CHECK(built.show(LayerView{}) == std::nullopt);
		CHECK(built.has("note"));
		CHECK(built.versions.compositions == 1); // the empty view composes nothing
		CHECK(built.versions.log().size() == commits);
		CHECK(built.versions.state().dump() == state);
		CHECK(built.versions.sourceDocument().dump() == source);
		CHECK(built.versions.proposals().empty());
		CHECK(built.layersChanged == 0);
	}
}

TEST_CASE("layers compose: keys no layer has are left out, the base is refused, and a refusal changes nothing") {
	for(const Notation& notation : notations()) {
		INFO(notation.name);
		Built built(notation);
		CHECK(built.show(hiding({"someone"})) == std::nullopt);
		CHECK(built.runtime.layerView().empty());
		CHECK(built.versions.compositions == 0);

		CHECK(built.show(hiding({std::string(affresco::baseLayerKey)})).value_or("") == "the base can't be hidden");
		CHECK(built.runtime.layerView().empty());

		built.versions.refusal = "these layers overlap";
		CHECK(built.show(hiding({"agent"})).value_or("") == "these layers overlap");
		CHECK(built.runtime.layerView().empty());
		CHECK(built.has("note"));
	}
}

TEST_CASE("layers compose: a hidden feature leaves the app, and its state comes back byte for byte") {
	for(const Notation& notation : notations()) {
		INFO(notation.name);
		Built built(notation);
		REQUIRE(built.runtime.hasAction("counter.add"));
		built.runtime.runAction("counter.add", built.window->root(), json::object());
		built.window->render();
		REQUIRE(built.versions.state()["counter"]["count"] == 1);
		const std::string state = built.versions.state().dump();

		CHECK(built.show(hiding({"feature:counter"})) == std::nullopt);
		CHECK_FALSE(built.runtime.hasAction("counter.add"));
		CHECK(built.has("note"));
		CHECK(built.versions.compositions == 0); // a feature is composition's to leave out
		CHECK(built.versions.state().dump() == state);

		CHECK(built.show(LayerView{}) == std::nullopt);
		CHECK(built.runtime.hasAction("counter.add"));
		CHECK(built.versions.state().dump() == state);
	}
}

TEST_CASE("layers compose: a feature disabled by a revision still loses its state") {
	Built built(notations().front());
	CHECK(built.show(hiding({"feature:counter"})) == std::nullopt);
	REQUIRE(built.versions.state().contains("counter"));
	const json off = {{"author", "studio"},
	                  {"message", "Turn the counter off"},
	                  {"patch", {{{"op", "replace"}, {"path", "/features/counter/enabled"}, {"value", false}}}}};
	REQUIRE(built.versions.commit(off) == std::nullopt);
	built.window->render();
	CHECK_FALSE(built.versions.state().contains("counter"));
}

TEST_CASE("layers compose: a preview shows itself without the view, and the view is back after it") {
	for(const Notation& notation : notations()) {
		INFO(notation.name);
		Built built(notation);
		CHECK(built.show(hiding({"agent"})) == std::nullopt);
		REQUIRE_FALSE(built.has("note"));
		const affresco::RevisionResult proposed =
		    built.versions.propose({{"author", "agent"},
			                        {"message", "Count"},
			                        {"patch", {{{"op", "replace"}, {"path", "/state/count"}, {"value", 2}}}}});
		REQUIRE(proposed.proposal > 0);
		CHECK(built.layersChanged >= 1);
		const int compositions = built.versions.compositions;

		REQUIRE(built.versions.preview(proposed.proposal) == std::nullopt);
		built.window->render();
		CHECK(built.has("note")); // the proposal as it would land, the view stepping aside
		CHECK(built.versions.compositions == compositions);
		CHECK(built.runtime.layerView() == hiding({"agent"}));

		built.versions.endPreview();
		built.window->render();
		CHECK_FALSE(built.has("note"));
	}
}

TEST_CASE("layers compose: a form composes on top of the view") {
	for(const Notation& notation : notations()) {
		INFO(notation.name);
		Built built(notation);
		CHECK(built.show(hiding({"agent"})) == std::nullopt);
		REQUIRE(built.runtime.setForm("tile"));
		built.window->render();
		CHECK(built.has("tileCount"));
		CHECK_FALSE(built.has("title"));
		REQUIRE(built.runtime.setForm("full"));
		built.window->render();
		CHECK(built.has("title"));
		CHECK_FALSE(built.has("note"));
	}
}

TEST_CASE("layers compose: a peer's revision lands on main's head, and the view follows it") {
	for(const Notation& notation : notations()) {
		INFO(notation.name);
		Built built(notation);
		CHECK(built.show(hiding({"agent"})) == std::nullopt);
		const int compositions = built.versions.compositions;
		const int changes = built.layersChanged;
		const json peer = {{"author", "studio"},
		                   {"message", "A reset"},
		                   {"patch", {{{"op", "add"}, {"path", "/actions/reset"}, {"value", json::array()}}}}};
		REQUIRE(built.versions.commit(peer) == std::nullopt);
		built.window->render();
		CHECK(built.versions.sourceDocument()["actions"].contains("reset")); // on main, as written
		CHECK(built.runtime.hasAction("reset"));                             // and in the view
		CHECK(built.versions.compositions == compositions + 1);              // composed once more
		CHECK(built.layersChanged == changes + 1);
		CHECK_FALSE(built.has("note"));
		CHECK(built.runtime.layerView() == hiding({"agent"}));
	}
}

TEST_CASE("layers compose: without Morph a fade steps from one view to the other at half way") {
	Built built(notations().front());
	REQUIRE_FALSE(built.window->morph().enabled());
	REQUIRE(built.runtime.fadeLayer("agent", 0.25f));
	built.window->render();
	CHECK_FALSE(built.has("note"));
	REQUIRE(built.runtime.layerView().fade);
	CHECK(built.runtime.layerView().fade.value_or(LayerFade{}).progress == doctest::Approx(0.25));
	REQUIRE(built.runtime.fadeLayer("agent", 0.75f));
	built.window->render();
	CHECK(built.has("note"));
	built.runtime.endFade();
	built.window->render();
	CHECK(built.runtime.layerView().empty());
	CHECK(built.has("note"));
	CHECK(built.versions.log().size() == 1U);
}

TEST_CASE("layers compose: the view left out while drawn for someone else shows main's head, and comes back") {
	for(const Notation& notation : notations()) {
		INFO(notation.name);
		Built built(notation);
		CHECK(built.show(hiding({"agent", "feature:counter"})) == std::nullopt);
		REQUIRE_FALSE(built.has("note"));
		built.runtime.setLayersDrawn(false);
		built.window->render();
		CHECK(built.has("note"));
		CHECK(built.runtime.hasAction("counter.add"));
		built.runtime.setLayersDrawn(true);
		built.window->render();
		CHECK_FALSE(built.has("note"));
		CHECK_FALSE(built.runtime.hasAction("counter.add"));
		CHECK(built.layersChanged == 0);
	}
}

TEST_CASE("layers compose: a lens composes on top of the view, and waits where the view moved its collection") {
	json document = jsonApp();
	document["state"]["notes"] =
	    json::parse(R"json([{ "id": "n1", "title": "Hello" }, { "id": "n2", "title": "World" }])json");
	const json list = json::parse(R"json({ "type": "column", "id": "notes", "children": [
		{ "type": "label", "id": "noteRow", "repeat": { "for": "it", "in": "state.notes", "key": "id" },
		  "text": "{{it.title}}", "width": 200, "height": 20 } ] })json");
	json kept = list; // before the note: the view keeps its place
	kept["id"] = "kept";
	kept["children"][0]["id"] = "keptRow";
	json moved = list; // after the note: the view moves it up
	moved["id"] = "moved";
	moved["children"][0]["id"] = "movedRow";
	json& children = document["root"]["children"];
	children.insert(children.begin(), kept);
	children.push_back(moved);
	document["components"]["lens.list"] = json::parse(R"json({
		"params": { "items": [], "map": {}, "group": null, "onSet": "" },
		"node": { "type": "column", "children": [
			{ "type": "label", "id": "lensRow", "repeat": { "for": "it", "in": "{{items}}" },
			  "text": "{{it.title}}", "width": 200, "height": 20 } ] }
	})json");
	Notation lensed = notations().front();
	lensed.document = std::move(document);
	lensed.withoutNote = [](json source) {
		source["root"]["children"].erase(2); // kept, title, note, moved
		return source;
	};
	Built built(lensed);
	constexpr std::string_view keptAt = "/root/children/0/children/0";
	constexpr std::string_view movedAt = "/root/children/3/children/0";
	REQUIRE(built.runtime.setLens(keptAt, "lens.list"));
	REQUIRE(built.runtime.setLens(movedAt, "lens.list"));
	built.window->render();
	CHECK(built.lensed("kept"));
	CHECK(built.lensed("moved"));

	CHECK(built.show(hiding({"agent"})) == std::nullopt);
	CHECK_FALSE(built.has("note"));
	CHECK(built.has("lensRow")); // the kept collection's lens, on the view
	CHECK(built.lensed("kept"));
	CHECK_FALSE(built.lensed("moved"));         // the moved one shows as written, its lens waiting
	CHECK(built.runtime.lenses().size() == 2U); // both kept, at their addresses on main

	CHECK(built.show(LayerView{}) == std::nullopt);
	CHECK(built.has("note"));
	CHECK(built.lensed("kept"));
	CHECK(built.lensed("moved"));
	REQUIRE(built.runtime.lenses().size() == 2U);
	CHECK(built.runtime.lenses().back().address == movedAt);
}
