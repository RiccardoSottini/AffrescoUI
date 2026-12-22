/// @file
/// The host's layers (apps/host/Layers): the Layers tool opening the panel, layers.json written on each change and
/// read back untrusted before the first frame, a hidden author's new commits staying hidden, "Keep it this way" as one
/// revision by the person that can be undone, the tools that edit by place pausing while the view isn't main's head,
/// and Accept from the panel under the review's permissions.

#include "../../../apps/host/HostScreens.hpp"
#include "../../../apps/host/Layers.hpp"
#include "../../../apps/host/Style.hpp"
#include "../../../apps/host/Toolbox.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

using affresco::json;
using affresco::LayerInfo;
using affresco::LayerKind;
using affresco::LayerView;
using affresco::ProposalInfo;
using affresco::Screen;
using affresco::Tool;

// NOLINTBEGIN(bugprone-unchecked-optional-access): REQUIRE checks each optional first, and a missed one
// throws, failing the test

namespace {

/// A folder of its own for a test's files, removed when it goes.
struct Folder {
	std::filesystem::path path; ///< The folder.

	/// Makes it, empty.
	/// @param name Its name, under the system's temporary folder.
	explicit Folder(const std::string& name)
	    : path(std::filesystem::temp_directory_path() / ("affrescoui-layers-" + name)) {
		std::filesystem::remove_all(path);
		std::filesystem::create_directories(path);
	}
	/// Removes it.
	~Folder() {
		std::error_code error;
		std::filesystem::remove_all(path, error);
	}
	Folder(const Folder&) = delete;            ///< It owns the folder.
	Folder& operator=(const Folder&) = delete; ///< It owns the folder.
};

/// A notes app: a title, a count, and an assistant to ask about a part; "studio" and the person change it directly,
/// "agent" proposes. Generated test data only.
/// @param reviewers The reviewers, as a JSON array's text.
/// @return The document.
std::string notesScreen(const std::string& reviewers = R"(["studio", "user"])") {
	return R"json({
	"format": "affrescoui-screen", "version": 2,
	"permissions": { "reviewers": )json" +
	       reviewers + R"json(, "ask": ["agent"] },
	"window": { "title": "notes", "width": 400, "height": 300 },
	"state": { "n": 0 },
	"actions": { "assistant.point": [{ "increment": "state.n" }] },
	"root": { "id": "root", "children": [
		{ "id": "title", "type": "label", "text": "Notes", "width": 200, "height": 20 },
		{ "id": "count", "type": "label", "text": "0", "width": 200, "height": 20 }] } })json";
}

/// A change by one author of a label's text, straight to main.
/// @param screen The app.
/// @param author Who.
/// @param index The label (0: title, 1: count).
/// @param text Its text.
void change(Screen& screen, const std::string& author, int index, const std::string& text) {
	const json patch = {
	    {{"op", "replace"}, {"path", "/root/children/" + std::to_string(index) + "/text"}, {"value", text}}};
	const std::optional<std::string> refused =
	    screen.versions().commit({{"author", author}, {"message", "Text"}, {"patch", patch}});
	INFO(refused.value_or(""));
	REQUIRE_FALSE(refused);
}

/// A label's text as the app shows it, the view's (not main's document).
/// @param screen The app.
/// @param index The label (0: title, 1: count).
/// @return The text.
std::string shownText(Screen& screen, int index) {
	return dynamic_cast<affresco::Label&>(*screen.find(index == 0 ? "title" : "count")).text();
}

/// The notes app open in a hidden window, with its layers.
struct Notes {
	affresco::Application app{{nullptr, true}}; ///< Hidden windows.
	Screen screen;                              ///< The app.
	affresco::Window& main;                     ///< Its window.
	std::optional<host::Layers> layers{};       ///< Its layers.

	/// Opens it, its layers kept in a file.
	/// @param file The layers file; empty keeps nothing.
	/// @param reviewers The reviewers, as a JSON array's text.
	explicit Notes(const std::filesystem::path& file = {}, const std::string& reviewers = R"(["studio", "user"])")
	    : screen(Screen::fromString(notesScreen(reviewers), {})), main(screen.createWindow(app)) {
		const std::filesystem::path screens = std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / "shared" / "host";
		layers.emplace(
		    host::Layers::Link{.application = app,
			                   .screen = screen,
			                   .main = main,
			                   .file = file,
			                   .panel = host::hostScreenFile(screens, host::layersScreen, "notes.json"),
			                   .exploded = host::hostScreenFile(screens, host::explodedScreen, "notes.json")});
	}
};

/// A layer, as the stack lists it.
/// @param key Its key.
/// @param kind What it is.
/// @param proposal The proposal's id, for a proposal.
/// @return It.
LayerInfo layer(const std::string& key, LayerKind kind = LayerKind::Author, int proposal = 0) {
	LayerInfo info;
	info.key = key;
	info.label = key;
	info.kind = kind;
	info.proposal = proposal;
	info.hideable = kind != LayerKind::Base;
	return info;
}

/// An open proposal.
/// @param id Its id.
/// @param head Its head commit.
/// @return It.
ProposalInfo proposal(int id, const std::string& head) {
	ProposalInfo info;
	info.id = id;
	info.head = head;
	return info;
}

} // namespace

TEST_CASE("layers host: layers.json is read untrusted, every key checked against the layers there are now") {
	std::vector<LayerInfo> layers = {layer(std::string(affresco::baseLayerKey), LayerKind::Base), layer("studio"),
	                                 layer("agent"), layer("proposal:3", LayerKind::Proposal, 3)};
	layers.push_back(layer("plugin:charts"));
	layers.back().hideable = false;
	layers.back().why = "it changed the data model 'cards'";
	const std::vector<ProposalInfo> proposals = {proposal(3, std::string(64, 'a'))};

	SUBCASE("what it wrote, it reads back") {
		LayerView view;
		view.hidden = {"studio", "agent"};
		view.shown = {3};
		const std::string text = host::layersFileText(view, proposals);
		CHECK(json::parse(text) ==
		      json{{"version", 1}, {"hidden", {"studio", "agent"}}, {"shown", {std::string(64, 'a')}}});
		CHECK(host::readLayersFile(text, layers, proposals) == view);
	}
	SUBCASE("a forged file names nothing that can't be hidden now") {
		const std::string forged = json{
		    {"version", 1},
		    {"hidden",
			 {"nobody", std::string(affresco::baseLayerKey), "plugin:charts", "proposal:3", 7, nullptr, "studio",
			  "studio"}},
		    {"shown", {std::string(64, 'b'), 3, "studio", ""}},
		    {"extra", true}}.dump();
		const LayerView view = host::readLayersFile(forged, layers, proposals);
		CHECK(view.hidden == std::vector<std::string>{"studio"});
		CHECK(view.shown.empty());
		CHECK_FALSE(view.fade);
	}
	SUBCASE("anything but version 1 of an object is main's head") {
		for(const std::string text :
		    {"", "[]", "null", R"({"hidden": ["studio"]})", R"({"version": 2, "hidden": ["studio"]})",
		     R"({"version": "1", "hidden": ["studio"]})", R"({"version": 1, "hidden": "studio"})",
		     R"({"version": 1, "hidden": ["studio"])"}) {
			INFO(text);
			CHECK(host::readLayersFile(text, layers, proposals).empty());
		}
	}
	SUBCASE("at most 64 keys, and 16 proposals shown") {
		std::vector<LayerInfo> many;
		std::vector<ProposalInfo> open;
		json hidden = json::array();
		json shown = json::array();
		for(int index = 0; index < 100; ++index) {
			many.push_back(layer("author" + std::to_string(index)));
			hidden.push_back("author" + std::to_string(index));
		}
		for(int id = 1; id <= 20; ++id) {
			many.push_back(layer("proposal:" + std::to_string(id), LayerKind::Proposal, id));
			open.push_back(proposal(id, std::string(63, 'c') + static_cast<char>('a' + id)));
			shown.push_back(open.back().head);
		}
		const std::string text = json{{"version", 1}, {"hidden", hidden}, {"shown", shown}}.dump();
		CHECK(host::readLayersFile(text, many, open).hidden.size() == host::maxLayerKeys);
		CHECK(host::readLayersFile(text, many, open).shown.empty());
		const std::string onlyShown = json{{"version", 1}, {"hidden", json::array()}, {"shown", shown}}.dump();
		CHECK(host::readLayersFile(onlyShown, many, open).shown.size() == host::maxShownProposals);
	}
}

TEST_CASE("layers host: the view follows the history, and the corner mark says what it hides") {
	const std::vector<LayerInfo> layers = {layer(std::string(affresco::baseLayerKey), LayerKind::Base), layer("studio"),
	                                       layer("proposal:4", LayerKind::Proposal, 4)};
	LayerView view;
	view.hidden = {"studio", "agent"}; // agent's layer went: its commits were all undone
	view.shown = {4, 5};               // 5 closed
	const LayerView kept = host::keptView(view, layers);
	CHECK(kept.hidden == std::vector<std::string>{"studio"});
	CHECK(kept.shown == std::vector<int>{4});

	CHECK(host::cornerWords({}).empty());
	CHECK(host::cornerWords(kept) == "1 layer hidden, 1 pending shown");
	CHECK(host::cornerWords(view) == "2 layers hidden, 2 pending shown");
	LayerView shown;
	shown.shown = {4};
	CHECK(host::cornerWords(shown) == "1 pending layer shown");
}

TEST_CASE("layers host: Layers is offered with the app's layers, and choosing it opens the panel") {
	Notes notes;
	{
		const host::Toolbox toolbox(notes.screen, notes.main, nullptr);
		CHECK_FALSE(notes.main.toolOffered(Tool::Layers));
	}
	const host::Toolbox toolbox(notes.screen, notes.main, nullptr, nullptr, nullptr, nullptr, &*notes.layers);
	CHECK(notes.main.toolOffered(Tool::Layers));
	notes.main.setTool(Tool::Layers);
	CHECK(notes.main.tool() == Tool::Use); // as Forms: the panel is open, the strip back to Use
	CHECK(notes.layers->isOpen());

	notes.layers->close();
	notes.main.onLayerMarkPressed.emit(); // the corner mark opens it too
	CHECK(notes.layers->isOpen());
}

TEST_CASE("layers host: layers.json is written on each change, restored before the first frame, and capped") {
	const Folder folder("file");
	const std::filesystem::path file = folder.path / "layers.json";
	{
		Notes notes(file);
		change(notes.screen, "studio", 0, "Studio's notes");
		change(notes.screen, "user", 1, "1");
		CHECK_FALSE(std::filesystem::exists(file)); // main's head keeps nothing

		const std::optional<std::string> refused = notes.layers->setHidden("studio", true);
		INFO(refused.value_or(""));
		REQUIRE_FALSE(refused);
		REQUIRE(std::filesystem::exists(file));
		CHECK(json::parse(std::ifstream(file))["hidden"] == json{"studio"});
		CHECK(shownText(notes.screen, 0) == "Notes");
		CHECK(shownText(notes.screen, 1) == "1");

		// A hidden author's new commits stay hidden: the key is the author
		change(notes.screen, "studio", 0, "Studio's notes, again");
		CHECK(notes.layers->view().hidden == std::vector<std::string>{"studio"});
		CHECK(shownText(notes.screen, 0) == "Notes");
	}
	{
		Notes again(file);
		change(again.screen, "studio", 0, "Studio's notes"); // the history is the app's; here it is made again
		again.layers->restore();
		CHECK(again.layers->view().hidden == std::vector<std::string>{"studio"});
		CHECK(shownText(again.screen, 0) == "Notes");

		again.layers->showAll();
		CHECK(again.layers->atHead());
		CHECK_FALSE(std::filesystem::exists(file)); // removed at main's head
		CHECK(shownText(again.screen, 0) == "Studio's notes");
	}
	SUBCASE("a file over 16 KiB is never read") {
		std::ofstream(file)
		    << json{{"version", 1}, {"hidden", {"studio"}}, {"pad", std::string(host::maxLayersFileBytes, 'x')}}.dump();
		Notes big(file);
		change(big.screen, "studio", 0, "Studio's notes");
		big.layers->restore();
		CHECK(big.layers->atHead());
	}
	SUBCASE("a forged file with unknown keys is ignored") {
		std::ofstream(file) << R"({"version": 1, "hidden": ["nobody", "revision:0", "feature:ghost"],
			"shown": ["0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"]})";
		Notes forged(file);
		change(forged.screen, "studio", 0, "Studio's notes");
		forged.layers->restore();
		CHECK(forged.layers->atHead());
		CHECK(shownText(forged.screen, 0) == "Studio's notes");
	}
}

TEST_CASE("layers host: Keep it this way is one revision by the person, and can be undone") {
	Notes notes;
	change(notes.screen, "studio", 0, "Studio's notes");
	change(notes.screen, "user", 1, "1");
	CHECK(notes.layers->keep().has_value()); // nothing hidden: nothing to leave out

	REQUIRE_FALSE(notes.layers->setHidden("studio", true));
	const std::size_t before = notes.screen.log().size();
	const std::optional<std::string> refused = notes.layers->keep();
	INFO(refused.value_or(""));
	REQUIRE_FALSE(refused);
	const std::vector<affresco::CommitInfo> log = notes.screen.log();
	REQUIRE(log.size() == before + 1);
	CHECK(log.back().author == "user");
	CHECK(log.back().message.starts_with("Leave out "));
	CHECK(notes.layers->atHead()); // main now looks as the view did
	CHECK(shownText(notes.screen, 0) == "Notes");
	CHECK(shownText(notes.screen, 1) == "1");

	std::string error;
	REQUIRE(notes.screen.undo(&error));
	CHECK(shownText(notes.screen, 0) == "Studio's notes");
}

TEST_CASE("layers host: while the view isn't main's head, Sculpt, Wire, Cut out, Ask, Draw and Style pause") {
	Notes notes;
	change(notes.screen, "studio", 0, "Studio's notes");
	host::Style style(notes.screen, notes.main);
	const host::Toolbox toolbox(notes.screen, notes.main, nullptr, nullptr, nullptr, &style, &*notes.layers);
	CHECK(notes.main.toolOffered(Tool::Sculpt));
	CHECK(notes.main.toolOffered(Tool::Wire));
	CHECK(notes.main.toolOffered(Tool::Ask));
	CHECK(notes.main.toolOffered(Tool::Style));

	REQUIRE_FALSE(notes.layers->setHidden("studio", true));
	CHECK_FALSE(notes.main.toolOffered(Tool::Sculpt));
	CHECK_FALSE(notes.main.toolOffered(Tool::Wire));
	CHECK_FALSE(notes.main.toolOffered(Tool::Ask));
	CHECK_FALSE(notes.main.toolOffered(Tool::Cut));
	CHECK_FALSE(notes.main.toolOffered(Tool::Style));
	CHECK_FALSE(notes.main.toolOffered(Tool::Draw));
	CHECK(notes.main.toolOffered(Tool::Layers)); // the way back

	notes.layers->showAll();
	CHECK(notes.main.toolOffered(Tool::Sculpt));
	CHECK(notes.main.toolOffered(Tool::Wire));
	CHECK(notes.main.toolOffered(Tool::Ask));
	CHECK(notes.main.toolOffered(Tool::Style));
}

TEST_CASE("layers host: Accept from the panel needs the reviewer") {
	const json patch = {{{"op", "replace"}, {"path", "/root/children/0/text"}, {"value", "Agent's notes"}}};
	{
		// The person's own proposal: an author never approves its own change, from the panel as from the review
		Notes notes({}, R"(["studio"])");
		const affresco::RevisionResult proposed =
		    notes.screen.versions().submit({{"author", "user"}, {"patch", patch}});
		REQUIRE(proposed.proposal > 0);
		const std::optional<std::string> refused = notes.layers->accept(proposed.proposal, proposed.commit);
		REQUIRE(refused.has_value());
		CHECK(refused->find("its own proposal") != std::string::npos);
		CHECK(notes.screen.proposals().size() == 1);
		CHECK(shownText(notes.screen, 0) == "Notes");
	}
	Notes notes;
	const affresco::RevisionResult proposed = notes.screen.versions().submit({{"author", "agent"}, {"patch", patch}});
	REQUIRE(proposed.proposal > 0);
	REQUIRE_FALSE(notes.layers->setShown(proposed.proposal, true));
	CHECK(notes.layers->view().shown == std::vector<int>{proposed.proposal});
	const std::optional<std::string> refused = notes.layers->accept(proposed.proposal, proposed.commit);
	INFO(refused.value_or(""));
	REQUIRE_FALSE(refused);
	CHECK(notes.screen.proposals().empty());
	CHECK(notes.layers->atHead()); // it closed: it left the view
	CHECK(shownText(notes.screen, 0) == "Agent's notes");

	CHECK(notes.layers->reject(proposed.proposal).has_value()); // nothing open
}

// NOLINTEND(bugprone-unchecked-optional-access)
