#pragma once

/// @file
/// @brief Window: a root panel with its input routing, focus, timers and layout, shown in an OS window with its own
/// OpenGL context, or headless (no display, no OpenGL).

#include "affresco/render/Clock.hpp"
#include "affresco/render/Events.hpp"
#include "affresco/render/Font.hpp"
#include "affresco/render/FrameStatistics.hpp"
#include "affresco/render/Panel.hpp"
#include "affresco/core/Signal.hpp"

#include <cstdint>
#include <optional>
#include <concepts>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

struct GLFWwindow;

namespace affresco {

class Bitmap;
class Label;

namespace platform {
class NativeWindow;
class AccessibilityAdapter;
} // namespace platform
namespace detail {
class Renderer;
struct Frame;
struct WindowFactory;
struct EmbeddedWindowFactory;
} // namespace detail

/// @brief An entry of a window's menu bar (Window::setMenuBar()): a menu, a command, or a separator.
struct MenuItem {
	std::string title;             ///< What it shows.
	std::string keyLabel;          ///< Its shortcut as shown (e.g. "Ctrl+S"), or empty. Only shown: the window's own
	                               ///< key handling runs shortcuts, so they never run twice.
	bool enabled = true;           ///< false greys it out.
	bool separator = false;        ///< A line between groups; the other fields are ignored.
	std::vector<MenuItem> submenu; ///< Its items, for a menu (the top level holds menus).
	std::function<void()> run;     ///< What choosing it does, for a command.
};

/// @brief The ring a window draws around the focused panel when the keyboard moved the focus there
/// (Window::setFocusRing()).
struct FocusRing {
	Color color = Color::hex(0x2563EB); ///< Its colour.
	float width = 2.0f;                 ///< How thick it is, in pixels.
	float offset = 2.0f;                ///< The gap between it and the panel, in pixels.

	/// @brief Whether two rings look the same.
	bool operator==(const FocusRing&) const = default;
};

/// @brief What a file dialog asks for (FileDialog::kind).
enum class FileDialogKind {
	Open,  ///< Files to open, which exist.
	Save,  ///< A file to save to, which may exist.
	Folder ///< A folder.
};

/// @brief A kind of file a file dialog lists (FileDialog::filters).
struct FileFilter {
	std::string name;                    ///< What it shows (e.g. "Images").
	std::vector<std::string> extensions; ///< The extensions, without the dot (e.g. "png", "jpg").
};

/// @brief A file dialog the OS shows (Window::chooseFiles()).
struct FileDialog {
	FileDialogKind kind = FileDialogKind::Open; ///< Open, save or choose a folder.
	std::string title;                          ///< Its title; empty for the OS's own.
	std::vector<FileFilter> filters{};          ///< The kinds of file listed (open and save); none lists all.
	std::string folder{};                       ///< The folder it starts in; empty for the OS's choice.
	std::string name{};                         ///< The file name it suggests (save).
	bool multiple = false;                      ///< Several files may be chosen (open).
};

/// @brief Answers file dialogs instead of the OS (Window::setFileDialogHandler()): tests, automation, or an app's own
/// dialog. Returns the paths chosen, or none for a cancel.
using FileDialogHandler = std::function<std::vector<std::string>(const FileDialog& dialog)>;

/// @brief A question the window asks the person itself (Window::confirm()).
struct Confirmation {
	std::string title;              ///< The question, in a line.
	std::string message;            ///< What saying yes does.
	std::string text;               ///< What it is about, shown whole and as it is, in a box that scrolls and wraps.
	std::string accept = "OK";      ///< The button that says yes.
	std::string decline = "Cancel"; ///< The button that says no.
};

/// @brief What Window::pick() needs from its caller: which panels it offers, and the words shown with them. It knows
/// panels, not what built them.
struct PickOptions {
	std::string hint{};                        ///< Shown at the top centre while it lasts; empty for none.
	std::function<Panel*(Panel*)> candidate{}; ///< The panel offered for a hit panel (it, an ancestor, ...), or
	                                           ///< nullptr to offer nothing there; empty offers the hit panel.
	std::function<std::string(const Panel&)> caption{}; ///< The text beside the panel offered; empty shows none.
	Panel* start = nullptr;                             ///< Where the keyboard starts; nullptr: the focused panel, else
	                                                    ///< the hovered one, else the first offered in tree order.
	Color color = Color::hex(0x3b82f6);                 ///< The outline; the tint over the panel is it at 15%.
};

/// @brief A root Panel filling a window: routes input to its panels, keeps the focus, hover and mouse capture, runs
/// timers and deferred tasks, lays the tree out, and draws only when something changed. Created by Application.
///
/// Its logic needs no display. An Application's window is an OS window with an OpenGL context, behind the render
/// module's platform layer and renderer; a headless window (for tests and automation) has neither, and does
/// everything but draw. Sizes are in window units; on HiDPI screens the framebuffer has more pixels. Its timers,
/// tooltip delay and double clicks read its clock(). Main thread only.
class Window {
public:
	~Window();

	Window(const Window&) = delete;
	Window& operator=(const Window&) = delete;
	Window(Window&&) = delete;
	Window& operator=(Window&&) = delete;

	/* Properties */

	/// @brief The title.
	[[nodiscard]] const std::string& title() const noexcept { return title_; }
	/// @brief Sets the title.
	/// @param title The title.
	void setTitle(std::string title);
	/// @brief The icon, or nullptr (the system's default).
	[[nodiscard]] const std::shared_ptr<const Bitmap>& icon() const noexcept { return icon_; }
	/// @brief Sets the icon: the window's on Windows and X11, the app's Dock icon on macOS (shared by its windows, and
	/// kept after the window closes); nothing on Wayland, the web or an embedded window.
	/// @param icon The image, or nullptr for the system's default.
	void setIcon(std::shared_ptr<const Bitmap> icon);

	/// @brief The width, in window units.
	[[nodiscard]] int width() const noexcept { return width_; }
	/// @brief The height, in window units.
	[[nodiscard]] int height() const noexcept { return height_; }
	/// @brief Resizes the window, clamped to the minimum size.
	/// @param width The width.
	/// @param height The height.
	void setSize(int width, int height);

	/// @brief The minimum width.
	[[nodiscard]] int minWidth() const noexcept { return minWidth_; }
	/// @brief The minimum height.
	[[nodiscard]] int minHeight() const noexcept { return minHeight_; }
	/// @brief Sets the minimum size, growing the window if needed.
	/// @param minWidth The minimum width.
	/// @param minHeight The minimum height.
	void setMinSize(int minWidth, int minHeight);

	/// @brief The clock its timers, tooltip delay and double clicks read, and the animations of what is built into it.
	[[nodiscard]] const Clock& clock() const noexcept { return *clock_; }

	/// @brief Whether the window is shown.
	[[nodiscard]] bool isVisible() const;
	/// @brief Shows or hides the window.
	/// @param visible true to show it.
	void setVisible(bool visible);

	/// @brief Whether the user asked to close the window, or setShouldClose() did.
	[[nodiscard]] bool shouldClose() const;
	/// @brief Closes the window as its close button does (Application then hides it), or takes that back so that
	/// setVisible() can show it again: a window is never destroyed before its Application.
	/// @param close true to close it.
	void setShouldClose(bool close);

	/// @brief Whether the window fills a display.
	[[nodiscard]] bool isFullscreen() const;
	/// @brief Makes the window fill the display it is mostly on, at that display's own resolution, or puts it back
	/// where it was. Headless (and embedded, where the host decides) it only remembers the wish. Filling it, the
	/// window shows for a few seconds a hint it draws itself, above everything, that Esc leaves; and Esc always does
	/// (the key is still delivered), so what a screen draws over the whole display never keeps the user in it.
	/// @param fullscreen true to fill it.
	void setFullscreen(bool fullscreen);

	/* Desktop */

	/// @brief Pixels per window unit on the window's display (2 on most HiDPI screens; 1 when headless).
	[[nodiscard]] float contentScale() const noexcept { return scale_; }
	/// @brief Whether the system shows light or dark windows (Light when headless, or where it can't be read).
	[[nodiscard]] ColorScheme colorScheme() const noexcept { return colorScheme_; }
	/// @brief Whether the system asks for less motion (false when headless, or where it can't be read): animations
	/// should then end at once.
	[[nodiscard]] bool reducedMotion() const noexcept { return reducedMotion_; }
	/// @brief Whether caps lock was on at the latest key event (false before the first one).
	[[nodiscard]] bool capsLock() const noexcept { return capsLock_; }

	/// @brief Sets the window's native menu bar (the screen's top on macOS, the window's top on Windows).
	/// @param menus The menus, each with its items; empty removes the bar.
	/// @return Whether the OS shows it: false when headless or where native menus aren't supported, and an app then
	/// draws a menu bar of its own.
	bool setMenuBar(std::vector<MenuItem> menus);
	/// @brief The menus last given to setMenuBar(), shown natively or not.
	[[nodiscard]] const std::vector<MenuItem>& menuBar() const noexcept { return menus_; }
	/// @brief Whether the OS shows the menu bar (see setMenuBar()).
	[[nodiscard]] bool nativeMenuBar() const noexcept { return nativeMenuBar_; }

	/// @brief Shows a file dialog over the window and waits until the user chooses or cancels (the frames stop
	/// meanwhile; the OS keeps the dialog responsive). Call it from input handling, never from a frame or a timer that
	/// repeats: the OS may refuse dialogs no user asked for.
	/// @param dialog What it asks for.
	/// @return The paths chosen (UTF-8, absolute), or none if the user cancelled, it failed, or there are no file
	/// dialogs (headless, Linux built without D-Bus). The handler of setFileDialogHandler() answers first, if set.
	std::vector<std::string> chooseFiles(const FileDialog& dialog);
	/// @brief Answers file dialogs instead of the OS, headless too (tests, automation, an app's own dialog).
	/// @param handler The handler; an empty one gives them back to the OS.
	void setFileDialogHandler(FileDialogHandler handler);
	/// @brief Whether chooseFiles() can show anything: a handler is set, or the OS shows file dialogs.
	[[nodiscard]] bool fileDialogs() const;

	/// @brief Asks the person a question the window draws itself, above everything a screen draws, overlays, the
	/// inspection layer and the full-screen hint included: nothing a screen draws can cover it, look like it to the
	/// code that answers, or answer it.
	///
	/// Only the person's own press answers (routingOwnPress()): a click begun and ended on one of its two buttons, or
	/// Enter for yes or Escape for no, pressed and let go while it is shown (so the key that brought it up can't answer
	/// it). A yes counts only from a press begun once it has been shown half a second, so a press already on its way
	/// when it came up (a double click's second, Enter typed on) can't say yes to a text not read. A key pressKey()
	/// presses, a timer, a deferred task or anything a screen runs can't. While it is shown,
	/// no input reaches the screen: the pointer, the wheel and the other keys reach its text, which can be read,
	/// scrolled, selected and copied, never changed. One question at a time; it goes when it is answered, or by
	/// dismissConfirmation(). Headless, it answers the same input (tests, automation).
	/// @param question What it asks.
	/// @param answered Gets the answer once, after the event that gave it is delivered; never if it is dismissed.
	/// @return An id for dismissConfirmation(), or 0 if a question is shown already (this one isn't asked).
	std::uint64_t confirm(const Confirmation& question, std::function<void(bool accepted)> answered);
	/// @brief Takes a question away unanswered: its callback never runs.
	/// @param id From confirm(); an unknown or answered one is ignored.
	void dismissConfirmation(std::uint64_t id);
	/// @brief The question shown, as the panel that holds it (its buttons have the role "button" and their text as
	/// their name), or nullptr: what automation finds and clicks, as a person does.
	[[nodiscard]] Panel* confirmation() const noexcept;

	/// @brief Asks the person to point at one of the window's panels, in a mode the window owns: the panel offered
	/// under the pointer is outlined, with its caption beside it and the hint at the top.
	///
	/// Meanwhile the screen hears no input: no panel gets a move, a button, a key, a character or a drop, the focus,
	/// hover and capture stay as they were (so what shows only on hover can't be pointed at), and none of the window's
	/// signals fire but onResize and onDisplay. A wheel still scrolls the nearest scrollable panel under the pointer,
	/// without its scroll handlers, so what is off screen can be reached. Only the person's own press ends it
	/// (routingOwnPress()): a click begun and ended on the same panel, or Enter or Space, picks; Escape or a right
	/// click cancels. A key or a button ends it only when let go, if it was pressed while picking. The arrow keys and
	/// Tab move between the panels offered (ACCESSIBILITY.md, "Pointing with the keyboard"). A question confirm() asks
	/// cancels it. Closing or destroying the window ends it without calling @p done.
	/// @param options What it offers and shows.
	/// @param done Gets the panel picked, or nullptr if the person cancelled; once, after the event that ended it is
	/// delivered (defer()), and never after cancelPick(). A panel picked but destroyed before then comes as nullptr.
	/// @return An id for cancelPick(), or 0 if one is running or a question is shown (this one doesn't start).
	std::uint64_t pick(PickOptions options, std::function<void(Panel* picked)> done);
	/// @brief Ends a pick without calling its callback: its caller cancelled it.
	/// @param id From pick(); an unknown or ended one is ignored.
	void cancelPick(std::uint64_t id);
	/// @brief Whether a pick is running (pick()).
	[[nodiscard]] bool picking() const noexcept { return picking_ != nullptr; }
	/// @brief Shows or hides what a pick draws (the outline, the caption and the hint), for every pick from now on;
	/// it is hidden while a picture of the window is drawn for someone else, say. The pick goes on either way.
	/// @param visible true (the default) to draw it.
	void setPickLayerVisible(bool visible);

	/* Content */

	/// @brief The root panel, which always fills the window.
	[[nodiscard]] Panel& root() noexcept { return root_; }

	/// @brief Creates a child of the root panel.
	/// @tparam T Panel or a subclass.
	/// @param args Forwarded to T's constructor.
	/// @return The child.
	template <std::derived_from<Panel> T = Panel, typename... Args> T& add(Args&&... args) {
		return root_.add<T>(std::forward<Args>(args)...);
	}

	/// @brief The panel receiving the keyboard, or nullptr.
	[[nodiscard]] Panel* focusedPanel() const noexcept { return focused_; }
	/// @brief Moves the keyboard focus (a left click also does).
	/// @param panel The panel, or nullptr.
	void setFocus(Panel* panel);
	/// @brief Whether the focus is visible: the keyboard moved it to the focused panel, rather than a click or the
	/// app (like CSS :focus-visible).
	[[nodiscard]] bool focusVisible() const noexcept { return focused_ && focusVisible_; }
	/// @brief Draws a ring around the focused panel, above everything, while the focus is visible (focusVisible()).
	/// It follows the panel's corners and isn't hit: clicks reach what is under it.
	/// @param ring The ring, or std::nullopt (the default) for none.
	void setFocusRing(std::optional<FocusRing> ring);
	/// @brief The ring setFocusRing() gave, or std::nullopt.
	[[nodiscard]] const std::optional<FocusRing>& focusRing() const noexcept { return focusRing_; }

	/// @brief Finds the panel at a point, laying out first if needed.
	/// @param point In window units.
	/// @return The deepest shown panel there, or nullptr outside the window.
	[[nodiscard]] Panel* panelAt(Vec2 point);

	/// @brief Sets the font of labels that don't have their own.
	/// @param font The font.
	void setDefaultFont(std::shared_ptr<const Font> font);
	/// @brief The font of labels that don't have their own, or nullptr.
	[[nodiscard]] const Font* defaultFont() const noexcept { return defaultFont_.get(); }

	/// @brief The system clipboard's text, as UTF-8 (a headless window keeps a clipboard of its own): at most its first
	/// 64 MiB, cut where a character starts.
	[[nodiscard]] std::string clipboardText() const;
	/// @brief Sets the system clipboard's text (a headless window keeps a clipboard of its own).
	/// @param utf8 UTF-8 text.
	void setClipboardText(const std::string& utf8);
	/// @brief The system clipboard's image, decoded (a headless window keeps a clipboard of its own), where the OS
	/// hands one over (macOS; elsewhere none yet): at most a 64 MiB PNG and 4,096 by 4,096 pixels.
	/// @return The image, or nullptr if the clipboard holds none (or none this OS gives).
	[[nodiscard]] std::shared_ptr<const Bitmap> clipboardImage() const;
	/// @brief Puts an image on the system clipboard (a headless window keeps a clipboard of its own), where the OS
	/// takes one (macOS).
	/// @param image The image.
	/// @return Whether it is there now.
	bool setClipboardImage(const std::shared_ptr<const Bitmap>& image);

	/// @brief The panel under the pointer, or nullptr. It and its ancestors count as hovered.
	[[nodiscard]] Panel* hoveredPanel() const noexcept { return hovered_; }
	/// @brief The last pointer position, in window units.
	[[nodiscard]] Vec2 pointer() const noexcept { return cursor_; }
	/// @brief The panel holding the mouse during a drag (from button press to release), or nullptr.
	[[nodiscard]] Panel* mouseGrabber() const noexcept { return grabbed_; }

	/* Signals, fired after the focused or hovered panel handled the event */

	Signal<const KeyEvent&> onKey;                 ///< Every key event.
	Signal<const CharEvent&> onChar;               ///< Every typed character.
	Signal<const MouseMoveEvent&> onMouseMove;     ///< Every pointer move.
	Signal<const MouseButtonEvent&> onMouseButton; ///< Every button press or release.
	Signal<const ScrollEvent&> onScroll;           ///< Every scroll.
	Signal<const CursorEnterEvent&> onCursorEnter; ///< The pointer entered or left.
	Signal<const ResizeEvent&> onResize;           ///< The window was resized.
	Signal<const DropEvent&> onDrop;               ///< Files were dropped from the OS.
	Signal<const DisplayEvent&>
	    onDisplay; ///< The display's scale, the system's colour scheme or its motion setting changed.

	/* Input routing: keyboard to the focused panel; mouse to the panel under the pointer, or to the panel that
	   received the button press until it is released (mouse capture, so drags work outside the panel). Deferred
	   tasks run once the outermost event is delivered. The OS callbacks call these; tests and automation can too. */

	/// @brief Delivers a key event to the focused panel, then onKey.
	/// @param event The event.
	void routeKey(const KeyEvent& event);
	/// @brief Delivers a typed character to the focused panel, then onChar.
	/// @param event The event; one that is no Unicode character (a surrogate, or past U+10FFFF) is dropped.
	void routeChar(const CharEvent& event);
	/// @brief Updates the hovered panel and delivers the move to the grabbing or hovered panel, then onMouseMove.
	/// @param position The pointer position.
	void routeMouseMove(Vec2 position);
	/// @brief Delivers a button event; a press focuses (left button) and captures, a release ends the capture.
	/// @param event The event.
	void routeMouseButton(const MouseButtonEvent& event);
	/// @brief Delivers a scroll to the panel under the pointer, then onScroll.
	/// @param event The event; one whose offset or position isn't a finite number is dropped.
	void routeScroll(const ScrollEvent& event);
	/// @brief Clears the hovered panel when the pointer leaves, then onCursorEnter.
	/// @param entered true if the pointer entered.
	void routeCursorEnter(bool entered);
	/// @brief Delivers files dropped from the OS: the pointer moves where they were dropped, then onDrop. Paths that
	/// aren't valid UTF-8, hold a NUL or are longer than 32 KiB are left out, and so is every path after the 4096th;
	/// a drop that loses all its paths isn't delivered.
	/// @param event The event.
	void routeDrop(const DropEvent& event);
	/// @brief Takes a new display scale, colour scheme or motion setting: a new scale draws everything again. Then
	/// onDisplay, if one changed.
	/// @param event The scale, scheme and motion setting now.
	void routeDisplay(const DisplayEvent& event);
	/// @brief Whether an input event is being delivered: what runs now runs because of the user's input, not a timer
	/// or a deferred task. A key pressKey() presses for a screen is no input of the user's.
	/// @return true while one of the route methods runs.
	[[nodiscard]] bool routingInput() const noexcept { return routing_ > pressedForScreen_; }
	/// @brief Whether the user's press is being delivered: a key, a typed character, a mouse button or a menu choice
	/// (routeKey(), routeChar(), routeMouseButton(), runChosen()); not a move, a scroll, or a key pressKey() presses.
	/// What only the user starts, such as filling the display, asks this.
	/// @return true while one of them runs.
	[[nodiscard]] bool routingPress() const noexcept { return pressing_ > 0; }
	/// @brief Whether the user's press is being delivered and nothing presses for the screen meanwhile: the press came
	/// from outside the window, and no binding of it is pressing another (pressKey()). What only the person may start
	/// or make, whichever handler a key has, asks this.
	/// @return true while routingPress() is, outside pressKey().
	[[nodiscard]] bool routingOwnPress() const noexcept { return pressing_ > 0 && pressedForScreen_ == 0; }
	/// @brief Whether the hint that Esc leaves full screen is shown (setFullscreen()), drawn above everything.
	/// @return true for the few seconds after the window starts filling the display.
	[[nodiscard]] bool showsFullscreenHint() const noexcept { return fullscreenHintShown_; }
	/// @brief Takes the key being delivered: a binding ran for it, so the focused panel doesn't act on it as well (a
	/// text field neither moves nor edits) and the character it types is dropped. It lasts until that character, the
	/// key's release or the next key.
	void takeKey() noexcept;
	/// @brief Whether the key being delivered was taken (see takeKey()).
	/// @return true from takeKey() until the key's character, its release or the next key.
	[[nodiscard]] bool keyTaken() const noexcept { return keyTaken_; }
	/// @brief Presses a key on one panel, as if it were focused: its press, the character it types (when typed is one
	/// and the panel didn't take the key) and its release. Only the panel hears it: not onKey or onChar of the window,
	/// and the focus doesn't move. What a binding took of the key being delivered now stays taken after it.
	/// @param target The panel; it types nothing once the press has hidden it.
	/// @param press The key and its modifiers; its action is ignored.
	/// @param typed The character the key types, or 0 for none (one below U+0020 is none).
	void pressKey(Panel& target, const KeyEvent& press, char32_t typed);

	/* Rendering */

	/// @brief Marks the whole layout and frame as out of date: the next pass lays out every panel again and measures
	/// every size again, and the next frame records and draws every panel again, as for something all panels read (the
	/// default font). A change to one panel needs only that panel's own invalidate(). Changes made by the layout pass
	/// itself don't count.
	void invalidate() noexcept {
		if(layingOut_) return;
		layoutDirty_ = redrawDirty_ = layoutAll_ = damageAll_ = true;
		++measureGeneration_;
		++paintGeneration_;
	}

	/// @brief Sets whether the locale is written right to left, which panels set to WritingDirection::Locale follow.
	/// @param rightToLeft Whether it is (Arabic, Hebrew).
	void setLocaleRightToLeft(bool rightToLeft) noexcept {
		if(rightToLeft == localeRightToLeft_) return;
		localeRightToLeft_ = rightToLeft;
		invalidate();
	}
	/// @brief Whether the locale is written right to left.
	[[nodiscard]] bool localeRightToLeft() const noexcept { return localeRightToLeft_; }

	/// @brief Runs a task once the current event has been fully delivered (or before the next frame).
	///
	/// Lets event handlers rebuild parts of the UI, even the panel whose handler is running.
	/// @param task The work to run; it may defer more.
	void defer(std::function<void()> task);
	/// @brief Runs the deferred tasks now, and those they defer, as the end of an event does: e.g. before something
	/// replaces what the window shows, so that the tasks run on what deferred them.
	void runDeferredTasks() { runDeferred(); }

	/// @brief Runs a task later, on the main thread (inside Application::run).
	/// @param delayMs Milliseconds from now.
	/// @param task The work to run; it may set more timers.
	/// @return An id for cancelTimer().
	std::uint64_t setTimer(double delayMs, std::function<void()> task);
	/// @brief Cancels a timer that hasn't run yet, even one due in the frame whose timers are running.
	/// @param id From setTimer(); unknown ids are ignored.
	void cancelTimer(std::uint64_t id);
	/// @brief How long until the next timer is due.
	/// @return Seconds (0 if one is due now), or std::nullopt if none is set.
	[[nodiscard]] std::optional<double> secondsToNextTimer() const;

	/// @brief Runs due timers and deferred tasks, then lays out, draws and presents a frame if something changed. A
	/// headless window lays out instead of drawing.
	void render();

	/// @brief Draws the current frame and saves it without presenting it.
	/// @param path Binary PPM file to write, at framebuffer resolution.
	/// @return false if it couldn't be written, or the window is headless.
	bool saveScreenshot(const std::filesystem::path& path);
	/// @brief Draws the current frame offscreen, at a fixed scale whatever the display, and saves it (for tests). The
	/// picture is lround(width * scale) by lround(height * scale) pixels.
	/// @param path Binary PPM file to write.
	/// @param scale Pixels per window unit: 2 looks like a Retina display, 1.25 like a display set to 125% (text is
	/// rasterised at the scale rounded to a quarter, so quarters match it exactly).
	/// @return false if it couldn't be written, the window is headless, or the scale isn't finite and above 0.
	bool saveScreenshot(const std::filesystem::path& path, float scale);

	/// @brief Draws one panel and its subtree into an image of its own, as a frame from scratch would (nothing retained
	/// is used or changed): for thumbnails, previews and exports. Laid out first, like a screenshot.
	///
	/// The image covers the panel's bounds (its visible area, clipped to its ancestors); the window's other panels,
	/// overlays and the tooltip are left out. The image is opaque: what the subtree doesn't cover is black. The panel's
	/// ancestors' transforms aren't applied. See SCREEN_FORMAT.md, "Images of panels".
	/// @param panel A panel of this window.
	/// @param scale Pixels per window unit (more than 0).
	/// @return The image, or nullptr if the window is headless or the panel isn't shown or has no area.
	/// @throws std::invalid_argument If the image would be past Bitmap::Limits.
	[[nodiscard]] std::shared_ptr<const Bitmap> renderToImage(Panel& panel, float scale);

	/// @brief The GLFW window, or nullptr for a headless window.
	[[nodiscard]] GLFWwindow* nativeHandle() const noexcept;

	/* Inspection */

	/// @brief What the last frame cost: how long it took and how many draw calls it made.
	[[nodiscard]] const FrameStatistics& frameStatistics() const noexcept { return statistics_; }

	/// @brief Sets a layer drawn above everything but the tooltip, the size of the window, for an inspector. It is
	/// never hit: the pointer reaches what is under it. Laid out and drawn only while it is visible.
	/// @param layer The layer, owned from now on, or nullptr (the default) for none.
	void setInspection(std::unique_ptr<Panel> layer);
	/// @brief The layer setInspection() gave, or nullptr.
	[[nodiscard]] Panel* inspection() const noexcept { return inspection_.get(); }

private:
	friend class Application;
	friend class Panel;
	friend class platform::NativeWindow;
	friend struct detail::WindowFactory;
	friend struct detail::EmbeddedWindowFactory;

	/// @brief Sets a window up around its parts.
	/// @param native The OS window, or nullptr for a headless one; owned from now on, and connected to this window.
	/// @param renderer Draws the frames in @p native's context, or nullptr for a headless window.
	/// @param clock The clock; must outlive the window.
	/// @param title The title.
	/// @param width Width in window units.
	/// @param height Height in window units.
	Window(std::unique_ptr<platform::NativeWindow> native, std::unique_ptr<detail::Renderer> renderer,
	       const Clock& clock, std::string title, int width, int height);

	/// @brief Lays the tree out if anything changed; the root fills the window.
	void updateLayout();
	/// @brief Schedules a layout pass and a frame, for a panel that changed. Changes made by the layout pass itself
	/// don't schedule another one.
	void requestLayout() noexcept {
		if(!layingOut_) layoutDirty_ = redrawDirty_ = true;
	}
	/// @brief Schedules a frame without a layout pass.
	void requestFrame() noexcept { redrawDirty_ = true; }
	/// @brief What the renderer draws: the tree, the overlays and the tooltip, and the damage the window gathered.
	/// @return The frame.
	[[nodiscard]] detail::Frame frame() noexcept;
	/// @brief Forgets the damage gathered, once a frame has taken it.
	void clearDamage() noexcept {
		damage_.reset();
		damageAll_ = false;
	}
	/// @brief Lays out and draws the tree into the back buffer, in this window's context.
	/// @pre The window has a renderer.
	void draw();
	/// @brief Takes a new size from the OS: lays out again and fires onResize.
	/// @param width In window units.
	/// @param height In window units.
	void resized(int width, int height);
	/// @brief Draws a frame now, whether or not something changed (the OS asks during a live resize).
	void refresh();

	/// @brief Changes the hovered panel, sending hover events to it and to its ancestors that the pointer entered or
	/// left, and updating the cursor and the tooltip.
	/// @param panel The panel under the pointer, or nullptr.
	void setHovered(Panel* panel);
	/// @brief Shows the hint that Esc leaves full screen for a few seconds, or hides it.
	/// @param shown true to show it.
	void showFullscreenHint(bool shown);
	/// @brief Lays out the overlays inside a subtree (after the tree), collecting them in drawing order.
	/// @param panel The subtree.
	void layoutOverlays(Panel& panel);
	/// @brief Lays out the focus ring around the focused panel, and lists what is drawn above the tree (drawn_).
	void layoutFocusRing();
	/// @brief Lays out the inspection layer over the window, if it is visible, and adds it to what is drawn (drawn_).
	void layoutInspection();
	/// @brief Lays out what a pick draws, if one is running and its layer is visible, and adds it to what is drawn.
	void layoutPick();
	/// @brief Lays out the question confirm() asks over the window, if one is shown, and adds it last to what is drawn.
	void layoutConfirmation();
	/// @brief Takes a key while a question is shown: Enter and Escape answer it, other keys reach its text.
	/// @param event The key.
	void confirmationKey(const KeyEvent& event);
	/// @brief Takes a mouse button while a question is shown: a press on one of its buttons answers it, a press
	/// elsewhere in it reaches what is there, and nothing reaches the screen.
	/// @param event The button.
	/// @param hit What is under the pointer: a part of the question.
	void confirmationButton(const MouseButtonEvent& event, Panel* hit);
	/// @brief Tells whether the question shown has been shown long enough for a press to say yes.
	/// @return true if so.
	[[nodiscard]] bool confirmationReady() const noexcept;
	/// @brief Answers the question shown, if the person's own press is being delivered, and takes it away.
	/// @param accepted The answer.
	void answerConfirmation(bool accepted);
	/// @brief Delivers a button to the screen, the window asking nothing: a press focuses (left button) and captures.
	/// @param event The button.
	/// @param hit The panel under the pointer.
	void deliverButton(const MouseButtonEvent& event, Panel* hit);
	/// @brief Offers the panel under a point, while picking (a move, a scroll).
	/// @param position In window units.
	void pickAt(Vec2 position);
	/// @brief Takes a key while picking: it moves between the panels offered, picks or cancels; nothing else hears it.
	/// @param event The key.
	void pickKey(const KeyEvent& event);
	/// @brief Takes a key that picks (Enter or Space, without modifiers) or cancels (Escape) while picking: it acts
	/// when let go, if it was pressed while picking.
	/// @param event The key.
	void pickAnswerKey(const KeyEvent& event);
	/// @brief Takes a mouse button while picking: a left click begun and ended on one panel picks it, a right click
	/// cancels; nothing else hears it.
	/// @param event The button.
	/// @param hit The panel under the pointer.
	void pickButton(const MouseButtonEvent& event, Panel* hit);
	/// @brief Ends the pick running, and gives its callback what was picked once the event is delivered.
	/// @param picked The panel, or nullptr for a cancel.
	void finishPick(Panel* picked);
	/// @brief Ends the pick running without calling its callback (cancelPick(), the window closing).
	void endPick();
	/// @brief Lays out, draws and presents a frame, and records what it cost (frameStatistics()).
	void drawAndPresent();
	/// @brief Lays out a snapshot's source (Panel::setSnapshot()) from the window's top left, unclipped.
	/// @param panel The source.
	/// @param shown Whether it counts as shown: only while it is drawn into its image.
	void layoutSnapshot(Panel& panel, bool shown) const;
	/// @brief Draws each snapshot whose subtree changed into a new image, and gives the images to their handlers.
	/// @pre The window has a renderer, laid out, and its context is current.
	void refreshSnapshots();
	/// @brief Draws one snapshot's source into an image: laid out shown, drawn, then laid out hidden again.
	/// @param panel The source, laid out hidden.
	/// @return The image, or nullptr if it has no area or would be past Bitmap::Limits.
	[[nodiscard]] std::shared_ptr<const Bitmap> drawSnapshot(Panel& panel);
	/// @brief Whether something in a snapshot's subtree changed since it was last drawn.
	/// @param panel The source.
	/// @return true if it is drawn again.
	[[nodiscard]] bool snapshotChanged(const Panel& panel) const noexcept;
	/// @brief Forgets that a subtree's drawing changed (a snapshot's, which no frame records).
	/// @param panel Its top.
	static void clearPaintMarks(Panel& panel) noexcept;
	/// @brief Draws a laid-out panel's subtree from scratch into an image of its bounds (renderToImage()).
	/// @param panel The panel, shown.
	/// @param scale Pixels per window unit, more than 0.
	/// @param least The least size of the frame drawn, in window units (the window's, so it is laid out as there).
	/// @return The image, or nullptr if the panel has no area.
	/// @throws std::invalid_argument If the image would be past Bitmap::Limits.
	[[nodiscard]] std::shared_ptr<const Bitmap> drawImage(Panel& panel, float scale, Vec2 least);
	/// @brief Lays out one overlay next to its anchor.
	/// @param overlay The overlay.
	/// @param parent Its parent: the anchor when it names none.
	void layoutOverlay(Panel& overlay, const Panel& parent);
	/// @brief Whether an overlay lays out right to left: its own direction, else its parent's.
	/// @param overlay The overlay.
	/// @param parent Its parent.
	/// @return true if it does.
	[[nodiscard]] bool overlayRightToLeft(const Panel& overlay, const Panel& parent) const noexcept;
	/// @brief Where an overlay's top left corner goes next to its anchor, on the other side when only that one has room
	/// and the overlay flips; records whether it flipped, and marks its children for layout when that changed.
	/// @param overlay The overlay.
	/// @param placement Its placement, mirrored right to left.
	/// @param anchor The anchor's frame.
	/// @param size The overlay's size.
	/// @return The corner, before it is kept inside the window.
	[[nodiscard]] Vec2 overlayCorner(Panel& overlay, Placement placement, const Rect& anchor, Vec2 size) const;
	/// @brief The origin an overlay lays out from: its corner kept inside the window, or the window itself for
	/// Placement::Window.
	/// @param overlay The overlay.
	/// @param at Its corner (overlayCorner()).
	/// @param size Its size.
	/// @return The origin.
	[[nodiscard]] Rect overlayOrigin(const Panel& overlay, Vec2 at, Vec2 size) const;
	/// @brief Starts the tooltip delay for the hovered panel or its nearest ancestor with a tooltip; hides any shown.
	void restartTooltip();
	/// @brief Runs the timers that are due.
	void runTimers();
	/// @brief Runs a menu item the user chose in the native menu bar, as input.
	/// @param run What it does (a copy is run: it may replace the menu bar).
	void runChosen(std::function<void()> run);
	/// @brief Drops the focus, hover, capture and pick pointers to a panel being destroyed.
	/// @param panel The panel.
	void forget(const Panel& panel) noexcept;
	/// @brief Runs deferred tasks until none are left.
	void runDeferred();
	/// @brief Shows the cursor of the grabbing or hovered panel.
	void updateCursor();
	/// @brief While alive, records the panels the window forgets (destroyed or taken out of the tree), for a delivery
	/// that holds pointers to panels while their handlers run, since any handler may destroy any of them. Nests.
	class ForgottenWatch;
	/// @brief Records a panel being forgotten for the ForgottenWatches alive, if any.
	/// @param panel The panel.
	void recordForgotten(const Panel& panel) noexcept;
	/// @brief Drops a pick's pointers to a panel being destroyed: its candidate, where it was pressed and where it
	/// started; the next move finds another candidate.
	/// @param panel The panel.
	void forgetInPick(const Panel& panel) noexcept;
	/// @brief Delivers a scroll to a panel, then scrolls the nearest scrollable one: it or an ancestor. While picking,
	/// only the scrolling happens. A handler that destroys a panel of the way ends it there.
	/// @param target The panel under the pointer.
	/// @param event The event, in the window's coordinates.
	void scrollFrom(Panel& target, const ScrollEvent& event);

	// Declaration order matters: the renderer must be destroyed before the OS window (and its GL context)
	std::unique_ptr<platform::NativeWindow> native_; ///< OS window and OpenGL context; nullptr when headless.
	std::unique_ptr<detail::Renderer> renderer_;     ///< Draws the tree; nullptr when headless.
	std::unique_ptr<platform::AccessibilityAdapter> accessibility_; ///< Shows the tree to screen readers, or nullptr.
	const Clock* clock_;                                            ///< See clock(); never null.
	std::string clipboard_;                                         ///< A headless window's clipboard.
	std::shared_ptr<const Bitmap> clipboardImage_;                  ///< A headless window's clipboard image.
	bool visible_ = true;                                           ///< Whether a headless window counts as shown.
	bool closing_ = false;                                          ///< Whether a headless window was asked to close.
	bool fullscreen_ = false;                      ///< Whether a headless window counts as filling a display.
	float scale_ = 1.0f;                           ///< See contentScale().
	ColorScheme colorScheme_ = ColorScheme::Light; ///< See colorScheme().
	bool reducedMotion_ = false;                   ///< See reducedMotion().
	bool capsLock_ = false;                        ///< See capsLock().
	std::vector<MenuItem> menus_;                  ///< See menuBar().
	bool nativeMenuBar_ = false;                   ///< See nativeMenuBar().
	FileDialogHandler fileDialogHandler_;          ///< See setFileDialogHandler().

	std::string title_;                ///< See title().
	int width_ = 0, height_ = 0;       ///< Size, in window units.
	int minWidth_ = 0, minHeight_ = 0; ///< Minimum size.
	Vec2 cursor_;                      ///< Last pointer position.
	bool layoutDirty_ = true;          ///< Layout needed before the next frame.
	bool redrawDirty_ = true;          ///< render() must draw.
	bool layingOut_ = false;           ///< A layout pass is running.
	bool layoutAll_ = true;            ///< The next pass lays out every panel (see invalidate()).
	bool localeRightToLeft_ = false;   ///< See localeRightToLeft().
	/// @brief Moves on when every panel must measure again (invalidate()).
	std::uint64_t measureGeneration_ = 0;
	std::uint64_t treeGeneration_ = 1;  ///< Moves on when panels come, go, move or change id (Panel::treeChanged()).
	std::uint64_t paintGeneration_ = 0; ///< See detail::Frame::paintGeneration.
	std::optional<Rect> damage_;        ///< Where panels were that are gone, since the last frame.
	bool damageAll_ = true; ///< The next frame draws everything (see detail::Frame::damageAll). ///< Panels' measured
	                        ///< sizes from an older generation are measured again.
	std::uint64_t layoutPass_ = 0; ///< Counts layout passes (Panel::layoutPass_ says which one it was in).
	bool forwardAnchor_ = false;   ///< A panel anchored to one not laid out yet in this pass.
	int routing_ = 0;              ///< Depth of event delivery in progress.
	int pressing_ = 0;             ///< Depth of the user's presses in progress (routingPress()).
	int pressedForScreen_ = 0;     ///< Depth of pressKey() in progress: no input of the user's.
	std::vector<std::function<void()>> deferred_; ///< See defer().

	std::shared_ptr<const Font> defaultFont_; ///< See defaultFont().
	std::shared_ptr<const Bitmap> icon_;      ///< See icon().
	Panel* focused_ = nullptr;                ///< See focusedPanel().
	Panel* hovered_ = nullptr;                ///< See hoveredPanel().
	Panel* grabbed_ = nullptr;                ///< See mouseGrabber().
	std::vector<const Panel*> forgotten_;     ///< Panels forgotten while a ForgottenWatch is alive; empty otherwise.
	int watching_ = 0;                        ///< ForgottenWatches alive.
	bool forgottenUncounted_ = false;         ///< A panel was forgotten that forgotten_ had no room for: every panel
	                                          ///< then counts as forgotten until no ForgottenWatch is alive.

	/// @brief A task waiting for its time.
	struct Timer {
		std::uint64_t id;           ///< See setTimer().
		double due;                 ///< clock().seconds() when it runs.
		std::function<void()> task; ///< The work.
	};
	std::vector<Timer> timers_;               ///< See setTimer().
	std::vector<Timer>* dueTimers_ = nullptr; ///< The due timers runTimers() is running, for cancelTimer().
	std::uint64_t nextTimerId_ = 1;           ///< The next timer's id.

	std::vector<Panel*> overlays_;       ///< Overlays shown in the last layout, in drawing order.
	std::vector<Panel*> drawn_;          ///< What is drawn above the tree: the overlays, then the focus ring if shown.
	std::vector<Panel*> snapshots_;      ///< Snapshot sources found in the last layout (Panel::setSnapshot()).
	std::optional<FocusRing> focusRing_; ///< See focusRing().
	std::unique_ptr<Panel> ring_;        ///< The focus ring's panel, created on first use.
	std::unique_ptr<Panel> inspection_;  ///< See inspection().
	FrameStatistics statistics_;         ///< See frameStatistics().
	bool keyInput_ = false;              ///< The latest input was a key, not a mouse press.
	bool keyTaken_ = false;              ///< See keyTaken().
	bool focusVisible_ = false;          ///< See focusVisible().
	std::unique_ptr<Label> tooltip_;     ///< The tooltip, created on first use.
	bool tooltipShown_ = false;          ///< The tooltip is on screen.
	std::uint64_t tooltipTimer_ = 0;     ///< The delay before showing it, if running.
	std::unique_ptr<Label> fullscreenHint_; ///< "Press Esc to leave full screen", created on first use.
	bool fullscreenHintShown_ = false;      ///< The hint is on screen.
	std::uint64_t fullscreenHintTimer_ = 0; ///< Hides it, if running.
	struct Asking;                          ///< The question confirm() asks (WindowConfirm.cpp).
	std::unique_ptr<Asking> asking_;        ///< It, while it is shown.
	std::uint64_t nextConfirmation_ = 1;    ///< The next question's id.
	struct Picking;                         ///< The pick running (Picking.hpp).
	std::unique_ptr<Picking> picking_;      ///< It, while it runs.
	std::uint64_t nextPick_ = 1;            ///< The next pick's id.
	bool pickLayerVisible_ = true;          ///< See setPickLayerVisible().
	/// @brief A pick that ended, until its callback runs.
	struct PickResult {
		std::uint64_t id = 0;   ///< The pick's id.
		Panel* panel = nullptr; ///< What was picked; nullptr once destroyed (forget()), or for a cancel.
	};
	std::vector<PickResult> pickResults_; ///< Picks that ended, whose callbacks are still to run.

	Cursor currentCursor_ = Cursor::Arrow; ///< Shape shown now.
	Panel root_;                           ///< Fills the window.
};

} // namespace affresco
