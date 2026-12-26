/// @file
/// Speaking a request to the assistant add-on (examples/shared/addons/assistant), in both notations, with a recogniser
/// the test drives: the microphone's button and its keys write in the field, nothing is sent until the person presses
/// Enter, Escape puts the text back, what goes wrong is said, and without a recogniser there is no button.

#include "FakeRecogniser.hpp"
#include "Headless.hpp"
#include "Helpers.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <memory>
#include <string>
#include <system_error>

using affresco::Action;
using affresco::json;
using affresco::Key;
using affresco::Mods;
using affresco::MouseButton;
using affresco::test::FakeRecogniser;

namespace {

#ifdef __APPLE__
constexpr int mod = 0x0008; ///< The keys' "mod": Super.
#else
constexpr int mod = 0x0002; ///< The keys' "mod": Control.
#endif
constexpr int alt = 0x0004;   ///< Alt.
constexpr int shift = 0x0001; ///< Shift.

/// A folder for what one screen keeps, removed after it.
struct Folder {
	std::filesystem::path path = affresco::test::uniqueTemporaryPath("affrescoui-assistant-voice"); ///< It.

	Folder() { std::filesystem::create_directories(path); }
	~Folder() {
		std::error_code error; // a test's folder left behind fails nothing
		std::filesystem::remove_all(path, error);
	}
	Folder(const Folder&) = delete;
	Folder(Folder&&) = delete;
	Folder& operator=(const Folder&) = delete;
	Folder& operator=(Folder&&) = delete;
};

/// The add-on's screen in a headless window, with an agent connected and a microphone.
struct Speaking {
	Folder data;                                                                     ///< What the screen keeps.
	affresco::test::MemoryChannel agent;                                             ///< What the agent is sent.
	affresco::detail::ManualClock clock;                                             ///< The window's time.
	std::unique_ptr<affresco::Window> window;                                        ///< The window.
	affresco::Screen screen;                                                         ///< The screen.
	std::shared_ptr<FakeRecogniser> microphone = std::make_shared<FakeRecogniser>(); ///< What it speaks to.

	/// Builds a screen.
	/// @param file Its name in tests/render/screens.
	explicit Speaking(const char* file)
	    : window(affresco::detail::createHeadlessWindow(800, 700, clock)),
	      screen(affresco::Screen::fromFile(std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / ".." / "tests" /
		                                        "render" / "screens" / file,
		                                    data.path, affresco::Screen::History::InMemory)) {
		screen.setSpeech(microphone);
		screen.build(*window);
		screen.connect(agent, "agent/claude");
		settle();
	}

	/// Lets animations and deferred steps finish.
	void settle() {
		for(int frame = 0; frame < 8; ++frame) {
			clock.advance(50.0);
			window->runDeferredTasks();
			window->render();
			microphone->heard->tell();
		}
	}

	/// Presses and lets go of a key.
	/// @param key It.
	/// @param mods What is held with it.
	void press(Key key, int mods = 0) {
		window->routeKey({key, 0, Action::Press, {mods}});
		window->routeKey({key, 0, Action::Release, {mods}});
		settle();
	}

	/// The person's own click.
	/// @param id The panel.
	void click(const char* id) {
		const affresco::Panel* panel = screen.find(id);
		REQUIRE(panel);
		const affresco::Rect& frame = panel->frame();
		const affresco::Vec2 at{(frame.left + frame.right) / 2.0f, (frame.top + frame.bottom) / 2.0f};
		window->routeMouseButton({MouseButton::Left, Action::Press, Mods{}, at});
		window->routeMouseButton({MouseButton::Left, Action::Release, Mods{}, at});
		settle();
	}

	/// The assistant's state.
	/// @return It.
	[[nodiscard]] const json& assistant() { return screen.versions().state()["assistant"]; }

	/// How many requests the agent got.
	/// @return It.
	[[nodiscard]] int requests() const {
		int count = 0;
		for(const json& message : agent.sent)
			if(message.value("type", "") == "request") ++count;
		return count;
	}
};

constexpr const char* json_ = "assistant.screen.json";      ///< The add-on in JSON.
constexpr const char* lisp_ = "assistant-lisp.screen.lisp"; ///< The add-on in Lisp.

} // namespace

TEST_CASE("assistant voice: a click speaks into the field, the person corrects it and presses Enter") {
	for(const char* file : {json_, lisp_}) {
		CAPTURE(file);
		Speaking person(file);
		person.click("assistantLauncher");
		REQUIRE(person.assistant()["open"] == true);
		person.click("assistantVoice");
		REQUIRE(person.microphone->heard->on);
		CHECK(person.window->listening());
		person.microphone->heard->handlers.started();
		person.microphone->heard->handlers.level(0.7f);
		person.microphone->heard->handlers.partial("make the bored");
		person.settle();
		CHECK(person.assistant()["draft"] == "make the bored");
		CHECK(person.screen.find("assistantVoiceHalo") != nullptr);
		CHECK(person.requests() == 0);

		person.click("assistantVoice"); // off
		person.microphone->heard->handlers.finished("Make the bored calmer");
		person.settle();
		CHECK(person.assistant()["draft"] == "Make the bored calmer");
		CHECK(person.requests() == 0); // it never sends by itself
		CHECK(person.screen.find("assistantVoiceHalo") == nullptr);

		person.window->routeChar({U'!'}); // the field has the focus, the caret after the words
		person.settle();
		CHECK(person.assistant()["draft"] == "Make the bored calmer!");
		person.press(Key::Enter);
		CHECK(person.requests() == 1);
		CHECK(person.agent.sent.back()["text"] == "Make the bored calmer!");
		CHECK(person.assistant()["draft"] == "");
	}
}

TEST_CASE("assistant voice: the keys open the panel and speak, Escape puts the text back, then closes the panel") {
	for(const char* file : {json_, lisp_}) {
		CAPTURE(file);
		Speaking person(file);
		person.press(Key::V, mod | alt);
		CHECK(person.assistant()["open"] == true);
		REQUIRE(person.microphone->heard->on);
		person.microphone->heard->handlers.started();
		person.microphone->heard->handlers.partial("never mind");
		person.settle();
		CHECK(person.assistant()["draft"] == "never mind");
		person.press(Key::Escape);
		CHECK(person.assistant()["draft"] == "");
		CHECK_FALSE(person.microphone->heard->on);
		CHECK(person.assistant()["open"] == true); // the first Escape was the microphone's

		person.press(Key::V, mod | alt);
		person.microphone->heard->handlers.started();
		person.microphone->heard->handlers.partial("so far");
		person.settle();
		person.press(Key::V, mod | alt); // off: the last words are awaited
		person.press(Key::Escape);       // and given up
		CHECK(person.assistant()["draft"] == "");
		CHECK(person.assistant()["open"] == true);
		person.press(Key::Escape);
		CHECK(person.assistant()["open"] == false);
	}
}

TEST_CASE("assistant voice: closing the panel turns the microphone off, and sending ends the listening") {
	for(const char* file : {json_, lisp_}) {
		CAPTURE(file);
		Speaking person(file);
		person.press(Key::V, mod | alt);
		person.microphone->heard->handlers.started();
		person.microphone->heard->handlers.partial("send this");
		person.settle();
		person.press(Key::Enter);
		CHECK(person.requests() == 1);
		CHECK_FALSE(person.microphone->heard->on);
		person.microphone->heard->handlers.finished("send this again");
		person.settle();
		CHECK(person.assistant()["draft"] == "");

		person.press(Key::V, mod | alt);
		CHECK(person.microphone->heard->on);
		person.press(Key::A, mod | shift); // the panel's own keys
		CHECK(person.assistant()["open"] == false);
		CHECK_FALSE(person.microphone->heard->on);
	}
}

TEST_CASE("assistant voice: no button without a recogniser; one that says what to set where one can be") {
	for(const char* file : {json_, lisp_}) {
		CAPTURE(file);
		Speaking person(file);
		person.screen.setSpeech(nullptr);
		person.click("assistantLauncher");
		CHECK(person.screen.find("assistantVoice") == nullptr);

		const auto unset = std::make_shared<FakeRecogniser>();
		unset->trouble = affresco::speech::Problem{"setup", "set one"};
		person.screen.setSpeech(unset);
		person.settle();
		person.click("assistantVoice");
		CHECK(unset->sessions == 0);
		const json& messages = person.assistant()["messages"];
		REQUIRE_FALSE(messages.empty());
		CHECK(messages.back()["error"] == true);
		CHECK(messages.back()["text"].get<std::string>().find("speech-to-text server") != std::string::npos);

		person.screen.setSpeech(person.microphone);
		person.settle();
		person.click("assistantVoice");
		person.microphone->heard->handlers.failed({"weird", "the engine said so"});
		person.settle();
		CHECK(person.assistant()["messages"].back()["text"].get<std::string>().find("the engine said so") !=
		      std::string::npos);

		person.click("assistantVoice");
		person.microphone->heard->handlers.failed({"dictation", "the engine said so"});
		person.settle();
		CHECK(person.assistant()["messages"].back()["text"].get<std::string>().find("Keyboard > Dictation") !=
		      std::string::npos);
	}
}

TEST_CASE("assistant voice: a spoken draft that reads as code is no typed code: it runs only on the person's yes") {
	Speaking person(lisp_);
	person.press(Key::V, mod | alt);
	person.microphone->heard->handlers.started();
	person.microphone->heard->handlers.finished("(+ 1 2)");
	person.settle();
	REQUIRE(person.assistant()["draft"] == "(+ 1 2)");
	person.press(Key::Enter);
	CHECK(person.window->confirmation() != nullptr); // typed, it would have run
	CHECK(person.requests() == 0);
	for(const json& message : person.assistant()["messages"]) CHECK(message.value("kind", "") != "result");

	Speaking typing(lisp_); // the same draft, typed
	typing.press(Key::A, mod | shift);
	for(const char character : std::string("(+ 1 2)")) typing.window->routeChar({static_cast<char32_t>(character)});
	typing.settle();
	REQUIRE(typing.assistant()["draft"] == "(+ 1 2)");
	typing.press(Key::Enter);
	CHECK(typing.window->confirmation() == nullptr);
	REQUIRE_FALSE(typing.assistant()["messages"].empty());
	CHECK(typing.assistant()["messages"].back()["text"] == "=> 3");
}
