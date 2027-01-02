#pragma once

/// @file
/// Window: a root panel with its input routing, focus, timers and layout, shown in an OS window with its own
/// OpenGL context, or headless (no display, no OpenGL).

#include "affresco/render/Carry.hpp"
#include "affresco/render/Clock.hpp"
#include "affresco/render/Events.hpp"
#include "affresco/render/Font.hpp"
#include "affresco/render/FrameStatistics.hpp"
#include "affresco/render/Morph.hpp"
#include "affresco/render/Panel.hpp"
#include "affresco/render/Sketch.hpp"
#include "affresco/render/Touch.hpp"
#include "affresco/core/Loop.hpp"
#include "affresco/core/Signal.hpp"

#include <cstdint>
#include <optional>
#include <concepts>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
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
struct Gesture;
struct TouchFound;
} // namespace detail

/// An entry of a window's menu bar (Window::setMenuBar()): a menu, a command, or a separator.
struct MenuItem {
	std::string title;             ///< What it shows.
	std::string keyLabel;          ///< Its shortcut as shown (for example "Ctrl+S"), or empty. Only shown: the window's
	                               ///< own key handling runs shortcuts, so they never run twice.
	bool enabled = true;           ///< false greys it out.
	bool separator = false;        ///< A line between groups; the other fields are ignored.
	std::vector<MenuItem> submenu; ///< Its items, for a menu (the top level holds menus).
	std::function<void()> run;     ///< What choosing it does, for a command.
};

/// The ring a window draws around the focused panel when the keyboard moved the focus there
/// (Window::setFocusRing()).
struct FocusRing {
	Color color = Color::hex(0x2563EB); ///< Its colour.
	float width = 2.0f;                 ///< How thick it is, in pixels.
	float offset = 2.0f;                ///< The gap between it and the panel, in pixels.

	/// Whether two rings look the same.
	bool operator==(const FocusRing&) const = default;
};

/// What a file dialog asks for (FileDialog::kind).
enum class FileDialogKind {
	Open,  ///< Files to open, which exist.
	Save,  ///< A file to save to, which may exist.
	Folder ///< A folder.
};

/// A kind of file a file dialog lists (FileDialog::filters).
struct FileFilter {
	std::string name;                    ///< What it shows (e.g. "Images").
	std::vector<std::string> extensions; ///< The extensions, without the dot (e.g. "png", "jpg").
};

/// A file dialog the OS shows (Window::chooseFiles()).
struct FileDialog {
	FileDialogKind kind = FileDialogKind::Open; ///< Open, save or choose a folder.
	std::string title;                          ///< Its title; empty for the OS's own.
	std::vector<FileFilter> filters{};          ///< The kinds of file listed (open and save); none lists all.
	std::string folder{};                       ///< The folder it starts in; empty for the OS's choice.
	std::string name{};                         ///< The file name it suggests (save).
	bool multiple = false;                      ///< Several files may be chosen (open).
};

/// Answers file dialogs instead of the OS (Window::setFileDialogHandler()): tests, automation, or an app's own
/// dialog. Returns the paths chosen, or none for a cancel.
using FileDialogHandler = std::function<std::vector<std::string>(const FileDialog& dialog)>;

/// A question the window asks the person itself (Window::confirm()).
struct Confirmation {
	std::string title;              ///< The question, in a line.
	std::string message;            ///< What saying yes does.
	std::string text;               ///< What it is about, shown whole and as it is, in a box that scrolls and wraps.
	std::string accept = "OK";      ///< The button that says yes.
	std::string decline = "Cancel"; ///< The button that declines.
};

/// What Window::pick() needs from its caller: which panels it offers, and the words shown with them. It knows
/// panels, not what built them.
struct PickOptions {
	std::string hint{};                        ///< Shown at the top centre while it lasts; empty for none.
	std::function<Panel*(Panel*)> candidate{}; ///< The panel offered for a hit panel (it, an ancestor, ...), or
	                                           ///< nullptr to offer nothing there; empty offers the hit panel.
	std::function<std::string(const Panel&)> caption{}; ///< The text beside the panel offered; empty shows none.
	std::string none{};     ///< Shown in the hint's place while the pointer is over a part that offers nothing; empty
	                        ///< keeps the hint.
	Panel* start = nullptr; ///< Where the keyboard starts; nullptr: the focused panel, else
	                        ///< the hovered one, else the first offered in tree order.
	Color color = Color::hex(0x3b82f6); ///< The outline; the tint over the panel is it at 15%.
};

/// Where a place mark would land, as Window::sketch() previews it: an outline, a line between two parts, a caption.
struct PlacePreview {
	Rect outline{};        ///< The container's frame, in window units; empty for none.
	Rect line{};           ///< The insertion line between two of its parts, in window units; empty for none.
	std::string caption{}; ///< What it says ("after Name, before Email"); empty shows none.
};

/// What Window::sketch() needs from its caller: the words shown, where a place can land, and the ink's colour. It
/// knows panels and marks, not what built them.
struct SketchOptions {
	std::string hint{}; ///< Shown at the top centre while it lasts; empty for none.
	std::function<std::optional<PlacePreview>(const Mark&)> preview{}; ///< What a mark under way would mark, shown
	                                                                   ///< as it is drawn; empty, or nullopt, for none.
	std::function<Panel*(Panel*)> container{}; ///< The container a place lands in for a hit panel (it, an
	                                           ///< ancestor, ...), or nullptr for none there; empty offers none.
	Color color = Color::hex(0xf59e0b);        ///< The ink; amber, so it reads as the person's, not the app's.
};

/// One option Window::choose() offers: a lens, say.
struct ChooseOption {
	std::string id{};    ///< What the caller knows it by; never shown.
	std::string label{}; ///< Its name, shown.
	std::string icon{};  ///< Its icon: a glyph's name in the window's fonts (Label::setIcon()); empty for none.
	std::string note{};  ///< A line saying what it is, under the options while it is marked; empty for the caption.
};

/// A choice Window::choose() asks under its options: which field plays a role, say.
struct ChooseChip {
	std::string role{};                 ///< What the caller knows it by; never shown.
	std::string label{};                ///< Its name, shown.
	std::vector<std::string> choices{}; ///< The values it offers, shown.
	std::size_t selected = 0;           ///< The one chosen when it opens (an index of choices).
};

/// What Window::choose() offers, and where, and who hears the person move between its options.
struct ChooseOptions {
	Rect area{};                         ///< The part of the window it is about, in window coordinates; it shows by it.
	std::vector<ChooseOption> options{}; ///< The options, in order.
	std::size_t selected = 0;            ///< The one chosen when it opens (an index of options).
	std::vector<ChooseChip> chips{};     ///< The choices under the options; none for none.
	std::string caption{};               ///< A line under it all, but a marked option's note; empty for none.
	/// Hears each option the person marks with the keys as they move (Left and Right, or Mod+Alt with an arrow,
	/// Up and Left going back), after the key is delivered; never at open, for a chip, or for a click, which chooses.
	/// None for none.
	std::function<void(std::size_t option)> marked{};
};

/// What the person chose in Window::choose().
struct ChooseResult {
	bool closed = false;              ///< Closed without choosing: option and chips say nothing.
	std::size_t option = 0;           ///< The option chosen (an index of ChooseOptions::options).
	std::vector<std::size_t> chips{}; ///< Each chip's choice, in the order of ChooseOptions::chips.
};

/// What the person's pointer and keys do to the app (Window::setTool()), chosen from the Toolbox the window draws
/// itself, the same in every app. Only the person's own input changes it.
enum class Tool : std::uint8_t {
	Use, ///< The app as its author made it: every event goes to it (the default).
	Ask, ///< The part under the pointer goes to the app's assistant as a pick.
	/// Parts are clay: moved anywhere, placed, resized, put away, removed or cut out into a small window of their own
	/// (a portal), by hand (Window::sculpt()).
	Sculpt,
	Lens,  ///< The collection under the pointer is shown another way (choose()).
	Forms, ///< Another form of the app is shown (its "forms"), chosen in a choice (choose()).
	Draw,  ///< The person draws on the app (sketch()): where a box, an arrow or a cross lands is a request's place.
	/// The part under the pointer is styled: translucent over what is behind it, raised by a shadow, or given momentum
	/// when it can be dragged, chosen in a choice (choose()).
	Style
};

/// What the document lets the person do to a part in Window::sculpt(), told by its caller (SculptOptions::traits).
struct SculptTraits {
	std::string name{};    ///< What the halo's bar calls it ("save", "the toolbar"); empty: "this part".
	std::string kind{};    ///< What lays out its parts ("row", "column"): Alt+Shift with an arrow moves among these.
	bool holds = false;    ///< It lays out parts: a drag can drop a part among them, or into it while it is empty.
	bool width = false;    ///< Its width is the document's to write: handles on its left and right edges.
	bool height = false;   ///< Its height is the document's to write: handles on its top and bottom edges.
	bool placed = false;   ///< Its parent places it by offsets: a drag puts it anywhere in its parent.
	bool cuttable = false; ///< It can be cut out into a portal: the bar offers Cut out.
};

/// What Window::sculpt() needs from its caller: which panels are parts the person can sculpt, and what each lets them
/// do. It knows panels, not what built them.
struct SculptOptions {
	/// The part a hit panel is or is inside (it or an ancestor), or nullptr for none; empty: no panel is a part. A
	/// part's siblings are the parts right below its nearest ancestor part, in tree order.
	std::function<Panel*(Panel*)> part{};
	/// What a part lets the person do, asked when the halo lands on it and for the parts a drag passes over; empty:
	/// every part is moved among its siblings, put away and removed, and nothing more.
	std::function<SculptTraits(Panel&)> traits{};
	Color color = Color::hex(0x8b5cf6); ///< The halo and its grip; the siblings' outlines are it at 35%.
};

/// What a gesture in Window::sculpt() does (SculptGesture::action).
enum class SculptAction : std::uint8_t {
	Move,   ///< A part moves to another place among its siblings, or into another part (SculptGesture::into).
	Tuck,   ///< Parts are tucked away (put away).
	Untuck, ///< A tucked part, shown ghosted in its parent's drawer (Panel::isGhosted()), comes back.
	Remove, ///< Parts are removed.
	CutOut, ///< A part is cut out into a portal (SculptGesture::at).
	Place,  ///< A part its parent places by offsets moves to another spot in it (SculptGesture::box).
	Resize  ///< A part's width, height or both change (SculptGesture::box).
};

/// A person's gesture in Window::sculpt(), for its caller to turn into a change.
struct SculptGesture {
	SculptAction action = SculptAction::Move; ///< What it does.
	/// Move, Untuck, CutOut, Place and Resize: the part; Tuck and Remove: the parts, none inside another and none
	/// without a parent part, in tree order. Valid until the callback returns.
	std::vector<Panel*> parts{};
	Panel* before = nullptr; ///< Move: the part it goes before now, or nullptr for after the last.
	Panel* after = nullptr;  ///< Move: the part it goes after now, or nullptr for before the first.
	std::size_t toIndex = 0; ///< Move: its place among the parts it goes among, counted without it.
	/// Move: the part it goes into, when that is not its parent part; before, after and toIndex are then among the
	/// parts right below it. nullptr: among its siblings.
	Panel* into = nullptr;
	/// Place and Resize: its box now, from its parent panel's top-left corner, in window units; rounded to whole
	/// units.
	Rect box{};
	Vec2 room{};         ///< Place and Resize: the size of its parent panel, in window units.
	bool width = false;  ///< Resize: whether its width changes.
	bool height = false; ///< Resize: whether its height changes.
	Vec2 at{};           ///< CutOut: where the portal opens, in window units: its top-left corner.
};

/// A small mark Window::showMark() draws at the top-right corner of a part of the window: a way into a choice.
struct AreaMark {
	Rect area{};         ///< The part of the window, in window coordinates.
	std::string icon{};  ///< Its icon: a glyph's name in the window's fonts (Label::setIcon()); empty for none.
	std::string label{}; ///< What it is called: its accessible name, and its text when it has no icon.
};

/// Why listening ended (Window::showListening()).
enum class ListeningEnd {
	Cancelled,   ///< The person pressed Escape.
	Released,    ///< The mouse press that began it was held to talk, and let go.
	Unfocused,   ///< The window lost the keyboard focus.
	Interrupted, ///< A question took the window (Window::confirm()).
	Closed,      ///< The window was hidden or closed, or made too small for the mark.
};

/// What Window::showListening() shows while the microphone is on, and who hears that the listening ended.
struct ListeningMark {
	std::string text{}; ///< What it says: that the microphone is on, and the way out.
	/// Called at once when the window ends it. After Released, Unfocused and Interrupted the mark stays up until
	/// Window::hideListening(), as the microphone may take a moment to go off: a later Cancelled or Closed, which leave
	/// no time for it, may still follow.
	std::function<void(ListeningEnd why)> ended{};
};

/// How Application::createWindow() opens a window: its border, its layer, its place and its focus. The default is
/// an ordinary window, placed by the OS.
struct WindowOptions {
	bool decorated = true; ///< Whether the OS draws its title bar and border; false opens a borderless window.
	bool floating = false; ///< Whether it stays above other apps' windows (always on top; Window::setFloating()).
	/// Where its top-left corner goes on the desktop, in screen units (Window::setPosition()); none: the OS places it.
	std::optional<Vec2> position{};
	bool focusOnShow = true; ///< Whether showing it gives it the keyboard focus.
};

/// The frame a window draws around a part cut out of an app (Window::setFrame()): a grip bar shown on hover, with
/// the app's icon, the part's name, a pin toggle and Close. The frame is its owner's (a host): no document draws or
/// hides it, and what its buttons do is what the owner says here.
struct FrameOptions {
	std::string icon{};  ///< The app's icon: a glyph's name in the window's fonts (Label::setIcon()); empty for none.
	std::string title{}; ///< The part's name, shown on the grip and read by screen readers.
	bool pinned = true;  ///< Whether the pin toggle shows the window on top (Window::setFloating()).
	std::function<void()> close{};           ///< What Close does; empty: Close isn't shown.
	std::function<void(bool)> pin{};         ///< Hears the pin toggled, with its new state; empty: no toggle.
	std::function<void()> openApplication{}; ///< What "Open the app" does; empty: it isn't shown.
};

/// What a listener of Window::onCloseRequested answers: whether the window closes when the person asks it to.
struct CloseRequest {
	bool keepOpen = false; ///< Set by a listener to keep the window open (its owner then decides what to do).
};

/// A root Panel filling a window: routes input to its panels, keeps the focus, hover and mouse capture, runs
/// timers and deferred tasks, lays the tree out, and draws only when something changed. Created by Application.
///
/// Its logic needs no display. An Application's window is an OS window with an OpenGL context, behind the render
/// module's platform layer and renderer; a headless window (for tests and automation) has neither, and does
/// everything but draw. Sizes are in window units; on HiDPI screens the framebuffer has more pixels. Its timers,
/// tooltip delay and double clicks read its clock(). Main thread only.
class Window : public Loop {
public:
	~Window() override;

	Window(const Window&) = delete;
	Window& operator=(const Window&) = delete;
	Window(Window&&) = delete;
	Window& operator=(Window&&) = delete;

	/* Properties */

	/// The title.
	[[nodiscard]] const std::string& title() const noexcept { return title_; }
	/// Sets the title.
	/// @param title The title.
	void setTitle(std::string title);
	/// The icon, or nullptr (the system's default).
	[[nodiscard]] const std::shared_ptr<const Bitmap>& icon() const noexcept { return icon_; }
	/// Sets the icon: the window's on Windows and X11, the app's Dock icon on macOS (shared by its windows, and
	/// kept after the window closes) unless Application::setIconWindow() named another window; nothing on Wayland, the
	/// web or an embedded window.
	/// @param icon The image, or nullptr for the system's default.
	void setIcon(std::shared_ptr<const Bitmap> icon);

	/// The width, in window units.
	[[nodiscard]] int width() const noexcept { return width_; }
	/// The height, in window units.
	[[nodiscard]] int height() const noexcept { return height_; }
	/// Resizes the window, clamped to the minimum size.
	/// @param width The width.
	/// @param height The height.
	void setSize(int width, int height);
	/// Lays the window out at another size without changing it on screen, for a picture at that size: width(),
	/// height() and onResize say it, as for a resize. Called again with the former size, it puts the layout back.
	/// @param width In window units.
	/// @param height In window units.
	void setLayoutSize(int width, int height);

	/// The minimum width.
	[[nodiscard]] int minWidth() const noexcept { return minWidth_; }
	/// The minimum height.
	[[nodiscard]] int minHeight() const noexcept { return minHeight_; }
	/// Sets the minimum size, growing the window if needed.
	/// @param minWidth The minimum width.
	/// @param minHeight The minimum height.
	void setMinSize(int minWidth, int minHeight);

	/// The clock its timers, tooltip delay and double clicks read, and the animations of what is built into it.
	[[nodiscard]] const Clock& clock() const noexcept override { return *clock_; }

	/// Whether the window is shown.
	[[nodiscard]] bool isVisible() const;
	/// Shows or hides the window.
	/// @param visible true to show it.
	void setVisible(bool visible);

	/// Whether the user asked to close the window, or setShouldClose() did.
	[[nodiscard]] bool shouldClose() const;
	/// Closes the window as its close button does (Application then hides it, and announces it with
	/// Application::onWindowClosed), or takes that back so that setVisible() can show it again (and its next closing is
	/// announced again). A closed window stays
	/// until its Application goes, unless its owner destroys it (Application::destroyWindow()).
	/// @param close true to close it.
	void setShouldClose(bool close);
	/// Shows the window, brings it to the front and gives it the keyboard focus, as clicking it does; a closed
	/// one is opened again. A hidden-windows Application (ApplicationOptions::hiddenWindows) never brings one on
	/// screen; headless, the window only counts as shown.
	void focus();

	/// Whether the window fills a display.
	[[nodiscard]] bool isFullscreen() const;
	/// Makes the window fill the display it is mostly on, at that display's own resolution, or puts it back
	/// where it was. Headless (and embedded, where the host decides) it only remembers the wish. Filling it, the
	/// window shows for a few seconds a hint it draws itself, above everything, that Esc leaves; and Esc always does
	/// (the key is still delivered), so what a screen draws over the whole display never keeps the user in it.
	/// @param fullscreen true to fill it.
	void setFullscreen(bool fullscreen);

	/* Placement (WindowPlacement.cpp): where the window is on the desktop, whether it stays on top, and the frame
	   (Frame.cpp) a host draws around a part cut out of an app */

	/// Where the window's top-left corner is on the desktop, in screen units: as many as window units, so a pointer
	/// moved by some window units moves a window by as many.
	/// @return It; headless, what setPosition() last set; the origin where the system has no global positions
	/// (Wayland, the web, embedded).
	[[nodiscard]] Vec2 position() const;
	/// Moves the window's top-left corner on the desktop; each coordinate is kept a million units from the origin at
	/// most. Headless it only remembers it; where the system has no global positions (Wayland, the web, embedded) it
	/// does nothing.
	/// @param position Where, in screen units; one that isn't a finite number is ignored.
	void setPosition(Vec2 position);
	/// Whether the window stays above other apps' windows (setFloating(), WindowOptions::floating).
	/// @return Whether it does; headless, what setFloating() last set.
	[[nodiscard]] bool isFloating() const;
	/// Keeps the window above other apps' windows, or not; on macOS a window kept on top shows on every Space, but
	/// never over another app's full-screen window. Headless it only remembers it; where the system has no
	/// always-on-top (Wayland, the web, embedded) it does nothing. The frame's pin toggle follows it.
	/// @param floating true to keep it on top.
	void setFloating(bool floating);
	/// The size of the work area of the display the window is mostly on: the display less the system's menu bar, dock
	/// or task bar, in screen units.
	/// @return It; std::nullopt headless and where the system can't tell (the web, embedded).
	[[nodiscard]] std::optional<Vec2> workArea() const;
	/// Draws a frame around the window's content, for a part cut out of an app (FrameOptions), or takes it away. The
	/// frame is a 22-unit bar across the window's top, shown while the pointer is over the window or the window has
	/// the focus, above everything the window draws but the question confirm() asks: the app's icon and the part's
	/// name (a grip: dragging it moves the window, setPosition()), the pin toggle (setFloating(), then
	/// FrameOptions::pin), "Open the app" and Close, each shown only when it has a callback. A press inside the bar
	/// reaches nothing under it. Cmd+W (Ctrl+W) runs Close and Cmd+Shift+O (Ctrl+Shift+O) opens the app, before the
	/// app hears them. Setting a frame sets the window's layer from FrameOptions::pinned.
	/// @param frame The frame; std::nullopt takes it away.
	void setFrame(const std::optional<FrameOptions>& frame);
	/// The frame's bar (setFrame()), for the accessibility tree and tests: a "toolbar" named for the part, holding
	/// the grip ("text"), the pin toggle ("switch", selected while on top) and "button"s.
	/// @return It, or nullptr with no frame.
	[[nodiscard]] Panel* frameBar() const noexcept;

	/* Desktop */

	/// Pixels per window unit on the window's display (2 on most HiDPI screens; 1 when headless).
	[[nodiscard]] float contentScale() const noexcept { return scale_; }
	/// Whether the system shows light or dark windows (Light when headless, or where it can't be read).
	[[nodiscard]] ColorScheme colorScheme() const noexcept { return colorScheme_; }
	/// Whether the system asks for less motion (false when headless, or where it can't be read): animations
	/// should then end at once.
	[[nodiscard]] bool reducedMotion() const noexcept { return reducedMotion_; }
	/// Whether the system asks for less transparency (false when headless, or where it can't be read): a part with a
	/// backdrop then draws its colour alone, opaque, and nothing behind it.
	[[nodiscard]] bool reducedTransparency() const noexcept { return reducedTransparency_; }
	/// Whether caps lock was on at the latest key event (false before the first one).
	[[nodiscard]] bool capsLock() const noexcept { return capsLock_; }

	/// Sets the window's native menu bar (the screen's top on macOS, the window's top on Windows).
	/// @param menus The menus, each with its items; empty removes the bar.
	/// @return Whether the OS shows it: false when headless or where native menus aren't supported, and an app then
	/// draws a menu bar of its own.
	bool setMenuBar(std::vector<MenuItem> menus);
	/// The menus last given to setMenuBar(), shown natively or not.
	[[nodiscard]] const std::vector<MenuItem>& menuBar() const noexcept { return menus_; }
	/// Whether the OS shows the menu bar (see setMenuBar()).
	[[nodiscard]] bool nativeMenuBar() const noexcept { return nativeMenuBar_; }

	/// Shows a file dialog over the window and waits until the user chooses or cancels (the frames stop
	/// meanwhile; the OS keeps the dialog responsive). Call it from input handling, never from a frame or a timer that
	/// repeats: the OS may refuse dialogs no user asked for.
	/// @param dialog What it asks for.
	/// @return The paths chosen (UTF-8, absolute), or none if the user cancelled, it failed, or there are no file
	/// dialogs (headless, Linux built without D-Bus). The handler of setFileDialogHandler() answers first, if set.
	std::vector<std::string> chooseFiles(const FileDialog& dialog);
	/// Answers file dialogs instead of the OS, headless too (tests, automation, an app's own dialog).
	/// @param handler The handler; an empty one gives them back to the OS.
	void setFileDialogHandler(FileDialogHandler handler);
	/// Whether chooseFiles() can show anything: a handler is set, or the OS shows file dialogs.
	[[nodiscard]] bool fileDialogs() const;

	/// Asks the person a question the window draws itself, above everything a screen draws, overlays, the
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
	/// Takes a question away unanswered: its callback never runs.
	/// @param id From confirm(); an unknown or answered one is ignored.
	void dismissConfirmation(std::uint64_t id);
	/// The question shown, as the panel that holds it (its buttons have the role "button" and their text as
	/// their name), or nullptr: what automation finds and clicks, as a person does.
	[[nodiscard]] Panel* confirmation() const noexcept;

	/// Asks the person to point at one of the window's panels, in a mode the window owns: the panel offered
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
	/// Asks the person to point at one or more panels, as pick() does, but Shift with a click, Enter or Space adds
	/// the panel offered and the pick goes on: each panel added stays outlined, and adding one again takes it off. A
	/// plain click, Enter or Space ends it with the panels added and the one offered last.
	/// @param options What it offers and shows.
	/// @param done Gets the panels picked, in the order they were added (none if the person cancelled), as pick()'s
	/// callback is called; a panel destroyed before then is left out.
	/// @return An id for cancelPick(), or 0 if one is running or a question is shown (this one doesn't start).
	std::uint64_t pickMany(PickOptions options, std::function<void(std::vector<Panel*> picked)> done);
	/// Ends a pick without calling its callback: its caller cancelled it.
	/// @param id From pick(); an unknown or ended one is ignored.
	void cancelPick(std::uint64_t id);
	/// Whether a pick is running (pick()).
	[[nodiscard]] bool picking() const noexcept { return picking_ != nullptr; }
	/// Shows or hides what a pick draws (the outline, the caption and the hint), what a choice draws (choose())
	/// and the marks (showMark(), showListening()), from now on; they are hidden while a picture of the window is drawn
	/// for someone else, say. The pick or the choice goes on either way; a hidden mark can't be clicked.
	/// @param visible true (the default) to draw them.
	void setPickLayerVisible(bool visible);

	/// Asks the person to draw on the window, in a mode the window owns, as pick() does: boxes, ellipses, arrows,
	/// crosses, lines and ink, recognised on the device as they are drawn (recognise()), and places marked with the
	/// keys. Meanwhile the screen hears no input, as with pick(); the wheel still scrolls. Enter (or the hint's Done)
	/// ends it with what was drawn; Escape, a right click, Enter with nothing drawn, the window closing, a question
	/// confirm() asks and another tool (setTool()) cancel it; Backspace undoes the last stroke or place. At most
	/// maxSketchStrokes strokes of maxStrokePoints points each are drawn; the hint says when no more fit. Tab and
	/// Shift+Tab walk the containers (SketchOptions::container), the arrow keys along one move its place, and Enter
	/// marks it (MarkShape::Place). Each mark's preview is asked once.
	/// @param options What it shows and where a place lands.
	/// @param done Gets the drawing, or nullopt if the person cancelled; once, after the event that ended it is
	/// delivered (defer()), and never after endSketch().
	/// @return An id for endSketch() (counted with pick()'s), or 0 if a pick, a drawing, a choice, sculpting or a
	/// question is shown (this one doesn't start).
	std::uint64_t sketch(SketchOptions options, std::function<void(std::optional<Sketch> drawn)> done);
	/// Ends a drawing without calling its callback: its caller cancelled it. One that ended, its callback still to run,
	/// gets none either.
	/// @param id From sketch(); an unknown or ended one is ignored.
	void endSketch(std::uint64_t id);
	/// Whether a drawing is under way (sketch()).
	[[nodiscard]] bool sketching() const noexcept { return sketching_ != nullptr; }
	/// What a drawing draws (its ink, its tidy shapes, its previews, the hint and Done), or nullptr when none is under
	/// way: for tests and automation.
	[[nodiscard]] const Panel* sketchLayer() const noexcept;
	/// Shows a drawing's ink over the window, above the tree and under the pick layer: what an assistant's card
	/// shows the person while its request runs. It is drawn at 40% and never hit, with or without a drawing under
	/// way, and stays shown while the pick layer is hidden (setPickLayerVisible()): hide it around a picture that must
	/// not show it. Another call replaces it.
	/// @param svgPath The ink, as SVG path data in window units (inkPath()); empty, or data that doesn't parse, shows
	/// none.
	/// @param color Its colour.
	void showInk(std::string_view svgPath, Color color);
	/// Hides the ink showInk() shows; nothing if none is shown.
	void hideInk();
	/// The ink showInk() shows, as it was given, so a picture can hide it and show it again after.
	/// @return Its SVG path data; empty if none is shown.
	[[nodiscard]] const std::string& shownInk() const noexcept { return shownInkPath_; }
	/// The colour of the ink showInk() shows.
	/// @return It; meaningless if none is shown.
	[[nodiscard]] Color shownInkColor() const noexcept { return shownInkColor_; }

	/// Offers the person options by a part of the window, with choices under them, in a mode the window owns, as
	/// pick() does: the person chooses or closes it.
	///
	/// The part is highlighted, and a strip under it (above it where there is no room) shows the options, the one
	/// chosen marked, the chips ("label: choice ▾") and the caption (the marked option's note instead, if it has one),
	/// above everything a screen draws but the question confirm() asks. Meanwhile the screen hears no input, as while
	/// picking, and the hover stays as it was. Left and Right move between the options (on a chip, they cycle its
	/// choices), Mod+Alt with an arrow moves between the options wherever the keys are (ChooseOptions::marked hears
	/// each move), Tab and Shift+Tab move between the options and the chips, Space or Enter on a chip cycles its
	/// choices, Enter on the options chooses and Escape closes: those two act when let go, if pressed while the strip
	/// is open. A click on an option chooses it, a click on a chip cycles it, and a click outside the strip closes it,
	/// each when the click ends where it began. Only the person's own press chooses or closes it (routingOwnPress()).
	/// The options and chips are in the strip's accessibility tree (chooser()): a "listbox" of "option"s, the chosen
	/// one selected, and a "combobox" per chip. A question confirm() asks closes it; closing, hiding or destroying the
	/// window ends it without calling @p done.
	/// @param options What it offers, and where; there must be an option.
	/// @param done Gets what was chosen, or closed; once, after the event that ended it is delivered (defer()), never
	/// after cancelChoose(). If it can't open, it gets closed at once.
	/// @return An id for cancelChoose(), or 0 if it didn't open: no option, or a choice, a pick or a question is on.
	std::uint64_t choose(ChooseOptions options, std::function<void(ChooseResult result)> done);
	/// Ends a choice without calling its callback: its caller cancelled it.
	/// @param id From choose(); an unknown or ended one is ignored.
	void cancelChoose(std::uint64_t id);
	/// Whether a choice is open (choose()).
	[[nodiscard]] bool choosing() const noexcept { return choosing_ != nullptr; }
	/// The choice open, as the panel that holds what it draws (its strip has the role "toolbar"), or nullptr: what
	/// automation and tests find and click, as a person does.
	[[nodiscard]] Panel* chooser() const noexcept;
	/// Shows a small mark at the top-right corner of a part of the window, above everything a screen draws, in
	/// place of the one shown. It is never hit: the pointer still hovers what is under it. The person's own click on
	/// it (routingOwnPress()), begun and ended on it, reaches no panel and calls @p clicked. It is not drawn while a
	/// choice is open.
	/// @param mark Where it goes, and what it shows.
	/// @param clicked Called on each click, after the event is delivered (defer()).
	/// @return An id for hideMark().
	std::uint64_t showMark(AreaMark mark, std::function<void()> clicked);
	/// Takes the mark away.
	/// @param id From showMark(); an unknown one, or one another mark replaced, is ignored.
	void hideMark(std::uint64_t id);
	/// The mark shown (showMark()), or nullptr.
	[[nodiscard]] Panel* areaMark() const noexcept;

	/// Says that the microphone is on, with a mark the window draws itself at its top centre, above everything a screen
	/// draws but the question confirm() asks: nothing a screen draws can cover it, change it or take it away. In a
	/// window too narrow for the text it is the red dot alone. The app goes on hearing its input meanwhile, except the
	/// Escape that ends it.
	///
	/// The window ends it, telling ListeningMark::ended, on Escape (the person's own, routingOwnPress()), when it loses
	/// the keyboard focus once the microphone is on, when a question is asked, and when it is hidden or closed. A mouse
	/// press under way when it starts, held half a second or more, is held to talk: letting it go ends it. The caller
	/// turns the microphone off at once, whatever the reason, and calls hideListening() when it is off: before
	/// ListeningMark::ended returns for Cancelled and Closed, after which the window takes the mark away itself.
	/// @param mark What it says, and who hears its end.
	/// @return An id for listeningLive() and hideListening(), or 0 if one is shown, a question is shown or the window
	/// isn't on screen (one an Application opened hidden never is) or is too small for the mark: the microphone stays
	/// off then.
	std::uint64_t showListening(ListeningMark mark);
	/// Notes that the microphone is on: from now on, losing the focus ends the listening (before, the system may be
	/// asking the person, which takes the focus). If the window doesn't have it now, it has 3 seconds to come back.
	/// @param id From showListening(); an unknown or ended one is ignored.
	void listeningLive(std::uint64_t id);
	/// Takes the mark away, the microphone being off; ListeningMark::ended isn't called.
	/// @param id From showListening(); an unknown or ended one is ignored.
	void hideListening(std::uint64_t id);
	/// Whether the mark is up (showListening()).
	/// @return true if it is.
	[[nodiscard]] bool listening() const noexcept { return listening_ != nullptr; }

	/* The Toolbox: what the person's own pointer and keys do to the app (Tool), a strip the window draws itself */

	/// Chooses what the person's pointer and keys do; onToolChanged hears a change, at once. With Tool::Use every event
	/// goes to the app as before. With any other, the app hears none of the person's pointer, keys, characters or
	/// drops: its hover ends, a drag under way ends, and the pointer and keys go to onToolMouseMove, onToolMouseButton
	/// and onToolKey instead (the wheel still scrolls, unheard). Tool::Ask, Tool::Lens and Tool::Style point at one
	/// part through a pick (pick()), and Tool::Draw at places through a drawing (sketch()), that a listener of
	/// onToolChanged starts: if none starts, or once it ends, the tool is Tool::Use again. Tool::Forms points at
	/// nothing: a listener of onToolChanged opens its choice (choose()), and the tool is Tool::Use again at once, as it
	/// is once a pointing tool's pick ends. The person chooses one with the keys (Mod+T, then Mod and V, A, S, L, F, D
	/// or P, Mod being Cmd on macOS and Ctrl elsewhere; Escape for Use, once a drag or a stroke under way is dropped)
	/// or the pointer on the strip (setToolboxOpen()). A tool not offered (setToolOffered()) is ignored.
	/// @param tool The tool.
	void setTool(Tool tool);
	/// What the person's pointer and keys do now (setTool()).
	/// @return The tool; Tool::Use until one is chosen.
	[[nodiscard]] Tool tool() const noexcept { return tool_; }
	/// Offers a tool on the strip, or not: a host hides one it can't serve (Tool::Ask for an app with no assistant).
	/// Every tool but Tool::Forms, Tool::Draw and Tool::Style is offered until told otherwise (a host offers Forms
	/// to an app that has forms, Draw to an app whose assistant takes drawings, and Style where it styles parts), and
	/// Tool::Use always is. Hiding the tool on returns to Tool::Use.
	/// @param tool The tool.
	/// @param offered Whether the strip shows it and its key chooses it.
	void setToolOffered(Tool tool, bool offered);
	/// Whether a tool is offered (setToolOffered()).
	/// @param tool The tool.
	/// @return true if the strip shows it.
	[[nodiscard]] bool toolOffered(Tool tool) const noexcept;
	/// Opens or closes the Toolbox: a strip at the bottom of the window, above everything a screen draws but a
	/// question, holding a button per tool offered, with its chord ("⌘L" on macOS, "Ctrl+L" elsewhere), the tool on
	/// marked. Mod is Cmd on macOS and Ctrl elsewhere. The person opens and closes it with Mod+T, when no binding of
	/// the app takes it and no text field has the keys, or Mod+Shift+T always; while it is open Mod and V, A, S, L,
	/// F, D or P choose a tool, even while a text field has the keys (no tool is on C: Mod+C copies), and Mod+/ shows
	/// or hides a line of every chord above it. A bare letter never does anything to it. Escape returns to Tool::Use,
	/// or with Use on closes it. Closed by default; onToolboxToggled hears it open and close. The pointer over a tool's
	/// button shows a card with its name, its chord and what it does. While a tool other than Tool::Use is on, a 6 px
	/// dot marks the window's bottom-right corner, and "⌘T: tools" ("Ctrl+T: tools") shows when the pointer is over
	/// it; a click on it opens or closes the strip.
	/// @param open Whether the strip shows.
	void setToolboxOpen(bool open);
	/// Whether the strip shows (setToolboxOpen()).
	/// @return true if it does.
	[[nodiscard]] bool toolboxOpen() const noexcept;
	/// The strip (setToolboxOpen()), for the accessibility tree and tests: a "toolbar" of "radio" buttons, the tool
	/// on selected.
	/// @return It, or nullptr while it is closed.
	[[nodiscard]] Panel* toolbox() const noexcept;
	/// The corner mark (setToolboxOpen()).
	/// @return It, or nullptr while the tool is Tool::Use and no note (setToolNote()) or taken chord shows it.
	[[nodiscard]] Panel* toolMark() const noexcept;
	/// Puts the strip where the person left it (a host restores it): 0 to 1 across the room the window leaves it on
	/// each axis, so it keeps its corner as the window resizes. The person drags the strip by any part of it (a press
	/// that moves more than 4 px chooses no tool); onToolboxMoved hears where it ends.
	/// @param place Where; none (or a coordinate that isn't finite): the bottom's middle, the default.
	void setToolboxPlace(std::optional<Vec2> place);
	/// Where the strip is put (setToolboxPlace()).
	/// @return It; none: the default.
	[[nodiscard]] std::optional<Vec2> toolboxPlace() const noexcept;
	/// Gives the corner mark a note to show with Tool::Use on (a host names the form it pinned): the mark shows, and
	/// its hint reads the note, then the Toolbox's chord. The mark also shows, with no note, once the app took Mod+T,
	/// its hint naming Mod+Shift+T, and a click on it opens the strip.
	/// @param note The note; empty: none.
	void setToolNote(std::string note);

	/// Lets the person sculpt the window's parts, in a mode the window owns (the Toolbox's Sculpt), until endSculpt().
	///
	/// The part under the pointer gets a halo: its box outlined, a grip on the side it moves along, its siblings
	/// faintly outlined, and above it a bar with its name and Put away (Bring back on a tucked part), Remove and, when
	/// it can be cut out (SculptTraits::cuttable), Cut out; a press on a button is that gesture. Dragging the part
	/// shows where it lands among the parts of any part under the pointer that lays out parts (SculptTraits::holds),
	/// its own parent among them: a drop line, or the target lit when it is empty; the release there is a move, and
	/// one past the window's edge cuts it out there. A part its parent places by offsets (SculptTraits::placed) is
	/// dragged to any spot instead, snapping to its parent's edges and centre and to its siblings' edges within 6
	/// units (Shift: no snap); the release is a placement. Handles on the edges whose size the document writes
	/// (SculptTraits::width, SculptTraits::height) resize it, a corner with Shift keeping the ratio; the release is a
	/// resize. Shift+drag is the eraser: the parts it paints over are tinted, and the release tucks them.
	///
	/// With the keyboard, the halo starts on the focused part; Tab and Shift+Tab move it through the parts, Alt with an
	/// arrow moves its part one place (Left or Up earlier, Right or Down later), Alt+Shift with an arrow moves it into
	/// the earlier or later part of the same kind (SculptTraits::kind), Delete or Backspace removes it, Shift with
	/// either tucks it, and Mod+Enter cuts it out (Mod being Cmd on macOS and Ctrl elsewhere). A click, Delete or
	/// Backspace on a tucked part (ghosted in its parent's open drawer) brings it back. A part without a parent part
	/// (the top one) is outlined but neither moved, tucked, removed nor cut out. A gesture that would change nothing
	/// (a drop at its own place, Alt with an arrow at the end of its row) shows a note saying so instead. Escape,
	/// which otherwise returns to Tool::Use, first drops a drag, a placement, a resize or a stroke under way.
	///
	/// Meanwhile the screen hears no input, as while picking: no panel gets a move, a button, a key, a character or a
	/// drop, the focus, hover and capture stay as they were, and none of the window's signals fire but onResize and
	/// onDisplay. A wheel still scrolls, without scroll handlers. Only the person's own input makes a gesture
	/// (routingOwnPress()). A pick or a choice takes the input while it runs, and a question confirm() asks takes it
	/// while shown. Closing or destroying the window ends it.
	/// @param options Which panels are parts.
	/// @param gestured Gets each gesture, after the event that made it is delivered (defer()); never after
	/// endSculpt(). A gesture whose parts were all destroyed before then is dropped.
	/// @return An id for endSculpt(), or 0 if one is on already (this one doesn't start).
	std::uint64_t sculpt(SculptOptions options, std::function<void(const SculptGesture&)> gestured);
	/// Ends sculpting: the halo goes, and gestures not yet given are dropped.
	/// @param id From sculpt(); an unknown or ended one is ignored.
	void endSculpt(std::uint64_t id);
	/// Whether sculpting is on (sculpt()).
	[[nodiscard]] bool sculpting() const noexcept { return sculpting_ != nullptr; }
	/// The part the halo is on, or nullptr: what the keyboard's gestures act on.
	[[nodiscard]] Panel* sculptedPart() const noexcept;
	/// What sculpting draws (the halo, its grip, its bar and handles, the siblings' outlines, the drop line, the lit
	/// target, the guides, the eraser's tint and the note), or nullptr when it is off: for tests and automation.
	[[nodiscard]] const Panel* sculptLayer() const noexcept;
	/// What sculpting draws, to act on: automation presses the bar's buttons and drags the handles by their roles.
	/// @return The layer, or nullptr when sculpting is off.
	[[nodiscard]] Panel* sculptLayer() noexcept;
	/// Shows a short note to the person at the bottom of the window while sculpting (why a gesture was refused, say),
	/// in place of the one shown, for noteMs; a polite live region. Ignored when sculpting is off.
	/// @param text The note; empty hides it.
	void noteSculpt(std::string text);
	/// How long a note noteSculpt() shows stays, in milliseconds.
	static constexpr double sculptNoteMs = 4000.0;

	/* Content */

	/// The root panel, which always fills the window.
	[[nodiscard]] Panel& root() noexcept { return root_; }

	/// Shows one panel of the tree alone: it fills the window, whatever its place and size in the tree, and only it is
	/// drawn, hit and read by a screen reader, with the overlays (menus, dialogs) the tree has open. The tree stays as
	/// it is, so showing it whole again brings everything back. A focused panel outside it loses the focus. When the
	/// panel goes, so does its being alone: the window shows the whole tree.
	/// @param panel The panel, in this window's tree; nullptr, or the root, for the whole tree.
	void showAlone(Panel* panel);
	/// The panel shown alone.
	/// @return It, or nullptr while the whole tree is shown.
	[[nodiscard]] Panel* alone() const noexcept { return alonePath_.empty() ? nullptr : alonePath_.back(); }

	/// Creates a child of the root panel.
	/// @tparam T Panel or a subclass.
	/// @param args Forwarded to T's constructor.
	/// @return The child.
	template <std::derived_from<Panel> T = Panel, typename... Args> T& add(Args&&... args) {
		return root_.add<T>(std::forward<Args>(args)...);
	}

	/// The panel receiving the keyboard, or nullptr.
	[[nodiscard]] Panel* focusedPanel() const noexcept { return focused_; }
	/// Moves the keyboard focus (a left click also does).
	/// @param panel The panel, or nullptr.
	void setFocus(Panel* panel);
	/// Whether the focus is visible: the keyboard moved it to the focused panel, rather than a click or the
	/// app (like CSS :focus-visible).
	[[nodiscard]] bool focusVisible() const noexcept { return focused_ && focusVisible_; }
	/// Draws a ring around the focused panel, above everything, while the focus is visible (focusVisible()).
	/// It follows the panel's corners and isn't hit: clicks reach what is under it.
	/// @param ring The ring, or std::nullopt (the default) for none.
	void setFocusRing(std::optional<FocusRing> ring);
	/// The ring setFocusRing() gave, or std::nullopt.
	[[nodiscard]] const std::optional<FocusRing>& focusRing() const noexcept { return focusRing_; }

	/// Finds the panel at a point, laying out first if needed.
	/// @param point In window units.
	/// @return The deepest shown panel there, or nullptr outside the window.
	[[nodiscard]] Panel* panelAt(Vec2 point);

	/// Sets the font of labels that don't have their own.
	/// @param font The font.
	void setDefaultFont(std::shared_ptr<const Font> font);
	/// The font of labels that don't have their own, or nullptr.
	[[nodiscard]] const Font* defaultFont() const noexcept { return defaultFont_.get(); }

	/// The system clipboard's text, as UTF-8 (a headless window keeps a clipboard of its own): at most its first
	/// 64 MiB, cut where a character starts.
	[[nodiscard]] std::string clipboardText() const;
	/// Sets the system clipboard's text (a headless window keeps a clipboard of its own).
	/// @param utf8 UTF-8 text.
	void setClipboardText(const std::string& utf8);
	/// The system clipboard's image, decoded (a headless window keeps a clipboard of its own), where the OS
	/// hands one over (macOS; elsewhere none yet): at most a 64 MiB PNG and 4,096 by 4,096 pixels.
	/// @return The image, or nullptr if the clipboard holds none (or none this OS gives).
	[[nodiscard]] std::shared_ptr<const Bitmap> clipboardImage() const;
	/// Puts an image on the system clipboard (a headless window keeps a clipboard of its own), where the OS
	/// takes one (macOS).
	/// @param image The image.
	/// @return Whether it is there now.
	bool setClipboardImage(const std::shared_ptr<const Bitmap>& image);

	/// The panel under the pointer, or nullptr. It and its ancestors count as hovered.
	[[nodiscard]] Panel* hoveredPanel() const noexcept { return hovered_; }
	/// The last pointer position, in window units.
	[[nodiscard]] Vec2 pointer() const noexcept { return cursor_; }
	/// The panel holding the mouse during a drag (from button press to release), or nullptr.
	[[nodiscard]] Panel* mouseGrabber() const noexcept { return grabbed_; }
	/// Whether the pointer is near a panel's scroll bar, or holds it: the bar is then drawn wider.
	/// @param panel The panel.
	/// @param axis The bar's axis.
	/// @return true if so.
	[[nodiscard]] bool isScrollBarActive(const Panel& panel, ScrollBar::Axis axis) const noexcept;
	/// Whether a panel's scroll bars show: always for a mouse, and for a finger, which scrolls the content itself, only
	/// while it does and a moment after.
	/// @param panel The panel.
	/// @return true if so.
	[[nodiscard]] bool showsScrollBars(const Panel& panel) const noexcept;

	/* Signals, fired after the focused or hovered panel handled the event */

	Signal<const KeyEvent&> onKey;                 ///< Every key event.
	Signal<const CharEvent&> onChar;               ///< Every typed character.
	Signal<const MouseMoveEvent&> onMouseMove;     ///< Every pointer move.
	Signal<const MouseButtonEvent&> onMouseButton; ///< Every button press or release.
	Signal<const ScrollEvent&> onScroll;           ///< Every scroll.
	Signal<const CursorEnterEvent&> onCursorEnter; ///< The pointer entered or left.
	Signal<const ResizeEvent&> onResize;           ///< The window was resized.
	Signal<const DropEvent&> onDrop;               ///< Files were dropped from the OS.
	Signal<Tool> onToolChanged;                    ///< The tool changed (setTool()), with the new one.
	Signal<bool> onToolboxToggled;                 ///< The strip opened (true) or closed (setToolboxOpen()).
	Signal<Vec2> onToolboxMoved;       ///< The person dragged the strip, with where it ended (setToolboxPlace()).
	Signal<const KeyEvent&> onToolKey; ///< A key the app doesn't hear, with a tool other than Use on.
	Signal<const MouseMoveEvent&> onToolMouseMove;     ///< A pointer move the app doesn't hear, with a tool on.
	Signal<const MouseButtonEvent&> onToolMouseButton; ///< A button the app doesn't hear, with a tool on.
	Signal<const DisplayEvent&>
	    onDisplay; ///< The display's scale, the system's colour scheme or its motion setting changed.
	/// The person asked to close the window (its close button, or the system's shortcut): a listener that sets
	/// CloseRequest::keepOpen keeps it open, and its owner decides what follows (hiding it, say). With no listener
	/// that does, the window closes (shouldClose()). Raised by routeCloseRequest(); a frame's Close runs
	/// FrameOptions::close instead.
	Signal<CloseRequest&> onCloseRequested;

	/* Input routing: keyboard to the focused panel; mouse to the panel under the pointer, or to the panel that
	   received the button press until it is released (mouse capture, so drags work outside the panel). Deferred
	   tasks run once the outermost event is delivered. The OS callbacks call these; tests and automation can too. */

	/// Delivers a key event to the focused panel, then onKey.
	/// @param event The event.
	void routeKey(const KeyEvent& event);
	/// Delivers a typed character to the focused panel, then onChar.
	/// @param event The event; one that is no Unicode character (a surrogate, or past U+10FFFF) is dropped.
	void routeChar(const CharEvent& event);
	/// Delivers text the person pasted where only the platform sees it, such as a browser's page: a press of the paste
	/// shortcut, during which the clipboard holds that text. The panel with the focus takes it whole, by its own rules
	/// and as one step of its undo.
	/// @param utf8 The text; none does nothing.
	void routePaste(std::string utf8);
	/// Updates the hovered panel and delivers the move to the grabbing or hovered panel, then onMouseMove.
	/// @param position The pointer position.
	void routeMouseMove(Vec2 position);
	/// Delivers a button event; a press focuses (left button) and captures, a release ends the capture.
	/// @param event The event.
	void routeMouseButton(const MouseButtonEvent& event);
	/// Delivers a scroll to the panel under the pointer, then onScroll.
	/// @param event The event; one whose offset or position isn't a finite number is dropped.
	void routeScroll(const ScrollEvent& event);
	/// Clears the hovered panel when the pointer leaves, then onCursorEnter. The frame (setFrame()) shows while the
	/// pointer is in.
	/// @param entered true if the pointer entered.
	void routeCursorEnter(bool entered);
	/// Asks the window to close, as the person does with its close button or the system's shortcut: onCloseRequested,
	/// and unless a listener keeps it open, the window closes (setShouldClose()).
	/// @return Whether it closes.
	bool routeCloseRequest();
	/// Delivers files dropped from the OS: the pointer moves where they were dropped, then onDrop. Paths that
	/// aren't valid UTF-8, hold a NUL or are longer than 32 KiB are left out, and so is every path after the 4096th;
	/// a drop that loses all its paths isn't delivered.
	/// @param event The event.
	void routeDrop(const DropEvent& event);
	/// Takes the keyboard focus of the whole window, given or lost: the frame (setFrame()) shows with it, and the
	/// microphone goes off without it (showListening()).
	/// @param focused true if the window has it now.
	void routeFocus(bool focused);
	/// Takes a new display scale, colour scheme or motion setting: a new scale draws everything again. Then
	/// onDisplay, if one changed.
	/// @param event The scale, scheme and motion setting now.
	void routeDisplay(const DisplayEvent& event);
	/// Takes what a finger did, and does what the gesture it makes means through the routes above, as the person's own
	/// press (routingOwnPress()): a tap clicks; a finger that moves scrolls what is under it, or drags what says a
	/// finger drags it (Panel::touchDrag()); one that rests is a right click, or takes hold of what is dragged after a
	/// rest; two pinch (Panel::pinchContent()). A scroll goes on once the finger is lifted, until the next touch. A tap
	/// that hits nothing pressable goes to the nearest thing that is within touchReach. No hover is left once the
	/// fingers are lifted, and a finger taken away undoes its press without a click.
	/// @param point What it did; one whose position or time isn't finite is dropped. Its times only need to count from
	/// the same moment as each other's.
	void routeTouch(const TouchPoint& point);
	/// Whether the release being delivered ends a press that was taken back (a finger the system took away, or that
	/// turned out to be one of two): what acts on a release, or keeps what a drag did, undoes it instead.
	/// @return true while such a release is delivered.
	[[nodiscard]] bool cancellingPress() const noexcept { return cancellingPress_; }

	/* The device: what kind it is, the pointer used, and what of the window it covers */

	/// The pointer used last: a finger (routeTouch()), or the mouse, which it is at first.
	[[nodiscard]] InputDevice pointerDevice() const noexcept { return pointerDevice_; }
	/// Says which pointer the person uses, until another one is: the platform does as the program starts on a device
	/// with a touch screen, and tests do.
	/// @param device The pointer.
	void setPointerDevice(InputDevice device);
	/// The kind of device the window is shown on; Desktop unless the platform says otherwise.
	[[nodiscard]] DeviceKind device() const noexcept { return device_; }
	/// Says which kind of device the window is shown on: the platform does, and tests do.
	/// @param device The kind.
	void setDevice(DeviceKind device);
	/// Whether the person sees the window in a page of a browser, where there are no other programs, folders of the
	/// computer or windows: true in a browser build, and where the host says so.
	[[nodiscard]] bool inBrowser() const noexcept { return inBrowser_; }
	/// Says whether the person sees the window in a page of a browser: a server that runs the app for a page does, and
	/// tests do.
	/// @param browser Whether they do.
	void setInBrowser(bool browser);
	/// What the device covers of the window's edges; zeros unless the platform says otherwise.
	[[nodiscard]] const SafeArea& safeArea() const noexcept { return safeArea_; }
	/// Says what the device covers of the window's edges: the platform does, as an on-screen keyboard shows and hides,
	/// and tests do. While a keyboard shows for the panel with the focus, where its text goes scrolls into the part
	/// left, and the content moves up for what no scroll can do.
	/// @param area How far from each edge, in window units; what isn't a finite number, or is negative, counts as 0.
	void setSafeArea(const SafeArea& area);
	Signal<> onDevice; ///< pointerDevice(), device() or safeArea() changed.
	/// What the on-screen keyboard shown takes, or TextEntry::None. One shows when a touch leaves the focus on a panel
	/// that takes text (Panel::textEntry()), at once or in what it opened, and hides when the focus leaves it.
	[[nodiscard]] TextEntry onScreenKeyboard() const noexcept { return keyboard_; }
	/// Says that the person hid the on-screen keyboard: the focus stays, and the next tap shows it again.
	void onScreenKeyboardHidden();
	/// Whether an input event is being delivered: what runs now runs because of the user's input, not a timer
	/// or a deferred task. A key pressKey() presses for a screen is no input of the user's.
	/// @return true while one of the route methods runs.
	[[nodiscard]] bool routingInput() const noexcept { return routing_ > pressedForScreen_; }
	/// Whether the user's press is being delivered: a key, a typed character, a mouse button or a menu choice
	/// (routeKey(), routeChar(), routeMouseButton(), runChosen()); not a move, a scroll, or a key pressKey() presses.
	/// What only the user starts, such as filling the display, asks this.
	/// @return true while one of them runs.
	[[nodiscard]] bool routingPress() const noexcept { return pressing_ > 0; }
	/// Whether the user's press is being delivered and nothing presses for the screen meanwhile: the press came
	/// from outside the window, and no binding of it is pressing another (pressKey()). What only the person may start
	/// or make, whichever handler a key has, asks this.
	/// @return true while routingPress() is, outside pressKey().
	[[nodiscard]] bool routingOwnPress() const noexcept { return pressing_ > 0 && pressedForScreen_ == 0; }
	/// Whether the hint that Esc leaves full screen is shown (setFullscreen()), drawn above everything.
	/// @return true for the few seconds after the window starts filling the display.
	[[nodiscard]] bool showsFullscreenHint() const noexcept { return fullscreenHintShown_; }
	/// Takes the key being delivered: a binding ran for it, so the focused panel doesn't act on it as well (a
	/// text field neither moves nor edits) and the character it types is dropped. It lasts until that character, the
	/// key's release or the next key.
	void takeKey() noexcept;
	/// Whether the key being delivered was taken (see takeKey()).
	/// @return true from takeKey() until the key's character, its release or the next key.
	[[nodiscard]] bool keyTaken() const noexcept { return keyTaken_; }
	/// Presses a key on one panel, as if it were focused: its press, the character it types (when typed is one
	/// and the panel didn't take the key) and its release. Only the panel hears it: not onKey or onChar of the window,
	/// and the focus doesn't move. What a binding took of the key being delivered now stays taken after it.
	/// @param target The panel; it types nothing once the press has hidden it.
	/// @param press The key and its modifiers; its action is ignored.
	/// @param typed The character the key types, or 0 for none (one below U+0020 is none).
	void pressKey(Panel& target, const KeyEvent& press, char32_t typed);

	/* Rendering */

	/// Marks the whole layout and frame as out of date: the next pass lays out every panel again and measures
	/// every size again, and the next frame records and draws every panel again, as for something all panels read (the
	/// default font). A change to one panel needs only that panel's own invalidate(). Changes made by the layout pass
	/// itself don't count.
	void invalidate() noexcept {
		if(layingOut_) return;
		layoutDirty_ = redrawDirty_ = layoutAll_ = damageAll_ = true;
		++measureGeneration_;
		++paintGeneration_;
	}

	/// Sets whether the locale is written right to left, which panels set to WritingDirection::Locale follow.
	/// @param rightToLeft Whether it is (Arabic, Hebrew).
	void setLocaleRightToLeft(bool rightToLeft) noexcept {
		if(rightToLeft == localeRightToLeft_) return;
		localeRightToLeft_ = rightToLeft;
		invalidate();
	}
	/// Whether the locale is written right to left.
	[[nodiscard]] bool localeRightToLeft() const noexcept { return localeRightToLeft_; }

	/// Runs a task once the current event has been fully delivered (or before the next frame).
	///
	/// Lets event handlers rebuild parts of the UI, even the panel whose handler is running.
	/// @param task The work to run; it may defer more.
	void defer(std::function<void()> task) override;
	/// Runs the deferred tasks now, and those they defer, as the end of an event does: for example before something
	/// replaces what the window shows, so that the tasks run on what deferred them.
	void runDeferredTasks() { runDeferred(); }

	/// Runs a task later, on the main thread (inside Application::run).
	/// @param delayMs Milliseconds from now.
	/// @param task The work to run; it may set more timers.
	/// @return An id for cancelTimer().
	std::uint64_t setTimer(double delayMs, std::function<void()> task) override;
	/// Cancels a timer that hasn't run yet, even one due in the frame whose timers are running.
	/// @param id From setTimer(); unknown ids are ignored.
	void cancelTimer(std::uint64_t id) override;
	/// How long until the next timer is due.
	/// @return Seconds (0 if one is due now), or std::nullopt if none is set.
	[[nodiscard]] std::optional<double> secondsToNextTimer() const;

	/// Runs due timers and deferred tasks, then lays out, draws and presents a frame if something changed. A
	/// headless window lays out instead of drawing.
	void render();

	/// Draws the current frame and saves it without presenting it.
	/// @param path Binary PPM file to write, at framebuffer resolution.
	/// @return false if it couldn't be written, or the window is headless.
	bool saveScreenshot(const std::filesystem::path& path);
	/// Draws the current frame offscreen, at a fixed scale whatever the display, and saves it (for tests). The
	/// picture is lround(width * scale) by lround(height * scale) pixels.
	/// @param path Binary PPM file to write.
	/// @param scale Pixels per window unit: 2 looks like a Retina display, 1.25 like a display set to 125% (text is
	/// rasterised at the scale rounded to a quarter, so quarters match it exactly).
	/// @param presented true for the frame as shown now, a morph in flight included (the automation runner's
	/// scenarios with `"morph": true`); false for the settled app, which pictures for agents and tools show.
	/// @return false if it couldn't be written, the window is headless, or the scale isn't finite and above 0.
	bool saveScreenshot(const std::filesystem::path& path, float scale, bool presented = false);

	/// Draws one panel and its subtree into an image of its own, as a frame from scratch would (nothing retained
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

	/// The GLFW window, or nullptr for a headless window.
	[[nodiscard]] GLFWwindow* nativeHandle() const noexcept;

	/* Morph */

	/// The window's Morph controller: changes to its tree animate by themselves while it is on.
	[[nodiscard]] Morph& morph() noexcept { return morph_; }
	/// The window's Morph controller, to read.
	[[nodiscard]] const Morph& morph() const noexcept { return morph_; }

	/* Momentum */

	/// The window's carry: a part with momentum that a drag carries trails the pointer, and lands where a flick
	/// reaches.
	[[nodiscard]] Carry& carry() noexcept { return carry_; }
	/// The window's carry, to read.
	[[nodiscard]] const Carry& carry() const noexcept { return carry_; }

	/* Inspection */

	/// What the last frame cost: how long it took and how many draw calls it made.
	[[nodiscard]] const FrameStatistics& frameStatistics() const noexcept { return statistics_; }

	/// Sets a layer drawn above everything but the tooltip, the size of the window, for an inspector. It is
	/// never hit: the pointer reaches what is under it. Laid out and drawn only while it is visible.
	/// @param layer The layer, owned from now on, or nullptr (the default) for none.
	void setInspection(std::unique_ptr<Panel> layer);
	/// The layer setInspection() gave, or nullptr.
	[[nodiscard]] Panel* inspection() const noexcept { return inspection_.get(); }

private:
	friend class Application;
	friend class Carry; // requests frames while the part it carries moves
	friend class Morph; // schedules layout and frames, and reads the tree generation to find its panels again
	friend class Panel;
	friend class platform::NativeWindow;
	friend struct detail::WindowFactory;
	friend struct detail::EmbeddedWindowFactory;

	/// Sets a window up around its parts.
	/// @param native The OS window, or nullptr for a headless one; owned from now on, and connected to this window.
	/// @param renderer Draws the frames in @p native's context, or nullptr for a headless window.
	/// @param clock The clock; must outlive the window.
	/// @param title The title.
	/// @param width Width in window units.
	/// @param height Height in window units.
	Window(std::unique_ptr<platform::NativeWindow> native, std::unique_ptr<detail::Renderer> renderer,
	       const Clock& clock, std::string title, int width, int height);

	/// Lays the tree out if anything changed; the root fills the window.
	void updateLayout();
	/// Schedules a layout pass and a frame, for a panel that changed. Changes made by the layout pass itself
	/// don't schedule another one.
	void requestLayout() noexcept {
		if(!layingOut_) layoutDirty_ = redrawDirty_ = true;
	}
	/// Schedules a frame without a layout pass.
	void requestFrame() noexcept { redrawDirty_ = true; }
	/// What the renderer draws: the tree, the overlays and the tooltip, and the damage the window gathered.
	/// @return The frame.
	[[nodiscard]] detail::Frame frame() noexcept;
	/// Forgets the damage gathered, once a frame has taken it.
	void clearDamage() noexcept {
		damage_.reset();
		damageAll_ = false;
	}
	/// Lays out and draws the tree into the back buffer, in this window's context.
	/// @pre The window has a renderer.
	void draw();
	/// Takes a new size from the OS: lays out again and fires onResize.
	/// @param width In window units.
	/// @param height In window units.
	void resized(int width, int height);
	/// Draws a frame now, whether or not something changed (the OS asks during a live resize).
	void refresh();

	struct Touching; ///< The fingers on the window, and what goes on after them (Touching.hpp).
	/// What a finger that lands somewhere finds.
	/// @param position Where, in window units.
	/// @return It; for a thin handle near it, with how far that is (Touching::reached).
	[[nodiscard]] detail::TouchFound touchFound(Vec2 position);
	/// The part a finger near something thin takes hold of (TouchDrag::Handle).
	/// @param position The finger, in window units.
	/// @return How far from the finger the nearest one is, or std::nullopt for none within touchReach.
	[[nodiscard]] std::optional<Vec2> handleNear(Vec2 position);
	/// What a finger that moves on a panel drags: what the nearest of it and its ancestors says, unless something
	/// between them scrolls the way the finger would go.
	/// @param hit The panel, or nullptr.
	/// @param position The finger, in window units.
	/// @return It.
	[[nodiscard]] static TouchDrag dragFrom(const Panel* hit, Vec2 position);
	/// What one panel says a finger does to it; one that says it is dragged, and shows a resize cursor, is a handle.
	/// @param panel The panel.
	/// @param position The finger, in window units.
	/// @return It.
	[[nodiscard]] static TouchDrag dragOn(const Panel& panel, Vec2 position);
	/// Whether the person uses the app itself: no question, pick, drawing, choice or tool is on.
	/// @return true if they do.
	[[nodiscard]] bool usingApp() const noexcept;
	/// Where a tap goes: to where it is, or to the nearest panel that takes a press when nothing there does.
	/// @param position The finger, in window units.
	/// @return Where, in window units.
	[[nodiscard]] Vec2 tapTarget(Vec2 position);
	/// Does what a gesture means.
	/// @param gesture It.
	void act(const detail::Gesture& gesture);
	/// Does what a gesture that holds something means: presses it, moves it, lets it go or takes its press back.
	/// @param gesture One of DragBegan to HoldLifted; another does nothing.
	void actOnHeld(const detail::Gesture& gesture);
	/// Moves the pointer somewhere and presses or releases a button there.
	/// @param position Where, in window units.
	/// @param button The button.
	/// @param action Press or Release.
	void touchButton(Vec2 position, MouseButton button, Action action);
	/// Presses and releases a button where a finger is, then leaves.
	/// @param position Where, in window units.
	/// @param button The button.
	void touchClick(Vec2 position, MouseButton button);
	/// Leaves no hover behind: a finger that is lifted is nowhere.
	void touchLeaves();
	/// Takes a press back: its release does nothing (cancellingPress()).
	void cancelTouchPress();
	/// Scrolls what is under a finger that pans, each axis the nearest panel that can.
	/// @param moved How far the finger moved, in window units.
	/// @return true if something scrolled.
	bool touchScroll(Vec2 moved);
	/// Tells a pan to the handlers of the panel it started on, as a wheel's scroll.
	/// @param moved How far the finger moved, in window units.
	void hearTouchScroll(Vec2 moved);
	/// Finds the panel two fingers zoom: the nearest that takes a pinch at their middle.
	/// @param middle In window units.
	void startPinch(Vec2 middle);
	/// Follows two fingers: zooms the panel startPinch() found, or scrolls.
	/// @param gesture What they did.
	void followPinch(const detail::Gesture& gesture);
	/// Offers a pan along one axis to a panel, then to its ancestors, until one scrolls.
	/// @param delta Pixels, along one axis.
	/// @return true if one did.
	bool panFrom(Vec2 delta);
	/// Goes on with a pan once its finger is lifted, a step at a time.
	void glide();
	/// Shows the on-screen keyboard for the panel with the focus, or hides it.
	/// @param touched Whether a touch asks: only one can show it (a browser refuses it otherwise).
	void syncKeyboard(bool touched);
	/// Goes through what a tap leaves for the next frames, such as a dialog that opens and takes the focus, within the
	/// tap's own event: a browser shows its keyboard in no other. Then the keyboard is asked for if a text has the
	/// focus. What takes longer than a few frames shows none: the person taps the text.
	void settleTap();
	/// What the panel with the focus takes from an on-screen keyboard, while it hears keys at all.
	/// @return It.
	[[nodiscard]] TextEntry focusedEntry() const;
	/// Brings where text goes into the part of the window the on-screen keyboard leaves, when it changed.
	void keepEntryVisible();
	/// Ends showing a part alone when a panel being destroyed is that part or holds it.
	/// @param panel The panel.
	void forgetAlone(const Panel& panel) noexcept;
	/// Drops the pointers of a gesture to a panel being destroyed.
	/// @param panel The panel.
	void forgetInTouch(const Panel& panel) noexcept;

	/// Changes the hovered panel, sending hover events to it and to its ancestors that the pointer entered or
	/// left, and updating the cursor and the tooltip.
	/// @param panel The panel under the pointer, or nullptr.
	void setHovered(Panel* panel);
	/// Shows the hint that Esc leaves full screen for a few seconds, or hides it.
	/// @param shown true to show it.
	void showFullscreenHint(bool shown);
	/// Lays out the overlays inside a subtree (after the tree), collecting them in drawing order.
	/// @param panel The subtree.
	void layoutOverlays(Panel& panel);
	/// Shows the whole tree again (showAlone()), without touching the focus.
	void endAlone() noexcept;
	/// Lays out the focus ring around the focused panel, and lists what is drawn above the tree (drawn_).
	void layoutFocusRing();
	/// Lays out the inspection layer over the window, if it is visible, and adds it to what is drawn (drawn_).
	void layoutInspection();
	/// Lays out what a pick draws, if one is running and its layer is visible, and adds it to what is drawn.
	void layoutPick();
	/// Lays out the microphone's mark (showListening()), if it is up and the pick layer is visible, and adds it to what
	/// is drawn.
	void layoutListening();
	/// Puts the microphone's mark up, if there is room for it (showListening(), which asks first whether anyone sees
	/// the window).
	/// @param mark What it says, and who hears its end.
	/// @return Its id, or 0.
	std::uint64_t putListening(ListeningMark mark);
	/// Ends the listening and tells who started it (ListeningMark::ended), if it is on.
	/// @param why Why.
	void endListening(ListeningEnd why);
	/// Ends the listening if the window is now too small for its mark.
	void fitListening();
	/// Gives a key to what has the keyboard: a question, the frame, the Toolbox or a mode of the window, else the
	/// focused panel and onKey.
	/// @param event The key.
	void deliverKey(const KeyEvent& event);
	/// Takes the Escape that ends the listening, with its repeats and its release, before anything else hears it.
	/// @param event The key.
	/// @return Whether it was taken.
	bool listeningKey(const KeyEvent& event);
	/// Notes the left button going down and up: a press the listening began with and held is let go here.
	/// @param event The button.
	void listeningButton(const MouseButtonEvent& event);
	/// Lays out what a drawing draws (its ink, its marks, a place's preview) and the ink showInk() shows, under what a
	/// pick draws, and adds them to what is drawn. What the drawing draws is left out while the pick layer is hidden.
	void layoutSketch();
	/// Lays out the mark (showMark()) and what a choice draws, if they are shown and the pick layer is visible, and
	/// adds them to what is drawn.
	void layoutChoice();
	/// Takes a key while a choice is open: it moves between the options and the chips, cycles a chip, chooses or
	/// closes; nothing else hears it.
	/// @param event The key.
	void chooseKey(const KeyEvent& event);
	/// Takes a key that moves or cycles while a choice is open (the arrows, Tab, and Space or Enter on a chip).
	/// @param event The key, pressed or repeated.
	/// @return Whether it was one.
	bool chooseMoveKey(const KeyEvent& event);
	/// Takes a mouse button while a choice is open: a click on an option chooses it, on a chip cycles it, outside
	/// the strip closes it; nothing else hears it.
	/// @param event The button.
	void chooseButton(const MouseButtonEvent& event);
	/// Ends the choice open, and gives its callback what was chosen once the event is delivered.
	/// @param chosen Whether an option was chosen; false closes it.
	void finishChoose(bool chosen);
	/// Ends the choice open without calling its callback (cancelChoose(), the window closing).
	void endChoose();
	/// Lays out the Toolbox's strip, its corner mark and the mark's hint, if they show and the pick layer is
	/// visible, and adds them to what is drawn (Toolbox.cpp).
	void layoutToolbox();
	/// Takes a key the Toolbox acts on before anything else but a question: Mod+Shift+T (Cmd+Shift+T on macOS,
	/// Ctrl+Shift+T elsewhere) with a tool on, a pick or a choice open (with no tool on, the app hears it first:
	/// toolboxAfterApp()); and, unless a pick or a choice is open, Mod and a tool's letter (or /) while the strip
	/// shows, Escape while the strip shows, Escape with a tool on, and Mod+T with a tool on. A key
	/// taken is taken whole: its repeats and its release too, and its character.
	/// @param event The key.
	/// @return Whether it took it: nothing else hears it.
	bool toolboxKey(const KeyEvent& event);
	/// Does what a key's press does to the Toolbox, if anything (toolboxKey() says which keys).
	/// @param event The press.
	/// @return Whether it did something: the key is the Toolbox's.
	bool toolboxPress(const KeyEvent& event);
	/// Does what Mod+Shift+T (Cmd+Shift+T, Ctrl+Shift+T) does to the Toolbox before the app hears it: with a tool on, a
	/// pick or a choice open, opens or closes the strip; with none, nothing, as the app hears it first
	/// (toolboxAfterApp()).
	/// @return Whether it did something: the key is the Toolbox's.
	bool toolboxShortcut();
	/// Does what Escape does to the Toolbox: back to Use with a tool on, else closes the strip; nothing while a drag
	/// or a stroke is under way, which hears it first.
	/// @return Whether it did something: the key is the Toolbox's.
	bool toolboxEscape();
	/// Makes the app clay for a tool that was just turned on: its tooltip and a press under way end, nothing is
	/// hovered, and the corner mark names the tool.
	/// @param tool The tool turned on (not Tool::Use).
	void becomeClay(Tool tool);
	/// Chooses the offered tool a key's letter stands for, pressed with Mod while the strip shows; C is never a tool's,
	/// and stays a text field's (Mod+C copies) while one has the focus.
	/// @param key The key.
	/// @return Whether a tool has that key.
	bool chooseToolByKey(Key key);
	/// Takes Mod+T (Cmd+T on macOS, Ctrl+T elsewhere) after the app heard it, with Tool::Use on: unless a binding took
	/// it, a text field has the keys, or a pick or a choice is open, it opens or closes the strip. Mod+Shift+T does the
	/// same unless a binding took it, so an app that binds either keeps it. A bare T is the app's. Once a binding or a
	/// text field kept Mod+T, the corner mark shows, naming Mod+Shift+T, and a click on it opens the strip.
	/// @param event The key.
	void toolboxAfterApp(const KeyEvent& event);
	/// Takes a mouse button on the strip or the corner mark: a click begun and ended on a tool's button chooses it,
	/// on the mark opens or closes the strip.
	/// @param event The button.
	/// @return Whether the strip or the mark took it: nothing else hears it.
	bool toolboxButton(const MouseButtonEvent& event);
	/// Lays out the frame's bar (setFrame()), if there is one and the pick layer is visible, and adds it to what is
	/// drawn while it shows: the pointer in the window, the window focused, or its grip dragged (Frame.cpp).
	void layoutFrame();
	/// Takes a key the frame acts on, before the app and the Toolbox: Cmd+W (Ctrl+W) with a Close, Cmd+Shift+O
	/// (Ctrl+Shift+O) with an "Open the app". A key taken is taken whole: its repeats and its release too.
	/// @param event The key.
	/// @return Whether it took it: nothing else hears it.
	bool frameKey(const KeyEvent& event);
	/// Takes a mouse button inside the frame's bar, unless a question is asked (confirm()), and the release of a press
	/// it took: a left press on the grip starts moving the window; a click begun and ended on a control, from the
	/// person's own press, runs it.
	/// @param event The button.
	/// @return Whether the bar took it: nothing else hears it.
	bool frameButton(const MouseButtonEvent& event);
	/// Moves the window while its grip is dragged: by how far the pointer is from where it took the grip.
	/// @param position Where the pointer is, in window coordinates.
	/// @return Whether a drag took the move: nothing else hears it.
	bool frameDragged(Vec2 position);
	/// Whether a point is on the frame's bar, as last laid out.
	/// @param point The point, in window coordinates.
	/// @return true if it is.
	[[nodiscard]] bool overFrame(Vec2 point) const noexcept;
	/// Gives a key to what is drawn above the app, outside a question: the frame (frameKey()), then the Toolbox
	/// (toolboxKey()), then a drawing under way (sketchKey()).
	/// @param event The key.
	/// @return Whether one took it: nothing else hears it.
	bool overlaysKey(const KeyEvent& event);
	/// Gives a mouse button to what is drawn above the app: the frame (frameButton()), then, outside a question, the
	/// Toolbox (toolboxButton()).
	/// @param event The button.
	/// @return Whether one took it: nothing else hears it.
	bool overlaysButton(const MouseButtonEvent& event);
	/// Whether the Toolbox or the frame covers a point, so no panel under it is hovered.
	/// @param point The point, in window coordinates.
	/// @return true if one does.
	[[nodiscard]] bool overOverlays(Vec2 point) const noexcept;
	/// Follows whether the pointer is in the window and whether it has the focus: the frame shows while either is.
	/// @param pointerInside Whether the pointer is in now; nothing for no change.
	/// @param focused Whether the window has the focus now; nothing for no change.
	void frameShowing(std::optional<bool> pointerInside, std::optional<bool> focused);
	/// Whether a point is on the strip or the corner mark, as last laid out.
	/// @param point The point, in window coordinates.
	/// @return true if it is.
	[[nodiscard]] bool overToolbox(Vec2 point) const noexcept;
	/// Follows the pointer for the corner mark's hint and the strip's hover card, and drags the strip.
	/// @param position Where the pointer is.
	void toolboxPointerMoved(Vec2 position);
	/// Shows the corner mark with Tool::Use on, or not, as its note and the taken chord ask (setToolNote()).
	void showUseMark();
	/// Lays out the strip's hover card and its line of chords above it, if they show (ToolboxCards.cpp).
	void layoutToolCards();
	/// Moves the strip with a press on it that became a drag (setToolboxPlace()).
	/// @param position Where the pointer is.
	/// @return Whether the press is a drag now.
	bool dragToolbox(Vec2 position);
	/// Makes the strip again from the tools offered, the tool on marked (setToolboxOpen(), setToolOffered()).
	void buildToolStrip();
	/// Returns to Tool::Use once the pick Tool::Ask, Tool::Lens or Tool::Style points with ends
	/// (WindowPick.cpp), or the drawing Tool::Draw points with (WindowSketch.cpp).
	/// @param pick The pick or the drawing that ended (their ids are counted together).
	void toolPickEnded(std::uint64_t pick);
	/// Ends the pick or the drawing a pointing tool lasted for, when the tool changes while it is under way: its
	/// caller hears a cancel.
	/// @param pointing The pick or the drawing the tool lasted for (0 for none).
	void endPointing(std::uint64_t pointing);
	/// Takes a mouse button on the mark: a click begun and ended on it calls its callback.
	/// @param event The button.
	/// @return Whether the mark took it: nothing else hears it.
	bool markButton(const MouseButtonEvent& event);
	/// Lays out the question confirm() asks over the window, if one is shown, and adds it last to what is drawn.
	void layoutConfirmation();
	/// Takes a key while a question is shown: Enter and Escape answer it, other keys reach its text.
	/// @param event The key.
	void confirmationKey(const KeyEvent& event);
	/// Takes a mouse button while a question is shown: a press on one of its buttons answers it, a press
	/// elsewhere in it reaches what is there, and nothing reaches the screen.
	/// @param event The button.
	/// @param hit What is under the pointer: a part of the question.
	void confirmationButton(const MouseButtonEvent& event, Panel* hit);
	/// Tells whether the question shown has been shown long enough for a press to say yes.
	/// @return true if so.
	[[nodiscard]] bool confirmationReady() const noexcept;
	/// Answers the question shown, if the person's own press is being delivered, and takes it away.
	/// @param accepted The answer.
	void answerConfirmation(bool accepted);
	/// Hands a button to what is above the screen: a scroll bar held, the frame, the Toolbox or a drawing.
	/// @param event The button.
	/// @param hit The panel under the pointer.
	/// @return true if one took it: nothing else hears it.
	bool takenAbove(const MouseButtonEvent& event, Panel* hit);
	/// Delivers a button to the screen, the window asking nothing: a press focuses (left button) and captures.
	/// @param event The button.
	/// @param hit The panel under the pointer.
	void deliverButton(const MouseButtonEvent& event, Panel* hit);
	/// Finds the innermost scroll bar under a point, and shows it wider. A finger finds none: it scrolls the content.
	/// @param hit The panel under the point, or nullptr.
	/// @param position In window units.
	void offerScrollBar(Panel* hit, Vec2 position);
	/// Makes a bar the one the pointer is near.
	/// @param panel Its panel, or nullptr for none.
	/// @param axis Its axis.
	void showScrollBar(Panel* panel, ScrollBar::Axis axis);
	/// Shows the bars of the panel a finger scrolls, and hides them when it hasn't for a moment.
	/// @param panel The panel, or nullptr to hide them now.
	void showWhileScrolled(Panel* panel);
	/// The bar being held, as it is now.
	/// @return The bar, or std::nullopt while a question or a tool has the pointer, or if it scrolls nothing any more.
	[[nodiscard]] std::optional<ScrollBar> heldScrollBar() const;
	/// Hears a move for the scroll bars: scrolls with the one being dragged, else looks for one under the pointer.
	/// @param position In window units.
	/// @return true if a bar has the pointer: nothing else hears the move.
	bool scrollBarMove(Vec2 position);
	/// Takes a button on a scroll bar: a press on the thumb drags it, one beside it pages.
	/// @param event The button.
	/// @param hit The panel under the pointer.
	/// @return true if a bar took it: nothing else hears it.
	bool scrollBarButton(const MouseButtonEvent& event, Panel* hit);
	/// Tells the window's own listeners of a button a scroll bar took (an open menu closes on it), and no panel.
	/// @param event The button.
	/// @return true, as scrollBarButton() does.
	bool heardBesideBar(const MouseButtonEvent& event);
	/// Scrolls one page towards the pointer, held beside the thumb, and again later while it is.
	/// @param nextMs When it does it again, in milliseconds.
	void pageScrollBar(double nextMs);
	/// Lets go of the scroll bar held.
	void releaseScrollBar();
	/// Takes the tooltip away, or no longer shows the one about to.
	void cancelTooltip();
	/// Offers the panel under a point, while picking (a move, a scroll).
	/// @param position In window units.
	void pickAt(Vec2 position);
	/// Takes a key while picking: it moves between the panels offered, picks or cancels; nothing else hears it.
	/// @param event The key.
	void pickKey(const KeyEvent& event);
	/// Takes a key that picks (Enter or Space, without modifiers), adds (with Shift, pickMany()) or cancels (Escape)
	/// while picking: it acts when let go, if it was pressed while picking.
	/// @param event The key.
	void pickAnswerKey(const KeyEvent& event);
	/// Takes a mouse button while picking: a left click begun and ended on one panel picks it (or adds it, with
	/// Shift, pickMany()), a right click cancels; nothing else hears it.
	/// @param event The button.
	/// @param hit The panel under the pointer.
	void pickButton(const MouseButtonEvent& event, Panel* hit);
	/// Ends the pick running, and gives its callback what was picked once the event is delivered.
	/// @param picked The panel, or nullptr for a cancel.
	void finishPick(Panel* picked);
	/// Adds the panel offered to the pick running, or takes it off if it was added (pickMany()); the pick goes on.
	/// @param panel The panel.
	void addPick(Panel* panel);
	/// Starts a pick (pick(), pickMany()).
	/// @param options What it offers and shows.
	/// @param many Whether Shift adds a panel (pickMany()).
	/// @param done Gets the panels picked, nullptr for one destroyed since; none for a cancel.
	/// @return Its id, or 0 if it doesn't start.
	std::uint64_t startPick(PickOptions options, bool many, std::function<void(std::vector<Panel*>)> done);
	/// Ends the pick running without calling its callback (cancelPick(), the window closing).
	void endPick();
	/// Takes a mouse button while drawing: a left press starts a stroke, its release ends it; nothing else hears it.
	/// A left press on Done ends the drawing when it is let go there; a right click cancels when it is let go.
	/// @param event The button.
	/// @return true if the drawing took it (no one else hears it).
	bool sketchButton(const MouseButtonEvent& event);
	/// Follows the pointer while drawing: a stroke under way grows by each point at least strokePointSpacing from
	/// its last, up to maxStrokePoints.
	/// @param position In window units.
	/// @return true if the drawing took it (no one else hears it).
	bool sketchMove(Vec2 position);
	/// Takes a key while drawing: Enter ends it, Escape cancels, the arrow keys and Tab mark a place; nothing else
	/// hears it. Backspace undoes the last stroke or place.
	/// @param event The key.
	/// @return true if the drawing took it (no one else hears it).
	bool sketchKey(const KeyEvent& event);
	/// Ends the drawing under way, and gives its callback what was drawn once the event is delivered.
	/// @param drawn The drawing, or nullopt for a cancel.
	void finishSketch(std::optional<Sketch> drawn);
	/// Ends the drawing under way without calling its callback (endSketch()).
	void dropSketch();
	/// Lays out, draws and presents a frame, and records what it cost (frameStatistics()).
	void drawAndPresent();
	/// Lays out a snapshot's source (Panel::setSnapshot()) from the window's top left, unclipped.
	/// @param panel The source.
	/// @param shown Whether it counts as shown: only while it is drawn into its image.
	void layoutSnapshot(Panel& panel, bool shown) const;
	/// Draws each snapshot whose subtree changed into a new image, and gives the images to their handlers.
	/// @pre The window has a renderer, laid out, and its context is current.
	void refreshSnapshots();
	/// Draws one snapshot's source into an image: laid out shown, drawn, then laid out hidden again.
	/// @param panel The source, laid out hidden.
	/// @return The image, or nullptr if it has no area or would be past Bitmap::Limits.
	[[nodiscard]] std::shared_ptr<const Bitmap> drawSnapshot(Panel& panel);
	/// Whether something in a snapshot's subtree changed since it was last drawn.
	/// @param panel The source.
	/// @return true if it is drawn again.
	[[nodiscard]] bool snapshotChanged(const Panel& panel) const noexcept;
	/// Forgets that a subtree's drawing changed (a snapshot's, which no frame records).
	/// @param panel Its top.
	static void clearPaintMarks(Panel& panel) noexcept;
	/// Draws a laid-out panel's subtree from scratch into an image of its bounds (renderToImage()).
	/// @param panel The panel, shown.
	/// @param scale Pixels per window unit, more than 0.
	/// @param least The least size of the frame drawn, in window units (the window's, so it is laid out as there).
	/// @return The image, or nullptr if the panel has no area.
	/// @throws std::invalid_argument If the image would be past Bitmap::Limits.
	[[nodiscard]] std::shared_ptr<const Bitmap> drawImage(Panel& panel, float scale, Vec2 least);
	/// Lays out one overlay next to its anchor.
	/// @param overlay The overlay.
	/// @param parent Its parent: the anchor when it names none.
	void layoutOverlay(Panel& overlay, const Panel& parent);
	/// Whether an overlay lays out right to left: its own direction, else its parent's.
	/// @param overlay The overlay.
	/// @param parent Its parent.
	/// @return true if it does.
	[[nodiscard]] bool overlayRightToLeft(const Panel& overlay, const Panel& parent) const noexcept;
	/// Where an overlay's top left corner goes next to its anchor, on the other side when only that one has room
	/// and the overlay flips; records whether it flipped, and marks its children for layout when that changed.
	/// @param overlay The overlay.
	/// @param placement Its placement, mirrored right to left.
	/// @param anchor The anchor's frame.
	/// @param size The overlay's size.
	/// @return The corner, before it is kept inside the window.
	[[nodiscard]] Vec2 overlayCorner(Panel& overlay, Placement placement, const Rect& anchor, Vec2 size) const;
	/// The origin an overlay lays out from: its corner kept inside the window, or the window itself for
	/// Placement::Window.
	/// @param overlay The overlay.
	/// @param at Its corner (overlayCorner()).
	/// @param size Its size.
	/// @return The origin.
	[[nodiscard]] Rect overlayOrigin(const Panel& overlay, Vec2 at, Vec2 size) const;
	/// Starts the tooltip delay for the hovered panel or its nearest ancestor with a tooltip; hides any shown.
	void restartTooltip();
	/// Runs the timers that are due.
	void runTimers();
	/// Runs a menu item the user chose in the native menu bar, as input.
	/// @param run What it does (a copy is run: it may replace the menu bar).
	void runChosen(std::function<void()> run);
	/// Drops the focus, hover, capture and pick pointers to a panel being destroyed.
	/// @param panel The panel.
	void forget(const Panel& panel) noexcept;
	/// Runs deferred tasks until none are left.
	void runDeferred();
	/// Shows the cursor of the grabbing or hovered panel.
	void updateCursor();
	/// While alive, records the panels the window forgets (destroyed or taken out of the tree), for a delivery
	/// that holds pointers to panels while their handlers run, since any handler may destroy any of them. Nests.
	class ForgottenWatch;
	/// Records a panel being forgotten for the ForgottenWatches alive, if any.
	/// @param panel The panel.
	void recordForgotten(const Panel& panel) noexcept;
	/// Drops a pick's pointers to a panel being destroyed: its candidate, where it was pressed and where it
	/// started; the next move finds another candidate.
	/// @param panel The panel.
	void forgetInPick(const Panel& panel) noexcept;
	/// Drops a drawing's pointers to a panel being destroyed: the keyboard's container and a place's, in the drawing
	/// under way and in drawings ended whose callbacks are still to run.
	/// @param panel The panel.
	void forgetInSketch(const Panel& panel) noexcept;
	/// Follows the pointer while sculpting: the halo, a drag's drop line, or the eraser's stroke.
	/// @param position In window units.
	void sculptMove(Vec2 position);
	/// Follows a drag under way while sculpting: a placement, a resize, or a move's drop target and place, or past the
	/// window's edge.
	/// @param position The pointer, in window units.
	/// @param travel How far it moved since the press.
	void sculptDrag(Vec2 position, Vec2 travel);
	/// Gives a pointer move to the tool that is on (routeMouseMove()): sculpting, else onToolMouseMove; while a
	/// question is asked, neither. The hover stays as it was.
	/// @param position In window units.
	void toolMove(Vec2 position);
	/// Takes a mouse button while sculpting: a left press starts a drag, a placement or a resize (Shift: a stroke),
	/// or runs a button of the halo's bar; its release ends it; a click on a tucked part brings it back.
	/// @param event The button.
	void sculptButton(const MouseButtonEvent& event);
	/// Takes a left press while sculpting: a button of the halo's bar, a resize handle, a stroke with Shift, else a
	/// drag or a placement of the part under the pointer.
	/// @param event The press.
	void sculptPress(const MouseButtonEvent& event);
	/// Takes a left release while sculpting: it ends a stroke, a drag, a placement or a resize with its gesture, or
	/// the note saying why there is none.
	/// @param event The release.
	void sculptRelease(const MouseButtonEvent& event);
	/// Ends a placement or a resize of the halo's part: its gesture, or a note when it lands where it was.
	/// @param resized Whether it was a resize, else a placement.
	/// @param landed Where the part's box lands, in window units; std::nullopt for nowhere.
	/// @param edges The edges a resize dragged (edgeBit()).
	void sculptBoxed(bool resized, std::optional<Rect> landed, unsigned edges);
	/// Ends a drag that moves the halo's part: past the window's edge a cut out there, else the move to its drop.
	/// @param gesture The move to the drop, if there is one.
	/// @param drop Where it drops among the parts a drag drops among, or std::nullopt.
	/// @param outside Whether the release is past the window's edge.
	/// @param travel How far the pointer moved since the press.
	void sculptDropped(SculptGesture gesture, std::optional<std::size_t> drop, bool outside, Vec2 travel);
	/// Takes a key while sculpting: Tab, Alt+arrows, Alt+Shift+arrows, Delete, Backspace, Mod+Enter, Escape and Shift
	/// (sculpt()).
	/// @param event The key.
	void sculptKey(const KeyEvent& event);
	/// Takes a key pressed on the halo's part: Delete and Backspace (with Shift, put away), Mod+Enter, Alt+arrows.
	/// @param event The key.
	void sculptPartKey(const KeyEvent& event);
	/// Moves the halo's part by an Alt+arrow: among its siblings, or with Shift into the next container of their
	/// kind; or notes why it stays.
	/// @param event The key.
	void sculptArrow(const KeyEvent& event);
	/// Gives the gesture of the halo's bar or a key on the halo's part (Tuck, Untuck, Remove or CutOut), or the note
	/// saying why not: the top part, a part that can't be cut out.
	/// @param action The gesture's action.
	void sculptAct(SculptAction action);
	/// Lays out what sculpting draws, if it is on and the pick layer is visible, and adds it to what is drawn.
	void layoutSculpt();
	/// Gives a gesture to sculpting's caller once the event is delivered, if it comes from the person's own input.
	/// @param gesture The gesture.
	void sculptGesture(SculptGesture gesture);
	/// Drops sculpting's pointers to a panel being destroyed: the halo's part, a drag's, a stroke's, a gesture's.
	/// @param panel The panel.
	void forgetInSculpt(const Panel& panel) noexcept;
	/// Delivers a scroll to a panel, then scrolls the nearest scrollable one: it or an ancestor. While picking,
	/// only the scrolling happens. A handler that destroys a panel of the way ends it there.
	/// @param target The panel under the pointer.
	/// @param event The event, in the window's coordinates.
	void scrollFrom(Panel& target, const ScrollEvent& event);

	// Declaration order matters: the renderer must be destroyed before the OS window (and its GL context)
	std::unique_ptr<platform::NativeWindow> native_; ///< OS window and OpenGL context; nullptr when headless.
	std::unique_ptr<detail::Renderer> renderer_;     ///< Draws the tree; nullptr when headless.
	std::unique_ptr<platform::AccessibilityAdapter> accessibility_; ///< Shows the tree to screen readers, or nullptr.
	const Window* sharing_ = nullptr; ///< The window whose OpenGL context it shares (Application), or nullptr.
	bool closeAnnounced_ = false;     ///< Whether its Application announced its closing (Application::onWindowClosed).
	const Clock* clock_;              ///< See clock(); never null.
	std::string clipboard_;           ///< A headless window's clipboard.
	std::optional<std::string> pasted_;              ///< What clipboardText() gives while routePaste() runs.
	std::shared_ptr<const Bitmap> clipboardImage_;   ///< A headless window's clipboard image.
	bool visible_ = true;                            ///< Whether a headless window counts as shown.
	bool closing_ = false;                           ///< Whether a headless window was asked to close.
	bool fullscreen_ = false;                        ///< Whether a headless window counts as filling a display.
	Vec2 position_{};                                ///< Where a headless window counts as being (setPosition()).
	bool floating_ = false;                          ///< Whether a headless window counts as kept on top.
	bool pointerIn_ = false;                         ///< Whether the pointer is in the window (the frame shows).
	bool windowFocused_ = false;                     ///< Whether the window has the keyboard focus (the frame shows).
	float scale_ = 1.0f;                             ///< See contentScale().
	ColorScheme colorScheme_ = ColorScheme::Light;   ///< See colorScheme().
	bool reducedMotion_ = false;                     ///< See reducedMotion().
	bool reducedTransparency_ = false;               ///< See reducedTransparency().
	bool capsLock_ = false;                          ///< See capsLock().
	InputDevice pointerDevice_ = InputDevice::Mouse; ///< See pointerDevice().
	DeviceKind device_ = DeviceKind::Desktop;        ///< See device().
#ifdef __EMSCRIPTEN__
	bool inBrowser_ = true; ///< See inBrowser().
#else
	bool inBrowser_ = false; ///< See inBrowser().
#endif
	SafeArea safeArea_{};                  ///< See safeArea().
	TextEntry keyboard_ = TextEntry::None; ///< See onScreenKeyboard().
	bool cancellingPress_ = false;         ///< See cancellingPress().
	int touchRouting_ = 0;                 ///< Depth of the routes run for a finger: no mouse moved.
	float lifted_ = 0.0f;                  ///< How far the content is moved up for the on-screen keyboard, in units.
	std::unique_ptr<Touching> touching_;   ///< The fingers, made at the first touch; nullptr until then.
	std::vector<MenuItem> menus_;          ///< See menuBar().
	bool nativeMenuBar_ = false;           ///< See nativeMenuBar().
	FileDialogHandler fileDialogHandler_;  ///< See setFileDialogHandler().

	std::string title_;                ///< See title().
	int width_ = 0, height_ = 0;       ///< Size, in window units.
	int minWidth_ = 0, minHeight_ = 0; ///< Minimum size.
	Vec2 cursor_;                      ///< Last pointer position.
	bool layoutDirty_ = true;          ///< Layout needed before the next frame.
	bool redrawDirty_ = true;          ///< render() must draw.
	bool layingOut_ = false;           ///< A layout pass is running.
	bool layoutAll_ = true;            ///< The next pass lays out every panel (see invalidate()).
	bool localeRightToLeft_ = false;   ///< See localeRightToLeft().
	/// Moves on when every panel must measure again (invalidate()).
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
	/// The scroll bar the pointer is near, or holds.
	struct BarUse {
		Panel* panel = nullptr;                           ///< Its panel; nullptr when none is, or it went while held.
		ScrollBar::Axis axis = ScrollBar::Axis::Vertical; ///< Its axis.
		bool held = false;                                ///< Whether a press on it isn't over.
		bool dragging = false;                            ///< Whether the press was on the thumb, which follows.
		MouseButton button = MouseButton::Left;           ///< The button that holds it.
		int side = 0;                                     ///< Which way a press beside the thumb pages: -1 or 1.
		float grip = 0;                                   ///< Where on the thumb it was pressed.
		std::uint64_t timer = 0;                          ///< The next page's timer, or 0.
	};
	BarUse barUse_;                       ///< See BarUse.
	std::vector<const Panel*> forgotten_; ///< Panels forgotten while a ForgottenWatch is alive; empty otherwise.
	int watching_ = 0;                    ///< ForgottenWatches alive.
	bool forgottenUncounted_ = false;     ///< A panel was forgotten that forgotten_ had no room for: every panel
	                                      ///< then counts as forgotten until no ForgottenWatch is alive.

	/// A task waiting for its time.
	struct Timer {
		std::uint64_t id;           ///< See setTimer().
		double due;                 ///< clock().seconds() when it runs.
		std::function<void()> task; ///< The work.
	};
	std::vector<Timer> timers_;               ///< See setTimer().
	std::vector<Timer>* dueTimers_ = nullptr; ///< The due timers runTimers() is running, for cancelTimer().
	std::uint64_t nextTimerId_ = 1;           ///< The next timer's id.
	/// See carry(). After the timers, so its own is cancelled while they are there; before every panel the window owns
	/// (the tree, the focus ring, the inspection layer), so it is still there when each of them is forgotten.
	Carry carry_{*this};

	std::vector<Panel*> alonePath_;      ///< From the root to the panel shown alone (showAlone()); empty for none.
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
	std::uint64_t nextPick_ = 1;            ///< The next pick's or drawing's id (sketch() counts with pick()).
	struct Listening;                       ///< The microphone's mark (Listening.hpp).
	std::unique_ptr<Listening> listening_;  ///< It, while the microphone is on (showListening()).
	std::uint64_t nextListening_ = 1;       ///< The next one's id.
	bool listeningEscape_ = false;          ///< The Escape that ended it isn't let go yet.
	bool leftHeld_ = false;                 ///< The left button is down.
	struct Sketching;                       ///< The drawing under way (Sketching.hpp).
	std::unique_ptr<Sketching> sketching_;  ///< It, while it runs.
	bool pickLayerVisible_ = true;          ///< See setPickLayerVisible().
	/// A pick that ended, until its callback runs.
	struct PickResult {
		std::uint64_t id = 0;         ///< The pick's id.
		std::vector<Panel*> panels{}; ///< What was picked, in order; each nullptr once destroyed (forget()); none for a
		                              ///< cancel.
	};
	std::vector<PickResult> pickResults_; ///< Picks that ended, whose callbacks are still to run.
	/// A drawing that ended, until its callback runs.
	struct SketchResult {
		std::uint64_t id = 0;          ///< The drawing's id.
		std::optional<Sketch> drawn{}; ///< What was drawn; a place's container is nullptr once destroyed.
	};
	std::vector<SketchResult> sketchResults_; ///< Drawings that ended, whose callbacks are still to run.
	std::unique_ptr<Panel> shownInk_;         ///< The ink showInk() shows, or nullptr.
	std::string shownInkPath_;                ///< Its path data as given; empty while shownInk_ is nullptr.
	Color shownInkColor_{};                   ///< Its colour.
	struct Choosing;                          ///< The choice open (Choosing.hpp).
	std::unique_ptr<Choosing> choosing_;      ///< It, while it is open.
	struct Marking;                           ///< The mark shown (Choosing.hpp).
	std::unique_ptr<Marking> marking_;        ///< It, while it is shown.
	std::uint64_t nextChoice_ = 1;            ///< The next id choose() or showMark() gives.
	std::vector<std::uint64_t> choicesTold_;  ///< Choices that ended, whose callbacks are still to run.
	Tool tool_ = Tool::Use;                   ///< See tool().
	struct Sculpting;                         ///< Sculpting, while on (Sculpting.hpp).
	std::unique_ptr<Sculpting> sculpting_;    ///< It, while on.
	std::uint64_t nextSculpt_ = 1;            ///< The next id sculpt() gives.
	struct Toolboxing;                        ///< The Toolbox's strip, its mark and what they hold (Toolboxing.hpp).
	std::unique_ptr<Toolboxing> toolbox_;     ///< It, made when first needed; nullptr until then.
	struct Framing;                           ///< The frame's bar and what it holds (Frame.hpp).
	std::unique_ptr<Framing> frame_;          ///< It, while set (setFrame()).

	Cursor currentCursor_ = Cursor::Arrow; ///< Shape shown now.
	Panel root_;                           ///< Fills the window.
	Morph morph_{*this}; ///< See morph(); last, so it goes first, while the tree and the timers are still there.
};

} // namespace affresco
