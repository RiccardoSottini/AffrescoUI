/// @file
/// The host's Changes window in words (examples/shared/host/changes.screen.json and .lisp), for a person who reviews
/// without code: no path, commit id or operation shows, and every warning still does, as a sentence or a count. The
/// window's screen alone, in a headless window, with the host's answers written out; its two notations say the same.

#include "../../apps/ui/launcher/HostScreens.hpp"

#include "Headless.hpp"
#include "HistoryFiles.hpp" // TemporaryFolder

#include <affresco/affresco.hpp>
#include <affresco/render/Label.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using affresco::test::TemporaryFolder;

namespace {

/// The host's window's screen with a host that answers what the test gives it.
struct Changes {
	std::map<std::string, json> answers;      ///< What each of the host's calls answers; what is not here answers `{}`.
	std::vector<json> asked;                  ///< What `changes.undo` and `changes.resolve` were asked, oldest first.
	ManualClock clock;                        ///< The window's clock.
	std::unique_ptr<affresco::Window> window; ///< A headless window, of the size the host opens it at.
	affresco::Screen screen;                  ///< The screen.

	/// Builds it.
	/// @param notation "json" or "lisp".
	/// @param given The host's first answers.
	/// @param locale The person's language.
	Changes(const std::string& notation, std::map<std::string, json> given, const std::string& locale = "en")
	    : answers(std::move(given)), window(createHeadlessWindow(1120, 740, clock)),
	      screen(host::readHostScreen(std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / "shared" / "host" /
		                              ("changes.screen." + notation))) {
		screen.setLocale(locale);
		for(const char* name : {"assistant.view", "changes.list", "changes.load", "changes.source", "changes.undoPlan",
		                        "changes.undo", "changes.resolve", "changes.accept"})
			screen.onCall(name, [this, name = std::string(name)](const std::string& arguments) {
				if(name == "changes.undo" || name == "changes.resolve") asked.push_back(json::parse(arguments));
				const auto answer = answers.find(name);
				return answer == answers.end() ? std::string("{}") : answer->second.dump();
			});
		screen.build(*window);
		look();
	}

	/// Lets the window list the changes again, and lays out what it shows.
	void look() {
		for(int frame = 0; frame < 4; ++frame) {
			clock.advance(500.0);
			window->render();
		}
	}

	/// The window's state.
	/// @return It.
	[[nodiscard]] json state() const { return json::parse(screen.stateJson()); }

	/// Collects the texts of a panel's labels and editors, depth first.
	/// @param panel The panel.
	/// @param found Where they go.
	static void collect(const affresco::Panel& panel, std::vector<std::string>& found) {
		if(const auto* label = dynamic_cast<const affresco::Label*>(&panel); label != nullptr && !label->text().empty())
			found.push_back(label->text());
		if(const auto* editor = dynamic_cast<const affresco::TextEditor*>(&panel)) found.push_back(editor->text());
		for(const std::unique_ptr<affresco::Panel>& child : panel.children()) collect(*child, found);
	}

	/// Everything the window says.
	/// @return The texts, depth first.
	[[nodiscard]] std::vector<std::string> texts() const {
		std::vector<std::string> found;
		collect(window->root(), found);
		return found;
	}

	/// Tells whether a text is shown, whole.
	/// @param text The text.
	/// @return true if so.
	[[nodiscard]] bool says(const std::string& text) const {
		const std::vector<std::string> all = texts();
		return std::ranges::find(all, text) != all.end();
	}

	/// The first text shown that has one of some parts in it.
	/// @param parts The parts.
	/// @return It, or std::nullopt.
	[[nodiscard]] std::optional<std::string> mentions(const std::vector<std::string>& parts) const {
		for(const std::string& text : texts())
			for(const std::string& part : parts)
				if(text.contains(part)) return text;
		return std::nullopt;
	}

	/// Clicks a part at its middle.
	/// @param id The part.
	void click(const std::string& id) {
		const affresco::Panel* panel = screen.find(id);
		REQUIRE_MESSAGE(panel != nullptr, id);
		const affresco::Rect& bounds = panel->bounds();
		const affresco::Vec2 at{(bounds.left + bounds.right) / 2.0f, (bounds.top + bounds.bottom) / 2.0f};
		window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, {}, at});
		window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, {}, at});
		look();
	}
};

/// The id of every commit and head the host answers with: none may show.
constexpr const char* commitId = "c0ffee5";

/// What no text may have in it on the Simple face: paths, ids, operations and the names of code.
/// @return Them.
std::vector<std::string> codeWords() {
	return {"/root",     "/program", "/components", "#board", commitId,      ".json",    "moveCard", "revision ",
	        "Revision ", "defn",     "{",           "agent/", "files.write", "revert: ", "+2"};
}

/// What is said of a change that alters what the person has in the app now.
constexpr const char* altersNow = "Changes what is in the app now, such as the items of a list";

/// What is said of a change that touches nothing of the person's.
constexpr const char* dataStays = "Your data stays as it is";

/// What the host lists while one proposal waits, with a part a merge left out, and two changes were applied.
/// @param leftOut The parts left out.
/// @return changes.list's answer.
json listed(json leftOut = json::array()) {
	return {{"selection", {{"proposal", 3}}},
	        {"selectionCount", 1},
	        {"source", nullptr},
	        {"sourceCount", 0},
	        {"previewing", nullptr},
	        {"canAsk", true},
	        {"proposals",
	         {{{"id", 3},
	           {"head", commitId},
	           {"author", "agent/helper"},
	           {"message", "Add a Blocked column"},
	           {"time", "2026-12-26T09:05:00Z"},
	           {"leftOut", std::move(leftOut)}}}},
	        {"closed", json::array()},
	        {"history",
	         {{{"number", 2}, {"id", "c2"}, {"author", "user"}, {"message", "Rename Done"}, {"time", ""}},
	          {{"number", 0}, {"id", "c0"}, {"author", "file"}, {"message", "original"}, {"time", ""}}}}};
}

/// A proposal with every warning there is.
/// @return changes.load's answer.
json risky() {
	return {
	    {"kind", "proposal"},
	    {"proposal", 3},
	    {"author", "agent/helper"},
	    {"message", "Add a Blocked column"},
	    {"head", commitId},
	    {"notation", "json"},
	    {"files", {{{"file", "board.json"}, {"added", 2}, {"removed", 2}, {"before", "{"}, {"after", "}"}}}},
	    {"assets", {{{"name", "pictures/blocked.svg"}}, {{"name", "old.svg"}, {"removed", true}}}},
	    {"run", {{{"note", "Clear the filter"}, {"set", "state.filter"}, {"to", ""}}, {{"set", "state.x"}, {"to", 1}}}},
	    {"behaviour", {"set the action moveCard", "set #board/onDrop"}},
	    {"person",
		 {"brings the asset 'pictures/blocked.svg' (image/svg+xml, 1 KiB)", "removes the asset 'old.svg'",
		  "runs 2 steps once when it is accepted", "uses files.write"}},
	    {"conflicts", {{{"path", "/root/children/0"}, {"reason", "changed since"}}}},
	    {"impact",
		 {{"view", 3},
		  {"logic", 1},
		  {"model", json::array()},
		  {"data", "destructive: 12 records change, 5 archived (restorable)"},
		  {"state", 0}}}};
}

/// An applied change, as the host describes it.
/// @return changes.load's answer.
json applied() {
	return {
	    {"kind", "commit"},
	    {"commit", commitId},
	    {"revision", 3},
	    {"author", "user"},
	    {"message", "Make the cards larger"},
	    {"head", commitId},
	    {"notation", "json"},
	    {"files", {{{"file", "board.json"}, {"added", 1}, {"removed", 1}}, {{"file", "live state"}, {"state", true}}}},
	    {"assets", json::array()},
	    {"impact", {{"view", 1}, {"logic", 1}, {"model", json::array()}, {"data", "none"}, {"state", 1}}}};
}

/// What undoing it takes when two later changes were built on it.
/// @return changes.undoPlan's answer.
json conflictingPlan() {
	return {{"of", {{"number", 3}, {"id", commitId}, {"message", "Make the cards larger"}}},
	        {"head", "c5"},
	        {"outcome", "choose"},
	        {"blocked", ""},
	        {"untouched", 1},
	        {"later",
	         {{{"number", 4},
	           {"id", "c4"},
	           {"author", "user"},
	           {"message", "Show who owns a card"},
	           {"parts", {"/components/card/node/children"}}},
	          {{"number", 5},
	           {"id", "c5"},
	           {"author", "agent/helper"},
	           {"message", "Colour the cards that are late"},
	           {"parts", {"/components/card/node/width"}}}}},
	        {"laterMore", 0},
	        {"state", {{"undone", json::array()}, {"kept", {"/state/cards"}}}},
	        {"warnings",
	         {"the feature 'wordCount' would be left out: features.wordCount.requires.points: nothing gives it",
	          "it ran 2 steps once when it landed: those are not undone"}}};
}

/// The answers of a host whose person sees changes in words.
/// @param list changes.list's.
/// @param load changes.load's.
/// @return Them.
std::map<std::string, json> simply(json list, json load) {
	return {
	    {"assistant.view", {{"view", "simple"}}}, {"changes.list", std::move(list)}, {"changes.load", std::move(load)}};
}

} // namespace

TEST_CASE("changes in words: a proposal shows every warning, and no path, id or operation") {
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		Changes changes(notation, simply(listed(), risky()));
		CHECK(changes.says("Add a Blocked column"));
		CHECK(changes.says("Changes how 3 parts look"));
		CHECK(changes.says("Changes what the app does, in 2 places"));
		CHECK(changes.says("Brings 1 file into the app: blocked.svg"));
		CHECK(changes.says("Removes 1 file from the app: old.svg"));
		CHECK(changes.says("When you accept, it also does this, once: Clear the filter"));
		CHECK(changes.says("When you accept, it also does something once, without saying what"));
		CHECK(changes.says(
		    "Removes or changes data you have: 12 records change, 5 are put away, and you can get them back"));
		CHECK(changes.says(
		    "Only you can accept this: it changes the app's files or shows a new one, it does something once "
		    "when accepted, and it uses something outside the app"));
		CHECK(
		    changes.says("It clashes with changes made since, so it can't be accepted yet. Ask the assistant to update "
			             "it."));
		CHECK(changes.screen.find("changesAccept") == nullptr); // as with its files
		CHECK(changes.screen.find("changesReject") != nullptr);
		CHECK(changes.screen.find("changesPreview") != nullptr);
		CHECK(changes.screen.find("changesBody") == nullptr);
		CHECK(changes.mentions({"From helper · Dec 26"}).has_value());
		const std::optional<std::string> leaked = changes.mentions(codeWords());
		CHECK_MESSAGE(!leaked, *leaked);
	}
}

TEST_CASE("changes in words: what happens to the records is said, in the danger colour when some are lost") {
	const std::vector<std::pair<std::string, std::string>> effects = {
	    {"none", "Your data stays as it is"},
	    {"migrates 312 records", "Updates 312 of your records to fit"},
	    {"migrates the records", "Updates your records to fit"},
	    {"destructive", "Removes or changes data you have"},
	    {"destructive: 1 records change, 1 archived (restorable)",
		 "Removes or changes data you have: 1 record changes, 1 is put away, and you can get it back"},
	    {"refused: id 17: songs[17].duration: expected an integer",
		 "It doesn't fit the data you have now, so it can't be accepted as it is. Ask the assistant to change it."},
	    {"destructive: 3 records change, 0 archived (restorable); refused: songs: no",
		 "Removes or changes data you have: 3 records change, none is put away"},
	    {"destructive: 3 records change, 0 archived (restorable); refused: songs: no",
		 "It doesn't fit the data you have now, so it can't be accepted as it is. Ask the assistant to change it."}};
	for(const std::string notation : {"json", "lisp"})
		for(const auto& [effect, sentence] : effects) {
			CAPTURE(notation);
			CAPTURE(effect);
			json change = applied();
			change["impact"]["data"] = effect;
			change["impact"]["state"] = 0;
			change["run"] = json::array();
			Changes changes(notation, simply(listed(), change));
			CHECK_MESSAGE(changes.says(sentence), changes.mentions({"data", "records"}).value_or("nothing"));
		}
}

TEST_CASE("changes in words: the person's data is said to stay only when what is in the app now does too") {
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		json change = applied();
		const Changes changes(notation, simply(listed(), change));
		CHECK(changes.says(altersNow));
		CHECK_FALSE(changes.says(dataStays));
		CHECK_FALSE(changes.mentions({"what the app does"})); // the logic counts the same item

		change["impact"].erase("state"); // a host that can't tell: neither is said
		const Changes unknown(notation, simply(listed(), change));
		CHECK_FALSE(unknown.says(altersNow));
		CHECK_FALSE(unknown.says(dataStays));

		change["impact"]["state"] = 0; // nor of a step run once, which could change either, or a commit's, not known
		for(const json& run : {json(nullptr), json::array({json{{"set", "state.cards"}, {"to", json::array()}}})}) {
			change["run"] = run;
			CHECK_FALSE(Changes(notation, simply(listed(), change)).says(dataStays));
		}
		change["run"] = json::array();
		CHECK(Changes(notation, simply(listed(), change)).says(dataStays));
	}
}

TEST_CASE("changes in words: a waiting proposal that takes an item out of the app says so, in JSON and in a program") {
	const TemporaryFolder folder;
	const std::filesystem::path document = folder.path() / "app.screen.json";
	const std::filesystem::path program = folder.path() / "app.screen.lisp";
	std::ofstream(document) << R"json({ "format": "affrescoui-screen", "version": 2,
		"permissions": { "reviewers": ["studio"], "ask": ["agent"] },
		"state": { "cards": [{ "id": 1 }, { "id": 2 }] },
		"root": { "id": "root", "children": [{ "id": "title", "type": "label", "text": "Cards", "textColor": "#111111" }] } })json";
	std::ofstream(program) << R"lisp((defstate cards [{:id 1} {:id 2}] "The cards.")
(defn ink "The title's colour." [] "#111111")
(defscreen main :permissions {:ask ["agent"] :reviewers ["studio"]}
  (column#root (label#title :text "Cards" :textColor ~(ink))))
)lisp";
	struct Case {
		std::filesystem::path app; ///< The app.
		json patch;                ///< What is proposed.
		bool alters;               ///< Whether it alters what is in the app now.
	};
	const auto replacing = [](const char* path, const char* value) {
		return json::array({{{"op", "replace"}, {"path", path}, {"value", value}}});
	};
	const json removed = json::array({{{"op", "remove"}, {"path", "/state/cards/0"}}});
	const std::vector<Case> cases = {
	    {document, removed, true},
	    {document, replacing("/root/children/0/textColor", "#222222"), false},
	    {program, removed, true},
	    {program, replacing("/program/app.screen.lisp/state.cards", R"((defstate cards [{:id 1}] "The cards."))"),
		 true},
	    {program, replacing("/program/app.screen.lisp/ink", R"((defn ink "The title's colour." [] "#222222"))"),
		 false}};
	for(const Case& one : cases) {
		CAPTURE(one.patch.dump());
		affresco::Screen app =
		    affresco::Screen::fromFile(one.app, folder.path() / "data", affresco::Screen::History::InMemory);
		const affresco::RevisionResult result = app.versions().submit({{"author", "agent"}, {"patch", one.patch}});
		CAPTURE(result.error);
		REQUIRE(result.proposal > 0);
		for(const std::string notation : {"json", "lisp"}) {
			CAPTURE(notation);
			const Changes changes(notation, simply(listed(), app.fileChanges({{"proposal", result.proposal}})));
			CHECK(changes.says(altersNow) == one.alters);
			CHECK(changes.says(dataStays) != one.alters);
		}
	}
}

TEST_CASE("changes in words: an undo that meets later changes is chosen in words, and its warnings stay") {
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		std::map<std::string, json> answers = simply(listed(), applied());
		answers["changes.undoPlan"] = conflictingPlan();
		Changes changes(notation, answers);
		CHECK(changes.says("Changes what is in the app now, such as the items of a list"));
		CHECK(changes.says("Later changes were built on this one. Choose what becomes of them."));
		CHECK(changes.says("Show who owns a card"));
		CHECK(changes.says("Colour the cards that are late"));
		CHECK(changes.says("By you"));
		CHECK(changes.says("1 later change stays as it is"));
		CHECK(changes.says("Data changed since stays as it is"));
		CHECK(changes.says("1 other part of the app may stop working"));
		CHECK(changes.says("What it ran once when it was accepted is not undone"));
		CHECK(changes.says("Ask the assistant to undo it"));
		const std::optional<std::string> leaked = changes.mentions(codeWords());
		CHECK_MESSAGE(!leaked, *leaked);
		changes.click("changesUndoDropping");
		REQUIRE(changes.asked.size() == 1);
		CHECK(changes.asked[0] == json{{"commit", commitId}, {"drop", "all"}, {"head", "c5"}});

		answers["changes.undoPlan"]["outcome"] = "blocked";
		answers["changes.undoPlan"]["blocked"] = "revert: /root/children/0 is gone";
		Changes blocked(notation, answers);
		CHECK(blocked.says("This change can't be undone on its own."));
		CHECK(blocked.screen.find("changesAskUndo") != nullptr);
		CHECK_FALSE(blocked.mentions(codeWords()));
	}
}

TEST_CASE("changes in words: who made a change and an undo's title carry no channel, number or id") {
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		json list = listed();
		list["history"] = {
		    {{"number", 5}, {"id", "c5"}, {"author", "user"}, {"message", "Revert \"Restore revision 1 (c0ffee5)\""}},
		    {{"number", 4}, {"id", "c4"}, {"author", "user"}, {"message", "Restore revision 1 (c0ffee5)"}},
		    {{"number", 3},
			 {"id", "c3"},
			 {"author", "app"},
			 {"message", R"(Revert "Say "hi"" (with what revision 2 built on it))"}},
		    {{"number", 2}, {"id", "c2"}, {"author", "agent"}, {"message", "Say \"hi\""}},
		    {{"number", 1}, {"id", "c1"}, {"author", "plugin:dark"}, {"message", "A dark theme"}},
		    {{"number", 0}, {"id", "c0"}, {"author", "file"}, {"message", "original"}}};
		const Changes changes(notation, simply(list, applied()));
		CHECK(changes.says("Undone: An earlier version, brought back"));
		CHECK(changes.says("An earlier version, brought back"));
		CHECK(changes.says("Undone: Say \"hi\""));
		CHECK(changes.says("Say \"hi\""));
		CHECK(changes.says("By the app itself"));
		CHECK(changes.says("From the assistant"));
		CHECK(changes.says("From dark"));
		CHECK(changes.says("The app as it first opened"));
		CHECK(changes.says("Before any change"));
		const std::optional<std::string> leaked = changes.mentions(codeWords());
		CHECK_MESSAGE(!leaked, *leaked);
	}
}

TEST_CASE("changes in words: a part changed on both sides is settled without its path") {
	const json parts = {{{"path", "/root/children/0/text"}, {"mine", "Late"}, {"theirs", "Overdue"}},
	                    {{"path", "/program/app.lisp/count"}, {"mine", "(defn count [] 3)"}, {"theirs", "(none)"}}};
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		json change = risky();
		change["conflicts"] = json::array();
		Changes changes(notation, simply(listed(parts), change));
		CHECK(changes.says("Changed on both sides"));
		CHECK(changes.says("Part 1 of 2"));
		CHECK(changes.says("Yours: Late. Theirs: Overdue."));
		CHECK(
		    changes.says("Its two versions can only be read as code. If you use theirs, preview the change before you "
			             "accept it."));
		const std::optional<std::string> leaked = changes.mentions(codeWords());
		CHECK_MESSAGE(!leaked, *leaked);
		changes.click("changesUseTheirs0");
		REQUIRE(changes.asked.size() == 1);
		CHECK(changes.asked[0] == json{{"proposal", 3}, {"path", "/root/children/0/text"}, {"take", "theirs"}});
	}
}

TEST_CASE("changes in words: what went wrong is said in words, and a source asked for shows the change instead") {
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		std::map<std::string, json> answers = simply(listed(), applied());
		answers["changes.undo"] = {{"error", "revert: permission denied: #board"}};
		Changes changes(notation, answers);
		changes.click("changesUndo");
		CHECK(changes.says("That could not be done, and nothing was changed."));
		CHECK_FALSE(changes.mentions(codeWords()));
		changes.answers["changes.undo"] = {{"error", "nothing to undo here"}}; // readable as it is
		changes.click("changesUndo");
		CHECK(changes.says("nothing to undo here"));

		changes.answers["changes.list"]["source"] = {{"source", "#board"}};
		changes.answers["changes.list"]["sourceCount"] = 1;
		changes.answers["changes.source"] = {
		    {"text", "(defview board"}, {"file", "board.lisp"}, {"address", "/a/b"}, {"notation", "lisp"}};
		changes.look();
		CHECK(changes.state()["source"].is_null());
		CHECK(changes.says("Make the cards larger"));

		changes.answers["assistant.view"] = {{"view", "advanced"}}; // the person switched, in the assistant say
		changes.answers["changes.list"]["sourceCount"] = 2;
		changes.look();
		CHECK(changes.screen.find("changesSource") != nullptr);
		changes.answers["assistant.view"] = {{"view", "simple"}};
		changes.look();
		CHECK(changes.screen.find("changesSource") == nullptr);
		CHECK(changes.says("What it affects"));
	}
}

TEST_CASE("changes in words: the lines are seen, and fit the window, one under the other") {
	for(const std::string notation : {"json", "lisp"})
		for(const int width : {1120, 760}) { // as it opens, and as narrow as it gets
			CAPTURE(notation);
			CAPTURE(width);
			Changes changes(notation, simply(listed(), risky()));
			changes.window->setSize(width, 740);
			changes.window->render();
			const affresco::Panel* list = changes.screen.find("changesAffected");
			REQUIRE(list != nullptr);
			float below = list->bounds().top;
			for(int line = 0; line < 7; ++line) {
				CAPTURE(line);
				const affresco::Panel* row = changes.screen.find("changesAffected" + std::to_string(line));
				REQUIRE(row != nullptr);
				CHECK(row->bounds().top >= below);
				CHECK(row->bounds().right <= list->bounds().right);
				const affresco::Panel& text = *row->children().back();
				CHECK(text.bounds().bottom <= row->bounds().bottom);
				CHECK(text.bounds().right <= row->bounds().right);
				CHECK(text.bounds().height() >= 14.0f); // a line's height at least: a label of none shows nothing
				CHECK(text.bounds().width() >= 60.0f);
				below = row->bounds().bottom;
			}
		}
}

TEST_CASE("changes in words: both notations say the same, in every language, with files or in words") {
	std::map<std::string, json> undo = simply(listed(), applied());
	undo["changes.undoPlan"] = conflictingPlan();
	for(const char* language : {"en", "es", "fr"})
		for(const std::map<std::string, json>& answers :
		    {simply(listed({{{"path", "/a"}, {"mine", "1"}, {"theirs", "(b)"}}}), risky()), undo})
			for(const char* view : {"simple", "advanced"}) {
				CAPTURE(language);
				CAPTURE(view);
				std::map<std::string, json> given = answers;
				given["assistant.view"] = {{"view", view}};
				const std::vector<std::string> said = Changes("json", given, language).texts();
				CHECK(said.size() > 10);
				CHECK(said == Changes("lisp", given, language).texts());
			}
}
