/// @file
/// The layers of a history (affresco/core/Layers.hpp, vcs::Repository): main's commits grouped by who wrote them,
/// and the document a view of them gives, each hidden run taken out by the undo's merge and the shown proposals put
/// on top. A view never commits, never touches the live state and never tells the observer.

#include "Helpers.hpp"

#include <affresco/core/Layers.hpp>
#include <affresco/core/VersionControl.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/vcs/Repository.hpp>

#include "layers/LayerStack.hpp" // modules/vcs/src: the test-only work counts

#include <doctest/doctest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

using affresco::json;
using affresco::LayerComposition;
using affresco::LayerInfo;
using affresco::LayerKind;
using affresco::LayerView;
using affresco::RevisionStatus;
using affresco::vcs::Repository;
namespace testing = affresco::vcs::testing;

namespace {

/// A screen of labels a person, "studio" and "agent" change; "guest" only proposes.
/// @return The screen.
json labels() {
	return json::parse(R"json({
		"format": "affrescoui-screen", "version": 2,
		"state": { "count": 0 },
		"permissions": { "allow": ["studio", "agent"], "reviewers": ["studio"] },
		"models": { "notes": { "version": 1, "fields": { "title": { "type": "string", "required": true } },
			"seed": [{ "id": "n1", "title": "First" }] } },
		"root": { "type": "panel", "id": "main", "children": [
			{ "type": "label", "id": "a", "text": "A" },
			{ "type": "label", "id": "b", "text": "B" },
			{ "type": "label", "id": "c", "text": "C" }
		] }
	})json");
}

/// Lands a change on main, or fails the test: the person's through commit(), as the host commits them, any other
/// author's through submit(), as a peer's.
/// @param repository The repository.
/// @param author Who writes it.
/// @param edits Paths and values to set.
/// @param message Its message.
void land(Repository& repository, const std::string& author, const json& edits, const std::string& message = "Change") {
	const json revision = {{"author", author}, {"message", message}, {"set", edits}};
	if(author == Repository::personChannel) {
		const std::optional<std::string> error = repository.commit(revision);
		INFO(error.value_or(""));
		REQUIRE_FALSE(error);
		return;
	}
	const affresco::RevisionResult result = repository.submit(revision);
	INFO(result.error);
	REQUIRE(result.status == RevisionStatus::Applied);
}

/// Opens a proposal of "guest", or fails the test.
/// @param repository The repository.
/// @param edits Paths and values to set.
/// @param message Its message.
/// @return Its id.
int propose(Repository& repository, const json& edits, const std::string& message) {
	const affresco::RevisionResult result =
	    repository.submit({{"author", "guest"}, {"message", message}, {"set", edits}});
	INFO(result.error);
	REQUIRE(result.status == RevisionStatus::Proposed);
	return result.proposal;
}

/// A layer by key, or fails the test.
/// @param layers The layers.
/// @param key Its key.
/// @return The layer.
LayerInfo layer(const std::vector<LayerInfo>& layers, const std::string& key) {
	const auto found = std::ranges::find(layers, key, &LayerInfo::key);
	INFO(key);
	REQUIRE(found != layers.end());
	return *found;
}

/// The document a view gives, or fails the test.
/// @param repository The repository.
/// @param hidden The layers it hides.
/// @param shown The proposals it shows.
/// @return The composition.
LayerComposition compose(const Repository& repository, const std::vector<std::string>& hidden,
                         const std::vector<int>& shown = {}) {
	LayerView view;
	view.hidden = hidden;
	view.shown = shown;
	LayerComposition composed = repository.composeLayers(view);
	INFO(composed.error.value_or(""));
	REQUIRE_FALSE(composed.error);
	return composed;
}

/// The error a view gives.
/// @param repository The repository.
/// @param hidden The layers it hides.
/// @param shown The proposals it shows.
/// @return The error, or "" if it composed.
std::string refusal(const Repository& repository, const std::vector<std::string>& hidden,
                    const std::vector<int>& shown = {}) {
	LayerView view;
	view.hidden = hidden;
	view.shown = shown;
	return repository.composeLayers(view).error.value_or("");
}

/// A label's text in a document of labels().
/// @param document The document.
/// @param index The label's place in the root.
/// @return Its text.
json textOf(const json& document, std::size_t index) { return document["root"]["children"][index]["text"]; }

/// Counts what the observer hears.
struct Listener final : affresco::VersionObserver {
	int documents = 0; ///< documentChanged() calls.
	int proposals = 0; ///< proposalsChanged() calls.
	/// Counts one.
	void documentChanged() override { ++documents; }
	/// Counts one.
	void proposalsChanged() override { ++proposals; }
};

} // namespace

TEST_CASE("layers vcs: the base, the person's tweaks apart from their changes, each author, the proposals") {
	const affresco::format::Rules rules;
	Repository repository(rules, labels());
	std::vector<LayerInfo> layers = repository.layers();
	REQUIRE(layers.size() == 1);
	CHECK(layers[0].key == affresco::baseLayerKey);
	CHECK(layers[0].kind == LayerKind::Base);
	CHECK_FALSE(layers[0].hideable);
	CHECK(layers[0].why == "it is the app as loaded");
	CHECK(layers[0].commits == 1);

	land(repository, "user", {{"#a/text", "A1"}});
	REQUIRE(repository.commitGesture({{"author", "user"}, {"message", "Moved"}, {"set", {{"#b/text", "B1"}}}}) ==
	        std::nullopt);
	land(repository, "user", {{"#c/text", "C1"}});
	land(repository, "studio", {{"#a/text", "A2"}});
	land(repository, "agent/lint", {{"#b/text", "B2"}});
	layers = repository.layers();
	REQUIRE(layers.size() == 5);
	CHECK(layers[1].key == "user");
	CHECK(layers[1].label == "Your changes");
	CHECK(layers[1].kind == LayerKind::Person);
	CHECK(layers[1].commits == 2);
	CHECK(layers[1].runs == 2); // a tweak between them
	CHECK(layers[2].key == "gestures:user");
	CHECK(layers[2].label == "Your tweaks");
	CHECK(layers[2].kind == LayerKind::Gestures);
	CHECK(layers[2].commits == 1);
	CHECK(layers[3].key == "studio");
	CHECK(layers[3].label == "Studio changes");
	CHECK(layers[3].kind == LayerKind::Author);
	CHECK(layers[4].key == "agent/lint");
	CHECK(layers[4].hideable);

	SUBCASE("a merge counts as its proposal's author, and an open proposal is a layer of its own") {
		const int merged = propose(repository, {{"#c/text", "C2"}}, "Guest's first");
		REQUIRE_FALSE(repository.accept(merged, {"studio", repository.proposals()[0].head, false}));
		const int open = propose(repository, {{"#a/text", "A3"}}, "Guest's second");
		layers = repository.layers();
		CHECK(layer(layers, "studio").commits == 1); // the reviewer who merged it isn't its author
		CHECK(layer(layers, "guest").commits == 1);
		CHECK(layer(layers, "guest").kind == LayerKind::Author);
		const LayerInfo pending = layer(layers, "proposal:" + std::to_string(open));
		CHECK(pending.kind == LayerKind::Proposal);
		CHECK(pending.proposal == open);
		CHECK(pending.label == "Guest's second (pending)");
		CHECK(pending.commits == 1);
	}
	SUBCASE("an undo joins the layer of what it undid, and hides with it") {
		REQUIRE(repository.commit(repository.undoRevision(4, "user")) == std::nullopt); // the person's undo
		layers = repository.layers();
		CHECK(layer(layers, "studio").commits == 2);
		CHECK(layer(layers, "studio").runs == 2);
		CHECK(layer(layers, "user").commits == 2);
		const LayerComposition composed = compose(repository, {"studio"});
		CHECK(composed.document == repository.document()); // the change and its undo, out together
		CHECK(composed.hiddenCommits.size() == 2);
	}
	SUBCASE("the base can't be hidden, nor a layer there is no such of") {
		CHECK(refusal(repository, {std::string(affresco::baseLayerKey)}) ==
		      "layers: 'revision:0' can't be hidden: it is the app as loaded");
		CHECK(refusal(repository, {"nobody"}) == "layers: no layer 'nobody'");
		CHECK(refusal(repository, {}, {99}) == "layers: proposal 99 is not open");
	}
}

TEST_CASE("layers vcs: hiding one run, two runs, and a layer under another's later change") {
	const affresco::format::Rules rules;
	Repository repository(rules, labels());
	land(repository, "studio", {{"#a/text", "A1"}});
	land(repository, "user", {{"#b/text", "B1"}});
	land(repository, "studio", {{"#c/text", "C1"}});
	const json head = repository.document();

	LayerComposition composed = compose(repository, {"user"});
	CHECK(textOf(composed.document, 0) == "A1");
	CHECK(textOf(composed.document, 1) == "B");
	CHECK(textOf(composed.document, 2) == "C1");
	CHECK(composed.overlaps.empty());
	CHECK(composed.hiddenCommits == std::vector<std::string>{repository.log()[2].id});

	composed = compose(repository, {"studio"});
	CHECK(textOf(composed.document, 0) == "A");
	CHECK(textOf(composed.document, 1) == "B1");
	CHECK(textOf(composed.document, 2) == "C");
	CHECK(composed.hiddenCommits.size() == 2);

	composed = compose(repository, {"studio", "user"}); // side by side: one stretch, one merge
	testing::clearLayerWork();
	composed = compose(repository, {"user", "studio"});
	CHECK(testing::layerWork().merges == 1);
	CHECK(textOf(composed.document, 0) == "A");
	CHECK(textOf(composed.document, 1) == "B");
	CHECK(textOf(composed.document, 2) == "C");
	CHECK(repository.document() == head);

	SUBCASE("a later change of the same part stays, and is an overlap") {
		land(repository, "user", {{"#a/text", "A2"}});
		composed = compose(repository, {"studio"});
		CHECK(textOf(composed.document, 0) == "A2");
		CHECK(textOf(composed.document, 2) == "C");
		REQUIRE(composed.overlaps.size() == 1);
		CHECK(composed.overlaps[0].path == "/root/children/0/text");
		CHECK(composed.overlaps[0].address == "#a");
		CHECK(composed.overlaps[0].layers == std::vector<std::string>{"user"});
	}
}

TEST_CASE("layers vcs: a layer that changed a data model can't be hidden, and says which run did") {
	const affresco::format::Rules rules;
	Repository repository(rules, labels());
	land(repository, "studio", {{"/models/notes/seed/0/title", "Primo"}});
	land(repository, "agent", {{"#a/text", "A1"}});
	land(repository, "studio", {{"#b/text", "B1"}});
	land(repository, "studio", {{"#c/text", "C1"}});
	std::vector<LayerInfo> layers = repository.layers();
	CHECK_FALSE(layer(layers, "studio").hideable);
	CHECK(layer(layers, "studio").why == "revision 1 changed the data model 'notes'");
	CHECK(layer(layers, "agent").hideable);
	CHECK(refusal(repository, {"studio"}) ==
	      "layers: 'studio' can't be hidden: revision 1 changed the data model 'notes'");
	CHECK(textOf(compose(repository, {"agent"}).document, 0) == "A");

	Repository spanning(rules, labels());
	land(spanning, "studio", {{"#a/text", "A1"}});
	land(spanning, "studio", {{"/models/notes/seed/0/title", "Primo"}});
	land(spanning, "agent", {{"#b/text", "B1"}});
	land(spanning, "studio", {{"#c/text", "C1"}}); // only the first run holds the model: the whole layer stays
	layers = spanning.layers();
	CHECK(layer(layers, "studio").runs == 2);
	CHECK(layer(layers, "studio").why == "revision 2, in its run of revisions 1 to 2, changed the data model 'notes'");
}

TEST_CASE("layers vcs: the shown proposals go on top, in order, the upper one winning") {
	const affresco::format::Rules rules;
	Repository repository(rules, labels());
	land(repository, "studio", {{"#c/text", "C1"}});
	const int lower = propose(repository, {{"#a/text", "Lower"}}, "Lower");
	const int upper = propose(repository, {{"#a/text", "Upper"}, {"#b/text", "B2"}}, "Upper");

	LayerComposition composed = compose(repository, {}, {lower, upper});
	CHECK(textOf(composed.document, 0) == "Upper");
	CHECK(textOf(composed.document, 1) == "B2");
	CHECK(textOf(composed.document, 2) == "C1");
	REQUIRE(composed.overlaps.size() == 1);
	CHECK(composed.overlaps[0].path == "/root/children/0/text");
	CHECK(composed.overlaps[0].layers == std::vector<std::string>{"proposal:" + std::to_string(upper)});

	composed = compose(repository, {}, {upper, lower});
	CHECK(textOf(composed.document, 0) == "Lower");
	CHECK(textOf(composed.document, 1) == "B2");

	composed = compose(repository, {"studio"}, {lower}); // below them, a layer hidden
	CHECK(textOf(composed.document, 0) == "Lower");
	CHECK(textOf(composed.document, 2) == "C");
	CHECK(refusal(repository, {}, {lower, lower}) == "layers: a proposal is shown twice");
}

TEST_CASE("layers vcs: the empty view is the head, and hiding then showing again gives the head back") {
	const affresco::format::Rules rules;
	for(const int commits : {1, 1000}) {
		CAPTURE(commits);
		Repository repository(rules, labels());
		for(int i = 1; i <= commits; ++i) // ten runs of each, a hundred deep
			land(repository, (i - 1) / 100 % 2 == 0 ? "user" : "studio",
			     {{(i - 1) / 100 % 2 == 0 ? "#a/text" : "#b/text", "v" + std::to_string(i)}});
		testing::clearLayerWork();
		CHECK(compose(repository, {}).document == repository.document());
		CHECK(testing::layerWork().walked == 0); // the empty view walks nothing
		CHECK(testing::layerWork().merges == 0);

		const LayerComposition hidden = compose(repository, {"user"});
		CHECK(textOf(hidden.document, 0) == "A");
		CHECK(textOf(hidden.document, 1) == repository.document()["root"]["children"][1]["text"]);
		CHECK(hidden.hiddenCommits.size() == (commits == 1 ? 1U : 500U));
		CHECK(testing::layerWork().merges == (commits == 1 ? 1U : 5U)); // one per run
		CHECK(testing::layerWork().rebuilt <= 2U * testing::layerWork().merges);
		CHECK(compose(repository, {}).document == repository.document());

		testing::clearLayerWork();
		CHECK(compose(repository, {"user"}).document == hidden.document); // the same view: kept
		CHECK(testing::layerWork().composed == 0);
		CHECK(testing::layerWork().walked == 0);
		land(repository, "user", {{"#c/text", "C1"}});
		CHECK(textOf(compose(repository, {"user"}).document, 2) == "C");
		CHECK(testing::layerWork().walked == 1); // followed by the one new commit
		CHECK(testing::layerWork().composed == 1);
	}
}

TEST_CASE("layers vcs: a run with snapshots on both sides, and one across a snapshot") {
	const affresco::format::Rules rules;
	Repository repository(rules, labels());
	for(int i = 1; i <= 200; ++i) {
		const bool studio = i >= 65 && i <= 128;
		land(repository, studio ? "studio" : "user", {{studio ? "#b/text" : "#a/text", "v" + std::to_string(i)}});
	}
	testing::clearLayerWork();
	LayerComposition composed = compose(repository, {"studio"}); // revisions 64 and 128 are snapshots
	CHECK(textOf(composed.document, 0) == "v200");
	CHECK(textOf(composed.document, 1) == "B");
	CHECK(testing::layerWork().merges == 1);
	CHECK(testing::layerWork().rebuilt == 0);

	composed = compose(repository, {"user"}); // revisions 1 to 64 and 129 to 200
	CHECK(textOf(composed.document, 0) == "A");
	CHECK(textOf(composed.document, 1) == "v128");

	Repository across(rules, labels());
	for(int i = 1; i <= 150; ++i) {
		const bool studio = i >= 100 && i <= 140;
		land(across, studio ? "studio" : "user", {{studio ? "#b/text" : "#a/text", "v" + std::to_string(i)}});
	}
	testing::clearLayerWork();
	composed = compose(across, {"studio"});
	CHECK(textOf(composed.document, 0) == "v150");
	CHECK(textOf(composed.document, 1) == "B");
	CHECK(testing::layerWork().rebuilt == 2); // revisions 99 and 140, each from the snapshot before it
}

TEST_CASE("layers vcs: a view commits nothing, leaves the state and tells the observer nothing") {
	const affresco::format::Rules rules;
	Repository repository(rules, labels());
	land(repository, "studio", {{"#a/text", "A1"}});
	land(repository, "user", {{"#a/text", "A2"}});
	const int open = propose(repository, {{"#b/text", "B1"}}, "Guest's");
	repository.state()["count"] = 3;
	Listener listener;
	repository.setObserver(&listener);
	const std::string head = repository.head().id;
	const std::size_t logged = repository.log().size();
	const json document = repository.document();
	const json state = repository.state();

	static_cast<void>(compose(repository, {"studio"}, {open}));
	static_cast<void>(compose(repository, {"user"}));
	static_cast<void>(refusal(repository, {"nobody"}));
	static_cast<void>(repository.layers());
	CHECK(repository.head().id == head);
	CHECK(repository.log().size() == logged);
	CHECK(repository.document() == document);
	CHECK(repository.state() == state);
	CHECK(repository.proposals().size() == 1);
	CHECK(listener.documents == 0);
	CHECK(listener.proposals == 0);
	repository.setObserver(nullptr);
}
