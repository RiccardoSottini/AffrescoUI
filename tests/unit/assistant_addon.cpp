/// @file
/// The assistant add-on (examples/shared/addons/assistant), through the rendering check's screen that includes
/// it: the launcher shows by default (an app that hides it shows it again for an agent, a conversation or a request),
/// the panel opens on the composer and says when no agent is connected, Escape gives the focus back to the launcher, a
/// message sent is kept, a request to a connected agent comes back as a proposal card the person accepts or rejects,
/// the person points at elements of the app for their next message, or draws on it, and the past conversations are
/// kept, listed, gone on with and deleted.

#include "AudioWav.hpp"
#include "Headless.hpp"
#include "Helpers.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/Label.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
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

/// A folder of its own for one test's "persist" state, removed after it.
struct DataFolder {
	/// Creates it.
	DataFolder() { std::filesystem::create_directories(path); }
	DataFolder(const DataFolder&) = delete;
	DataFolder& operator=(const DataFolder&) = delete;
	/// Removes it and what is in it.
	~DataFolder() {
		std::error_code ignored;
		std::filesystem::remove_all(path, ignored);
	}

	/// The folder: unique to this process, so parallel runs don't meet.
	std::filesystem::path path = std::filesystem::temp_directory_path() /
#ifdef _WIN32
	                             ("affrescoui-assistant-" + std::to_string(_getpid()));
#else
	                             ("affrescoui-assistant-" + std::to_string(getpid()));
#endif
};

/// The rendering check's screen that includes the add-on.
/// @return Its path.
std::filesystem::path assistantScreen() {
	return std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / ".." / "tests" / "render" / "screens" /
	       "assistant.screen.json";
}

/// The rendering check's program that includes the add-on's Lisp version.
/// @return Its path.
std::filesystem::path assistantLispScreen() {
	return std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / ".." / "tests" / "render" / "screens" /
	       "assistant-lisp.screen.lisp";
}

/// The add-on's screen built in a headless window of its size, with its data in a given folder.
struct Built {
	ManualClock clock;                        ///< The window's time.
	std::unique_ptr<affresco::Window> window; ///< The window.
	affresco::Screen screen;                  ///< The screen.

	/// Loads and builds the screen.
	/// @param data The folder its "persist" state is kept in.
	/// @param before What to do with the screen before it is built (the host's calls, which its onShow steps use), or
	/// nothing.
	/// @param file The screen: the JSON one, or the Lisp one (assistantLispScreen()).
	explicit Built(const std::filesystem::path& data, const std::function<void(affresco::Screen&)>& before = {},
	               const std::filesystem::path& file = assistantScreen())
	    : window(createHeadlessWindow(800, 700, clock)),
	      screen(affresco::Screen::fromFile(file, data, affresco::Screen::History::InMemory)) {
		if(before) before(screen);
		screen.build(*window);
		window->render();
	}

	/// Runs a document action, then lets its animation and its deferred steps finish.
	/// @param name The action.
	void run(const std::string& name) {
		screen.runAction(name, window->root(), "{}");
		settle();
	}

	/// Renders frames a quarter of a second apart, so animations and deferred steps finish.
	void settle() {
		for(int frame = 0; frame < 4; ++frame) {
			clock.advance(250.0);
			window->render();
		}
	}

	/// Types characters into the focused panel.
	/// @param text The characters (ASCII).
	void type(const std::string& text) {
		for(const char c : text) window->routeChar({static_cast<char32_t>(c)});
		window->render();
	}

	/// Presses and releases a key, as a keyboard does before the next character.
	/// @param key The key.
	/// @param mods The modifier bits held.
	void press(affresco::Key key, int mods = 0) {
		window->routeKey({key, 0, affresco::Action::Press, {mods}});
		window->routeKey({key, 0, affresco::Action::Release, {mods}});
		settle();
	}

	/// Whether a panel with this id exists and is shown.
	/// @param id The id.
	/// @return Whether it is.
	[[nodiscard]] bool shown(const std::string& id) {
		const affresco::Panel* panel = screen.find(id);
		return panel != nullptr && panel->isVisible();
	}

	/// Whether the focus is on the panel with this id or inside it.
	/// @param id The id.
	/// @return Whether it is.
	[[nodiscard]] bool focusIn(const std::string& id) const {
		for(const affresco::Panel* panel = window->focusedPanel(); panel != nullptr; panel = panel->parent())
			if(panel->id() == id) return true;
		return false;
	}

	/// Clicks the button with this accessible label inside a panel, at its middle.
	/// @param id The panel's id.
	/// @param label The button's label.
	void click(const std::string& id, const std::string& label) {
		const affresco::Panel* button = labelled(screen.find(id), label);
		REQUIRE(button != nullptr);
		const affresco::Rect& bounds = button->bounds();
		const affresco::Vec2 at{(bounds.left + bounds.right) / 2.0f, (bounds.top + bounds.bottom) / 2.0f};
		window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, {}, at});
		window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, {}, at});
		settle();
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

	/// Reads the add-on's state.
	/// @return state.assistant.
	[[nodiscard]] json assistant() const { return json::parse(screen.stateJson())["assistant"]; }

	/// Clicks the middle of the panel with this id, as the mouse does.
	/// @param id The id.
	/// @param mods The modifiers held (Shift adds a part to a pick of several), none by default.
	void clickAt(const std::string& id, affresco::Mods mods = {}) {
		const affresco::Panel* panel = screen.find(id);
		REQUIRE(panel != nullptr);
		const affresco::Rect& bounds = panel->bounds();
		const affresco::Vec2 at{(bounds.left + bounds.right) / 2.0f, (bounds.top + bounds.bottom) / 2.0f};
		window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, mods, at});
		window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, mods, at});
		settle();
	}

	/// Presses the add-on's point shortcut, mod+alt+a ("mod" is Cmd on macOS, Ctrl elsewhere).
	void pressPoint() {
#ifdef __APPLE__
		press(affresco::Key::A, 0x0008 | 0x0004); // Super and Alt
#else
		press(affresco::Key::A, 0x0002 | 0x0004); // Control and Alt
#endif
	}

	/// Presses the add-on's draw shortcut, mod+alt+d.
	void pressDraw() {
#ifdef __APPLE__
		press(affresco::Key::D, 0x0008 | 0x0004); // Super and Alt
#else
		press(affresco::Key::D, 0x0002 | 0x0004); // Control and Alt
#endif
	}

	/// Draws a box around a panel in one stroke, a press to a release, while a drawing is under way.
	/// @param id The panel's id.
	void boxAround(const std::string& id) {
		const affresco::Panel* panel = screen.find(id);
		REQUIRE(panel != nullptr);
		const affresco::Rect& bounds = panel->bounds();
		const affresco::Rect around{bounds.left - 6.0f, bounds.top - 6.0f, bounds.right + 6.0f, bounds.bottom + 6.0f};
		const std::vector<affresco::Vec2> corners = {{around.left, around.top},
		                                             {around.right, around.top},
		                                             {around.right, around.bottom},
		                                             {around.left, around.bottom},
		                                             {around.left, around.top}};
		window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, {}, corners.front()});
		for(std::size_t side = 0; side + 1U < corners.size(); ++side)
			for(int step = 1; step <= 20; ++step) {
				const float along = static_cast<float>(step) / 20.0f;
				const affresco::Vec2 from = corners[side];
				const affresco::Vec2 to = corners[side + 1U];
				window->routeMouseMove({from.x + (to.x - from.x) * along, from.y + (to.y - from.y) * along});
			}
		window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, {}, corners.back()});
		settle();
	}
};

/// The add-on's two notations, each with the screen that includes it.
/// @return The JSON screen, then the Lisp one.
std::vector<std::filesystem::path> bothNotations() { return {assistantScreen(), assistantLispScreen()}; }

} // namespace

TEST_CASE("assistant add-on: the launcher shows by default, and once hidden waits for an agent or a request") {
	const DataFolder data;
	Built built(data.path);
	CHECK(built.shown("assistantLauncher"));
	built.run("test.hide");
	CHECK_FALSE(built.shown("assistantLauncher"));
	built.run("test.online");
	CHECK(built.shown("assistantLauncher"));
	built.run("test.offline");
	CHECK_FALSE(built.shown("assistantLauncher"));
	built.run("test.show");
	CHECK(built.shown("assistantLauncher"));
}

TEST_CASE("assistant add-on: the panel opens on the composer, says it is offline, and Escape closes it") {
	const DataFolder data;
	Built built(data.path);
	built.run("test.offline");
	built.run("test.show");
	CHECK_FALSE(built.shown("assistantPanel"));

	built.run("assistant.open");
	CHECK(built.assistant()["open"] == true);
	CHECK(built.shown("assistantPanel"));
	CHECK(built.shown("assistantOffline"));
	CHECK(built.shown("assistantEmpty"));
	CHECK(built.focusIn("assistantComposer"));

	built.press(affresco::Key::Escape);
	CHECK(built.assistant()["open"] == false);
	CHECK_FALSE(built.shown("assistantPanel"));
	CHECK(built.focusIn("assistantLauncher"));
}

TEST_CASE("assistant add-on: Enter sends the draft, Shift+Enter starts a line, and the conversation is kept") {
	const DataFolder data;
	{
		Built built(data.path);
		built.run("test.online");
		built.run("assistant.open");
		built.type("Bigger");
		built.press(affresco::Key::Enter, 0x0001); // Shift
		built.type("titles");
		CHECK(built.assistant()["draft"] == "Bigger\ntitles");

		built.press(affresco::Key::Enter);
		const json assistant = built.assistant();
		CHECK(assistant["draft"] == "");
		REQUIRE(assistant["messages"].size() == 2); // no agent really answers here: the request fails
		CHECK(assistant["messages"][0]["text"] == "Bigger\ntitles");
		CHECK(assistant["messages"][0]["mine"] == true);
		CHECK(assistant["messages"][1]["mine"] == false);
		CHECK(assistant["messages"][1]["error"] == true);
		CHECK_FALSE(built.shown("assistantEmpty"));
		CHECK(built.shown("assistantMessage0"));
		CHECK(built.shown("assistantMessage1"));

		built.press(affresco::Key::Enter); // an empty draft sends nothing
		CHECK(built.assistant()["messages"].size() == 2);

		// The failed reply remembers what it answered: retry asks it again
		CHECK(built.assistant()["messages"][1]["asked"] == "Bigger\ntitles");
		CHECK(built.shown("assistantRetry1"));
		CHECK(built.shown("assistantCopy1"));
		built.click("assistantRetry1", "Retry");
		const json retried = built.assistant();
		REQUIRE(retried["messages"].size() == 4);
		CHECK(retried["messages"][2]["text"] == "Bigger\ntitles");
		CHECK(retried["messages"][2]["mine"] == true);
		built.click("assistantCopy3", "Copy");
		CHECK(built.assistant()["copied"] == 3);
	}
	Built again(data.path);
	again.run("test.hide");
	const json assistant = again.assistant();
	REQUIRE(assistant["messages"].size() == 4);
	CHECK(assistant["messages"][0]["text"] == "Bigger\ntitles");
	CHECK(assistant["open"] == false);       // only the conversation is kept, not whether the panel was open
	CHECK(again.shown("assistantLauncher")); // a conversation shows the launcher
}

TEST_CASE("assistant add-on: New conversation keeps the one shown with the past ones, kept across a restart") {
	const DataFolder data;
	{
		Built built(data.path);
		built.run("test.online");
		built.run("assistant.open");
		built.type("Bigger");
		built.press(affresco::Key::Enter, 0x0001); // Shift: a new line
		built.type("titles");
		built.press(affresco::Key::Enter);
		REQUIRE(built.assistant()["messages"].size() == 2); // the request, and the failed reply

		built.click("assistantNew", "New conversation");
		json assistant = built.assistant();
		CHECK(assistant["messages"].empty());
		CHECK(assistant["conversation"] == "");
		REQUIRE(assistant["conversations"].size() == 1);
		CHECK(assistant["conversations"][0]["title"] == "Bigger titles"); // on one line
		CHECK(assistant["conversations"][0]["count"] == 2);
		CHECK(assistant["conversations"][0]["messages"].size() == 2);
		CHECK(built.shown("assistantEmpty"));
		CHECK(built.focusIn("assistantComposer"));

		built.click("assistantNew", "New conversation"); // an empty conversation isn't kept
		CHECK(built.assistant()["conversations"].size() == 1);

		// What the host was asked to ask (--ask) starts a conversation of its own
		built.type("Draft");
		built.press(affresco::Key::Enter);
		built.screen.runAction("assistant.start", built.window->root(), R"({"text": "Add a chart"})");
		built.settle();
		assistant = built.assistant();
		REQUIRE(assistant["conversations"].size() == 2);
		CHECK(assistant["conversations"][0]["title"] == "Draft");
		REQUIRE_FALSE(assistant["messages"].empty());
		CHECK(assistant["messages"][0]["text"] == "Add a chart");

		built.click("assistantHistoryButton", "Past conversations");
		CHECK(built.shown("assistantHistory"));
		CHECK_FALSE(built.shown("assistantMessages"));
		CHECK(built.shown("assistantPast1"));
	}
	Built again(data.path);
	again.run("test.online");
	again.run("assistant.open");
	json assistant = again.assistant();
	CHECK(assistant["history"] == false); // whether the list showed isn't kept
	REQUIRE(assistant["conversations"].size() == 2);
	CHECK(assistant["messages"][0]["text"] == "Add a chart");

	again.click("assistantHistoryButton", "Past conversations");
	again.click("assistantPast1", "Bigger titles"); // goes on with it: the one shown takes its place in the list
	assistant = again.assistant();
	CHECK(assistant["history"] == false);
	CHECK(assistant["messages"][0]["text"] == "Bigger\ntitles");
	REQUIRE(assistant["conversations"].size() == 2);
	CHECK(assistant["conversations"][0]["title"] == "Add a chart");
	CHECK(assistant["conversations"][1]["title"] == "Draft");
	CHECK(assistant["conversation"] != "");

	again.click("assistantHistoryButton", "Past conversations");
	again.click("assistantPast0", "Delete Add a chart");
	CHECK(again.assistant()["conversations"].size() == 1);
	again.click("assistantHistory", "Delete all");
	CHECK(again.assistant()["conversations"].empty());
	CHECK(again.shown("assistantHistoryEmpty"));
}

/// The add-on with an agent connected: the person asks, the agent proposes and replies.
struct Conversation {
	affresco::test::MemoryChannel agent; ///< What the agent is sent; it outlives the screen.
	DataFolder data;                     ///< The persisted conversation.
	Built built{data.path};              ///< The screen.

	/// Connects the agent, then the person types a request and sends it with Enter.
	Conversation() {
		built.screen.connect(agent, "agent");
		built.run("assistant.open");
		built.type("Rename the page");
		built.press(affresco::Key::Enter);
	}

	/// The requests the agent was sent.
	/// @return Them, oldest first.
	[[nodiscard]] std::vector<json> requests() const {
		std::vector<json> found;
		for(const json& message : agent.sent)
			if(message.value("type", "") == "request") found.push_back(message);
		return found;
	}

	/// The agent proposes a new page title and replies to the request.
	/// @return The proposal's id.
	int propose() {
		const std::vector<json> asked = requests();
		REQUIRE(asked.size() == 1);
		const affresco::RevisionResult proposed = built.screen.submitRevision(
		    R"({"author": "agent/helper", "message": "Rename the page", "set": {"#pageTitle/text": "Tasks"}})");
		REQUIRE(proposed.status == affresco::RevisionStatus::Proposed);
		agent.receive(json{{"type", "reply"}, {"request", asked[0]["id"]}, {"text", "Renamed it."}}.dump());
		built.settle();
		return proposed.proposal;
	}
};

namespace {

/// Whether a label in a panel or its descendants shows a text.
/// @param in The panel, or nullptr.
/// @param text The text.
/// @return Whether one does.
bool says(const affresco::Panel* in, const std::string& text) {
	if(in == nullptr) return false;
	if(const auto* label = dynamic_cast<const affresco::Label*>(in); label != nullptr && label->text() == text)
		return true;
	return std::ranges::any_of(in->children(),
	                           [&](const std::unique_ptr<affresco::Panel>& child) { return says(child.get(), text); });
}

} // namespace

TEST_CASE("assistant add-on: a request to a connected agent comes back as a proposal the person accepts") {
	Conversation chat;
	const std::vector<json> asked = chat.requests();
	REQUIRE(asked.size() == 1);
	CHECK(asked[0]["text"] == "Rename the page");
	CHECK(asked[0]["from"] == "user");
	CHECK(chat.built.shown("assistantTyping")); // the agent is working on it

	const int proposal = chat.propose();
	const std::string id = std::to_string(proposal);
	const json messages = chat.built.assistant()["messages"];
	REQUIRE(messages.size() == 3);
	CHECK(messages[1]["text"] == "Renamed it.");
	CHECK(messages[2]["kind"] == "card");
	CHECK(messages[2]["id"] == proposal);
	CHECK(messages[2]["title"] == "Rename the page");
	REQUIRE(messages[2]["lines"].size() == 1);
	CHECK(chat.built.shown("assistantCard" + id));
	CHECK_FALSE(chat.built.shown("assistantTyping"));
	CHECK(chat.built.screen.revision() == 0); // a reply is never the person's decision

	chat.built.click("assistantCard" + id, "Accept");
	CHECK(chat.built.screen.proposals().empty());
	CHECK(chat.built.screen.revision() == 1);
	CHECK(json::parse(chat.built.screen.documentJson())["root"]["children"][0]["text"] == "Tasks");
	CHECK(chat.built.assistant()["decided"][id] == "accepted");
	CHECK(chat.built.shown("assistantCard" + id)); // the card stays, saying it was accepted
}

TEST_CASE("assistant add-on: files attached show as chips, go with the request, and a proposal shows its assets") {
	affresco::test::MemoryChannel agent;
	const DataFolder data;
	Built built(data.path);
	built.screen.connect(agent, "agent");
	const std::filesystem::path file = data.path / "Clip One.wav";
	const std::vector<std::uint8_t> wav =
	    affresco::test::wavFile(affresco::test::toneSamples(22050, 22050, 440), 22050, 1); // a second of a tone
	std::ofstream(file, std::ios::binary)
	    .write(reinterpret_cast<const char*>(wav.data()), static_cast<std::streamsize>(wav.size()));
	int dialogs = 0;
	built.window->setFileDialogHandler([&](const affresco::FileDialog& dialog) {
		++dialogs;
		CHECK(dialog.multiple);
		return std::vector<std::string>{file.string()};
	});
	built.run("assistant.open");

	built.click("assistantPanel", "Attach files"); // the paperclip: the dialog, then a chip
	CHECK(dialogs == 1);
	json assistant = built.assistant();
	REQUIRE(assistant["attachments"].size() == 1);
	CHECK(assistant["attachments"][0]["name"] == "clip-one.wav");
	CHECK(assistant["attachments"][0]["duration"] == doctest::Approx(1.0));
	CHECK(built.shown("assistantAttached0"));
	built.click("assistantAttached0", "Remove clip-one.wav");
	CHECK(built.assistant()["attachments"].empty());
	CHECK_FALSE(built.shown("assistantAttachments"));

	built.run("assistant.attach"); // again, and this time it goes with the message
	built.type("Use this file");
	built.press(affresco::Key::Enter);
	assistant = built.assistant();
	CHECK(assistant["attachments"].empty());
	REQUIRE(assistant["messages"].size() == 2);
	CHECK(assistant["messages"][0]["kind"] == "files");
	CHECK(assistant["messages"][0]["files"][0]["name"] == "clip-one.wav");
	CHECK(built.shown("assistantFiles0"));
	std::vector<json> asked;
	for(const json& message : agent.sent)
		if(message.value("type", "") == "request") asked.push_back(message);
	REQUIRE(asked.size() == 1);
	REQUIRE(asked[0]["attachments"].size() == 1);
	const json attached = asked[0]["attachments"][0];
	CHECK(attached["name"] == "clip-one.wav");
	CHECK(attached["type"] == "audio/wav");
	CHECK(attached.dump().find(data.path.string()) == std::string::npos); // never where the file is

	const json revision = {{"author", "agent/helper"},
	                       {"message", "Keep the file"},
	                       {"assets", {{{"name", "clip.wav"}, {"attachment", attached["id"]}}}},
	                       {"run", {{{"set", "state.assistant.draft"}, {"to", "done"}}}}};
	const affresco::RevisionResult proposed = built.screen.submitRevision(revision.dump());
	REQUIRE_MESSAGE(proposed.status == affresco::RevisionStatus::Proposed, proposed.error);
	agent.receive(json{{"type", "reply"}, {"request", asked[0]["id"]}, {"text", "It waits for you."}}.dump());
	built.settle();
	const json messages = built.assistant()["messages"];
	REQUIRE(messages.size() == 5); // the files, the request, the reply, the card and what it brings
	CHECK(messages[3]["kind"] == "card");
	CHECK(messages[4]["kind"] == "extras");
	CHECK(messages[4]["assets"][0]["name"] == "clip.wav");
	CHECK(messages[4]["run"].size() == 1);
	CHECK(built.shown("assistantAdds" + std::to_string(proposed.proposal)));

	built.click("assistantCard" + std::to_string(proposed.proposal), "Accept");
	CHECK(built.screen.proposals().empty());
	CHECK(built.assistant()["draft"] == "done"); // its run step ran once, on accept
}

TEST_CASE("assistant add-on: the person rejects a proposal, and main stays as it was") {
	Conversation chat;
	const std::string id = std::to_string(chat.propose());
	chat.built.click("assistantCard" + id, "Reject");
	CHECK(chat.built.screen.proposals().empty());
	CHECK(chat.built.screen.revision() == 0);
	CHECK(chat.built.assistant()["decided"][id] == "rejected");
	CHECK(says(chat.built.screen.find("assistantCard" + id), "Rejected")); // its card says so, not Closed
}

TEST_CASE("assistant add-on: a proposal accepted outside its card says Accepted there, not Closed") {
	Conversation chat;
	const int id = chat.propose();
	const std::vector<affresco::ProposalInfo> waiting = chat.built.screen.proposals();
	REQUIRE(waiting.size() == 1);
	REQUIRE(chat.built.screen.acceptProposal(id, waiting[0].head)); // another reviewing client, say
	chat.built.settle();
	CHECK(says(chat.built.screen.find("assistantCard" + std::to_string(id)), "Accepted"));
	CHECK_FALSE(says(chat.built.screen.find("assistantCard" + std::to_string(id)), "Closed"));
}

TEST_CASE("assistant add-on: Point steps the panel aside, a click picks without running the app, and the chip waits") {
	const DataFolder data;
	Built built(data.path);
	built.run("test.online");
	built.run("assistant.open");

	built.click("assistantPanel", "Point at something");
	CHECK(built.window->picking());
	CHECK(built.assistant()["open"] == false); // the panel is modal: it steps aside
	CHECK(built.assistant()["pointing"] == true);
	CHECK_FALSE(built.shown("assistantPanel"));

	built.clickAt("pageTitle");
	CHECK_FALSE(built.window->picking());
	const json assistant = built.assistant();
	CHECK_FALSE(json::parse(built.screen.stateJson()).contains("titleClicks")); // the click picked, it didn't click
	CHECK(assistant["open"] == true);
	CHECK(assistant["pointing"] == false);
	CHECK(assistant["justPointed"].is_null());
	REQUIRE(assistant["pointed"].size() == 1);
	CHECK(assistant["pointed"][0]["node"] == "#pageTitle");
	CHECK(assistant["pointed"][0]["source"]["address"] == "#pageTitle");
	CHECK(built.shown("assistantPointedList"));
	CHECK(built.shown("assistantPointed0"));
	CHECK(built.shown("assistantPointedNote"));
	CHECK(Built::labelled(built.screen.find("assistantPointed0"), "label #pageTitle") != nullptr);
	CHECK(built.focusIn("assistantComposer"));
	CHECK(built.screen.picks().size() == 1);

	built.click("assistantPanel", "Point at something"); // the same element again is kept once
	built.clickAt("pageTitle");
	CHECK(built.assistant()["pointed"].size() == 1);
	CHECK(built.screen.picks().size() == 1);

	built.click("assistantPointed0", "Remove label #pageTitle");
	CHECK(built.assistant()["pointed"].empty());
	CHECK(built.screen.picks().empty()); // the engine forgot it too
	CHECK_FALSE(built.shown("assistantPointedRow"));
	CHECK(built.focusIn("assistantComposer"));
}

TEST_CASE("assistant add-on: Shift+click points at several parts, and the panel opens with a chip for each") {
	for(const std::filesystem::path& file : bothNotations()) {
		CAPTURE(file.filename().string());
		const DataFolder data;
		Built built(data.path, {}, file);
		built.run("test.online");
		built.run("assistant.open");
		built.click("assistantPanel", "Point at something");
		REQUIRE(built.window->picking());
		built.clickAt("pageTitle", affresco::Mods{0x0001}); // Shift: added, and the pick goes on
		CHECK(built.window->picking());
		CHECK(built.assistant()["pointed"].empty()); // nothing joins before it ends
		const affresco::Rect& page = built.window->root().frame();
		const affresco::Vec2 empty{page.right - 200.0f, page.top + 300.0f}; // the page itself, away from the parts
		built.window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, {}, empty});
		built.window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, {}, empty});
		built.settle();
		CHECK_FALSE(built.window->picking());
		const json assistant = built.assistant();
		CHECK(assistant["open"] == true);
		REQUIRE(assistant["pointed"].size() == 2);
		CHECK(assistant["pointed"][0]["node"] == "#pageTitle");
		CHECK(assistant["pointed"][1]["node"] == "/root");
		CHECK(built.shown("assistantPointed0"));
		CHECK(built.shown("assistantPointed1"));
		CHECK(built.screen.picks().size() == 2);
	}
}

TEST_CASE("assistant add-on: three parts pointed at with Shift+click, in the Lisp version, are three chips") {
	const DataFolder data;
	Built built(data.path, {},
	            std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / ".." / "tests" / "render" / "screens" /
	                "assistant-picks.screen.lisp");
	built.run("test.online");
	built.run("assistant.open");
	built.click("assistantPanel", "Point at something");
	built.clickAt("pageTitle", affresco::Mods{0x0001});
	built.clickAt("pageNote", affresco::Mods{0x0001});
	built.clickAt("pageSave");
	const json pointed = built.assistant()["pointed"];
	REQUIRE(pointed.size() == 3);
	CHECK(pointed[0]["node"] == "#pageTitle");
	CHECK(pointed[1]["node"] == "#pageNote");
	CHECK(pointed[2]["node"] == "#pageSave");
	CHECK(json::parse(built.screen.stateJson()).value("saved", 0) == 0); // the click picked, it didn't press Save
}

TEST_CASE("assistant add-on: Escape cancels pointing: the panel comes back only if it was open") {
	const DataFolder data;
	Built built(data.path);
	built.run("test.online");
	built.run("assistant.open");
	built.click("assistantPanel", "Point at something");
	REQUIRE(built.window->picking());
	built.press(affresco::Key::Escape);
	CHECK_FALSE(built.window->picking());
	CHECK(built.assistant()["pointing"] == false);
	CHECK(built.assistant()["open"] == true);
	CHECK(built.assistant()["pointed"].empty());

	built.press(affresco::Key::Escape); // closes the panel
	REQUIRE(built.assistant()["open"] == false);
	built.pressPoint(); // the shortcut works with the panel closed
	REQUIRE(built.window->picking());
	built.press(affresco::Key::Escape);
	CHECK_FALSE(built.window->picking());
	CHECK(built.assistant()["open"] == false);
	CHECK(built.assistant()["pointing"] == false);
}

TEST_CASE("assistant add-on: by keyboard alone the person points, types and sends, and the request carries it") {
	affresco::test::MemoryChannel agent;
	const DataFolder data;
	Built built(data.path);
	built.screen.connect(agent, "agent");

	built.pressPoint();
	REQUIRE(built.window->picking());
	for(int step = 0; step < 3; ++step) built.press(affresco::Key::Down);
	built.press(affresco::Key::Enter);
	CHECK_FALSE(built.window->picking());
	json assistant = built.assistant();
	REQUIRE(assistant["pointed"].size() == 1);
	CHECK(assistant["open"] == true);
	CHECK(built.focusIn("assistantComposer"));
	const json record = assistant["pointed"][0];

	built.type("Make this larger");
	built.press(affresco::Key::Enter);
	assistant = built.assistant();
	CHECK(assistant["pointed"].empty());
	REQUIRE(assistant["messages"].size() == 2);
	CHECK(assistant["messages"][0]["kind"] == "pointed");
	CHECK(assistant["messages"][0]["items"] == json::array({record}));
	CHECK(assistant["messages"][1]["text"] == "Make this larger");
	CHECK(built.shown("assistantPointedSent0"));
	CHECK(Built::labelled(built.screen.find("assistantPointedSent0"), "Show source") == nullptr); // sent: no buttons
	CHECK(built.screen.picks().empty()); // sent once: the request has it now

	std::vector<json> asked;
	for(const json& message : agent.sent)
		if(message.value("type", "") == "request") asked.push_back(message);
	REQUIRE(asked.size() == 1);
	REQUIRE(asked[0]["picks"].size() == 1);
	CHECK(asked[0]["picks"][0]["id"] == record["id"]);
	CHECK(asked[0]["picks"][0]["node"] == record["node"]);
}

TEST_CASE("assistant add-on: four elements at most, and Show source asks the host for where one is written") {
	const DataFolder data;
	json opened;
	Built built(data.path, [&opened](affresco::Screen& screen) { // a host with a changes window
		screen.onCall("changes.available", [](const std::string&) { return std::string("true"); });
		screen.onCall("changes.open", [&opened](const std::string& text) {
			opened = json::parse(text);
			return std::string("null");
		});
	});
	built.run("test.pointed");
	built.run("assistant.open");
	REQUIRE(built.assistant()["pointed"].size() == 4);
	CHECK(built.shown("assistantPointed3"));
	const affresco::Panel* point = Built::labelled(built.screen.find("assistantPanel"), "Point at something");
	REQUIRE(point != nullptr);
	CHECK(point->accessibleState().disabled);

	built.pressPoint(); // a fifth is refused: no pick starts
	CHECK_FALSE(built.window->picking());
	CHECK(built.assistant()["open"] == true);

	built.click("assistantPointed1", "Show source");
	CHECK(opened.dump().find("/program/board.lisp/card-title") != std::string::npos);
	CHECK(opened.dump().find("12") != std::string::npos); // and its line
}

TEST_CASE("assistant add-on: a commit since an element was pointed at drops it quietly, where it was having moved") {
	const DataFolder data;
	Built built(data.path);
	built.run("test.online");
	built.run("assistant.open");
	built.click("assistantPanel", "Point at something");
	built.clickAt("pageTitle");
	REQUIRE(built.assistant()["pointed"].size() == 1);
	built.press(affresco::Key::Escape);

	const affresco::RevisionResult committed = built.screen.submitRevision(
	    R"({"author": "studio", "message": "Rename", "set": {"#pageTitle/text": "Tasks"}})");
	REQUIRE_MESSAGE(committed.status == affresco::RevisionStatus::Applied, committed.error);
	built.settle();
	built.run("assistant.open");
	CHECK(built.assistant()["pointed"].empty());
	CHECK(built.screen.picks().empty());
	CHECK_FALSE(built.shown("assistantPointedRow"));
}

TEST_CASE("assistant add-on: Draw steps the panel aside, a drawing is one chip, and the request carries it") {
	for(const std::filesystem::path& file : bothNotations()) {
		CAPTURE(file.filename().string());
		affresco::test::MemoryChannel agent;
		const DataFolder data;
		Built built(data.path, {}, file);
		built.screen.connect(agent, "agent");
		built.run("assistant.open");

		built.pressDraw();
		REQUIRE(built.window->sketching());
		CHECK(built.assistant()["open"] == false); // the panel steps aside, as it does for Point
		CHECK(built.assistant()["pointing"] == true);
		built.boxAround("pageTitle");
		built.press(affresco::Key::Enter);
		CHECK_FALSE(built.window->sketching());

		json assistant = built.assistant();
		CHECK(assistant["open"] == true);
		CHECK(assistant["pointing"] == false);
		CHECK(assistant["justDrawn"].is_null());
		REQUIRE(assistant["pointed"].size() == 1);
		const json drawing = assistant["pointed"][0];
		CHECK(drawing["kind"] == "sketch");
		CHECK_FALSE(drawing.contains("ink")); // the ink never enters the state
		REQUIRE(drawing["marks"].size() == 1);
		const affresco::Panel* chip = built.screen.find("assistantPointed0");
		REQUIRE(chip != nullptr);
		CHECK(Built::labelled(chip, "Drawing · 1 mark") != nullptr);
		CHECK(chip->tooltip().starts_with("Drawing · 1 mark\n"));
		CHECK(Built::labelled(chip, "Show source") == nullptr); // a drawing has no source
		CHECK(built.focusIn("assistantComposer"));

		built.pressDraw(); // one drawing per message: a second takes the first's place
		REQUIRE(built.window->sketching());
		built.boxAround("pageTitle");
		built.press(affresco::Key::Enter);
		assistant = built.assistant();
		REQUIRE(assistant["pointed"].size() == 1);
		CHECK(assistant["pointed"][0]["id"] != drawing["id"]);
		REQUIRE(built.screen.picks().size() == 1);
		CHECK(built.screen.picks()[0]["id"] == assistant["pointed"][0]["id"]);

		built.type("Put a subtitle here");
		built.press(affresco::Key::Enter);
		std::vector<json> asked;
		for(const json& message : agent.sent)
			if(message.value("type", "") == "request") asked.push_back(message);
		REQUIRE(asked.size() == 1);
		REQUIRE(asked[0]["picks"].size() == 1);
		CHECK(asked[0]["picks"][0]["id"] == assistant["pointed"][0]["id"]);
		CHECK(asked[0]["picks"][0]["kind"] == "sketch");
		CHECK(asked[0].dump().find("\"ink\"") == std::string::npos);
	}
}

TEST_CASE("assistant add-on: a drawing's chip is removable, and Escape cancels a drawing") {
	for(const std::filesystem::path& file : bothNotations()) {
		CAPTURE(file.filename().string());
		const DataFolder data;
		Built built(data.path, {}, file);
		built.run("test.online");
		built.run("assistant.open");
		built.pressDraw();
		REQUIRE(built.window->sketching());
		built.press(affresco::Key::Escape);
		CHECK_FALSE(built.window->sketching());
		CHECK(built.assistant()["open"] == true);
		CHECK(built.assistant()["pointed"].empty());

		built.pressDraw();
		built.boxAround("pageTitle");
		built.press(affresco::Key::Enter);
		REQUIRE(built.assistant()["pointed"].size() == 1);
		built.click("assistantPointed0", "Remove Drawing · 1 mark");
		CHECK(built.assistant()["pointed"].empty());
		CHECK(built.screen.picks().empty());
	}
}

TEST_CASE("assistant add-on: a card says whether its proposal landed where the person drew") {
	for(const std::filesystem::path& file : bothNotations()) {
		CAPTURE(file.filename().string());
		affresco::test::MemoryChannel agent;
		const DataFolder data;
		Built built(data.path, {}, file);
		built.screen.connect(agent, "agent");
		built.run("assistant.open");
		built.pressDraw();
		built.boxAround("pageTitle");
		built.press(affresco::Key::Enter);
		built.type("Rename this");
		built.press(affresco::Key::Enter);
		std::vector<json> asked;
		for(const json& message : agent.sent)
			if(message.value("type", "") == "request") asked.push_back(message);
		REQUIRE(asked.size() == 1);

		// A program's title is changed in its definition, not by its id: there, the proposal on the state alone
		const bool program = file.extension() == ".lisp";
		const affresco::RevisionResult inside =
		    program ? affresco::RevisionResult{affresco::RevisionStatus::Rejected, 0, {}, 0, {}}
			        : built.screen.submitRevision(
		                  R"({"author": "agent/helper", "message": "Rename", "set": {"#pageTitle/text": "Tasks"}})");
		const affresco::RevisionResult elsewhere = built.screen.submitRevision(
		    json{{"author", "agent/helper"},
			     {"message", "A note"},
			     {"patch", json::array({{{"op", "add"}, {"path", "/state/note"}, {"value", "Hi"}}})}}
		        .dump());
		if(!program) REQUIRE_MESSAGE(inside.status == affresco::RevisionStatus::Proposed, inside.error);
		REQUIRE_MESSAGE(elsewhere.status == affresco::RevisionStatus::Proposed, elsewhere.error);
		agent.receive(json{{"type", "reply"}, {"request", asked[0]["id"]}, {"text", "Done."}}.dump());
		built.settle();

		std::vector<json> cards;
		const json messages = built.assistant()["messages"]; // kept: a temporary's member dies before a loop over it
		for(const json& message : messages)
			if(message.value("kind", "") == "card") cards.push_back(message);
		REQUIRE(cards.size() == (program ? 1U : 2U));
		for(const json& card : cards) {
			const std::string summary = card.value("summary", "");
			if(card["id"] == elsewhere.proposal) CHECK(summary.ends_with(" · Not where you drew"));
			else CHECK(summary.ends_with(" · Where you drew"));
		}
		CHECK(built.screen.sketchFor(elsewhere.proposal).has_value()); // the host finds the drawing to show its ink
	}
}

TEST_CASE("assistant add-on: a card with no drawing has no landed line") {
	Conversation chat;
	const int proposal = chat.propose();
	const json messages = chat.built.assistant()["messages"]; // kept: a temporary's member dies before a loop over it
	int cards = 0;
	for(const json& message : messages)
		if(message.value("kind", "") == "card" && message["id"] == proposal) {
			++cards;
			CHECK(message.value("summary", "").find(" · ") == std::string::npos);
		}
	CHECK(cards == 1);
}

TEST_CASE("assistant add-on: assistant.start shows the host's kept picks as chips, and only those") {
	for(const std::filesystem::path& file : bothNotations()) {
		CAPTURE(file.filename().string());
		affresco::test::MemoryChannel agent;
		const DataFolder data;
		Built built(data.path, {}, file);
		built.screen.connect(agent, "agent");
		const std::optional<std::string> kept = built.screen.keepPick(built.screen.get("pageTitle"));
		REQUIRE(kept.has_value());
		json picks = built.screen.picks();
		REQUIRE(picks.size() == 1);
		picks.push_back({{"id", "made-up"}, {"node", "#pageTitle"}}); // a record the engine didn't keep: ignored
		built.screen.runAction("assistant.start", built.window->root(),
		                       json{{"text", "Move the part picked"}, {"picks", picks}}.dump());
		built.settle();

		const json assistant = built.assistant();
		CHECK(assistant["open"] == true);
		REQUIRE(assistant["messages"].size() == 2);
		CHECK(assistant["messages"][0]["kind"] == "pointed");
		REQUIRE(assistant["messages"][0]["items"].size() == 1);
		CHECK(assistant["messages"][0]["items"][0]["id"] == kept.value_or(""));
		std::vector<json> asked;
		for(const json& message : agent.sent)
			if(message.value("type", "") == "request") asked.push_back(message);
		REQUIRE(asked.size() == 1);
		CHECK(asked[0]["text"] == "Move the part picked");
		REQUIRE(asked[0]["picks"].size() == 1);
		CHECK(asked[0]["picks"][0]["id"] == kept.value_or(""));
	}
}

namespace {

/// Presses at a point, drags to another in two moves, and lets go there.
/// @param built The screen.
/// @param from Where it presses.
/// @param to Where it lets go.
void drag(const Built& built, affresco::Vec2 from, affresco::Vec2 to) {
	built.window->routeMouseMove(from);
	built.window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, {}, from});
	built.window->routeMouseMove({(from.x + to.x) / 2.0f, (from.y + to.y) / 2.0f});
	built.window->render();
	built.window->routeMouseMove(to);
	built.window->render();
	built.window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, {}, to});
	built.window->render();
}

/// Where the assistant's panel is.
/// @param built The screen.
/// @return Its frame.
affresco::Rect panelOf(Built& built) {
	const affresco::Panel* panel = built.screen.find("assistantPanel");
	REQUIRE(panel != nullptr);
	return panel->frame();
}

/// Whether a rectangle is wholly inside the window.
/// @param built The screen.
/// @param frame The rectangle.
/// @return true if so.
bool inside(const Built& built, const affresco::Rect& frame) {
	return frame.left >= 0.0f && frame.top >= 0.0f && frame.right <= static_cast<float>(built.window->width()) &&
	       frame.bottom <= static_cast<float>(built.window->height());
}

} // namespace

TEST_CASE("assistant add-on: the panel moves by its header, stays inside the window, and keeps its place") {
	for(const std::filesystem::path& notation : bothNotations()) {
		CAPTURE(notation);
		const DataFolder data;
		affresco::Rect kept{};
		{
			Built built(data.path, {}, notation);
			built.run("assistant.open");
			const affresco::Rect first = panelOf(built);
			CHECK(first.right == 784.0f); // where it always opened
			CHECK(first.bottom == 628.0f);
			const affresco::Vec2 grip{first.left + 60.0f, first.top + 20.0f};

			drag(built, grip, {grip.x + 2.0f, grip.y + 1.0f}); // a click's jitter moves nothing
			CHECK(panelOf(built) == first);
			CHECK_FALSE(built.shown("assistantCorner"));

			drag(built, grip, {grip.x - 300.0f, grip.y - 40.0f});
			kept = panelOf(built);
			CHECK(kept.left == first.left - 300.0f);
			CHECK(kept.top == first.top - 40.0f);
			CHECK(built.shown("assistantCorner"));
			CHECK(built.assistant()["open"] == true);

			drag(built, {kept.left + 60.0f, kept.top + 20.0f}, {-500.0f, 5000.0f}); // off the window: against its edges
			CHECK(panelOf(built).left == 0.0f);
			CHECK(panelOf(built).bottom == 700.0f);
			built.window->setSize(700, 500);
			built.window->render();
			CHECK(inside(built, panelOf(built)));
			built.window->setSize(800, 700);
			built.window->render();
			CHECK(panelOf(built).bottom == 700.0f);

			const affresco::Rect cornered = panelOf(built);
			drag(built, {60.0f, cornered.top + 20.0f}, {60.0f + kept.left, kept.top + 20.0f});
			CHECK(panelOf(built) == kept);

			// Its buttons aren't the grip: a press that slides on one moves nothing
			const affresco::Rect button = built.screen.find("assistantNew")->frame();
			drag(built, {button.left + 4.0f, button.top + 16.0f}, {button.left + 24.0f, button.top + 16.0f});
			CHECK(panelOf(built) == kept);
		}
		Built again(data.path, {}, notation); // the next run of the app
		again.run("assistant.open");
		CHECK(panelOf(again) == kept);
		again.window->setFocus(again.screen.find("assistantGrip"));
		again.press(affresco::Key::Right);
		again.press(affresco::Key::Down);
		CHECK(panelOf(again).left == kept.left + 16.0f);
		CHECK(panelOf(again).top == kept.top + 16.0f);

		again.window->setSize(460, 700); // too narrow to move: in its corner
		again.window->render();
		CHECK(panelOf(again).right == 444.0f);
		again.press(affresco::Key::Left);
		CHECK(panelOf(again).right == 444.0f);
		again.window->setSize(800, 700);
		again.window->render();

		again.clickAt("assistantCorner");
		CHECK(panelOf(again).right == 784.0f);
		CHECK(panelOf(again).bottom == 628.0f);
		CHECK_FALSE(again.shown("assistantCorner"));
	}
}

namespace {

/// The entry of a small app that includes the add-on and, in its form narrower than 700, gives the launcher a rise and
/// a size of its own. Its font and the add-on are found in the examples' folder, copied beside it.
/// @param lisp Whether the entry is a program.
/// @return Its text.
std::string_view risingApp(bool lisp) {
	if(lisp)
		return R"lisp((ns rising.index (:require "shared/addons/assistant/assistant.lisp"))
(defscreen main "A page with a small form."
  :window {:title "Rising" :width 800 :height 700}
  :fonts {:default {:file "shared/fonts/Roboto-Regular.ttf" :size 14 :fallback [icons]}
          :icons {:file "shared/fonts/Lucide.ttf" :size 14}}
  (node#page))
(defcomputed assistantRise "Over the small form's bar." (if (= form "small") 60 0))
(defcomputed assistantLauncherSize "Larger in the small form." (if (= form "small") 48 state.assistant.size))
(defform small "The page in a small window." :when (< window.width 700) (node#small))
)lisp";
	return R"json({
	"format": "affrescoui-screen", "version": 2,
	"include": ["shared/addons/assistant/assistant.json"],
	"window": { "title": "Rising", "width": 800, "height": 700 },
	"fonts": {
		"default": { "file": "shared/fonts/Roboto-Regular.ttf", "size": 14, "fallback": ["icons"] },
		"icons": { "file": "shared/fonts/Lucide.ttf", "size": 14 }
	},
	"computed": {
		"assistantRise": "{{form == 'small' ? 60 : 0}}",
		"assistantLauncherSize": "{{form == 'small' ? 48 : state.assistant.size}}"
	},
	"root": { "id": "page" },
	"forms": { "small": { "when": "{{window.width < 700}}", "node": { "id": "small" } } }
})json";
}

} // namespace

TEST_CASE("assistant add-on: an app's form raises the launcher and sizes it, and a panel the person moved stays") {
	for(const bool lisp : {false, true}) {
		CAPTURE(lisp);
		const DataFolder data;
		std::filesystem::copy(std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / "shared", data.path / "shared",
		                      std::filesystem::copy_options::recursive);
		const std::filesystem::path entry = data.path / (lisp ? "index.screen.lisp" : "index.screen.json");
		std::ofstream(entry, std::ios::binary) << risingApp(lisp);
		Built built(data.path / "data", {}, entry);
		const auto launcher = [&built] {
			const affresco::Panel* panel = built.screen.find("assistantLauncher");
			REQUIRE(panel != nullptr);
			return panel->frame();
		};
		const auto resize = [&built](int width, int height) {
			built.window->setSize(width, height);
			built.settle();
		};
		CHECK(launcher().bottom == 684.0f); // the defaults: 16 from the edges, 40 wide
		CHECK(launcher().right - launcher().left == 40.0f);
		const json before = built.assistant();
		resize(650, 700);
		REQUIRE(built.screen.form() == "small");
		CHECK(launcher().bottom == 624.0f);
		CHECK(launcher().right - launcher().left == 48.0f);
		CHECK(built.assistant() == before); // no state is written as the form shows
		built.run("assistant.open");
		CHECK(panelOf(built).bottom == 560.0f); // over the launcher: 700 - 16 - 60 - 48 - 16
		CHECK(panelOf(built).top >= 0.0f);

		// Moved by the person, it stays across the forms, wholly inside the window
		resize(800, 700);
		const affresco::Rect cornered = panelOf(built);
		const affresco::Vec2 grip{cornered.left + 60.0f, cornered.top + 20.0f};
		drag(built, grip, {40.0f + 60.0f, 90.0f + 20.0f});
		const affresco::Rect moved = panelOf(built);
		CHECK(moved.left == 40.0f);
		CHECK(moved.top == 90.0f);
		const json place = built.assistant()["place"];
		resize(650, 700);
		REQUIRE(built.screen.form() == "small");
		CHECK(panelOf(built).left == 40.0f);
		CHECK(panelOf(built).top == 90.0f);
		CHECK(inside(built, panelOf(built)));
		CHECK(launcher().bottom == 624.0f); // the launcher still clears the form's bar
		resize(800, 700);
		CHECK(panelOf(built) == moved);
		CHECK(built.assistant()["place"] == place);
	}
}

TEST_CASE("assistant add-on: the header's buttons and its title never overlap, moved or folded") {
	for(const std::filesystem::path& notation : bothNotations()) {
		CAPTURE(notation);
		const DataFolder data;
		Built built(data.path, {}, notation);
		const auto apart = [&](std::size_t least) {
			std::vector<affresco::Rect> parts;
			for(const char* id : {"assistantGrip", "assistantCorner", "assistantViewButton", "assistantReviewsButton",
			                      "assistantHistoryButton", "assistantNew", "assistantFold", "assistantClose"})
				if(built.shown(id)) parts.push_back(built.screen.find(id)->frame());
			CHECK(parts.size() >= least);
			std::ranges::sort(parts, {}, &affresco::Rect::left);
			for(std::size_t part = 1; part < parts.size(); ++part) CHECK(parts[part - 1U].right <= parts[part].left);
		};
		built.run("assistant.open");
		apart(6);
		const affresco::Rect first = panelOf(built);
		drag(built, {first.left + 60.0f, first.top + 20.0f}, {first.left - 140.0f, first.top});
		apart(7);
		built.run("assistant.fold");
		apart(4);
		CHECK_FALSE(built.shown("assistantViewButton"));
	}
}

TEST_CASE("assistant add-on: the panel folds to its header, which says what waits, and unfolds") {
	for(const std::filesystem::path& notation : bothNotations()) {
		CAPTURE(notation);
		const DataFolder data;
		Built built(data.path, {}, notation);
		built.run("test.online");
		built.run("assistant.open");
		const affresco::Rect first = panelOf(built);
		drag(built, {first.left + 60.0f, first.top + 20.0f}, {first.left - 140.0f, first.top});
		const affresco::Rect open = panelOf(built);

		built.clickAt("assistantFold");
		CHECK(panelOf(built).height() == 56.0f);
		CHECK(panelOf(built).top == open.top); // the header stays under the pointer
		CHECK(built.focusIn("assistantFold"));
		CHECK_FALSE(built.shown("assistantInput"));
		CHECK_FALSE(built.shown("assistantNew"));
		CHECK(built.shown("assistantClose"));

		// A double click on the header unfolds it, and folds it; the app's own way to open it unfolds it too
		const affresco::Vec2 grip{open.left + 60.0f, open.top + 20.0f};
		const auto twice = [&] {
			for(int click = 0; click < 2; ++click) {
				built.window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, {}, grip});
				built.window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, {}, grip});
			}
			built.settle();
		};
		twice();
		CHECK(panelOf(built) == open);
		CHECK(built.focusIn("assistantComposer"));
		twice();
		CHECK(panelOf(built).height() == 56.0f);
		built.run("assistant.toggle");
		CHECK(panelOf(built) == open);
		CHECK(built.assistant()["open"] == true);
		built.run("assistant.toggle");
		CHECK(built.assistant()["open"] == false);
	}
}

TEST_CASE("assistant add-on: the app under the panel stays usable, and only Escape inside it closes it") {
	for(const std::filesystem::path& notation : bothNotations()) {
		CAPTURE(notation);
		const DataFolder data;
		Built built(data.path, {}, notation);
		built.run("assistant.open");
		int heard = 0;
		built.window->root().onMouseButton.connect([&](const affresco::MouseButtonEvent&) { ++heard; });
		const affresco::Vec2 outside{5.0f, 690.0f};
		affresco::Panel* under = built.window->panelAt(outside);
		REQUIRE(under != nullptr);
		if(under != &built.window->root())
			under->onMouseButton.connect([&](const affresco::MouseButtonEvent&) { ++heard; });
		built.window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, {}, outside});
		built.window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, {}, outside});
		built.settle();
		CHECK(heard == 2);
		CHECK(built.assistant()["open"] == true);
		built.window->setFocus(built.screen.find("assistantGrip"));
		built.press(affresco::Key::Escape);
		CHECK(built.assistant()["open"] == false);
	}
}

TEST_CASE("assistant add-on: opened again from the keyboard, its field has the focus and shows the ring") {
	for(const std::filesystem::path& notation : bothNotations()) {
		CAPTURE(notation);
		const DataFolder data;
		Built built(data.path, {}, notation);
		built.run("assistant.open");
		CHECK(built.focusIn("assistantComposer"));
		built.press(affresco::Key::Escape);
		CHECK(built.focusIn("assistantLauncher"));
		built.press(affresco::Key::Enter);
		CHECK(built.assistant()["open"] == true);
		CHECK(built.focusIn("assistantComposer"));
		CHECK(built.window->focusVisible());
	}
}

TEST_CASE("assistant add-on: folded, its header says how many proposals wait") {
	for(const std::filesystem::path& notation : bothNotations()) {
		CAPTURE(notation);
		const DataFolder data;
		Built built(data.path, {}, notation);
		built.run(notation == assistantScreen() ? "test.waiting" : "test.cards");
		built.run("assistant.open");
		const auto status = [&] {
			return dynamic_cast<const affresco::Label&>(*built.screen.find("assistantStatus")).text();
		};
		CHECK(status().find("wait") == std::string::npos);
		built.run("assistant.fold");
		CHECK(status().find("for you") != std::string::npos);
	}
}

TEST_CASE("assistant add-on: read from right to left, its header still follows the pointer") {
	const DataFolder data;
	Built built(data.path);
	built.run("test.arabic");
	built.run("assistant.open");
	const affresco::Rect first = panelOf(built);
	const affresco::Rect grip = built.screen.find("assistantGrip")->frame();
	drag(built, {grip.right - 40.0f, grip.top + 20.0f}, {grip.right - 140.0f, grip.top + 5.0f});
	CHECK(panelOf(built).left == first.left - 100.0f);
	CHECK(panelOf(built).top == first.top - 15.0f);
}
