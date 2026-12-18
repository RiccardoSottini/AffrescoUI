/// @file
/// The assistant add-on's review history and cards in its Lisp version (examples/shared/addons/assistant), through the
/// rendering check's screen that includes it, with real proposals: a change an agent proposes waits as a card whose
/// changes show one per line, the header's button shows it in the review history, and once the person decides, the
/// history keeps it: an accepted one as the commit that merged it, a rejected one with its title and changes; where
/// the host has a Changes window, each opens there; and a request carries its conversation for the agents.

#include "Headless.hpp"
#include "Helpers.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/Label.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// The rendering check's screen that includes the add-on's Lisp version.
/// @return Its path.
std::filesystem::path screenFile() {
	return std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / ".." / "tests" / "render" / "screens" /
	       "assistant-lisp.screen.lisp";
}

/// The Lisp version's screen in a headless window, the panel open.
struct Reviews {
	/// What a test does to the screen before it is built: registers a host's native functions, say.
	using Prepare = std::function<void(affresco::Screen&)>;

	affresco::test::MemoryChannel agent; ///< An agent connected in the process; it outlives the screen.
	/// The folder of its "persist" state: unique to this process, so parallel runs don't meet.
	std::filesystem::path data = std::filesystem::temp_directory_path() /
#ifdef _WIN32
	                             ("affrescoui-assistant-reviews-" + std::to_string(_getpid()));
#else
	                             ("affrescoui-assistant-reviews-" + std::to_string(getpid()));
#endif
	ManualClock clock;                        ///< The window's time.
	std::unique_ptr<affresco::Window> window; ///< The window.
	std::unique_ptr<affresco::Screen> screen; ///< The screen.

	/// Loads and builds the screen, connects the agent, and opens the panel.
	/// @param prepare What to do to the screen before it is built, if anything.
	explicit Reviews(const Prepare& prepare = {}) : window(createHeadlessWindow(800, 700, clock)) {
		std::filesystem::remove_all(data);
		std::filesystem::create_directories(data);
		screen = std::make_unique<affresco::Screen>(
		    affresco::Screen::fromFile(screenFile(), data, affresco::Screen::History::InMemory));
		if(prepare) prepare(*screen);
		screen->build(*window);
		window->render();
		screen->connect(agent, "agent");
		run("assistant.open");
	}
	Reviews(const Reviews&) = delete;
	Reviews& operator=(const Reviews&) = delete;
	/// Closes the screen, then removes its folder.
	~Reviews() {
		screen.reset();
		std::error_code ignored;
		std::filesystem::remove_all(data, ignored);
	}

	/// Runs a document action, then lets its deferred steps finish.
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

	/// An agent proposes four definitions, the first naming the message (so each proposal changes something), the last
	/// of several lines.
	/// @param message The proposal's message.
	/// @return The proposal's id.
	int propose(const std::string& message) {
		const std::string file = "/program/assistant-lisp.screen.lisp/";
		const json revision = {{"author", "agent/helper"},
		                       {"message", message},
		                       {"set",
		                        {{file + "one", "(def one \"" + message + "\")"},
		                         {file + "two", "(def two 2)"},
		                         {file + "three", "(def three 3)"},
		                         {file + "said", "(defn said\n  \"Says it,\n  on lines.\"\n  [] \"hi\")"}}}};
		const affresco::RevisionResult proposed = screen->submitRevision(revision.dump());
		REQUIRE_MESSAGE(proposed.status == affresco::RevisionStatus::Proposed, proposed.error);
		settle();
		return proposed.proposal;
	}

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

	/// The texts of the labels in a panel and its descendants, depth first.
	/// @param in The panel, or nullptr.
	/// @param found Where they go.
	static void collect(const affresco::Panel* in, std::vector<std::string>& found) {
		if(in == nullptr) return;
		if(const auto* label = dynamic_cast<const affresco::Label*>(in)) found.push_back(label->text());
		for(const std::unique_ptr<affresco::Panel>& child : in->children()) collect(child.get(), found);
	}

	/// The texts of the labels in the panel with an id.
	/// @param id The id.
	/// @return Them.
	[[nodiscard]] std::vector<std::string> texts(const std::string& id) const {
		std::vector<std::string> found;
		collect(screen->find(id), found);
		return found;
	}

	/// The add-on's state.
	/// @return state.assistant.
	[[nodiscard]] json assistant() const { return json::parse(screen->stateJson())["assistant"]; }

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

	/// The requests the agent was sent.
	/// @return Them, oldest first.
	[[nodiscard]] std::vector<json> requests() const {
		std::vector<json> found;
		for(const json& message : agent.sent)
			if(message.value("type", "") == "request") found.push_back(message);
		return found;
	}

	/// A newer commit on main, landed at once.
	/// @param message Its message.
	/// @return Its full id.
	std::string commit(const std::string& message) const {
		screen->setMode(affresco::Mode::AcceptEdits);
		const affresco::RevisionResult applied = screen->submitRevision(json{
		    {"message", message}, {"set", {{"/program/assistant-lisp.screen.lisp/n", "(def n \"" + message + "\")"}}}}
		                                                                    .dump());
		REQUIRE_MESSAGE(applied.status == affresco::RevisionStatus::Applied, applied.error);
		screen->setMode(affresco::Mode::Default);
		return applied.commit;
	}

	/// The head a waiting proposal has now.
	/// @param id The proposal.
	/// @return Its head commit.
	[[nodiscard]] std::string head(int id) const {
		for(const affresco::ProposalInfo& proposal : screen->proposals())
			if(proposal.id == id) return proposal.head;
		FAIL("no such proposal");
		return {};
	}
};

/// A host with a Changes window: changes.available answers true, and changes.open keeps what it was asked to open.
struct ChangesWindow {
	std::vector<json> opened; ///< What changes.open was asked, oldest first.

	/// Registers the two on a screen.
	/// @return What Reviews runs before the screen is built.
	[[nodiscard]] Reviews::Prepare prepare() {
		return [this](affresco::Screen& screen) {
			screen.onCall("changes.available", [](const std::string&) { return std::string("true"); });
			screen.onCall("changes.open", [this](const std::string& text) {
				opened.push_back(json::parse(text));
				return std::string("null");
			});
		};
	}
};

/// Whether a list of texts holds one that contains a part.
/// @param texts The list.
/// @param part The part.
/// @return Whether one does.
bool mentions(const std::vector<std::string>& texts, const std::string& part) {
	return std::ranges::any_of(texts, [&](const std::string& text) { return text.contains(part); });
}

} // namespace

TEST_CASE("assistant reviews: a waiting change's card shows each change on one line, and unfolds them all") {
	Reviews reviews;
	const std::string id = std::to_string(reviews.propose("Count to three"));
	const std::string card = "assistantWaiting" + id;
	REQUIRE(reviews.screen->find(card) != nullptr);
	const std::vector<std::string> texts = reviews.texts(card);
	CHECK(mentions(texts, "Count to three"));
	CHECK(mentions(texts, "Waiting"));
	for(const std::string& text : texts) CHECK_FALSE(text.contains('\n')); // no change runs over the next
	CHECK(reviews.screen->find("assistantChangep" + id + "-2") != nullptr);
	CHECK(reviews.screen->find("assistantChangep" + id + "-3") == nullptr); // three, until unfolded

	CHECK(reviews.screen->find("assistantMorep" + id) != nullptr);

	reviews.click(reviews.screen->find("assistantReviewsButton")); // there, the card is compact, at the top
	CHECK(reviews.assistant()["seenWaiting"] == std::stoi(id));    // its badge pulsed for it
	CHECK(reviews.screen->find("assistantChangew" + id + "-0") == nullptr);
	reviews.click(reviews.screen->find("assistantMorew" + id));
	CHECK(reviews.assistant()["expanded"]["w" + id] == true);
	CHECK_FALSE(reviews.assistant()["expanded"].contains("p" + id));        // the conversation's card stays folded
	CHECK(reviews.screen->find("assistantChangew" + id + "-3") != nullptr); // all four
}

TEST_CASE("assistant reviews: the header's button lists what waits, and keeps what the person decided") {
	Reviews reviews;
	const int accepted = reviews.propose("Count to three");
	const int rejected = reviews.propose("Switch to dark");

	reviews.click(reviews.screen->find("assistantReviewsButton"));
	CHECK(reviews.assistant()["reviews"] == true);
	CHECK(reviews.screen->find("assistantMessages") == nullptr); // in place of the conversation
	REQUIRE(reviews.screen->find("assistantReviewCard" + std::to_string(accepted)) != nullptr);
	REQUIRE(reviews.screen->find("assistantReviewCard" + std::to_string(rejected)) != nullptr);
	CHECK(reviews.screen->find("assistantTimeline") == nullptr); // nothing decided yet

	reviews.click(Reviews::labelled(reviews.screen->find("assistantReviewCard" + std::to_string(accepted)), "Accept"));
	reviews.click(Reviews::labelled(reviews.screen->find("assistantReviewCard" + std::to_string(rejected)), "Reject"));
	CHECK(reviews.screen->proposals().empty());
	const json kept = reviews.assistant()["rejected"];
	REQUIRE(kept.size() == 1);
	CHECK(kept[0]["id"] == rejected);
	CHECK(kept[0]["title"] == "Switch to dark");
	CHECK(kept[0]["lines"].size() == 4);

	const std::vector<std::string> timeline = reviews.texts("assistantTimeline");
	CHECK(mentions(timeline, "Count to three"));
	CHECK(mentions(timeline, "Accepted"));
	CHECK(mentions(timeline, "Switch to dark"));
	CHECK(mentions(timeline, "Rejected"));

	reviews.click(reviews.screen->find("assistantFilter-rejected"));
	CHECK(reviews.assistant()["reviewFilter"] == "rejected");
	CHECK_FALSE(mentions(reviews.texts("assistantTimeline"), "Count to three"));
	reviews.click(reviews.screen->find("assistantEntry0")); // a rejected change unfolds its changes
	CHECK(reviews.assistant()["expanded"]["x" + std::to_string(rejected)] == true);
	CHECK(reviews.screen->find("assistantRejected" + std::to_string(rejected) + "-3") != nullptr);

	reviews.click(reviews.screen->find("assistantReviewsButton"));
	CHECK(reviews.assistant()["reviews"] == false);
	CHECK(reviews.screen->find("assistantMessages") != nullptr); // the conversation again
}

TEST_CASE("assistant reviews: a long proposal says how many changes it keeps, and a rejection outlives many changes") {
	Reviews reviews;
	const std::string file = "/program/assistant-lisp.screen.lisp/";
	json set = json::object();
	for(int d = 0; d < 25; ++d)
		set[file + "d" + std::to_string(d)] = "(def d" + std::to_string(d) + " " + std::to_string(d) + ")";
	const affresco::RevisionResult proposed =
	    reviews.screen->submitRevision(json{{"author", "agent/helper"}, {"message", "Many"}, {"set", set}}.dump());
	REQUIRE_MESSAGE(proposed.status == affresco::RevisionStatus::Proposed, proposed.error);
	reviews.settle();
	const std::string id = std::to_string(proposed.proposal);
	CHECK(mentions(reviews.texts("assistantMorep" + id), "Show 20 of 25 changes"));

	reviews.click(reviews.screen->find("assistantReviewsButton")); // there, the card is compact and its buttons in view
	reviews.click(Reviews::labelled(reviews.screen->find("assistantReviewCard" + id), "Reject"));
	REQUIRE(reviews.assistant()["rejected"].size() == 1);
	reviews.screen->setMode(affresco::Mode::AcceptEdits); // the changes below land at once
	for(int n = 0; n < 55; ++n) {                         // more changes on main than the history keeps
		const affresco::RevisionResult applied = reviews.screen->submitRevision(json{
		    {"message", "Step " + std::to_string(n)},
		    {"set", {{file + "n", "(def n " + std::to_string(n) + ")"}}}}.dump());
		REQUIRE_MESSAGE(applied.status == affresco::RevisionStatus::Applied, applied.error);
	}
	reviews.settle();
	reviews.click(reviews.screen->find("assistantFilter-rejected"));
	CHECK(mentions(reviews.texts("assistantTimeline"), "Many"));
	CHECK(reviews.screen->find("assistantReviewsEmpty") == nullptr);
}

TEST_CASE("assistant reviews: Open diff opens a commit in the Changes window, and without it no row is a button") {
	ChangesWindow host;
	Reviews reviews(host.prepare());
	REQUIRE(reviews.assistant()["canReview"] == true);
	const std::string id = reviews.commit("Count to three");
	reviews.click(reviews.screen->find("assistantReviewsButton"));
	REQUIRE(reviews.screen->find("assistantOpenChanges") != nullptr);
	const affresco::Panel* row = reviews.screen->find("assistantEntry0");
	REQUIRE(row != nullptr);
	CHECK(row->accessibleRole() == "button");
	CHECK(row->cursor() == affresco::Cursor::Hand);
	CHECK(mentions(reviews.texts("assistantReviewsNote"), "Open one"));

	reviews.click(reviews.screen->find("assistantEntryDiff0"));
	REQUIRE(host.opened.size() == 1);
	CHECK(host.opened[0] == json{{"commit", id}}); // the full id, as the window opens a commit on main
	reviews.click(row);                            // the whole row is a shortcut for it
	REQUIRE(host.opened.size() == 2);
	CHECK(host.opened[1] == json{{"commit", id}});
	reviews.click(reviews.screen->find("assistantOpenChanges")); // and the window on its own page
	REQUIRE(host.opened.size() == 3);
	CHECK(host.opened[2] == json::object());

	Reviews plain; // a host without the window
	plain.commit("Count to three");
	plain.click(plain.screen->find("assistantReviewsButton"));
	const affresco::Panel* item = plain.screen->find("assistantEntry0");
	REQUIRE(item != nullptr);
	CHECK(item->accessibleRole() == "listitem");
	CHECK(item->cursor() == affresco::Cursor::Arrow);
	CHECK(plain.screen->find("assistantEntryDiff0") == nullptr);
	CHECK(plain.screen->find("assistantOpenChanges") == nullptr);
	CHECK_FALSE(mentions(plain.texts("assistantReviewsNote"), "Open one")); // no promise of a click
}

TEST_CASE("assistant reviews: a rejected entry keeps its head, opens read-only at it, and unfolds with its count") {
	ChangesWindow host;
	Reviews reviews(host.prepare());
	const std::string file = "/program/assistant-lisp.screen.lisp/";
	json set = json::object();
	for(int d = 0; d < 25; ++d)
		set[file + "d" + std::to_string(d)] = "(def d" + std::to_string(d) + " " + std::to_string(d) + ")";
	const affresco::RevisionResult proposed =
	    reviews.screen->submitRevision(json{{"author", "agent/helper"}, {"message", "Many"}, {"set", set}}.dump());
	REQUIRE_MESSAGE(proposed.status == affresco::RevisionStatus::Proposed, proposed.error);
	reviews.settle();
	const std::string head = reviews.head(proposed.proposal);

	reviews.click(reviews.screen->find("assistantReviewsButton"));
	reviews.click(
	    Reviews::labelled(reviews.screen->find("assistantReviewCard" + std::to_string(proposed.proposal)), "Reject"));
	const json kept = reviews.assistant()["rejected"];
	REQUIRE(kept.size() == 1);
	CHECK(kept[0]["head"] == head);
	CHECK(mentions(reviews.texts("assistantEntry0"), "25 changes")); // its count, on its line

	reviews.click(reviews.screen->find("assistantEntryDiff0"));
	REQUIRE(host.opened.size() == 1);
	CHECK(host.opened[0] == json{{"proposal", proposed.proposal}, {"head", head}});

	reviews.click(reviews.screen->find("assistantEntry0")); // the row itself unfolds it in place
	CHECK(host.opened.size() == 1);
	CHECK(reviews.assistant()["expanded"]["x" + std::to_string(proposed.proposal)] == true);
	CHECK(reviews.screen->find("assistantRejected" + std::to_string(proposed.proposal) + "-19") != nullptr);
	CHECK(mentions(reviews.texts("assistantRejectedMore" + std::to_string(proposed.proposal)), "The first 20 of 25"));
}

TEST_CASE("assistant reviews: a proposal accepted elsewhere says Accepted; one accepted here can be undone") {
	Reviews reviews;
	/// Asks, and the agent's proposal comes back on a card in the conversation.
	const auto asked = [&reviews](const std::string& text) {
		reviews.type(text);
		reviews.press(affresco::Key::Enter);
		const int proposal = reviews.propose(text);
		reviews.agent.receive(
		    json{{"type", "reply"}, {"request", reviews.requests().back()["id"]}, {"text", "It waits."}}.dump());
		reviews.settle();
		REQUIRE(reviews.screen->find("assistantCard" + std::to_string(proposal)) != nullptr);
		return proposal;
	};
	const int elsewhere = asked("Count to three");
	const std::string card = "assistantCard" + std::to_string(elsewhere);
	CHECK(mentions(reviews.texts(card), "Waiting"));
	REQUIRE(reviews.screen->acceptProposal(elsewhere, reviews.head(elsewhere))); // the Changes window, say
	reviews.settle();
	CHECK(mentions(reviews.texts(card), "Accepted"));
	CHECK_FALSE(mentions(reviews.texts(card), "Closed"));
	CHECK_FALSE(reviews.assistant()["decided"].contains(std::to_string(elsewhere)));

	const int here = asked("Count to four");
	const std::string other = "assistantCard" + std::to_string(here);
	reviews.click(Reviews::labelled(reviews.screen->find(other), "Accept"));
	CHECK(mentions(reviews.texts(other), "the change is in the app now"));
	const int before = reviews.screen->revision();
	reviews.click(reviews.screen->find("assistantUndoCard" + std::to_string(here)));
	CHECK(reviews.screen->revision() == before + 1); // a commit that reverts the merge
	CHECK(reviews.assistant()["decided"][std::to_string(here)] == "undone");
	CHECK(mentions(reviews.texts(other), "Undone"));

	const int again = asked("Count to five");
	reviews.click(Reviews::labelled(reviews.screen->find("assistantCard" + std::to_string(again)), "Reject"));
	CHECK(mentions(reviews.texts("assistantCard" + std::to_string(again)), "Rejected")); // not Closed
	CHECK(reviews.assistant()["confirmed"]["kind"] == "rejected");
	for(int second = 0; second < 7; ++second) reviews.settle(); // the word fades after six seconds
	CHECK(reviews.assistant()["confirmed"].is_null());
}

TEST_CASE("assistant reviews: the Accepted filter keeps merges older than the 50 latest commits") {
	Reviews reviews;
	for(int n = 0; n < 3; ++n) {
		const int id = reviews.propose("Merge " + std::to_string(n));
		REQUIRE(reviews.screen->acceptProposal(id, reviews.head(id)));
	}
	for(int n = 0; n < 55; ++n) reviews.commit("Step " + std::to_string(n));
	reviews.settle();
	reviews.click(reviews.screen->find("assistantReviewsButton"));
	reviews.click(reviews.screen->find("assistantFilter-accepted"));
	const std::vector<std::string> timeline = reviews.texts("assistantTimeline");
	for(int n = 0; n < 3; ++n) CHECK(mentions(timeline, "Merge " + std::to_string(n)));
	CHECK_FALSE(mentions(timeline, "Step "));
}

TEST_CASE("assistant reviews: Escape steps back from a list to the conversation before it closes the panel") {
	Reviews reviews;
	reviews.click(reviews.screen->find("assistantReviewsButton"));
	REQUIRE(reviews.assistant()["reviews"] == true);
	reviews.press(affresco::Key::Escape);
	CHECK(reviews.assistant()["reviews"] == false);
	CHECK(reviews.assistant()["open"] == true);
	CHECK(reviews.screen->find("assistantMessages") != nullptr);

	reviews.click(reviews.screen->find("assistantHistoryButton"));
	REQUIRE(reviews.assistant()["history"] == true);
	reviews.press(affresco::Key::Escape);
	CHECK(reviews.assistant()["history"] == false);
	CHECK(reviews.assistant()["open"] == true);

	reviews.press(affresco::Key::Escape); // from the conversation, it closes, once it has shrunk
	CHECK(reviews.assistant()["open"] == false);
}

TEST_CASE("assistant reviews: a request carries its conversation's id, and after a resume its last exchanges") {
	Reviews reviews;
	REQUIRE(reviews.assistant()["conversation"] == "");
	reviews.type("Make it blue");
	reviews.press(affresco::Key::Enter);
	std::vector<json> asked = reviews.requests();
	REQUIRE(asked.size() == 1);
	const json conversation = reviews.assistant()["conversation"];
	REQUIRE(conversation.is_string());
	CHECK_FALSE(conversation.get<std::string>().empty()); // an id from the first request on
	CHECK(conversation.get<std::string>().size() <= 100);
	CHECK(asked[0]["options"]["conversation"] == conversation);
	CHECK_FALSE(asked[0]["options"].contains("earlier")); // nothing before it

	reviews.agent.receive(json{{"type", "reply"}, {"request", asked[0]["id"]}, {"text", "Made it blue."}}.dump());
	reviews.settle();
	reviews.click(reviews.screen->find("assistantNew"));
	REQUIRE(reviews.assistant()["conversations"][0]["id"] == conversation); // kept under the id the agents saw
	reviews.click(reviews.screen->find("assistantHistoryButton"));
	reviews.click(reviews.screen->find("assistantPastOpen0"));
	REQUIRE(reviews.assistant()["conversation"] == conversation);

	reviews.type("And bigger");
	reviews.press(affresco::Key::Enter);
	asked = reviews.requests();
	REQUIRE(asked.size() == 2);
	CHECK(asked[1]["options"]["conversation"] == conversation);
	CHECK(asked[1]["options"]["earlier"] == json::array({{{"asked", "Make it blue"}, {"said", "Made it blue."}}}));
	CHECK(asked[1]["options"].dump().size() < 8192);
}
