/// @file
/// The assistant add-on's Simple view (examples/shared/addons/assistant), in both notations, through the rendering
/// check's screens that include it: a change is said in words, with every warning and none of its code; the header's
/// button shows the code, for this app or, where the host keeps the choice, for every one; what is typed in the field
/// is a request, never evaluated; a change that is in the app can be undone from its card and from the history, or,
/// when later ones were built on it, by asking the assistant; and a request says which view its answer is read in.

#include "AgentHarness.hpp"
#include "Headless.hpp"
#include "Helpers.hpp"

#include <affresco/affresco.hpp>
#include <affresco/intelligence/Intelligence.hpp>
#include <affresco/intelligence/Settings.hpp>
#include <affresco/render/Label.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
namespace intelligence = affresco::intelligence;

namespace {

/// The rendering check's screens that include the add-on: its JSON version, then its Lisp one.
/// @return Their file names, in tests/render/screens.
std::vector<std::string> bothNotations() { return {"assistant.screen.json", "assistant-lisp.screen.lisp"}; }

/// A screen that includes the add-on in a headless window, with an agent connected, the panel open and the Simple view.
struct App {
	/// What a test does to the screen before it is built: registers a host's native functions, say.
	using Prepare = std::function<void(affresco::Screen&)>;

	affresco::test::MemoryChannel agent; ///< An agent connected in the process; it outlives the screen.
	/// The folder of its "persist" state, unique to this instance.
	std::filesystem::path data = affresco::test::uniqueTemporaryPath("affrescoui-assistant-simple");
	bool lisp = false;                        ///< Whether it is the Lisp version.
	ManualClock clock;                        ///< The window's time.
	std::unique_ptr<affresco::Window> window; ///< The window.
	std::unique_ptr<affresco::Screen> screen; ///< The screen.

	/// Loads and builds the screen, connects the agent, opens the panel, and chooses the Simple view.
	/// @param file The screen's file name, in tests/render/screens.
	/// @param prepare What to do to the screen before it is built, if anything.
	explicit App(const std::string& file, const Prepare& prepare = {})
	    : lisp(file.ends_with(".lisp")), window(createHeadlessWindow(800, 700, clock)) {
		std::filesystem::create_directories(data);
		screen = std::make_unique<affresco::Screen>(affresco::Screen::fromFile(
		    std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / ".." / "tests" / "render" / "screens" / file, data,
		    affresco::Screen::History::InMemory));
		if(prepare) prepare(*screen);
		screen->build(*window);
		window->render();
		screen->connect(agent, "agent");
		run("test.simple"); // the page opens in the Advanced view
		run("assistant.open");
	}
	App(const App&) = delete;
	App& operator=(const App&) = delete;
	/// Closes the screen, then removes its folder.
	~App() {
		screen.reset();
		std::error_code ignored;
		std::filesystem::remove_all(data, ignored);
	}

	/// Runs a document action, as a host would: no press of the person's. Its deferred steps finish.
	/// @param name The action.
	void run(const std::string& name) {
		screen->runAction(name, window->root(), "{}");
		settle();
	}

	/// Renders frames a quarter of a second apart, so animations and deferred steps finish.
	void settle() {
		for(int frame = 0; frame < 4; ++frame) {
			clock.advance(250.0);
			window->render();
		}
	}

	/// An agent proposes another title for the page.
	/// @param title The title, and the proposal's message.
	/// @return The proposal's id.
	int propose(const std::string& title) {
		const affresco::RevisionResult proposed = submit(title, "agent");
		REQUIRE_MESSAGE(proposed.status == affresco::RevisionStatus::Proposed, proposed.error);
		settle();
		return proposed.proposal;
	}

	/// A change of the page's title lands on main at once, as the person's.
	/// @param title The title, and the commit's message.
	/// @return The commit's number.
	int commit(const std::string& title) {
		screen->setMode(affresco::Mode::AcceptEdits);
		const affresco::RevisionResult applied = submit(title, "studio");
		REQUIRE_MESSAGE(applied.status == affresco::RevisionStatus::Applied, applied.error);
		screen->setMode(affresco::Mode::Default);
		settle();
		return applied.revision;
	}

	/// Sets values of the document or of its live state on main at once, as the person's change.
	/// @param values The values by path.
	void put(const json& values) {
		screen->setMode(affresco::Mode::AcceptEdits);
		const affresco::RevisionResult applied =
		    screen->submitRevision(json{{"author", "studio"}, {"message", "Values"}, {"set", values}}.dump());
		REQUIRE_MESSAGE(applied.status == affresco::RevisionStatus::Applied, applied.error);
		screen->setMode(affresco::Mode::Default);
		settle();
	}

	/// Submits another title for the page.
	/// @param title The title, and the message.
	/// @param author Who it is from.
	/// @return What became of it.
	[[nodiscard]] affresco::RevisionResult submit(const std::string& title, const std::string& author) const {
		const json set = lisp ? json{{"/program/assistant-lisp.screen.lisp/page-title",
		                              R"((defn page-title "The page's title." [] ")" + title + R"("))"}}
		                      : json{{"#pageTitle/text", title}};
		return screen->submitRevision(json{{"author", author}, {"message", title}, {"set", set}}.dump());
	}

	/// The person asks, and the agent's reply brings a proposal's card.
	/// @param title The proposal's title.
	/// @return The proposal's id.
	int converse(const std::string& title) {
		type("Rename the page");
		press(affresco::Key::Enter);
		const int proposal = propose(title);
		agent.receive(json{{"type", "reply"}, {"request", requests().back()["id"]}, {"text", "It waits."}}.dump());
		settle();
		return proposal;
	}

	/// The id of a proposal's card that a message brought.
	/// @param proposal The proposal.
	/// @return The node's id.
	[[nodiscard]] std::string card(int proposal) const {
		return (lisp ? "assistantCard" : "assistantSimple") + std::to_string(proposal);
	}

	/// The id of the simulated proposal's card, which no message brought (test.warnings).
	/// @return The node's id.
	[[nodiscard]] const char* warned() const { return lisp ? "assistantWaiting9" : "assistantSimpleWaitingp9"; }

	/// Finds a panel by its accessible label.
	/// @param in Where to look (it and its descendants), or nullptr.
	/// @param label The label.
	/// @return The first found, depth first, or nullptr.
	[[nodiscard]] static const affresco::Panel* labelled(const affresco::Panel* in, const std::string& label) {
		if(in == nullptr || in->accessibleLabel() == label) return in;
		for(const std::unique_ptr<affresco::Panel>& child : in->children())
			if(const affresco::Panel* found = labelled(child.get(), label)) return found;
		return nullptr;
	}

	/// Clicks a panel at its middle.
	/// @param panel The panel.
	void click(const affresco::Panel* panel) {
		REQUIRE(panel != nullptr);
		const affresco::Rect& bounds = panel->bounds();
		const affresco::Vec2 at{(bounds.left + bounds.right) / 2.0f, (bounds.top + bounds.bottom) / 2.0f};
		window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, {}, at});
		window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, {}, at});
		settle();
	}

	/// The texts of the labels in a panel and its descendants, one a line, depth first.
	/// @param in The panel, or nullptr.
	/// @return Them.
	[[nodiscard]] static std::string words(const affresco::Panel* in) {
		if(in == nullptr) return {};
		std::string all;
		if(const auto* label = dynamic_cast<const affresco::Label*>(in)) all += label->text() + "\n";
		for(const std::unique_ptr<affresco::Panel>& child : in->children()) all += words(child.get());
		return all;
	}

	/// The texts of the labels in the panel with an id, one a line.
	/// @param id The id.
	/// @return Them.
	[[nodiscard]] std::string words(const std::string& id) const {
		const affresco::Panel* panel = screen->find(id);
		REQUIRE_MESSAGE(panel != nullptr, id);
		return words(panel);
	}

	/// Types characters into the focused field, as the person's keys do.
	/// @param text The characters (ASCII).
	void type(const std::string& text) const {
		for(const char c : text) window->routeChar({static_cast<char32_t>(c)});
		window->render();
	}

	/// Presses and releases a key, then lets what it started finish.
	/// @param key The key.
	void press(affresco::Key key) {
		window->routeKey({key, 0, affresco::Action::Press, {}});
		window->routeKey({key, 0, affresco::Action::Release, {}});
		settle();
	}

	/// The add-on's state.
	/// @return state.assistant.
	[[nodiscard]] json assistant() const { return json::parse(screen->stateJson())["assistant"]; }

	/// The requests the agent was sent.
	/// @return Them, oldest first.
	[[nodiscard]] std::vector<json> requests() const {
		std::vector<json> found;
		for(const json& message : agent.sent)
			if(message.value("type", "") == "request") found.push_back(message);
		return found;
	}
};

/// Checks that a text shows no code of a change: none of what the simulated proposal's lines name.
/// @param text The text.
void checkNoCode(const std::string& text) {
	for(const std::string& code :
	    std::vector<std::string>{"/", "#", "{", "address2", "saveOne", "saveCustomer", "maps.lookup", "customers",
	                             "Review changes", "Show all", "elements"})
		CHECK_MESSAGE(!text.contains(code), code << " in " << text);
}

/// A change an agent proposes, and what its Simple card says of what the person has.
struct NowCase {
	std::string what;     ///< What it does, for a failure's message.
	json revision;        ///< The revision: its "set", "remove" or "patch".
	bool changes = false; ///< Whether it changes what is in the app now, else the data stays as it is.
};

/// What a card says of who may accept the simulated change (test.warnings).
constexpr const char* onlyTheyMayAccept = "Only you can accept this: it changes the app's files or shows a new one, it "
                                          "does something once when accepted, and "
                                          "it uses something outside the app";

} // namespace

TEST_CASE("assistant simple: a card says every warning of a change in words, and none of its code") {
	for(const std::string& file : bothNotations()) {
		CAPTURE(file);
		App app(file);
		app.run("test.warnings");
		const std::string card = app.words(app.warned());
		CAPTURE(card);
		for(const char* line :
		    {"Keep one address for each customer", "From the assistant", "Waiting", "Changes how 2 parts look",
		     "Changes what the app does, in 1 place",
		     "Removes or changes data you have: 12 records change, 3 are put away, and you can get them back",
		     "It clashes with changes made since", "Brings 1 file into the app: map-pin.svg",
		     "Removes 1 file from the app: old-map.png",
		     "When you accept, it also does this, once: Fills in the city from the postcode",
		     "When you accept, it also does something once, without saying what",
		     "Leaves 1 part as it is now: it changed", onlyTheyMayAccept, "Preview", "Reject"})
			CHECK_MESSAGE(card.contains(line), line);
		CHECK_FALSE(card.contains("Accept")); // it clashes: it can't be accepted yet
		checkNoCode(card);

		app.click(app.screen->find("assistantViewButton")); // Advanced: its code, as ever
		CHECK(app.assistant()["view"] == "advanced");
		const std::string advanced = app.words(app.lisp ? "assistantWaiting9" : "assistantWaitingp9");
		CHECK(advanced.contains("address2"));
		CHECK_FALSE(advanced.contains("Your data"));
	}
}

TEST_CASE("assistant simple: a change of what is in the app now says so, and never that the data stays as it is") {
	const std::string program = "/program/assistant-lisp.screen.lisp/";
	for(const std::string& file : bothNotations()) {
		CAPTURE(file);
		const bool lisp = file.ends_with(".lisp");
		std::vector<NowCase> cases{
		    {"an item removed", {{"remove", {"/state/items/0"}}}, true},
		    {"a list removed", {{"remove", {"/state/items"}}}, true},
		    {"a list replaced", {{"set", {{"/state/items", json::array({"One"})}}}}, true},
		    {"a state entry added", {{"patch", {{{"op", "add"}, {"path", "/state/more"}, {"value", 1}}}}}, false}};
		if(lisp) {
			cases.push_back(
			    {"a color", {{"set", {{program + "styles.calm", "(defstyle calm {:color \"#336699\"})"}}}}});
			cases.push_back({"a state key's item removed",
			                 {{"set", {{program + "state.seeds", "(defstate seeds [\"One\"])"}}}},
			                 true});
			cases.push_back({"a state key removed", {{"remove", {program + "state.seeds"}}}, true});
			cases.push_back({"a state key added", {{"set", {{program + "state.more", "(defstate more [1])"}}}}});
		} else {
			cases.push_back({"a color", {{"set", {{"#pageTitle/textColor", "#336699"}}}}});
		}
		for(NowCase& each : cases) {
			CAPTURE(each.what);
			App app(file);
			json seeds{{"/state/items", json::array({"One", "Two"})}};
			if(lisp) seeds[program + "state.seeds"] = R"((defstate seeds ["One" "Two"]))";
			app.put(seeds);

			each.revision["author"] = "agent";
			each.revision["message"] = "A change";
			const affresco::RevisionResult proposed = app.screen->submitRevision(each.revision.dump());
			REQUIRE_MESSAGE(proposed.status == affresco::RevisionStatus::Proposed, proposed.error);
			app.settle();
			const std::string id = std::to_string(proposed.proposal);
			const std::string card = app.words((lisp ? "assistantWaiting" : "assistantSimpleWaiting") + id);
			CAPTURE(card);
			CHECK(card.contains("Changes what is in the app now, such as the items of a list") == each.changes);
			CHECK(card.contains("Your data stays as it is") != each.changes);
			checkNoCode(card);
		}
	}
}

TEST_CASE("assistant simple: a decided card keeps what it said of what is in the app; one without it says neither") {
	for(const std::string& file : bothNotations()) {
		CAPTURE(file);
		App app(file);
		app.put({{"/state/kept", "Milk"}});
		app.run("assistant.open"); // the focus on the field
		app.type("Clear the note");
		app.press(affresco::Key::Enter);
		const affresco::RevisionResult proposed = app.screen->submitRevision(
		    json{{"author", "agent"}, {"message", "Clear the note"}, {"remove", {"/state/kept"}}}.dump());
		REQUIRE_MESSAGE(proposed.status == affresco::RevisionStatus::Proposed, proposed.error);
		app.settle();
		app.agent.receive(
		    json{{"type", "reply"}, {"request", app.requests().back()["id"]}, {"text", "It waits."}}.dump());
		app.settle();
		const std::string card = app.card(proposed.proposal);
		app.click(App::labelled(app.screen->find(card), "Accept"));
		for(int second = 0; second < 7; ++second) app.settle();
		CHECK(app.words(card).contains("Accepted"));
		CHECK(app.words(card).contains("Changes what is in the app now"));
		CHECK_FALSE(app.words(card).contains("Your data stays as it is"));

		// As one kept before cards said it
		json messages = app.assistant()["messages"];
		for(json& message : messages)
			if(message.contains("facts")) message["facts"].erase("now");
		app.put({{"/state/assistant/messages", messages}});
		CHECK(app.words(card).contains("Accepted"));
		CHECK_FALSE(app.words(card).contains("in the app now"));
		CHECK_FALSE(app.words(card).contains("Your data stays as it is"));
	}
}

TEST_CASE("assistant simple: a card keeps what it said once decided, and Undo undoes it") {
	for(const std::string& file : bothNotations()) {
		CAPTURE(file);
		App app(file);
		const int proposal = app.converse("Tasks");
		const std::string id = std::to_string(proposal);
		const auto says = [&](const std::string& line) {
			const std::string card = app.words(app.card(proposal));
			CHECK_MESSAGE(card.contains(line), line << " in " << card);
			checkNoCode(card);
		};
		says("Changes how 1 part looks");
		says("Your data stays as it is");
		app.click(App::labelled(app.screen->find(app.card(proposal)), "Preview"));
		says("Previewing");
		CHECK(app.screen->previewedProposal() == proposal);
		app.click(App::labelled(app.screen->find(app.card(proposal)), "Stop preview"));
		says("Waiting");
		CHECK_FALSE(app.screen->previewedProposal().has_value());
		app.click(App::labelled(app.screen->find(app.card(proposal)), "Accept"));
		says("Accepted");
		CHECK(app.screen->proposals().empty());
		for(int second = 0; second < 7; ++second) app.settle(); // the word on what was decided fades
		says("Changes how 1 part looks");
		says("Your data stays as it is");

		const int before = app.screen->revision();
		app.click(app.screen->find((app.lisp ? "assistantLinkp" : "assistantUndo") + id));
		app.settle();
		CHECK(app.screen->revision() == before + 1);
		CHECK(app.assistant()["decided"][id] == "undone");
		says("Undone");
		CHECK(app.assistant()["undoStuck"].is_null());
	}
}

TEST_CASE("assistant simple: in the Advanced view too, a second press of a card's Preview ends it") {
	for(const std::string& file : bothNotations()) {
		CAPTURE(file);
		App app(file);
		const int proposal = app.converse("Tasks");
		app.click(app.screen->find("assistantViewButton"));
		app.click(App::labelled(app.screen->find("assistantCard" + std::to_string(proposal)), "Preview"));
		CHECK(app.screen->previewedProposal() == proposal);
		const affresco::Panel* card = app.screen->find("assistantCard" + std::to_string(proposal));
		const affresco::Panel* stop = App::labelled(card, "Stop preview");
		app.click(stop != nullptr ? stop : App::labelled(card, "Preview"));
		CHECK_FALSE(app.screen->previewedProposal().has_value());
	}
}

TEST_CASE("assistant simple: Undo of a change that later ones were built on says so, and asks the assistant") {
	for(const std::string& file : bothNotations()) {
		CAPTURE(file);
		App app(file);
		const int proposal = app.converse("Tasks");
		const std::string id = std::to_string(proposal);
		app.click(App::labelled(app.screen->find(app.card(proposal)), "Accept"));
		for(int second = 0; second < 7; ++second) app.settle();
		app.commit("Later title");
		const int before = app.screen->revision();
		app.click(app.screen->find((app.lisp ? "assistantLinkp" : "assistantUndo") + id));
		app.settle();
		CHECK(app.screen->revision() == before); // nothing is undone by half
		CHECK(app.words(app.card(proposal))
		          .contains(app.lisp ? "Later changes were built on this one" : "can't be undone with a click"));
		app.click(App::labelled(app.screen->find(app.card(proposal)), "Ask the assistant to undo it"));
		const json asked = app.requests().back();
		CHECK(asked["text"].get<std::string>().starts_with("Undo the change \"Tasks\" of "));
		CHECK(app.assistant()["undoStuck"].is_null());
	}
}

TEST_CASE("assistant simple: the history has no code, and Undo on the changes that are in the app") {
	App app("assistant-lisp.screen.lisp");
	app.commit("First title");
	const int rejected = app.converse("Rejected title");
	app.click(App::labelled(app.screen->find(app.card(rejected)), "Reject"));
	app.commit("Second title");
	app.click(app.screen->find("assistantReviewsButton"));
	const std::string timeline = app.words("assistantTimeline");
	CAPTURE(timeline);
	CHECK(timeline.contains("Changed · studio"));
	CHECK(timeline.contains("Rejected · the assistant"));
	CHECK_FALSE(timeline.contains("Applied"));
	checkNoCode(app.words("assistantReviews"));
	CHECK(app.screen->find("assistantOpenChanges") == nullptr);
	CHECK(app.screen->find("assistantEntryDiff0") == nullptr);
	CHECK(app.screen->find("assistantEntryUndo1") == nullptr); // the rejected one is not in the app
	CHECK_FALSE(app.screen->find("assistantEntry1")->accessibleDescription().contains('#'));

	const int before = app.screen->revision();
	app.click(app.screen->find("assistantEntryUndo2")); // the first: the second title was built on it
	CHECK(app.screen->revision() == before);
	CHECK(app.words("assistantEntry2").contains("Later changes were built on this one"));
	app.click(app.screen->find("assistantEntryUndo0")); // the second: nothing was
	CHECK(app.screen->revision() == before + 1);
	const std::string after = app.words("assistantTimeline");
	CHECK_MESSAGE(after.starts_with("Second title"), after); // its undo, by the title of what it undid
	CHECK(after.contains("Undone"));
	CHECK(app.screen->find("assistantEntryUndo0") == nullptr); // an undo
	CHECK(app.screen->find("assistantEntryUndo1") == nullptr); // undone already
	app.click(app.screen->find("assistantEntryUndo3"));
	CHECK(app.screen->revision() == before + 2); // the first is free now
}

TEST_CASE("assistant simple: Lisp typed in the field is a request, and nothing is evaluated") {
	for(const std::string& file : bothNotations()) {
		CAPTURE(file);
		App app(file);
		const int before = app.screen->revision();
		app.type("(defn greet [] 1)");
		if(app.lisp) CHECK_FALSE(app.screen->find("assistantFormPreview")->isVisible());
		CHECK(App::labelled(app.screen->find("assistantPanel"), "Evaluate") == nullptr);
		app.press(affresco::Key::Enter);
		REQUIRE(app.requests().size() == 1);
		CHECK(app.requests()[0]["text"] == "(defn greet [] 1)");
		app.type("(+ 1 2)");
		app.run("assistant.send");
		REQUIRE(app.requests().size() == 2);
		CHECK(app.screen->revision() == before);
		const json messages = app.assistant()["messages"];
		CHECK(std::ranges::none_of(messages, [](const json& m) { return m.value("kind", "") == "code"; }));
	}
}

TEST_CASE("assistant simple: a request says which view its answer is read in") {
	for(const std::string& file : bothNotations()) {
		CAPTURE(file);
		App app(file);
		app.type("One");
		app.press(affresco::Key::Enter);
		CHECK(app.requests().back()["options"]["view"] == "simple");
		app.click(app.screen->find("assistantViewButton"));
		app.run("assistant.open"); // the focus back on the field
		app.type("Two");
		app.press(affresco::Key::Enter);
		CHECK(app.requests().back()["options"]["view"] == "advanced");
	}
}

TEST_CASE("assistant simple: without a host's call the header's button chooses this app's view, and keeps it") {
	for(const std::string& file : bothNotations()) {
		CAPTURE(file);
		App app(file);
		CHECK(app.assistant()["viewShared"] == false);
		CHECK(app.screen->find("assistantViewButton")->accessibleLabel() == "Show the code of each change");
		app.click(app.screen->find("assistantViewButton"));
		CHECK(app.assistant()["view"] == "advanced");
		CHECK(app.screen->find("assistantViewButton")->accessibleLabel() == "Hide the code");
		app.click(app.screen->find("assistantViewButton"));
		CHECK(app.assistant()["view"] == "simple");
		app.agent.receive(json{{"type", "reply"}, {"request", "x"}, {"text", "Hi"}, {"view", "advanced"}}.dump());
		app.settle();
		CHECK(app.assistant()["view"] == "simple"); // no reply chooses it
	}
}

TEST_CASE("assistant simple: where the host keeps the view it is every app's, and only the person's press chooses it") {
	for(const std::string& file : bothNotations()) {
		CAPTURE(file);
		const agentharness::DataFolder host;
		const auto kept = [&host](affresco::Screen& screen) { intelligence::registerAssistantView(screen, host.path); };
		App app(file, kept);
		CHECK(app.assistant()["viewShared"] == true);
		app.run("test.choose"); // the add-on's own action, with no press: the host refuses it
		CHECK(app.assistant()["view"] == "simple");
		CHECK_FALSE(intelligence::Settings::load(host.path).view.has_value());

		app.click(app.screen->find("assistantViewButton"));
		CHECK(app.assistant()["view"] == "advanced");
		CHECK(intelligence::Settings::load(host.path).view == intelligence::AssistantView::Advanced);
		for(const std::string& other : bothNotations()) {
			const App second(other, kept); // it opened in the Simple view: the host's choice replaces it
			CHECK(second.assistant()["view"] == "advanced");
		}
	}
}
