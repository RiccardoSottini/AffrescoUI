#pragma once

/// @file
/// Application: owns the windowing system and every window, and runs the event loop.

#include "affresco/core/Executor.hpp"
#include "affresco/core/Signal.hpp"
#include "affresco/render/Clock.hpp"
#include "affresco/render/Window.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace affresco {

namespace platform {
class NativeWindow;
class Platform;
} // namespace platform

/// How an Application opens its windows, for programs that drive them themselves instead of a person: tests
/// and automation (affresco::automation plays scenarios on hidden windows, on a clock it moves by hand).
struct ApplicationOptions {
	/// The clock every window reads; must outlive the Application. nullptr: the system's steady clock.
	const Clock* clock = nullptr;
	/// Opens windows hidden: never on screen, drawn offscreen only (Window::saveScreenshot). The environment
	/// variable AFFRESCOUI_HIDDEN=1 turns it on for every Application of a process (hiddenWindowsRequested()).
	bool hiddenWindows = false;
	/// Whether its windows morph: Auto turns Morph on for windows shown on screen only, never for hidden ones.
	/// The environment variable AFFRESCOUI_MORPH, set to 0 or 1, overrides it for every Application of a process
	/// (morphRequested()).
	MorphMode morph = MorphMode::Auto;
	/// Whether windows are drawn. false: they are laid out and take input, but no windowing system starts and no
	/// graphics context is made: for a program that shows them another way, as modules/ui/html does with a page's
	/// elements.
	bool drawn = true;
};

/// Whether a value of the environment variable AFFRESCOUI_HIDDEN asks for hidden windows, so that tests and
/// harnesses run every AffrescoUI program without a window on screen, in the Dock or in the app switcher.
/// @param value Its value, or nullptr when it is unset.
/// @return true unless it is unset, empty or "0".
[[nodiscard]] bool hiddenWindowsRequested(const char* value) noexcept;

/// What a value of the environment variable AFFRESCOUI_MORPH asks of Morph, so that a person or a harness turns
/// it off (or on) for every AffrescoUI program.
/// @param value Its value, or nullptr when it is unset.
/// @return Off for "0", On for "1", and Auto (as ApplicationOptions::morph says) for anything else or unset.
[[nodiscard]] MorphMode morphRequested(const char* value) noexcept;

/// Owns the windowing system (GLFW, or SDL 3 on a phone) and every Window, and runs the event loop.
///
/// One instance at a time. It is the Executor other modules post main-thread work to. Its windows read the time from
/// one clock: a SteadyClock, unless ApplicationOptions gives another.
class Application final : public Executor {
public:
	/// Starts the windowing system, with windows shown and on the system's steady clock.
	/// @throws std::logic_error If another Application exists.
	/// @throws std::runtime_error If the windowing system can't start.
	Application();
	/// Starts the windowing system, with windows opened as the options say.
	/// @param options The clock and whether windows are hidden.
	/// @throws std::logic_error If another Application exists.
	/// @throws std::runtime_error If the windowing system can't start.
	explicit Application(ApplicationOptions options);
	~Application() override;

	Application(const Application&) = delete;
	Application& operator=(const Application&) = delete;
	Application(Application&&) = delete;
	Application& operator=(Application&&) = delete;

	/// Opens a window with an OpenGL context of the build's backend.
	/// @param title The title.
	/// @param width Width in window units; on a phone the window fills the screen, whatever is asked for.
	/// @param height Height in window units.
	/// @return The window, owned by the application.
	/// @throws std::runtime_error If the window or its context can't be created.
	Window& createWindow(std::string title, int width, int height);
	/// Opens a second window whose OpenGL context shares its objects (textures, buffers) with another's, and
	/// which draws with that window's default font: its glyphs are those already rasterised (SCREEN_FORMAT.md, "Second
	/// windows"). A presenter's audience view, a detached panel.
	/// @param title The title.
	/// @param width Width in window units.
	/// @param height Height in window units.
	/// @param sharing A window of this application (a headless one shares nothing).
	/// @param options Its border, layer, place and focus (WindowOptions); the default is an ordinary window. Where the
	/// system has no global positions and no always-on-top (Wayland) the window opens with neither; next to a
	/// headless window it opens with the OS's border, then takes its layer and place.
	/// @return The window, owned by the application.
	/// @throws std::runtime_error If the window or its context can't be created.
	Window& createWindow(std::string title, int width, int height, const Window& sharing, WindowOptions options = {});

	/// Destroys a window, with every window opened sharing its OpenGL context (createWindow() with `sharing`), and
	/// all they hold: panels, timers, renderer and context. What still refers to them (a Screen built into one, a
	/// connection to their signals) must be gone first. Inside run() they are closed and hidden at once, and destroyed
	/// at the end of the loop's step (after onWindowClosed, or after the posted tasks), never under one of their own
	/// callbacks; outside run(), at once.
	/// @param window A window of this application; one it no longer has is ignored.
	void destroyWindow(Window& window);

	/// Lets only one window's icon (Window::setIcon(), now and later) be the application's where the system shows
	/// one per application (the Dock on macOS): the other windows' no longer change it, even once that window has
	/// gone, so a program whose windows each show an app of their own keeps one icon. Elsewhere each window keeps its
	/// own icon, and this does nothing; so does a headless window.
	/// @param window The window, of this application.
	void setIconWindow(const Window& window);

	/// Announces each window opened with createWindow(), before it returns: still empty.
	Signal<Window&> onWindowOpened;

	/// Announces, inside run(), each window that closed (its close button, or Window::setShouldClose()) once the
	/// Application has hid it: once per closing, again only after it was opened again. A slot may destroy it
	/// (destroyWindow()), or any other window, or open another.
	Signal<Window&> onWindowClosed;

	/// Announces, inside run(), that the person opened the application again while it runs: on macOS a click on
	/// its Dock icon, or opening it from the Finder, where a program shows its main window again if it was closed.
	/// Never elsewhere.
	Signal<> onReopen;

	/// Announces, inside run(), that a phone's system puts the application in the background: the time to save, before
	/// the slots return, as the system may end it there without another word. Until onForeground nothing is drawn, and
	/// no timer or posted task runs. A slot may not draw. Never on a desktop.
	Signal<> onBackground;
	/// Announces, inside run(), that the application is back from the background (onBackground). Every window draws
	/// again.
	Signal<> onForeground;
	/// Announces, inside run(), that the person asked to go back with the system's gesture or button (Android). The
	/// system does nothing by itself: the application may leave with quit(). Never elsewhere.
	Signal<> onBack;
	/// Announces, inside run(), a link the system opened the application with (setLinkScheme()): on iOS and Android,
	/// from another application or a camera. One that came before a slot was connected, as when the link started the
	/// application, is announced once there is one. It may be a secret: the library never logs it.
	Signal<const std::string&> onOpenLink;
	/// Says which links are the application's own (onOpenLink): those that begin with a scheme and ":". The system must
	/// know the scheme too (the application's Info.plist or manifest).
	/// @param scheme The scheme, without the ":"; in any case. Empty for none, as at first.
	void setLinkScheme(std::string scheme);

	/// Runs the event loop until every window is closed or quit() is called.
	///
	/// Sleeps while idle and draws only what changed. `AFFRESCOUI_SCREENSHOT=<file.ppm>` saves the first frame of each
	/// window and returns instead; with `AFFRESCOUI_SCREENSHOT_AFTER=<ms>`, after running normally for that long.
	/// @return EXIT_SUCCESS, or EXIT_FAILURE if a screenshot failed.
	int run();

	/// Makes run() return, once the task or event callback that calls it returns. Main thread only (from another
	/// thread, post() it).
	void quit();

	/// Runs a task on the main thread, inside run(). Safe to call from any thread.
	/// @param task The work to run.
	void post(std::function<void()> task) override;

	/// What woke the event loop from its wait.
	enum class Wake {
		Input,   ///< The windowing system delivered events: input, a resize, a redraw.
		Timer,   ///< A window's timer was due.
		Posted,  ///< A task was posted (post()).
		Unknown, ///< None of these: the system woke it for something that reached no window (or nothing woke it yet).
	};
	/// How many times run()'s loop has come back from waiting, since the Application started: while nothing
	/// happens it waits, so an idle second turns it once per timer due and once per task posted (tests and an
	/// inspector read it).
	/// @return The count.
	[[nodiscard]] std::uint64_t turns() const noexcept { return turns_; }
	/// How many of those turns had a reason (lastWake() after each).
	/// @param why The reason.
	/// @return The count.
	[[nodiscard]] std::uint64_t turns(Wake why) const { return turnsBy_.at(static_cast<std::size_t>(why)); }
	/// Why the loop's last wait ended (turns()).
	/// @return Unknown before the first. When several came at once: Posted, then Input, then Timer.
	[[nodiscard]] Wake lastWake() const noexcept { return lastWake_; }

private:
	/// Takes a new native window, with a renderer in its context (current), as a Window.
	/// @param native The native window, or nullptr for none.
	/// @param title Its title.
	/// @param width Width in window units.
	/// @param height Height in window units.
	/// @return The window, owned by the application; headless without a native window (ApplicationOptions::drawn).
	Window& adopt(std::unique_ptr<platform::NativeWindow> native, std::string title, int width, int height);

	/// Announces the windows that closed since the last time (onWindowClosed), then destroys those
	/// destroyWindow() was asked for.
	void announceClosed();
	/// Destroys the windows destroyWindow() was asked for, those that share their context first.
	void destroyDoomed();
	/// Whether a window is one destroyWindow() was asked for, still waiting.
	/// @param window The window.
	[[nodiscard]] bool doomed(const Window* window) const noexcept;

	/// Announces the times the person opened the application again since the last time (onReopen).
	void followReopen();
	/// Hears what the system tells the application besides its windows' events (onBackground and those after it).
	void followSystemEvents();
	/// Announces the links that came (onOpenLink), once somebody listens.
	void followLinks();
	/// Makes the windows' renderers again after the system threw their OpenGL contexts away.
	void followContexts();
	/// Tells every window the system's colour scheme and motion setting, if they changed. Where the system
	/// announces their changes (Platform::appearanceChanges()), they are read only after one.
	void followSystem();
	/// Waits until there is input, a task posted or a timer due, and counts the turn (turns(), lastWake()).
	/// @param timeoutSeconds The longest wait, or std::nullopt to wait for an event.
	void wait(std::optional<double> timeoutSeconds);

	// Declaration order matters: the windows go before the windowing system
	std::unique_ptr<platform::Platform> platform_; ///< The windowing system.
	SteadyClock steadyClock_;                      ///< The clock, unless the options gave another.
	const Clock* clock_ = &steadyClock_;           ///< Every window's clock; never null.
	bool hidden_ = false;                          ///< Its windows are hidden (ApplicationOptions::hiddenWindows).
	MorphMode morph_ = MorphMode::Auto;            ///< Whether its windows morph: the options' or the environment's.
	std::vector<std::unique_ptr<Window>> windows_; ///< In creation order.
	std::vector<Window*> doomed_;                  ///< Waiting to be destroyed (destroyWindow()), in run().
	bool running_ = false;                         ///< Cleared by quit().
	std::uint64_t turns_ = 0;                      ///< See turns().
	Wake lastWake_ = Wake::Unknown;                ///< See lastWake().
	std::array<std::uint64_t, 4> turnsBy_{};       ///< turns(Wake), by Wake.
	std::optional<std::uint64_t> appearanceSeen_;  ///< The appearance changes followSystem() last read after.
	std::uint64_t reopeningsSeen_ = 0;             ///< The reopenings followReopen() announced.
	std::uint64_t contextsSeen_ = 0;               ///< The lost contexts followContexts() made renderers for.
	std::vector<std::string> links_;               ///< Links nobody has heard of yet (followLinks()).
	std::atomic<bool> posted_ = false;             ///< A task was posted since the last wait.

	/// Runs the tasks posted so far.
	void runPostedTasks();

	std::mutex tasksMutex_;                    ///< Guards tasks_.
	std::vector<std::function<void()>> tasks_; ///< Posted, not yet run.
};

} // namespace affresco
