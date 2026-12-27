/// @file
/// The GLFW platform: windows with an OpenGL 4.1 core or OpenGL ES 3.0 context (AFFRESCOUI_GL_BACKEND), their
/// input, cursors, clipboard, dropped files, display scale, place on the desktop and layer, the close the person asks
/// for, and the event loop's waiting. What GLFW doesn't do (the colour scheme, native menu bars, file dialogs) comes
/// from platform/Desktop.hpp; the windows' hints, icon and display from platform/GlfwHints.cpp. Besides those files,
/// the only one of the render module that calls GLFW.

#include "platform/Desktop.hpp"
#include "platform/GlfwHints.hpp"
#include "platform/Platform.hpp"
#include "platform/UnitScale.hpp"
#ifdef __EMSCRIPTEN__
#include "platform/web/WebTouch.hpp"
#endif

#include "affresco/core/Log.hpp"
#include "affresco/render/Bitmap.hpp"
#include "affresco/render/Window.hpp"

#include <GLFW/glfw3.h>
#ifdef __EMSCRIPTEN__
#include <GLFW/emscripten_glfw3.h>
#endif

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace affresco::platform {

namespace {

/// Looks an OpenGL function up in the current context: GLFW's lookup returns a function pointer, so glad calls this
/// one, of the loader's own type, and not GLFW's through a cast (a call through the wrong type is undefined).
/// @param name The function's name.
/// @return Its address, or nullptr.
void* glFunction(const char* name) {
	return reinterpret_cast<void*>(glfwGetProcAddress(name)); // NOLINT(*-reinterpret-cast): GLFW's own type
}

#ifdef AFFRESCOUI_GLES3
constexpr const char* contextName = "OpenGL ES 3.0 context"; ///< What windows ask for, for errors.
#else
constexpr const char* contextName = "OpenGL 4.1 core context"; ///< What windows ask for, for errors.
#endif

/// What the platform's windows tell its event loop, and what it tells them. Main thread only.
struct LoopState {
	bool waiting = false;            ///< Inside waitEvents(): only then must a window's wake() post an event.
	std::uint64_t events = 0;        ///< The events the windows were delivered (Platform::eventsDelivered()).
	GLFWwindow* focused = nullptr;   ///< The window with the keyboard focus, where a gamepad's presses go, or nullptr.
	bool iconPinned = false;         ///< Whether only one window sets the application's icon (setIconWindow()).
	GLFWwindow* iconWindow = nullptr; ///< That window, while it is there.
	std::array<double, 9> padHeld{}; ///< When each gamepad key (gamepadKeys) was pressed, by GLFW's clock; 0 if up.
	std::array<double, 9> padRepeated{}; ///< When each held gamepad key last repeated.
};

/// A gamepad control and the key it presses: a button, or a direction of the left stick as well.
struct GamepadKey {
	int button;   ///< GLFW_GAMEPAD_BUTTON_*.
	int axis;     ///< GLFW_GAMEPAD_AXIS_* that presses it too, or -1.
	float sign;   ///< The stick's direction along axis: -1 or 1.
	int key;      ///< The GLFW_KEY_* it presses.
	int mods;     ///< The GLFW_MOD_* held with it.
	bool repeats; ///< Whether holding it repeats the key, as an arrow key does.
};

/// What a gamepad presses: the D-pad and the left stick the arrows, A Enter, B Escape, X Space, and the bumpers
/// Tab and Shift+Tab, so every keyboard path of a screen works from the sofa.
constexpr std::array<GamepadKey, 9> gamepadKeys{{
    {GLFW_GAMEPAD_BUTTON_DPAD_UP, GLFW_GAMEPAD_AXIS_LEFT_Y, -1.0F, GLFW_KEY_UP, 0, true},
    {GLFW_GAMEPAD_BUTTON_DPAD_DOWN, GLFW_GAMEPAD_AXIS_LEFT_Y, 1.0F, GLFW_KEY_DOWN, 0, true},
    {GLFW_GAMEPAD_BUTTON_DPAD_LEFT, GLFW_GAMEPAD_AXIS_LEFT_X, -1.0F, GLFW_KEY_LEFT, 0, true},
    {GLFW_GAMEPAD_BUTTON_DPAD_RIGHT, GLFW_GAMEPAD_AXIS_LEFT_X, 1.0F, GLFW_KEY_RIGHT, 0, true},
    {GLFW_GAMEPAD_BUTTON_A, -1, 0.0F, GLFW_KEY_ENTER, 0, false},
    {GLFW_GAMEPAD_BUTTON_B, -1, 0.0F, GLFW_KEY_ESCAPE, 0, false},
    {GLFW_GAMEPAD_BUTTON_X, -1, 0.0F, GLFW_KEY_SPACE, 0, false},
    {GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER, -1, 0.0F, GLFW_KEY_TAB, 0, false},
    {GLFW_GAMEPAD_BUTTON_LEFT_BUMPER, -1, 0.0F, GLFW_KEY_TAB, GLFW_MOD_SHIFT, false},
}};
constexpr double gamepadPollSeconds = 1.0 / 30.0; ///< How often the loop looks at the gamepads while one is connected.
constexpr double gamepadRepeatDelay = 0.4;        ///< Seconds a direction is held before it repeats.
constexpr double gamepadRepeatEvery = 0.1;        ///< Seconds between its repeats.
constexpr float gamepadStickPress = 0.6F;         ///< How far the stick leans before it presses a direction.

/// A GLFW window and its OpenGL context.
class GlfwWindow final : public NativeWindow {
public:
	/// Opens the window, makes its context current and turns vsync on. On Win32 and X11 it opens unitScale_
	/// times larger in pixels, so it is the given size in window units at the display's scale.
	/// @param title The title.
	/// @param width In window units.
	/// @param height In window units.
	/// @param sharing A window whose context shares its objects with this one's, or nullptr.
	/// @param hidden Whether it stays hidden for its whole life: setVisible(true) leaves it off screen.
	/// @param loop The platform's loop state, which outlives the window.
	/// @throws std::runtime_error If the window or its context can't be created.
	GlfwWindow(const std::string& title, int width, int height, GLFWwindow* sharing, bool hidden, LoopState& loop)
	    : loop_(loop), scalesUnits_(unitsArePixels()), unitScale_(startingUnitScale(scalesUnits_)),
	      handle_(glfwCreateWindow(unitsToPixels(width, unitScale_), unitsToPixels(height, unitScale_), title.c_str(),
		                           nullptr, sharing)),
	      hidden_(hidden) {
		if(!handle_)
			throw std::runtime_error(std::string("AffrescoUI: could not create a window with an ") + contextName);
		if(scalesUnits_) rescale(windowUnitScale()); // it opened on a display of another scale than the primary's
		glfwMakeContextCurrent(handle_);
		glfwSwapInterval(1);                                      // vsync: never render faster than the display
		glfwSetInputMode(handle_, GLFW_LOCK_KEY_MODS, GLFW_TRUE); // key events tell whether caps lock is on
#ifdef __EMSCRIPTEN__
		// The canvas follows its container on the page (web/), at the page's devicePixelRatio (GLFW's port scales the
		// framebuffer by default); a page without one keeps the window's size
		if(emscripten::glfw3::MakeCanvasResizable(handle_, "#canvas-container") != EMSCRIPTEN_RESULT_SUCCESS)
			log(LogLevel::Info, "AffrescoUI: the page has no #canvas-container: the canvas keeps its size");
#endif
	}

	/// Destroys the menu bar, the cursors and the window.
	~GlfwWindow() override {
		if(loop_.focused == handle_) loop_.focused = nullptr;
		if(loop_.iconWindow == handle_) loop_.iconWindow = nullptr; // its icon stays the application's
		menuBar_.reset();
		for(GLFWcursor* cursor : cursors_)
			if(cursor) glfwDestroyCursor(cursor);
		glfwDestroyWindow(handle_);
	}

	GlfwWindow(const GlfwWindow&) = delete;
	GlfwWindow& operator=(const GlfwWindow&) = delete;
	GlfwWindow(GlfwWindow&&) = delete;
	GlfwWindow& operator=(GlfwWindow&&) = delete;

	void connect(Window& window) override;

	void setTitle(const std::string& title) override { glfwSetWindowTitle(handle_, title.c_str()); }
	void setIcon(const Bitmap* icon) override;
	void setSize(int width, int height) override {
		glfwSetWindowSize(handle_, unitsToPixels(width, unitScale_), unitsToPixels(height, unitScale_));
	}
	void setMinSize(int width, int height) override {
		minSize_ = {width, height};
		applyMinSize();
	}
	[[nodiscard]] bool isVisible() const override { return glfwGetWindowAttrib(handle_, GLFW_VISIBLE) == GLFW_TRUE; }
	void setVisible(bool visible) override {
		if(visible && !hidden_) glfwShowWindow(handle_); // hidden windows never come on screen, nor take the focus
		else if(!visible) glfwHideWindow(handle_);
	}
	[[nodiscard]] bool shouldClose() const override { return glfwWindowShouldClose(handle_) == GLFW_TRUE; }
	void setShouldClose(bool close) override { glfwSetWindowShouldClose(handle_, close ? GLFW_TRUE : GLFW_FALSE); }
	void focus() override {
		if(!hidden_) glfwFocusWindow(handle_); // hidden windows never come on screen, nor take the focus
	}
	[[nodiscard]] bool isFullscreen() const override { return glfwGetWindowMonitor(handle_) != nullptr; }
	void setFullscreen(bool fullscreen) override;
	[[nodiscard]] Vec2 position() const override {
		if(!placesWindows()) return {};
		int x = 0, y = 0;
		glfwGetWindowPos(handle_, &x, &y);
		return {pointToUnits(x, unitScale_), pointToUnits(y, unitScale_)};
	}
	void setPosition(Vec2 position) override {
		if(placesWindows())
			glfwSetWindowPos(handle_, unitsToCoordinate(position.x, unitScale_),
			                 unitsToCoordinate(position.y, unitScale_));
	}
	[[nodiscard]] bool isFloating() const override {
		return placesWindows() && glfwGetWindowAttrib(handle_, GLFW_FLOATING) == GLFW_TRUE;
	}
	void setFloating(bool floating) override {
		if(!placesWindows()) return; // Wayland: no always-on-top, and GLFW would report an error
		glfwSetWindowAttrib(handle_, GLFW_FLOATING, floating ? GLFW_TRUE : GLFW_FALSE);
		desktop::showOnEveryDesktop(handle_, floating);
	}
	[[nodiscard]] std::optional<Vec2> workArea() const override {
		// Wayland tells no window's place: its primary display
		GLFWmonitor* monitor = placesWindows() ? displayOf(handle_) : glfwGetPrimaryMonitor();
		int x = 0, y = 0, width = 0, height = 0;
		if(monitor) glfwGetMonitorWorkarea(monitor, &x, &y, &width, &height);
		if(width <= 0 || height <= 0) return std::nullopt;
		return Vec2{pointToUnits(width, unitScale_), pointToUnits(height, unitScale_)};
	}

	[[nodiscard]] std::string clipboardText() const override {
		const char* text = glfwGetClipboardString(handle_);
		return text ? text : "";
	}
	void setClipboardText(const std::string& utf8) override { glfwSetClipboardString(handle_, utf8.c_str()); }
	[[nodiscard]] std::vector<std::uint8_t> clipboardImagePng(std::size_t most) const override {
		return desktop::clipboardImagePng(most);
	}
	bool setClipboardImage(const Bitmap& image) override { return desktop::setClipboardImage(image); }
	void setCursor(Cursor cursor) override;

	[[nodiscard]] PixelSize framebufferSize() const override {
		PixelSize size;
		glfwGetFramebufferSize(handle_, &size.width, &size.height);
		return size;
	}
#ifdef __EMSCRIPTEN__
	void showKeyboard(TextEntry entry) override {
		if(touch_) touch_->showKeyboard(entry);
	}
	void hideKeyboard() override {
		if(touch_) touch_->hideKeyboard();
	}
#endif
	void makeCurrent() override {
		if(glfwGetCurrentContext() != handle_) glfwMakeContextCurrent(handle_);
	}
	void present() override { glfwSwapBuffers(handle_); }
	[[nodiscard]] ProcAddressLoader procAddressLoader() const override { return glFunction; }
	// Outside the wait, the loop works out how long it may sleep before it sleeps: an empty event would only turn it
	// once more for nothing
	void wake() override {
		if(loop_.waiting) glfwPostEmptyEvent();
	}
	[[nodiscard]] void* handle() const noexcept override { return handle_; }
	[[nodiscard]] float contentScale() const override {
		if(scalesUnits_) return unitScale_; // pixels per window unit, which the display's scale rounded gives
		float x = 1.0f, y = 1.0f;
		glfwGetWindowContentScale(handle_, &x, &y);
		return x;
	}
	bool setMenuBar(const std::vector<MenuItem>& menus) override;
	[[nodiscard]] bool fileDialogs() const override { return desktop::fileDialogs(); }
	[[nodiscard]] std::vector<std::string> chooseFiles(const FileDialog& dialog) override {
		return desktop::chooseFiles(handle_, dialog);
	}

private:
	/// The Window a GLFW window delivers its events to.
	/// @param window The GLFW window.
	/// @return Its Window (set by connect()).
	static Window& owner(GLFWwindow* window) { return *static_cast<Window*>(glfwGetWindowUserPointer(window)); }
	/// The GlfwWindow of a connected GLFW window.
	/// @param window The GLFW window.
	/// @return It.
	static GlfwWindow& self(GLFWwindow* window) {
		// NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast): GlfwPlatform makes only GlfwWindows
		return static_cast<GlfwWindow&>(of(owner(window)));
	}
	/// The Window a GLFW window delivers an event to, counting the event (Platform::eventsDelivered()).
	/// @param window The GLFW window.
	/// @return Its Window.
	static Window& delivered(GLFWwindow* window) {
		++self(window).loop_.events;
		return owner(window);
	}
	/// The pointer's position now, in window units.
	/// @return The position.
	[[nodiscard]] Vec2 pointer() const {
		double x = 0.0, y = 0.0;
		glfwGetCursorPos(handle_, &x, &y);
		return {pointToUnits(x, unitScale_), pointToUnits(y, unitScale_)};
	}
	/// The unit scale for the display the window is on now.
	/// @return Pixels per window unit.
	[[nodiscard]] float windowUnitScale() const {
		float x = 1.0f, y = 1.0f;
		glfwGetWindowContentScale(handle_, &x, &y);
		return unitScale(x);
	}
	/// Gives GLFW setMinSize()'s limits in pixels at the unit scale now.
	void applyMinSize();
	/// Moves to another unit scale, keeping the window's size in window units (see the definition).
	/// @param scale The new unit scale.
	void rescale(float scale);
	/// Routes what happens to the window itself, as connect() does its input: its display or scale changing, the
	/// person asking it to close, and its focus.
	void connectWindowEvents();

	LoopState& loop_;                           ///< The platform's; outlives the window.
	bool scalesUnits_;                          ///< Window units are scaled to pixels here (unitsArePixels()).
	float unitScale_;                           ///< Pixels per window unit; exactly 1 unless scalesUnits_.
	GLFWwindow* handle_;                        ///< The window and its context; destroyed with this object.
	bool hidden_;                               ///< It never comes on screen (see the constructor).
	Window* window_ = nullptr;                  ///< The Window it was connected to.
	std::unique_ptr<desktop::MenuBar> menuBar_; ///< Its native menu bar, created on first use.
	bool noMenuBar_ = false;                    ///< Native menus aren't supported here.
	std::array<GLFWcursor*, 6> cursors_{};      ///< Standard cursors, created on first use (indexed by Cursor).
	std::array<int, 4> windowed_{};             ///< Where it was before it filled a display: x, y (screen
	                                            ///< coordinates), width, height (window units).
	std::array<int, 2> minSize_{GLFW_DONT_CARE, GLFW_DONT_CARE}; ///< setMinSize()'s, in window units.
#ifdef __EMSCRIPTEN__
	std::unique_ptr<WebTouch> touch_; ///< The fingers on the canvas and the page's keyboard, once connected.
#endif
};

void GlfwWindow::applyMinSize() {
#ifndef __EMSCRIPTEN__ // a page's canvas is as large as its container, however small
	const auto pixels = [this](int units) {
		return units == GLFW_DONT_CARE ? units : unitsToPixels(units, unitScale_);
	};
	glfwSetWindowSizeLimits(handle_, pixels(minSize_[0]), pixels(minSize_[1]), GLFW_DONT_CARE, GLFW_DONT_CARE);
#endif
}

// The window is resized to the same units at the new scale. This code is the only owner of that resize (windows are
// made without GLFW_SCALE_TO_MONITOR, under which Win32 would resize them by the display's raw scale, not the rounded
// one); the size callback the resize causes is converted at the new scale, so it gives back the same units. A window
// filling a display keeps the display's size; it returns to its units at the new scale.
void GlfwWindow::rescale(float scale) {
	if(scale == unitScale_) return;
	int width = 0, height = 0;
	glfwGetWindowSize(handle_, &width, &height);
	width = pixelsToUnits(width, unitScale_);
	height = pixelsToUnits(height, unitScale_);
	unitScale_ = scale;
	applyMinSize();
	if(!isFullscreen()) setSize(width, height);
}

// The display's own mode, so nothing changes its resolution; back in a window, it returns where it was
void GlfwWindow::setFullscreen(bool fullscreen) {
	if(fullscreen == isFullscreen()) return;
	if(!fullscreen) {
		glfwSetWindowMonitor(handle_, nullptr, windowed_[0], windowed_[1], unitsToPixels(windowed_[2], unitScale_),
		                     unitsToPixels(windowed_[3], unitScale_), GLFW_DONT_CARE);
		return;
	}
	GLFWmonitor* display = displayOf(handle_);
	const GLFWvidmode* mode = display ? glfwGetVideoMode(display) : nullptr;
	if(!mode) return; // no display to fill
	glfwGetWindowPos(handle_, windowed_.data(), &windowed_[1]);
	glfwGetWindowSize(handle_, &windowed_[2], &windowed_[3]);
	windowed_[2] = pixelsToUnits(windowed_[2], unitScale_);
	windowed_[3] = pixelsToUnits(windowed_[3], unitScale_);
	glfwSetWindowMonitor(handle_, display, 0, 0, mode->width, mode->height, mode->refreshRate);
}

// GLFW's callbacks are converted to typed events and routed immediately
void GlfwWindow::connect(Window& window) {
	window_ = &window;
	glfwSetWindowUserPointer(handle_, &window);

	// Size changes only mark the window dirty; the main loop or the refresh callback draws once.
	// (During a live resize on macOS the loop is blocked and the refresh callback fires after every step.)
	glfwSetWindowSizeCallback(handle_, [](GLFWwindow* native, int width, int height) {
		const float scale = self(native).unitScale_;
		resized(delivered(native), pixelsToUnits(width, scale), pixelsToUnits(height, scale));
	});
	glfwSetFramebufferSizeCallback(handle_,
	                               [](GLFWwindow* native, int, int) { framebufferResized(delivered(native)); });
	glfwSetWindowRefreshCallback(handle_, [](GLFWwindow* native) { refresh(delivered(native)); });

	glfwSetKeyCallback(handle_, [](GLFWwindow* native, int key, int scancode, int action, int mods) {
		delivered(native).routeKey({static_cast<Key>(key), scancode, static_cast<Action>(action), Mods{mods}});
	});
	glfwSetCharCallback(handle_, [](GLFWwindow* native, unsigned int codepoint) {
		delivered(native).routeChar({static_cast<char32_t>(codepoint)});
	});
	glfwSetCursorPosCallback(handle_, [](GLFWwindow* native, double x, double y) {
		const float scale = self(native).unitScale_;
		delivered(native).routeMouseMove({pointToUnits(x, scale), pointToUnits(y, scale)});
	});
	glfwSetMouseButtonCallback(handle_, [](GLFWwindow* native, int button, int action, int mods) {
		// Asked rather than taken from the last move: a click can come before any move event
		delivered(native).routeMouseButton(
		    {static_cast<MouseButton>(button), static_cast<Action>(action), Mods{mods}, self(native).pointer()});
	});
	glfwSetScrollCallback(handle_, [](GLFWwindow* native, double dx, double dy) { // steps, not positions: not scaled
		Window& w = delivered(native);
		w.routeScroll({{static_cast<float>(dx), static_cast<float>(dy)}, w.pointer()});
	});
	glfwSetCursorEnterCallback(
	    handle_, [](GLFWwindow* native, int entered) { delivered(native).routeCursorEnter(entered == GLFW_TRUE); });

	glfwSetDropCallback(handle_, [](GLFWwindow* native, int count, const char** paths) {
		const DropEvent event{std::vector<std::string>(paths, paths + count), self(native).pointer()};
		dropped(delivered(native), event);
	});
	connectWindowEvents();
#ifdef __EMSCRIPTEN__
	touch_ = std::make_unique<WebTouch>(window);
#endif
}

void GlfwWindow::connectWindowEvents() {
	// Another display, or the setting changed: on Win32 and X11 the window keeps its units at the new scale
	glfwSetWindowContentScaleCallback(handle_, [](GLFWwindow* native, float x, float) {
		GlfwWindow& changed = self(native);
		if(!changed.scalesUnits_) {
			displayChanged(delivered(native), x);
			return;
		}
		changed.rescale(unitScale(x));
		displayChanged(delivered(native), changed.unitScale_);
	});
	// GLFW set the window to close before it asks: a listener that keeps it open takes that back. Not counted as an
	// event delivered, as the close it replaces wasn't
	glfwSetWindowCloseCallback(handle_, [](GLFWwindow* native) {
		if(!closeRequested(owner(native))) glfwSetWindowShouldClose(native, GLFW_FALSE);
	});
	glfwSetWindowFocusCallback(handle_, [](GLFWwindow* native, int focused) {
		focusChanged(owner(native), focused == GLFW_TRUE);
		GlfwWindow& focusedWindow = self(native);
		if(focused == GLFW_TRUE) focusedWindow.loop_.focused = native;
		else if(focusedWindow.loop_.focused == native) focusedWindow.loop_.focused = nullptr;
		if(focused == GLFW_TRUE && focusedWindow.menuBar_)
			focusedWindow.menuBar_->activate(); // macOS: the bar is the app's
	});
	// A window may have had the focus since GLFW made it, before anyone listened
	if(glfwGetWindowAttrib(handle_, GLFW_FOCUSED) == GLFW_TRUE) {
		focusChanged(*window_, true);
		loop_.focused = handle_;
	}
}

bool GlfwWindow::setMenuBar(const std::vector<MenuItem>& menus) {
	if(noMenuBar_ || !window_) return false;
	if(!menuBar_) {
		Window* window = window_;
		menuBar_ =
		    desktop::createMenuBar(handle_, [window](std::function<void()> run) { chosen(*window, std::move(run)); });
		if(!menuBar_) {
			noMenuBar_ = true;
			return false;
		}
	}
	menuBar_->show(menus);
	return true;
}

void GlfwWindow::setIcon(const Bitmap* icon) {
	if(!loop_.iconPinned || loop_.iconWindow == handle_)
		desktop::setApplicationIcon(icon); // macOS: the Dock's, as its windows have none
#ifndef __EMSCRIPTEN__
	// Only Win32 and X11 windows have icons: GLFW reports an error elsewhere (Cocoa, Wayland)
	if(glfwGetPlatform() != GLFW_PLATFORM_WIN32 && glfwGetPlatform() != GLFW_PLATFORM_X11) return;
	if(!icon) {
		glfwSetWindowIcon(handle_, 0, nullptr); // the system's default
		return;
	}
	std::vector<std::uint8_t> pixels;
	const GLFWimage image = iconImage(*icon, pixels);
	glfwSetWindowIcon(handle_, 1, &image);
#endif
}

void GlfwWindow::setCursor(Cursor cursor) {
	if(cursor == Cursor::Arrow) {
		glfwSetCursor(handle_, nullptr); // the system default
		return;
	}

	static constexpr std::array<int, 6> standardShapes = {GLFW_ARROW_CURSOR,         GLFW_IBEAM_CURSOR,
	                                                      GLFW_POINTING_HAND_CURSOR, GLFW_RESIZE_EW_CURSOR,
	                                                      GLFW_RESIZE_NS_CURSOR,     GLFW_CROSSHAIR_CURSOR};
	const auto index = static_cast<std::size_t>(cursor);
	if(!cursors_[index]) cursors_[index] = glfwCreateStandardCursor(standardShapes[index]);
	glfwSetCursor(handle_, cursors_[index]);
}

/// Puts the hints hintOptions() set back as an ordinary window has them when it goes (hintOrdinaryWindow()), so a
/// window's options reach no later window, even when creating it threw.
class OrdinaryHintsAfter {
public:
	/// Remembers how windows open.
	/// @param hidden Whether they open hidden.
	explicit OrdinaryHintsAfter(bool hidden) noexcept : hidden_(hidden) {}
	/// Puts the hints back.
	~OrdinaryHintsAfter() { hintOrdinaryWindow(hidden_); }

	OrdinaryHintsAfter(const OrdinaryHintsAfter&) = delete;
	OrdinaryHintsAfter& operator=(const OrdinaryHintsAfter&) = delete;
	OrdinaryHintsAfter(OrdinaryHintsAfter&&) = delete;
	OrdinaryHintsAfter& operator=(OrdinaryHintsAfter&&) = delete;

private:
	bool hidden_; ///< Whether windows open hidden: their focus hints stay off.
};

/// GLFW, started for as long as it lives.
class GlfwPlatform final : public Platform {
public:
	/// Starts GLFW, sending its errors to the log.
	/// @param hiddenWindows Whether windows open hidden.
	/// @throws std::runtime_error If GLFW can't start.
	explicit GlfwPlatform(bool hiddenWindows) : hiddenWindows_(hiddenWindows) {
		glfwSetErrorCallback([](int code, const char* description) {
			log(LogLevel::Error, "AffrescoUI: GLFW error " + std::to_string(code) + ": " + description);
		});
		hintAngle();
#ifdef GLFW_COCOA_MENUBAR
		// Hidden, the app is no regular macOS app: GLFW neither builds its menu nor puts it in the Dock
		glfwInitHint(GLFW_COCOA_MENUBAR, hiddenWindows ? GLFW_FALSE : GLFW_TRUE);
#endif
		if(!glfwInit()) throw std::runtime_error("AffrescoUI: could not initialise GLFW");
		if(hiddenWindows) desktop::keepOutOfSwitcher();
		appearance_ = desktop::watchColorScheme([this] {
			++appearanceChanges_;
			glfwPostEmptyEvent();
		});
		desktop::watchReopen([this] {
			++reopenings_;
			glfwPostEmptyEvent();
		});
	}
	/// Stops GLFW; every window must be gone.
	~GlfwPlatform() override {
		appearance_.reset(); // nothing announced after GLFW stops
		desktop::watchReopen({});
		glfwTerminate();
	}

	GlfwPlatform(const GlfwPlatform&) = delete;
	GlfwPlatform& operator=(const GlfwPlatform&) = delete;
	GlfwPlatform(GlfwPlatform&&) = delete;
	GlfwPlatform& operator=(GlfwPlatform&&) = delete;

	[[nodiscard]] std::unique_ptr<NativeWindow> createWindow(const std::string& title, int width, int height) override {
		hintContext(); // other hints (e.g. GLFW_VISIBLE, set by tests) stay
		hintVisibility();
		hintScale();
		return std::make_unique<GlfwWindow>(title, width, height, nullptr, hiddenWindows_, loop_);
	}

	[[nodiscard]] std::unique_ptr<NativeWindow> createSharedWindow(const std::string& title, int width, int height,
	                                                               void* sharing,
	                                                               const WindowOptions& options) override {
		hintContext();
		hintVisibility();
		hintScale();
		hintOptions(options, hiddenWindows_, startingUnitScale(unitsArePixels()));
		const OrdinaryHintsAfter ordinary{hiddenWindows_}; // even when the window can't be created
		auto window = std::make_unique<GlfwWindow>(title, width, height, static_cast<GLFWwindow*>(sharing),
		                                           hiddenWindows_, loop_);
		if(options.floating) window->setFloating(true); // and on macOS, every Space
		return window;
	}

	void waitEvents(std::optional<double> timeoutSeconds) override {
		const bool pads = gamepadConnected();
		if(pads) timeoutSeconds = std::min(timeoutSeconds.value_or(gamepadPollSeconds), gamepadPollSeconds);
#ifdef __EMSCRIPTEN__ // a page can't wait: this takes what GLFW's port kept, such as the canvas's new size
		glfwPollEvents();
#else
		loop_.waiting = true;
		if(timeoutSeconds) glfwWaitEventsTimeout(*timeoutSeconds);
		else glfwWaitEvents();
		loop_.waiting = false;
#endif
		if(pads) pollGamepads();
	}

	void wake() override { glfwPostEmptyEvent(); }

	void setIconWindow(void* handle, const Bitmap* icon) override {
		loop_.iconPinned = true;
		loop_.iconWindow = static_cast<GLFWwindow*>(handle);
		desktop::setApplicationIcon(icon);
	}

	[[nodiscard]] ColorScheme colorScheme() const override { return desktop::colorScheme(); }
	[[nodiscard]] bool reducedMotion() const override { return desktop::reducedMotion(); }
	[[nodiscard]] bool reducedTransparency() const override { return desktop::reducedTransparency(); }
	[[nodiscard]] std::uint64_t eventsDelivered() const noexcept override { return loop_.events; }
	[[nodiscard]] std::optional<std::uint64_t> appearanceChanges() const noexcept override {
		return appearance_ ? std::optional(appearanceChanges_) : std::nullopt;
	}
	[[nodiscard]] std::uint64_t reopenings() const noexcept override { return reopenings_; }

private:
	/// Whether a gamepad is connected; then the loop wakes gamepadPollSeconds apart to look at it.
	/// @return Whether one is.
	[[nodiscard]] static bool gamepadConnected() {
#ifdef __EMSCRIPTEN__
		return false;
#else
		for(int pad = GLFW_JOYSTICK_1; pad <= GLFW_JOYSTICK_LAST; ++pad)
			if(glfwJoystickIsGamepad(pad) == GLFW_TRUE) return true;
		return false;
#endif
	}

	/// Whether any connected gamepad holds a control down: its button, or its stick leaning that way.
	/// @param control The control.
	/// @return Whether one does.
	[[nodiscard]] static bool gamepadHolds(const GamepadKey& control) {
#ifndef __EMSCRIPTEN__
		for(int pad = GLFW_JOYSTICK_1; pad <= GLFW_JOYSTICK_LAST; ++pad) {
			GLFWgamepadstate state{};
			if(glfwGetGamepadState(pad, &state) != GLFW_TRUE) continue;
			if(state.buttons[control.button] == GLFW_PRESS) return true;
			if(control.axis >= 0 && state.axes[control.axis] * control.sign > gamepadStickPress) return true;
		}
#endif
		return false;
	}

	/// Presses, repeats and releases the keys the gamepads' controls stand for (gamepadKeys), in the window with
	/// the keyboard focus, as its own keys would.
	void pollGamepads() {
		const double now = glfwGetTime();
		for(std::size_t i = 0; i < gamepadKeys.size(); ++i) {
			const GamepadKey& control = gamepadKeys.at(i);
			const bool down = gamepadHolds(control);
			double& since = loop_.padHeld.at(i);
			double& repeated = loop_.padRepeated.at(i);
			std::optional<Action> action;
			if(down && since == 0.0) {
				since = repeated = now;
				action = Action::Press;
			} else if(down && control.repeats && now - since >= gamepadRepeatDelay &&
			          now - repeated >= gamepadRepeatEvery) {
				repeated = now;
				action = Action::Repeat;
			} else if(!down && since != 0.0) {
				since = 0.0;
				action = Action::Release;
			}
			if(!action || !loop_.focused) continue;
			auto* window = static_cast<Window*>(glfwGetWindowUserPointer(loop_.focused));
			if(!window) continue;
			++loop_.events;
			window->routeKey({static_cast<Key>(control.key), 0, *action, Mods{control.mods}});
		}
	}

	/// Keeps the next window off screen and unfocused when windows open hidden.
	void hintVisibility() const {
		if(!hiddenWindows_) return;
		glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
		glfwWindowHint(GLFW_FOCUSED, GLFW_FALSE);
		glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
	}

	bool hiddenWindows_; ///< Windows open hidden (ApplicationOptions::hiddenWindows or AFFRESCOUI_HIDDEN).
	LoopState loop_;     ///< Shared with the windows, which it outlives.
	std::uint64_t appearanceChanges_ = 0;                  ///< Announced by appearance_ (main thread).
	std::uint64_t reopenings_ = 0;                         ///< See reopenings() (main thread).
	std::unique_ptr<desktop::AppearanceWatch> appearance_; ///< The system's announcements, or nullptr if none.
};

} // namespace

std::unique_ptr<Platform> createGlfwPlatform(bool hiddenWindows) {
	return std::make_unique<GlfwPlatform>(hiddenWindows);
}

std::unique_ptr<Platform> createPlatform(bool hiddenWindows) { return createGlfwPlatform(hiddenWindows); }

} // namespace affresco::platform
