/// @file
/// The SDL platform (render's platform/sdl): what SDL's events become (sizes, touches, keys, typed and composed text,
/// links, the background), and how the event loop waits for them. On SDL's dummy video driver: no display, no OpenGL.
/// Only a build with AFFRESCOUI_PLATFORM=sdl has it.

#include "Headless.hpp"
#include "platform/Platform.hpp"
#include "platform/sdl/SdlKeys.hpp"
#include "platform/sdl/SdlPlatform.hpp"
#include "platform/sdl/SdlText.hpp"

#include <affresco/render/Panel.hpp>
#include <affresco/render/TextArea.hpp>
#include <affresco/render/Window.hpp>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>

#include <doctest/doctest.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using affresco::DeviceKind;
using affresco::InputDevice;
using affresco::Key;
using affresco::SafeArea;
using affresco::TextEntry;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using affresco::platform::NativeWindow;
using affresco::platform::Platform;
using affresco::platform::sdl::TextComposer;
using affresco::platform::sdl::TextEdit;

namespace {

/// The platform on SDL's dummy driver, with a window that hears its events.
struct Started {
	std::optional<SafeArea> covered = SafeArea{}; ///< What the device covers, as the system would tell it.
	std::unique_ptr<Platform> platform;           ///< The platform.
	ManualClock clock;                            ///< The window's time.
	std::unique_ptr<NativeWindow> native;         ///< SDL's window.
	std::unique_ptr<affresco::Window> window;     ///< The one its events go to.

	/// Starts it.
	/// @param phone Whether it is a phone.
	explicit Started(bool phone) {
		SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
		affresco::platform::SdlOptions options;
		options.contexts = false;
		options.phone = phone;
		options.covered = [this](SDL_Window*) { return covered; };
		platform = affresco::platform::createSdlPlatform(std::move(options));
		native = platform->createWindow("Test", 400, 300);
		window = createHeadlessWindow(100, 100, clock);
		native->connect(*window);
		turn();
	}
	~Started() {
		native.reset(); // before SDL stops
	}
	Started(const Started&) = delete;
	Started& operator=(const Started&) = delete;
	Started(Started&&) = delete;
	Started& operator=(Started&&) = delete;

	/// SDL's window.
	/// @return It.
	[[nodiscard]] SDL_Window* sdl() const { return static_cast<SDL_Window*>(native->handle()); }
	/// Delivers what was queued.
	void turn() const { platform->waitEvents(0.0); }
	/// Queues an event of the window.
	/// @param type Its kind.
	/// @param fill Sets the rest.
	template <typename Fill> void push(SDL_EventType type, Fill fill) const {
		SDL_Event event{};
		event.type = type;
		event.window.windowID = SDL_GetWindowID(sdl());
		fill(event);
		REQUIRE(SDL_PushEvent(&event));
	}
	/// Queues an event with nothing more to say.
	/// @param type Its kind.
	void push(SDL_EventType type) const {
		push(type, [](SDL_Event&) {});
	}
	/// Queues what an on-screen keyboard does for a key: pressed and let go.
	/// @param code The key.
	void softKey(SDL_Scancode code) const {
		for(const bool down : {true, false})
			push(down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP, [&](SDL_Event& event) {
				event.key.scancode = code;
				event.key.down = down;
			});
	}
	/// Queues a typed text.
	/// @param text It; it outlives the turn.
	void text(const char* text) const {
		push(SDL_EVENT_TEXT_INPUT, [&](SDL_Event& event) { event.text.text = text; });
	}
	/// Queues what an input method composes.
	/// @param text It; it outlives the turn.
	void editing(const char* text) const {
		push(SDL_EVENT_TEXT_EDITING, [&](SDL_Event& event) { event.edit.text = text; });
	}
	/// Queues a finger's event.
	/// @param type Its kind.
	/// @param x From the left, 0 to 1.
	/// @param y From the top, 0 to 1.
	void finger(SDL_EventType type, float x, float y) const {
		push(type, [&](SDL_Event& event) {
			event.tfinger.windowID = SDL_GetWindowID(sdl());
			event.tfinger.fingerID = 7;
			event.tfinger.x = x;
			event.tfinger.y = y;
			event.tfinger.timestamp = SDL_GetTicksNS();
		});
	}
	/// Adds a text field over the whole window and gives it the focus, as a tap would.
	/// @return It.
	[[nodiscard]] affresco::TextArea& field() const {
		auto& area = window->root().add<affresco::TextArea>();
		area.setSize(affresco::px(400.0f), affresco::px(300.0f));
		finger(SDL_EVENT_FINGER_DOWN, 0.5f, 0.5f);
		finger(SDL_EVENT_FINGER_UP, 0.5f, 0.5f);
		turn();
		// A window without a renderer has no window of the system's to ask, so its keyboard is asked for here
		if(window->onScreenKeyboard() != TextEntry::None) native->showKeyboard(window->onScreenKeyboard());
		return area;
	}
};

} // namespace

TEST_CASE("sdl: keys, modifiers and buttons are the typed events'") {
	using namespace affresco::platform::sdl;
	CHECK(keyOf(SDL_SCANCODE_Q) == Key::Q);
	CHECK(keyOf(SDL_SCANCODE_0) == Key::Num0);
	CHECK(keyOf(SDL_SCANCODE_9) == Key::Num9);
	CHECK(keyOf(SDL_SCANCODE_F12) == Key::F12);
	CHECK(keyOf(SDL_SCANCODE_F13) == Key::F13);
	CHECK(keyOf(SDL_SCANCODE_KP_7) == Key::Keypad7);
	CHECK(keyOf(SDL_SCANCODE_RETURN) == Key::Enter);
	CHECK(keyOf(SDL_SCANCODE_VOLUMEUP) == Key::Unknown);
	CHECK(modsOf(SDL_KMOD_LSHIFT | SDL_KMOD_RGUI).shift());
	CHECK(modsOf(SDL_KMOD_LSHIFT | SDL_KMOD_RGUI).super());
	CHECK_FALSE(modsOf(SDL_KMOD_LSHIFT).control());
	CHECK(buttonOf(SDL_BUTTON_RIGHT) == affresco::MouseButton::Right);
	CHECK(buttonOf(SDL_BUTTON_MIDDLE) == affresco::MouseButton::Middle);
	CHECK(buttonOf(200) == std::nullopt);
}

TEST_CASE("sdl: a composition is what types it") {
	TextComposer composer;
	CHECK(composer.compose("ni") == TextEdit{0, U"ni"});
	CHECK(composer.compose("nih") == TextEdit{0, U"h"});
	CHECK(composer.compose("你") == TextEdit{3, U"你"});
	CHECK(composer.composing());
	CHECK(composer.commit("你好") == TextEdit{0, U"好"});
	CHECK_FALSE(composer.composing());
	CHECK(composer.compose("x") == TextEdit{0, U"x"});
	CHECK(composer.compose("") == TextEdit{1, U""}); // given up
	CHECK(composer.commit("a\x07\r") == TextEdit{0, U"a"});
}

TEST_CASE("sdl: a phone says its size, its kind and what it covers") {
	Started phone(true);
	CHECK(phone.window->width() == 400); // SDL's window's, not the 100 that was asked for
	CHECK(phone.window->height() == 300);
	CHECK(phone.window->device() != DeviceKind::Desktop);
	CHECK(phone.window->pointerDevice() == InputDevice::Touch);

	phone.covered = SafeArea{47.0f, 0.0f, 34.0f, 0.0f};
	phone.push(SDL_EVENT_WINDOW_SAFE_AREA_CHANGED);
	phone.turn();
	CHECK(phone.window->safeArea() == SafeArea{47.0f, 0.0f, 34.0f, 0.0f});

	REQUIRE(SDL_SetWindowSize(phone.sdl(), 300, 400)); // turned
	phone.turn();
	CHECK(phone.window->width() == 300);
	CHECK(phone.window->height() == 400);
}

TEST_CASE("sdl: fingers tap at their place in window units") {
	const Started phone(true);
	auto& button = phone.window->root().add<affresco::Panel>();
	button.setSize(affresco::px(100.0f), affresco::px(50.0f));
	int clicks = 0;
	button.onMouseButton.connect([&](const affresco::MouseButtonEvent& event) {
		clicks += event.action == affresco::Action::Release && !phone.window->cancellingPress();
	});
	phone.finger(SDL_EVENT_FINGER_DOWN, 0.1f, 0.05f); // 40, 15
	phone.finger(SDL_EVENT_FINGER_UP, 0.1f, 0.05f);
	phone.turn();
	CHECK(clicks == 1);
	phone.finger(SDL_EVENT_FINGER_DOWN, 0.1f, 0.05f);
	phone.finger(SDL_EVENT_FINGER_CANCELED, 0.1f, 0.05f);
	phone.turn();
	CHECK(clicks == 1); // the system took the finger away
}

TEST_CASE("sdl: a tap on a field shows the keyboard, and what it types is typed once") {
	const Started phone(true);
	const affresco::TextArea& field = phone.field();
	CHECK(phone.window->onScreenKeyboard() == TextEntry::Line);
	CHECK(SDL_TextInputActive(phone.sdl()));

	phone.softKey(SDL_SCANCODE_H); // SDL makes keys of the text, then says the text
	phone.softKey(SDL_SCANCODE_I);
	phone.text("hi");
	phone.turn();
	CHECK(field.text() == "hi");
	phone.softKey(SDL_SCANCODE_BACKSPACE);
	phone.turn();
	CHECK(field.text() == "h");

	phone.editing("ni");
	phone.turn();
	CHECK(field.text() == "hni");
	phone.editing("你");
	phone.text("你");
	phone.turn();
	CHECK(field.text() == "h你");

	phone.push(SDL_EVENT_SCREEN_KEYBOARD_HIDDEN); // the person put it away
	phone.turn();
	CHECK(phone.window->onScreenKeyboard() == TextEntry::None);
	CHECK_FALSE(SDL_TextInputActive(phone.sdl()));
}

TEST_CASE("sdl: several lines from a phone's keyboard are pasted, and Enter alone is pressed") {
	const Started phone(true);
	int enters = 0;
	const affresco::TextArea& field = phone.field();
	phone.window->onKey.connect([&](const affresco::KeyEvent& event) {
		enters += event.key == Key::Enter && event.action == affresco::Action::Press;
	});
	phone.softKey(SDL_SCANCODE_RETURN);
	phone.turn();
	CHECK(enters == 1);
	phone.softKey(SDL_SCANCODE_A);
	phone.softKey(SDL_SCANCODE_RETURN);
	phone.softKey(SDL_SCANCODE_B);
	phone.text("a\nb");
	phone.turn();
	CHECK(enters == 1);
	CHECK(field.text() == "a b"); // a field of one line
}

TEST_CASE("sdl: a real keyboard's keys and text on a desktop") {
	const Started desktop(false);
	CHECK(desktop.window->device() == DeviceKind::Desktop);
	std::vector<affresco::KeyEvent> keys;
	desktop.window->onKey.connect([&](const affresco::KeyEvent& event) { keys.push_back(event); });
	desktop.push(SDL_EVENT_KEY_DOWN, [](SDL_Event& event) {
		event.key.scancode = SDL_SCANCODE_S;
		event.key.mod = SDL_KMOD_LCTRL;
		event.key.down = true;
	});
	desktop.turn();
	REQUIRE(keys.size() == 1);
	CHECK(keys[0].key == Key::S);
	CHECK(keys[0].mods.control());
}

TEST_CASE("sdl: a link of the program's scheme is a link, and anything else a dropped file") {
	const Started phone(true);
	std::vector<std::string> links, files;
	affresco::platform::PlatformEvents events;
	events.link = [&](std::string link) { links.push_back(std::move(link)); };
	phone.platform->listen(std::move(events));
	phone.platform->setLinkScheme("myapp");
	phone.window->onDrop.connect([&](const affresco::DropEvent& drop) { files = drop.paths; });
	for(const char* data : {"MyApp:open?x=1", "/tmp/myapp:file"})
		phone.push(SDL_EVENT_DROP_FILE, [&](SDL_Event& event) {
			event.drop.windowID = 0;
			event.drop.data = data;
		});
	phone.push(SDL_EVENT_DROP_COMPLETE, [](SDL_Event& event) { event.drop.windowID = 0; });
	phone.turn();
	CHECK(links == std::vector<std::string>{"MyApp:open?x=1"});
	CHECK(files == std::vector<std::string>{"/tmp/myapp:file"});
}

TEST_CASE("sdl: Android's back is said, once a press") {
	const Started phone(true);
	int backs = 0;
	affresco::platform::PlatformEvents events;
	events.back = [&] { ++backs; };
	phone.platform->listen(std::move(events));
	phone.softKey(SDL_SCANCODE_AC_BACK);
	phone.turn();
	CHECK(backs == 1);
}

TEST_CASE("sdl: in the background the event loop waits until the program is back") {
	const Started phone(true);
	std::vector<std::string> told;
	affresco::platform::PlatformEvents events;
	events.background = [&] { told.emplace_back("background"); };
	events.foreground = [&] { told.emplace_back("foreground"); };
	phone.platform->listen(std::move(events));

	phone.push(SDL_EVENT_DID_ENTER_FOREGROUND); // as at its first start
	phone.turn();
	CHECK(told.empty());

	phone.push(SDL_EVENT_DID_ENTER_BACKGROUND);
	CHECK(told == std::vector<std::string>{"background"}); // at once: the system waits for nobody
	std::thread back([] {
		std::this_thread::sleep_for(std::chrono::milliseconds(60));
		SDL_Event event{};
		event.type = SDL_EVENT_DID_ENTER_FOREGROUND;
		SDL_PushEvent(&event);
	});
	const std::uint64_t before = SDL_GetTicksNS();
	phone.platform->wake();          // a task of another thread doesn't end the wait
	phone.platform->waitEvents(0.0); // nor does a timer that is due
	const std::uint64_t waited = SDL_GetTicksNS() - before;
	back.join();
	CHECK(waited >= 40'000'000);
	CHECK(told == std::vector<std::string>{"background", "foreground"});
}

TEST_CASE("sdl: another thread wakes the wait, and closing is asked") {
	const Started desktop(false);
	std::thread other([&] {
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
		desktop.platform->wake();
	});
	const std::uint64_t events = desktop.platform->eventsDelivered();
	desktop.platform->waitEvents(std::nullopt);
	other.join();
	CHECK(desktop.platform->eventsDelivered() == events); // a wake is no event of the person's

	bool keep = true;
	desktop.window->onCloseRequested.connect([&](affresco::CloseRequest& request) { request.keepOpen = keep; });
	desktop.push(SDL_EVENT_WINDOW_CLOSE_REQUESTED);
	desktop.turn();
	CHECK_FALSE(desktop.native->shouldClose());
	keep = false;
	desktop.push(SDL_EVENT_WINDOW_CLOSE_REQUESTED);
	desktop.turn();
	CHECK(desktop.native->shouldClose());
}
