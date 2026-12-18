/// @file
/// The assistant add-on's review history and cards in its Lisp version (examples/shared/addons/assistant), through the
/// rendering check's screen that includes it, with real proposals: a change an agent proposes waits as a card whose
/// changes show one per line, the header's button shows it in the review history, and once the person decides, the
/// history keeps it: an accepted one as the commit that merged it, a rejected one with its title and changes.

#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/Label.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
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

	/// Loads and builds the screen, and opens the panel.
	Reviews() : window(createHeadlessWindow(800, 700, clock)) {
		std::filesystem::remove_all(data);
		std::filesystem::create_directories(data);
		screen = std::make_unique<affresco::Screen>(
		    affresco::Screen::fromFile(screenFile(), data, affresco::Screen::History::InMemory));
		screen->build(*window);
		window->render();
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

	/// An agent proposes four definitions, the last of several lines.
	/// @param message The proposal's message.
	/// @return The proposal's id.
	int propose(const std::string& message) {
		const std::string file = "/program/assistant-lisp.screen.lisp/";
		const json revision = {{"author", "agent/helper"},
		                       {"message", message},
		                       {"set",
		                        {{file + "one", "(def one 1)"},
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
	CHECK(reviews.screen->find("assistantChangep" + id + "-0") == nullptr);
	reviews.click(reviews.screen->find("assistantMorep" + id));
	CHECK(reviews.assistant()["expanded"]["p" + id] == true);
	CHECK(reviews.screen->find("assistantChangep" + id + "-3") != nullptr); // all four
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
