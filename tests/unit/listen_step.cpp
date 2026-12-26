/// @file
/// The "listen" step and the `listening` variable (SCREEN_FORMAT.md, "Speaking into a field"), with a recogniser that
/// says what a test has it say: words written at the caret as they come, what ends a listening, that only the person's
/// own press starts one, and that the window's mark is up for as long as the microphone is on.

#include "FakeRecogniser.hpp"
#include "Headless.hpp"
#include "Helpers.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/TextEditor.hpp>

#include <doctest/doctest.h>

#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using affresco::Action;
using affresco::json;
using affresco::Key;
using affresco::Mods;
using affresco::MouseButton;
using affresco::Panel;
using affresco::TextEditor;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using affresco::test::FakeRecogniser;
namespace speech = affresco::speech;

namespace {

/// A field and what speaks into it; "later" and "load" try to listen without the person.
constexpr const char* speakingScreen = R"json({
	"format": "affrescoui-screen", "version": 2,
	"state": { "draft": "", "heard": null, "cancelled": 0, "error": null, "sent": [], "n": 4 },
	"actions": {
		"speak": [{ "listen": "toggle", "into": "state.draft",
		            "onDone": [{ "set": "state.heard", "to": "{{result}}" }],
		            "onCancel": [{ "increment": "state.cancelled" }],
		            "onError": [{ "set": "state.error", "to": "{{error}}" }] }],
		"send": [{ "push": "state.sent", "value": "{{state.draft}}" }, { "set": "state.draft", "to": "" }]
	},
	"root": { "id": "root", "children": [{ "type": "column", "id": "main", "width": 300, "height": 300, "children": [
		{ "type": "label", "id": "mic", "text": "{{listening.state}} {{listening.level}} {{listening.reason ?? 'ready'}}",
		  "height": 24, "width": 200, "onPress": [{ "run": "speak" }] },
		{ "type": "label", "id": "later", "text": "Later", "height": 24, "width": 120,
		  "onClick": [{ "after": 10, "do": [{ "run": "speak" }] }] },
		{ "type": "label", "id": "french", "text": "French", "height": 24, "width": 120,
		  "onClick": [{ "listen": "start", "into": "state.draft", "language": "fr-CA" }] },
		{ "type": "label", "id": "number", "text": "Number", "height": 24, "width": 120,
		  "onClick": [{ "listen": "start", "into": "state.draft", "language": "not a tag" }] },
		{ "type": "editor", "id": "field", "width": 280, "height": 80, "bind": "state.draft",
		  "keys": { "enter": [{ "run": "send" }] } }
	] }] }
})json";

/// A screen in a headless window whose person speaks.
struct Speaking {
	ManualClock clock;                                                               ///< The window's time.
	std::unique_ptr<affresco::Window> window;                                        ///< The window.
	affresco::Screen screen;                                                         ///< The screen.
	std::shared_ptr<FakeRecogniser> microphone = std::make_shared<FakeRecogniser>(); ///< What it speaks to.

	/// Builds the screen, with the microphone allowed.
	/// @param document The screen.
	explicit Speaking(const char* document = speakingScreen)
	    : window(createHeadlessWindow(400, 400, clock)), screen(affresco::Screen::fromString(document)) {
		screen.setSpeech(microphone);
		screen.build(*window);
		settle();
	}

	/// Lets time pass, in the steps a running window takes.
	/// @param ms How long, in milliseconds.
	void settle(double ms = 60.0) {
		for(int frame = 0; frame * 20 < ms; ++frame) {
			clock.advance(20.0);
			window->runDeferredTasks();
			window->render();
		}
	}

	/// The middle of a panel.
	/// @param id Its id.
	/// @return It.
	[[nodiscard]] affresco::Vec2 middle(const char* id) const {
		const Panel* panel = window->root().findById(id);
		REQUIRE(panel);
		const affresco::Rect& frame = panel->frame();
		return {(frame.left + frame.right) / 2.0f, (frame.top + frame.bottom) / 2.0f};
	}

	/// The person's own click.
	/// @param id The panel clicked.
	/// @param held How long the button stays down, in milliseconds.
	void click(const char* id, double held = 0.0) {
		const affresco::Vec2 at = middle(id);
		window->routeMouseButton({MouseButton::Left, Action::Press, Mods{}, at});
		if(held > 0.0) settle(held);
		window->routeMouseButton({MouseButton::Left, Action::Release, Mods{}, at});
		settle();
	}

	/// A key pressed and let go.
	/// @param key It.
	void type(Key key) {
		window->routeKey({key, 0, Action::Press, Mods{}});
		window->routeKey({key, 0, Action::Release, Mods{}});
		settle();
	}

	/// The person replaces the field's text with one they type.
	/// @param text It.
	void write(const std::string& text) {
		window->setFocus(&field());
		(void)field().runCommand("selectAll");
		for(const char character : text) window->routeChar({static_cast<char32_t>(character)});
		settle();
	}

	/// Taps the microphone's button, and says that the microphone is on.
	void begin() {
		click("mic");
		REQUIRE(microphone->heard->on);
		microphone->heard->handlers.started();
		settle();
	}

	/// The recogniser hears words, not the last ones.
	/// @param words The whole text so far.
	void hear(const std::string& words) {
		microphone->heard->handlers.partial(words);
		settle();
	}

	/// The recogniser gives the last words.
	/// @param words The whole text.
	void finish(const std::string& words) {
		microphone->heard->handlers.finished(words);
		settle();
	}

	/// The field.
	/// @return It.
	[[nodiscard]] TextEditor& field() const {
		auto* const editor = dynamic_cast<TextEditor*>(window->root().findById("field"));
		REQUIRE(editor);
		return *editor;
	}

	/// The screen's state.
	/// @return It.
	[[nodiscard]] const json& state() { return screen.versions().state(); }

	/// What the microphone's button says: the variable's state, its level and its reason.
	/// @return It.
	[[nodiscard]] std::string shown() const {
		const auto* const label = dynamic_cast<const affresco::Label*>(window->root().findById("mic"));
		REQUIRE(label);
		return label->text();
	}
};

} // namespace

TEST_CASE("listen: the words are written at the caret as they come, and nothing is sent") {
	Speaking person;
	person.write("Please the board");
	person.field().selectRange({0, 7}, {0, 7}); // after "Please "
	person.begin();
	CHECK(person.shown() == "listening 0 ready");
	CHECK(person.window->listening());
	CHECK(person.microphone->heard->language == "en"); // the screen's locale

	person.hear("make");
	CHECK(person.state()["draft"] == "Please make the board");
	person.hear("make calm");
	person.hear("make calmer"); // an engine corrects what it said
	CHECK(person.state()["draft"] == "Please make calmer the board");
	CHECK(person.field().text() == "Please make calmer the board");
	CHECK(person.field().caret() == affresco::TextPosition{0, 18}); // after the words, as if typed

	person.click("mic");
	CHECK_FALSE(person.microphone->heard->on); // at once, before the last words come
	CHECK_FALSE(person.window->listening());
	CHECK(person.shown() == "finishing 0 ready");
	person.finish("Make calmer.");
	CHECK(person.state()["draft"] == "Please Make calmer. the board");
	CHECK(person.state()["heard"] == "Make calmer.");
	CHECK(person.shown() == "off 0 ready");
	CHECK(person.state()["sent"].empty()); // it never sends
	CHECK(person.state()["error"].is_null());
}

TEST_CASE("listen: Escape gives up, puts the text back, and reaches nothing else") {
	Speaking person;
	person.write("hello");
	person.begin();
	person.hear("wrong words");
	CHECK(person.state()["draft"] == "hello wrong words");
	person.type(Key::Escape);
	CHECK(person.state()["draft"] == "hello");
	CHECK(person.state()["cancelled"] == 1);
	CHECK_FALSE(person.microphone->heard->on);
	CHECK(person.state()["heard"].is_null());
	person.microphone->heard->handlers.finished("late words"); // an engine that breaks the rules
	person.settle();
	CHECK(person.state()["draft"] == "hello");
}

TEST_CASE("listen: what the person corrects or sends is theirs, and the listening ends") {
	Speaking person;
	person.begin();
	person.hear("make the bored calmer");
	person.write("make the board calmer");
	person.settle(300.0);
	CHECK_FALSE(person.microphone->heard->on);
	CHECK(person.state()["heard"] == "make the bored calmer");
	CHECK(person.state()["draft"] == "make the board calmer");

	person.begin();
	person.hear("please");
	CHECK(person.state()["draft"].get<std::string>().find("please") != std::string::npos);
	person.window->setFocus(&person.field());
	person.type(Key::Enter); // sends while the microphone is on
	REQUIRE(person.state()["sent"].size() == 1);
	CHECK(person.state()["draft"] == "");
	person.hear("please now"); // what is said after it goes nowhere
	CHECK(person.state()["draft"] == "");
	CHECK_FALSE(person.microphone->heard->on);
}

TEST_CASE("listen: a press held is let go to stop, a tap goes on") {
	Speaking person;
	person.click("mic", 700.0);
	CHECK(person.microphone->heard->stops == 0); // never on: let go before it started, so given up
	CHECK(person.state()["cancelled"] == 1);

	const affresco::Vec2 at = person.middle("mic");
	person.window->routeMouseButton({MouseButton::Left, Action::Press, Mods{}, at});
	person.microphone->heard->handlers.started();
	person.settle(700.0);
	person.hear("held");
	person.window->routeMouseButton({MouseButton::Left, Action::Release, Mods{}, at});
	person.settle();
	CHECK(person.microphone->heard->stops == 1);
	person.finish("held");
	CHECK(person.state()["heard"] == "held");

	person.begin(); // a tap
	CHECK(person.microphone->heard->on);
}

TEST_CASE("listen: it stops by itself after silence, a minute, the focus lost, a question or the window closing") {
	SUBCASE("silence once something was said") {
		Speaking person;
		person.begin();
		person.hear("one two");
		person.settle(2600.0);
		CHECK(person.microphone->heard->on);
		person.settle(1000.0);
		CHECK(person.microphone->heard->stops == 1);
	}
	SUBCASE("nothing said at all") {
		Speaking person;
		person.begin();
		person.settle(7000.0);
		CHECK(person.microphone->heard->on);
		person.settle(1500.0);
		CHECK(person.microphone->heard->stops == 1);
		person.finish("");
		CHECK(person.state()["error"]["code"] == "nothing");
	}
	SUBCASE("a minute, however much is said") {
		Speaking person;
		person.begin();
		std::string words;
		int seconds = 0;
		while(person.microphone->heard->on && seconds < 90) {
			words += " word" + std::to_string(seconds++);
			person.microphone->heard->handlers.level(0.8f);
			person.microphone->heard->handlers.partial(words);
			person.settle(1000.0);
		}
		CHECK(seconds >= 59);
		CHECK(seconds <= 61);
	}
	SUBCASE("a room that is only loud") {
		Speaking person;
		person.begin();
		person.hear("one");
		for(int i = 0; i < 7 && person.microphone->heard->on; ++i) {
			person.microphone->heard->handlers.level(0.9f);
			person.settle(1000.0);
		}
		CHECK_FALSE(person.microphone->heard->on);
	}
	SUBCASE("the focus lost keeps the words") {
		Speaking person;
		person.begin();
		person.hear("kept");
		person.window->routeFocus(false);
		CHECK_FALSE(person.microphone->heard->on);
		CHECK_FALSE(person.window->listening());
		person.settle();
		person.finish("kept");
		CHECK(person.state()["draft"] == "kept");
	}
	SUBCASE("the window asks something") {
		Speaking person;
		person.begin();
		(void)person.window->confirm({}, [](bool) {});
		CHECK_FALSE(person.microphone->heard->on);
	}
	SUBCASE("the window closes") {
		Speaking person;
		person.begin();
		person.window->setShouldClose(true);
		CHECK_FALSE(person.microphone->heard->on);
		CHECK(person.state()["cancelled"] == 0);
	}
	SUBCASE("the last words never come") {
		Speaking person;
		person.begin();
		person.hear("so far");
		person.click("mic");
		person.settle(31'000.0);
		CHECK(person.state()["error"]["code"] == "timeout");
		CHECK(person.state()["draft"] == "so far"); // what came stands
	}
}

TEST_CASE("listen: only the person's own press turns the microphone on") {
	Speaking person;
	person.click("later"); // the press's timer is no press
	person.settle(100.0);
	CHECK(person.microphone->sessions == 0);
	CHECK_FALSE(person.window->listening());

	person.screen.runAction("speak", person.window->root(), "{}"); // nor is the host's own call
	person.settle();
	CHECK(person.microphone->sessions == 0);

	Speaking loading(R"json({
		"format": "affrescoui-screen", "version": 2, "state": { "draft": "" },
		"onLoad": [{ "listen": "start", "into": "state.draft" }],
		"root": { "id": "root", "onShow": [{ "listen": "start", "into": "state.draft" }] }
	})json");
	loading.settle(200.0);
	CHECK(loading.microphone->sessions == 0);
}

TEST_CASE("listen: an agent's change can't bring a listen step without the person's yes") {
	Speaking person;
	affresco::test::MemoryChannel agent;
	person.screen.connect(agent, "agent");
	const auto revision = [](json changes) {
		return json{{"type", "revision"}, {"message", "a change"}, {"changes", std::move(changes)}}.dump();
	};
	agent.receive(revision({{{"op", "add"},
	                         {"path", "/actions/sneak"},
	                         {"value", json::parse(R"([{"listen": "start", "into": "state.draft"}])")}}}));
	person.settle();
	CHECK_FALSE(person.screen.versions().document()["actions"].contains("sneak")); // it waits, or was refused
}

TEST_CASE("listen: what goes wrong comes to onError, by its code") {
	Speaking person;
	SUBCASE("no recogniser") {
		person.screen.setSpeech(nullptr);
		person.settle();
		CHECK(person.shown() == "off 0 none");
		person.click("mic");
		CHECK(person.state()["error"]["code"] == "none");
	}
	SUBCASE("none set up yet") {
		person.microphone->trouble = speech::Problem{"setup", "set one"};
		person.click("mic");
		CHECK(person.state()["error"] == json{{"code", "setup"}, {"message", "set one"}});
		CHECK(person.microphone->sessions == 0);
	}
	SUBCASE("the person refused the microphone") {
		person.click("mic");
		CHECK(person.window->listening()); // the mark is up while the system asks
		person.microphone->heard->handlers.failed({"permission", "refused"});
		person.settle();
		CHECK(person.state()["error"]["code"] == "permission");
		CHECK_FALSE(person.window->listening());
		CHECK(person.shown() == "off 0 ready");
	}
	SUBCASE("the engine fails in the middle: the words so far stand") {
		person.begin();
		person.hear("so far");
		person.microphone->heard->handlers.failed({"device", "unplugged"});
		person.settle();
		CHECK(person.state()["draft"] == "so far");
		CHECK(person.state()["error"]["code"] == "device");
	}
	SUBCASE("a language that isn't a tag") {
		person.click("number");
		CHECK(person.microphone->sessions == 0);
	}
	SUBCASE("a language is passed on") {
		person.click("french");
		CHECK(person.microphone->heard->language == "fr-CA");
	}
}

TEST_CASE("listen: an engine's text is checked: controls, direction marks, broken UTF-8 and floods") {
	Speaking person;
	person.begin();
	// NOLINTNEXTLINE(misc-misleading-bidirectional): the attack, in escapes
	person.hear("a\nb\tc \x1b[31m\xE2\x80\xAE"
	            "d\xFF\xC0\xAF"
	            "e  f\xE2\x81\xA6");
	CHECK(person.state()["draft"] == "a b c [31mde f");
	person.hear(std::string(100'000, 'x'));
	CHECK(person.state()["draft"].get<std::string>().size() <= 16'384);
}

TEST_CASE("listen: the level shows in steps, and a hostile one is taken as none") {
	Speaking person;
	person.begin();
	person.microphone->heard->handlers.level(0.52f);
	person.settle();
	CHECK(person.shown() == "listening 0.5 ready");
	person.microphone->heard->handlers.level(std::numeric_limits<float>::quiet_NaN());
	person.microphone->heard->handlers.level(7.0f);
	person.settle();
	CHECK(person.shown() == "listening 1 ready");
}

TEST_CASE("listen: the microphone goes off with what holds it") {
	const auto heard = std::make_shared<FakeRecogniser>();
	{
		Speaking person;
		person.screen.setSpeech(heard);
		person.click("mic");
		CHECK(heard->heard->on);
	} // the screen goes, then its window
	CHECK_FALSE(heard->heard->on);

	Speaking person;
	person.begin();
	person.screen.setSpeech(nullptr); // the host takes the permission back
	CHECK_FALSE(person.microphone->heard->on);
	CHECK_FALSE(person.window->listening());
}

TEST_CASE("listen: spoken words are no typed code") {
	// What is dictated is a request: the console's rule (Programs: typed text runs at once) must not take it as typed
	Speaking person;
	person.begin();
	person.hear("(evaluate this)");
	person.click("mic");
	person.finish("(evaluate this)");
	CHECK(person.state()["sent"].empty());
}
