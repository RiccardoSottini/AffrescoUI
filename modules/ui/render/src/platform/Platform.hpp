#pragma once

/// @file
/// platform::Platform and platform::NativeWindow: what the render module asks of the windowing system (GLFW, or
/// SDL 3 on a phone: modules/ui/render/README.md, "Platforms"), so that Window and Application never call it themselves
/// and a Window can run without one (headless).

#include "affresco/render/Events.hpp"
#include "affresco/render/Input.hpp"
#include "affresco/render/Touch.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace affresco {

class Bitmap;
class Window;
struct MenuItem;
struct WindowOptions;
struct FileDialog;

namespace platform {

using ProcAddressLoader = void* (*)(const char* name); ///< Looks an OpenGL function up by name.

/// A size in pixels of the framebuffer (on a display scaled above 100%, more than the window has units).
struct PixelSize {
	int width = 0;  ///< In pixels.
	int height = 0; ///< In pixels.
};

/// An OS window with an OpenGL context of the build's backend, as one Window sees it.
///
/// It speaks in window units (sizes, positions) everywhere but framebufferSize(): converting from the windowing
/// system's own coordinates, where they are pixels, is its job, not the Window's.
///
/// It delivers the OS's input and size changes to the Window it was connected to, converted to the typed events of
/// affresco/render/Events.hpp, through the protected functions below (the Window's routing methods). Main thread only.
/// It is owned by its Window, which outlives every callback.
class NativeWindow {
public:
	virtual ~NativeWindow() = default;

	NativeWindow() = default;
	NativeWindow(const NativeWindow&) = delete;
	NativeWindow& operator=(const NativeWindow&) = delete;
	NativeWindow(NativeWindow&&) = delete;
	NativeWindow& operator=(NativeWindow&&) = delete;

	/// Sends the OS's events to a window from now on.
	/// @param window The window that owns this one.
	virtual void connect(Window& window) = 0;

	/// Sets the title.
	/// @param title The title.
	virtual void setTitle(const std::string& title) = 0;
	/// Sets the icon (see Window::setIcon()); the pixels are copied.
	/// @param icon The image, or nullptr for the system's default.
	virtual void setIcon(const Bitmap* icon) = 0;
	/// Resizes the OS window.
	/// @param width In window units.
	/// @param height In window units.
	virtual void setSize(int width, int height) = 0;
	/// Sets how small the user can make the window.
	/// @param width In window units.
	/// @param height In window units.
	virtual void setMinSize(int width, int height) = 0;
	/// Whether the window is shown.
	[[nodiscard]] virtual bool isVisible() const = 0;
	/// Shows or hides it.
	/// @param visible true to show it.
	virtual void setVisible(bool visible) = 0;
	/// Whether the user asked to close it.
	[[nodiscard]] virtual bool shouldClose() const = 0;
	/// Asks the window to close, as its close button does, or takes that back (Window::setShouldClose()).
	/// @param close true to close it.
	virtual void setShouldClose(bool close) = 0;
	/// Brings the window to the front and gives it the keyboard focus (Window::focus()); the default does nothing.
	virtual void focus() {}
	/// Whether the window fills a display.
	[[nodiscard]] virtual bool isFullscreen() const = 0;
	/// Makes the window fill the display it is mostly on, or puts it back where it was.
	/// @param fullscreen true to fill it.
	virtual void setFullscreen(bool fullscreen) = 0;
	/// Where the window's top-left corner is on the desktop, in screen units: the windowing system's coordinates
	/// where they are units (Cocoa), divided by the unit scale where they are pixels (Win32, X11), so a move of the
	/// pointer by some window units moves the window by as many screen units. The default, for windowing systems with
	/// no global positions (Wayland, the web, embedded), is the origin.
	/// @return It.
	[[nodiscard]] virtual Vec2 position() const { return {}; }
	/// Moves the window's top-left corner on the desktop (position()); the default does nothing.
	/// @param position Where, in screen units.
	virtual void setPosition(Vec2 position) { static_cast<void>(position); }
	/// Whether the window stays above other apps' windows; the default, for windowing systems with no always-on-top
	/// (Wayland, the web, embedded), is false.
	/// @return Whether it does.
	[[nodiscard]] virtual bool isFloating() const { return false; }
	/// Keeps the window above other apps' windows, or not; the default does nothing.
	/// @param floating true to keep it on top.
	virtual void setFloating(bool floating) { static_cast<void>(floating); }
	/// The size of the work area of the display the window is mostly on (the display less the system's menu bar, dock
	/// or task bar), in screen units. The default, for systems that can't tell (the web, embedded), is none.
	/// @return It, or std::nullopt.
	[[nodiscard]] virtual std::optional<Vec2> workArea() const { return std::nullopt; }

	/// The system clipboard's text, as UTF-8.
	[[nodiscard]] virtual std::string clipboardText() const = 0;
	/// Sets the system clipboard's text.
	/// @param utf8 UTF-8 text.
	virtual void setClipboardText(const std::string& utf8) = 0;
	/// The system clipboard's image, as the bytes of a PNG file, where the OS hands one over; empty otherwise.
	/// @param most The most bytes taken: a larger image gives nothing.
	/// @return The bytes, or empty.
	[[nodiscard]] virtual std::vector<std::uint8_t> clipboardImagePng(std::size_t most) const {
		static_cast<void>(most);
		return {};
	}
	/// Puts an image on the system clipboard, where the OS takes one.
	/// @param image The image.
	/// @return Whether it is there now.
	virtual bool setClipboardImage(const Bitmap& image) {
		static_cast<void>(image);
		return false;
	}
	/// Shows a cursor shape over the window.
	/// @param cursor The shape (Arrow is the system default).
	virtual void setCursor(Cursor cursor) = 0;

	/// Shows the on-screen keyboard; what it types comes as keys and characters. Called within a touch's delivery:
	/// browsers show one only then. The default, for systems without one, does nothing.
	/// @param entry What it types; not TextEntry::None.
	virtual void showKeyboard(TextEntry entry) { static_cast<void>(entry); }
	/// Hides the on-screen keyboard; the default does nothing.
	virtual void hideKeyboard() {}

	/// The framebuffer's size.
	[[nodiscard]] virtual PixelSize framebufferSize() const = 0;
	/// The framebuffer the window shows, which its frames are copied into: 0 but on iOS, whose windows have one of
	/// their own.
	/// @return It.
	[[nodiscard]] virtual unsigned outputFramebuffer() const { return 0; }
	/// Makes the window's OpenGL context current, if it isn't.
	virtual void makeCurrent() = 0;
	/// Shows what was drawn into the back buffer.
	virtual void present() = 0;
	/// Looks the context's OpenGL functions up.
	/// @return The loader.
	[[nodiscard]] virtual ProcAddressLoader procAddressLoader() const = 0;
	/// Wakes the event loop, so it works out again how long it may sleep. Main thread only (Window::setTimer()):
	/// outside Platform::waitEvents() the loop works out its wait before it sleeps anyway, so only a wait under way
	/// needs waking.
	virtual void wake() = 0;
	/// The windowing system's own handle (a GLFWwindow*), for Window::nativeHandle().
	[[nodiscard]] virtual void* handle() const noexcept = 0;
	/// Pixels per window unit on the window's display now: the display's scale, which on windowing systems whose
	/// coordinates are pixels (Win32, X11) is rounded to a quarter from 1 to 4 (platform/UnitScale.hpp).
	[[nodiscard]] virtual float contentScale() const = 0;
	/// Shows a native menu bar for this window, replacing the one shown; choosing an item calls chosen().
	/// @param menus The menus; empty removes the bar.
	/// @return false where native menus aren't supported.
	virtual bool setMenuBar(const std::vector<MenuItem>& menus) = 0;
	/// Whether it can show file dialogs.
	[[nodiscard]] virtual bool fileDialogs() const = 0;
	/// Shows a file dialog over the window and waits for the user.
	/// @param dialog What it asks for.
	/// @return The paths chosen; none if cancelled, or where there are no file dialogs.
	[[nodiscard]] virtual std::vector<std::string> chooseFiles(const FileDialog& dialog) = 0;

protected:
	/// The native window a window owns.
	/// @param window A window with a native one.
	/// @return It.
	static NativeWindow& of(Window& window);
	/// Tells a window it was resized.
	/// @param window The window.
	/// @param width In window units.
	/// @param height In window units.
	static void resized(Window& window, int width, int height);
	/// Asks a window to draw again now (during a live resize, its event loop is blocked).
	/// @param window The window.
	static void refresh(Window& window);
	/// Tells a window its framebuffer has another size (a resize, or a move to a screen of another scale): the
	/// next frame draws everything, but the layout, in window units, doesn't change for it.
	/// @param window The window.
	static void framebufferResized(Window& window);
	/// Tells a window it moved to a display of another scale.
	/// @param window The window.
	/// @param scale Pixels per window unit.
	static void displayChanged(Window& window, float scale);
	/// Delivers files dropped from the OS.
	/// @param window The window.
	/// @param event The files and where.
	static void dropped(Window& window, const DropEvent& event);
	/// Runs a native menu item the user chose.
	/// @param window The window.
	/// @param run What the item does.
	static void chosen(Window& window, std::function<void()> run);
	/// Tells a window the person asked to close it (its close button, the system's shortcut): its listeners
	/// (Window::onCloseRequested) may keep it open.
	/// @param window The window.
	/// @return Whether it closes: false when a listener kept it open, and the windowing system's close is then taken
	/// back.
	[[nodiscard]] static bool closeRequested(Window& window);
	/// Tells a window it got or lost the keyboard focus.
	/// @param window The window.
	/// @param focused Whether it has it now.
	static void focusChanged(Window& window, bool focused);
};

/// What the system tells the program besides its windows' events (Platform::listen()). Each is called on the main
/// thread, inside Platform::waitEvents(); an empty one is left out.
struct PlatformEvents {
	std::function<void()> background; ///< A phone puts the program in the background, where it may be ended without
	                                  ///< another word: called before it is suspended, the time to save.
	std::function<void()> foreground; ///< It is back, and may draw again.
	std::function<void()> back;       ///< The person asked to go back (Android's gesture or button).
	/// The system opened the program with a link of its scheme (Platform::setLinkScheme()): a secret, never logged.
	std::function<void(std::string link)> link;
};

/// The windowing system: starts it, opens windows, and waits for their events. One at a time, owned by the
/// Application; main thread only, except wake().
class Platform {
public:
	virtual ~Platform() = default;

	Platform() = default;
	Platform(const Platform&) = delete;
	Platform& operator=(const Platform&) = delete;
	Platform(Platform&&) = delete;
	Platform& operator=(Platform&&) = delete;

	/// Opens a window with an OpenGL context of the build's backend, made current, with vsync.
	/// @param title The title.
	/// @param width In window units; a phone's window is as large as its screen, and says so once connected.
	/// @param height In window units.
	/// @return The window.
	/// @throws std::runtime_error If the window or its context can't be created.
	[[nodiscard]] virtual std::unique_ptr<NativeWindow> createWindow(const std::string& title, int width,
	                                                                 int height) = 0;
	/// Opens a window whose OpenGL context shares its objects (textures, buffers, shaders) with another's, with its
	/// border, layer, place and focus. The default opens an ordinary one that shares nothing, for windowing systems
	/// with a single window.
	/// @param title The title.
	/// @param width In window units.
	/// @param height In window units.
	/// @param sharing The other window's handle() (a GLFWwindow*).
	/// @param options Its border, layer, place and focus; what the windowing system can't do is left out (Wayland: no
	/// place and no layer).
	/// @return The window, its context current.
	/// @throws std::runtime_error If the window or its context can't be created.
	[[nodiscard]] virtual std::unique_ptr<NativeWindow>
	createSharedWindow(const std::string& title, int width, int height, void* sharing, const WindowOptions& options) {
		static_cast<void>(sharing);
		static_cast<void>(options);
		return createWindow(title, width, height);
	}

	/// Delivers the events that came, waiting for one first if there is none.
	/// @param timeoutSeconds The longest wait, or std::nullopt to wait until an event comes.
	virtual void waitEvents(std::optional<double> timeoutSeconds) = 0;

	/// Wakes waitEvents() up. Safe to call from any thread.
	virtual void wake() = 0;

	/// Lets only one window's icon be the application's where the system shows one per application
	/// (Application::setIconWindow()): the other windows' (NativeWindow::setIcon()) no longer change it, even once that
	/// window has gone. The default does nothing.
	/// @param handle The window's handle() (a GLFWwindow*).
	/// @param icon Its icon now, or nullptr for the application's own (its bundle's).
	virtual void setIconWindow(void* handle, const Bitmap* icon) {
		static_cast<void>(handle);
		static_cast<void>(icon);
	}

	/// Whether the system shows light or dark windows now (Light where it can't be read).
	[[nodiscard]] virtual ColorScheme colorScheme() const = 0;
	/// Whether the system asks for less motion now (false where it can't be read).
	[[nodiscard]] virtual bool reducedMotion() const = 0;
	/// Whether the system asks for less transparency now. The default: false, as where it can't be read.
	[[nodiscard]] virtual bool reducedTransparency() const { return false; }

	/// How many events the windowing system has delivered to the windows (input, resizes, redraws), so the
	/// event loop can tell what woke it (Application::lastWake()). The default counts none.
	/// @return The count since the platform started.
	[[nodiscard]] virtual std::uint64_t eventsDelivered() const noexcept { return 0; }
	/// How many times the system announced a change of colorScheme() or reducedMotion(), so the event loop
	/// reads them again only after one. The default announces none.
	/// @return The count since the platform started, or std::nullopt where the system announces nothing: they must
	/// then be read after every wake.
	[[nodiscard]] virtual std::optional<std::uint64_t> appearanceChanges() const noexcept { return std::nullopt; }
	/// How many times the person opened the application again while it ran (macOS: a click on its Dock icon), so
	/// the event loop can announce it (Application::onReopen). The default counts none.
	/// @return The count since the platform started.
	[[nodiscard]] virtual std::uint64_t reopenings() const noexcept { return 0; }

	/// Says what to call when the system tells the program something (PlatformEvents). The default never calls any:
	/// a desktop has no background, no back and no links.
	/// @param events What to call.
	// NOLINTNEXTLINE(performance-unnecessary-value-param): one that uses them keeps them
	virtual void listen(PlatformEvents events) { static_cast<void>(events); }
	/// Says which links are the program's own: one that begins with the scheme and ":" goes to PlatformEvents::link,
	/// and is never a dropped file. The default does nothing.
	/// @param scheme The scheme, in lower case, without the ":"; empty for none.
	// NOLINTNEXTLINE(performance-unnecessary-value-param): one that uses it keeps it
	virtual void setLinkScheme(std::string scheme) { static_cast<void>(scheme); }
	/// How many times the system threw the windows' OpenGL contexts away and gave new ones (Android, coming back from
	/// the background), so that the event loop makes their renderers again. The default counts none.
	/// @return The count since the platform started.
	[[nodiscard]] virtual std::uint64_t contextsLost() const noexcept { return 0; }
};

/// Starts GLFW.
/// @param hiddenWindows Whether its windows open hidden (never on screen, drawn offscreen only).
/// @return The platform.
/// @throws std::runtime_error If GLFW can't start.
[[nodiscard]] std::unique_ptr<Platform> createGlfwPlatform(bool hiddenWindows = false);

/// Starts the windowing system this build was made for (AFFRESCOUI_PLATFORM, cmake/AffrescoUIPlatform.cmake): defined
/// by the one that is compiled.
/// @param hiddenWindows Whether its windows open hidden (never on screen, drawn offscreen only).
/// @return The platform.
/// @throws std::runtime_error If it can't start.
[[nodiscard]] std::unique_ptr<Platform> createPlatform(bool hiddenWindows);

/// A platform without a display, for ApplicationOptions::drawn off: its windows are headless (createWindow() gives
/// nullptr), and waitEvents() only waits for wake().
/// @return The platform.
[[nodiscard]] std::unique_ptr<Platform> createNoDisplayPlatform();

} // namespace platform
} // namespace affresco
