#pragma once

/// @file
/// format::Events: input on the panels and the window, turned into a document's handlers.

#include "MarkedParts.hpp"
#include "Record.hpp"
#include "Shortcuts.hpp"

#include "affresco/render/Events.hpp"
#include "affresco/render/Window.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::format {

struct ViewEngine;

/// Whether a panel takes the characters typed while it has the focus: a text field, an editor, an image being typed
/// into, a terminal.
/// @param panel The panel, or nullptr.
/// @return true if it does.
[[nodiscard]] bool typesCharacters(const Panel* panel);

/// Turns input into the document's handlers: pointer events with clicks, double clicks and drag and drop,
/// keys and shortcuts, focus, hover and scroll, bubbling to the nearest ancestor with a handler, closing overlays on a
/// click outside, and the values widgets report.
///
/// Invariants: it connects each panel's signals once, when the panel is adopted, and the handlers read the panel's
/// current record, so updates need no reconnecting; every connection it makes is kept (Record::Hooks and the window's)
/// so disconnectAll() can take them back. A press, a drag or the last click never point at a destroyed panel
/// (forget()). Callers: the reconciler (hookUp(), forget()), the properties subsystem's panels' signals, the window's
/// signals, and ~Runtime (disconnectAll()). Main thread only.
class Events {
public:
	/// The events subsystem of an engine.
	/// @param engine The runtime; outlives this object.
	explicit Events(ViewEngine& engine) : engine_(engine) {}

	/// Connects the window's signals: its size for bindings, screen-wide shortcuts, overlays closed by a press.
	/// @param window The window built into.
	void connect(Window& window);
	/// The connections connectPortal() made to a portal's window.
	struct PortalHooks {
		Connection key = 0;    ///< onKey.
		Connection button = 0; ///< onMouseButton.
	};
	/// Connects a portal's window (PortalRoots): its keys resolve against its own focus, its ancestors' "keys" and
	/// the document's, and a press in it closes the overlays in it that close on a click outside them.
	/// @param window The portal's window, not the main one.
	/// @return The connections, for disconnectPortal().
	[[nodiscard]] PortalHooks connectPortal(Window& window);
	/// Disconnects what connectPortal() connected.
	/// @param window The portal's window.
	/// @param hooks What connectPortal() returned.
	void disconnectPortal(Window& window, const PortalHooks& hooks);
	/// Connects a panel's signals once; handlers read its current record.
	/// @param panel The panel.
	/// @param adopted Its record, which keeps the connections.
	void hookUp(Panel& panel, Record& adopted);
	/// Disconnects everything that can call into the runtime: the window's signals and those of every panel
	/// built from the document that is still in the window (~Runtime).
	void disconnectAll();
	/// Drops what points at a panel about to be destroyed (the press, the drag, the last click).
	/// @param panel The panel.
	void forget(const Panel& panel) noexcept;
	/// Runs a panel's handler for an event, if it has one (and isn't disabled).
	/// @param panel The panel.
	/// @param handler E.g. "onHover".
	/// @param event The event.
	void fire(Panel& panel, std::string_view handler, const json& event);
	/// As fire(), knowing which parts of the event another device wrote (partsOf()).
	/// @param panel The panel.
	/// @param handler E.g. "onDrop".
	/// @param event The event.
	/// @param parts They.
	void fire(Panel& panel, std::string_view handler, const json& event, const MarkedParts& parts);
	/// The chord in progress: the presses so far of a key with several ("ctrl+k"), or empty.
	/// @return It, normalised.
	[[nodiscard]] const std::string& chord() const noexcept { return chord_; }
	/// Whether the screen used the key the window is delivering: a binding ran or began a chord with it, an "onKey"
	/// handler heard it, it moved the focus, or the focused panel types it (a text field, an editor, an image being
	/// typed into, a terminal). Set before the window's other listeners hear the key.
	/// @return true if it did.
	[[nodiscard]] bool keyUsed() const noexcept { return keyUsed_; }
	/// A modal overlay opened or closed: it takes the focus (its first focusable node written with "autofocus",
	/// else its first focusable node, after the layout, unless the focus is or is to be inside it already) and keeps
	/// Tab inside, then gives the focus back to the panel that had it.
	/// @param overlay The overlay.
	/// @param open Whether it opened.
	void modal(Panel& overlay, bool open);
	/// Focuses a panel (the "focus" step), or its first focusable node if it takes no focus itself (once it is
	/// shown, for one not laid out yet).
	/// @param panel The panel.
	void focus(Panel& panel);
	/// The "focus" step: focuses a panel by id (focus()) after the update and its layout, so it exists and
	/// has its place. It wins over a focus scheduled before it, and gives way to a later step whose node exists, to a
	/// node that took the focus after it, and to a focus scheduled after it outside its node (a dialog a later key
	/// opened).
	/// @param path The panel's id, or a path of ids (findByPath()).
	void focusStep(std::string path);
	/// The panel a path of ids names: "#a #b" is the "b" inside "a", as in CSS, so that a component's inner node
	/// can be told apart between its uses.
	/// @param root Where the search starts.
	/// @param path Ids separated by spaces, each with or without its "#".
	/// @return The panel, or nullptr when one of the ids isn't found.
	[[nodiscard]] static Panel* findByPath(Panel& root, std::string_view path);
	/// Closes every open overlay that closes on a click outside it (the "dismiss" step, Escape).
	void dismissAll() { dismissOverlays(nullptr); }
	/// Presses a key on one panel for the "press" step: the panel handles it as its own (an editor moves or
	/// types), but no shortcut, "keys" binding or "onKey" runs for it and the focus doesn't move. A press made while
	/// one is being delivered is dropped, so a press can't send itself again.
	/// @param panel The panel.
	/// @param event The key and its modifiers.
	/// @param typed The character it types, or 0 for none.
	void press(Panel& panel, const KeyEvent& event, char32_t typed);
	/// A key press in another of the screen's windows (SecondWindows): it runs the screen's "keys", as if
	/// nothing had the focus.
	/// @param event The event.
	void keyFromAnotherWindow(const KeyEvent& event) { static_cast<void>(resolve(nullptr, event)); }
	/// Clicks a panel from the keyboard, or as a drawer's menu chooses it (giveDrawer()): its (or its nearest
	/// ancestor's) "onClick".
	/// @param panel The panel.
	/// @return true if one ran.
	bool keyClick(Panel& panel);

private:
	/// Sets the window of the key being delivered (keyWindow_) for a scope, and puts the one before back after it.
	class KeyWindowScope {
	public:
		/// Sets it.
		/// @param slot keyWindow_.
		/// @param window The portal's window, or nullptr for the main one.
		KeyWindowScope(Window*& slot, Window* window) noexcept : slot_(slot), previous_(std::exchange(slot, window)) {}
		/// Puts the one before back.
		~KeyWindowScope() { slot_ = previous_; }
		KeyWindowScope(const KeyWindowScope&) = delete;
		KeyWindowScope& operator=(const KeyWindowScope&) = delete;
		KeyWindowScope(KeyWindowScope&&) = delete;
		KeyWindowScope& operator=(KeyWindowScope&&) = delete;

	private:
		Window*& slot_;    ///< keyWindow_.
		Window* previous_; ///< What it was before.
	};
	/// A press that may become a click, a double click or a drag.
	struct Press {
		Panel* panel = nullptr;  ///< The panel pressed (it holds the mouse).
		Vec2 position;           ///< Where.
		Vec2 pointer;            ///< Where, in window units: where a carry starts (Window::carry()).
		Panel* source = nullptr; ///< The nearest panel with "drag", if any.
		bool dragging = false;   ///< It became a drag.
		bool carried = false;    ///< Its source has momentum, so the window's carry carries it (Window::carry()).
		bool cancelled = false;  ///< A carried drag was cancelled (Escape, a tool): its release drops nothing.
		json data;               ///< The drag's data.
		MarkedParts parts{};     ///< The parts of it another device wrote.
		Panel* over = nullptr;   ///< The drop target under the pointer.
	};
	/// The last click, for double clicks.
	struct Click {
		Panel* owner = nullptr; ///< Who handled it.
		double time = 0.0;      ///< When, on the window's clock.
	};

	/// Disconnects what hookUp() connected, so the panel no longer calls into the runtime.
	/// @param panel The panel.
	/// @param record Its record.
	static void unhook(Panel& panel, const Record& record);
	/// Connects a text editor's caret, which it writes to the state path of its "caret".
	/// @param panel The panel, a TextEditor.
	/// @return The connection, or 0 if it isn't one.
	Connection hookCaret(Panel& panel);
	/// Connects a text editor's view, which it writes to the state path of its "viewport".
	/// @param panel The panel, a TextEditor.
	/// @return The connection, or 0 if it isn't one.
	Connection hookView(Panel& panel);
	/// Connects a label's links to its "onLink".
	/// @param panel The panel, a Label.
	/// @return The connection, or 0 if it isn't one.
	Connection hookLink(Panel& panel);
	/// Follows the pointer entering or leaving a built panel: its "hovered" state, then "onHover" or "onLeave".
	/// @param panel The panel.
	/// @param hovered Whether the pointer is over it.
	void hoverChanged(Panel& panel, bool hovered);
	/// Follows a built panel gaining or losing the focus: its "focused" state, then "onFocus" or "onBlur".
	/// @param panel The panel.
	/// @param focused Whether it has the focus.
	void focusChanged(Panel& panel, bool focused);
	/// Connects the value the user changes: a text area's text, or a widget's (its type's ValueHooks).
	/// @param panel The panel.
	/// @param sets Its type's property sets.
	/// @return The connection, or 0 if it has none.
	Connection hookValue(Panel& panel, const PropertySets& sets);
	/// Which parts of an event a panel gives may have come from another device: what it says is what the panel shows
	/// (an item's id, a link, the text typed over), so it is marked when a part of that is, unless what isn't marked
	/// offers the same.
	/// @param panel The panel.
	/// @param record Its record.
	/// @param event The event; its "data", a drag's, is left to who knows it.
	/// @return They; none while no place is marked.
	[[nodiscard]] MarkedParts partsOf(const Panel& panel, const Record& record, const json& event) const;
	/// Whether the place a panel's value is bound to holds something another device wrote.
	/// @param record Its record.
	/// @return It.
	[[nodiscard]] bool boundMarked(const Record& record) const;
	/// Writes a value to a bound state path and runs the panel's "onChange".
	/// @param panel The panel.
	/// @param value The new value.
	void valueChanged(Panel& panel, const json& value);
	/// Resolves a key press in one walk: the chord in progress, the "keys" of the focused panel and its
	/// ancestors, then the document's; a focused text input keeps plain keys from the document's (rfcs/0001).
	/// @param from The focused panel, or nullptr.
	/// @param event The event.
	/// @return true if a binding ran, a chord started or went on, or a press ended one.
	bool resolve(Panel* from, const KeyEvent& event);
	/// Escape: cancels a carried drag, else ends a chord in progress (and does nothing else), else closes the open
	/// overlays.
	/// @param chording Whether a chord is in progress.
	/// @return true if it cancelled a drag or ended a chord, so the press is taken.
	bool escape(bool chording);
	/// Runs the bindings of a press: the focused panel's and its ancestors', then the document's unless a
	/// focused text input types the key or a focused node moves with it.
	/// @param from The focused panel, or nullptr.
	/// @param event The event.
	/// @param name The key's name (shortcut()).
	/// @param press The press, with the chord in progress before it.
	/// @param waits Set when a key starts with the press.
	/// @return true if a binding ran.
	bool runPress(Panel* from, const KeyEvent& event, const std::string& name, const std::string& press, bool& waits);
	/// Runs the "keys" binding of a press on the focused panel or its nearest ancestor that has one.
	/// @param from The focused panel, or nullptr.
	/// @param press The press, with the chord in progress before it.
	/// @param waits Set when one of their keys starts with the press, so it may start or go on with a chord.
	/// @return true if a binding ran.
	bool runPanelKeys(Panel* from, const std::string& press, bool& waits);
	/// Runs the bindings of Alt pressed and released alone ("alt"): the focused panel's and its ancestors', then
	/// the document's.
	/// @param from The focused panel, or nullptr.
	/// @return true if a binding ran.
	bool runAltAlone(Panel* from);
	/// Ends a press's resolution: keeps the chord it starts or goes on with, drops the one it ends, and takes
	/// the key from the focused panel if the bindings had it.
	/// @param press The press, with the chord in progress before it.
	/// @param ran Whether a binding ran.
	/// @param waits Whether a key starts with the press.
	/// @param chording Whether a chord was in progress before it.
	/// @return true if the press is the bindings' (it ran, starts or ends a chord).
	bool settleChord(const std::string& press, bool ran, bool waits, bool chording);
	/// Runs the document's "keys" binding of a press, on the root.
	/// @param press The press, with the chord in progress before it.
	/// @param waits Set when one of its keys starts with the press, so it may start or go on with a chord.
	/// @return true if a binding ran.
	bool runDocumentKeys(const std::string& press, bool& waits);
	/// Runs a key's handler if one of its bindings applies: plain steps, a binding `{when, do, with}`
	/// (skipped if its "when" is false or its command is disabled) or a list of them (the first that applies).
	/// @param handler The handler, as written.
	/// @param owner The panel whose "keys" it is (the root for the document's).
	/// @param locals Their locals.
	/// @param press The press, normalised.
	/// @param where Its place, for errors.
	/// @return true if it ran.
	bool runBinding(const json& handler, Panel& owner, const Scope& locals, const std::string& press,
	                const std::string& where);
	/// Runs one binding `{when, do, with}` of a key if it applies: its "when" is true and its command enabled.
	/// @param binding The binding.
	/// @param owner The panel whose "keys" it is (the root for the document's).
	/// @param locals Their locals.
	/// @param event The key event.
	/// @param at Its place, for errors.
	/// @return true if it ran, or failed (reported).
	bool runOneBinding(const json& binding, Panel& owner, const Scope& locals, const json& event,
	                   const std::string& at);
	/// The panel that handles an event: this one or its nearest ancestor with the handler (bubbling).
	/// @param from The panel the event happened on.
	/// @param handler E.g. "onClick".
	/// @return The panel, or nullptr if none handles it.
	Panel* handlerOwner(Panel* from, std::string_view handler);
	/// Runs an event's handler on the panel or its nearest ancestor with one.
	/// @param from The panel the event happened on.
	/// @param handler E.g. "onClick".
	/// @param event The event (pointer events get left/top/width/height relative to the handling panel).
	/// @param position The pointer, for pointer events (else nullptr).
	/// @param parts Which parts of it another device wrote, when the panel it happened on gave any (partsOf()).
	/// @return true if someone handled it.
	bool bubble(Panel& from, std::string_view handler, json event, const Vec2* position = nullptr,
	            const MarkedParts& parts = {});
	/// A pointer event's fields: where, in the window and in a panel.
	/// @param type The event type.
	/// @param panel The handling panel.
	/// @param position The pointer.
	/// @return The event.
	static json pointerEvent(std::string_view type, const Panel& panel, Vec2 position);
	/// Adds the modifier keys held to a pointer event: `shift`, `ctrl`, `alt`, `cmd`, and `mod` (Cmd on macOS,
	/// Ctrl elsewhere, as in shortcuts).
	/// @param event The event, which receives them.
	void addModifiers(json& event) const;
	/// Keeps the modifier keys held after a key event: its own, with a modifier key it presses or releases.
	/// @param event The key event.
	void keepModifiers(const KeyEvent& event) noexcept;
	/// Follows Alt pressed and released with no other key or modifier between: the press a document's keys name
	/// "alt" (key hints, a menu bar's letters).
	/// @param event A key event.
	/// @return true if it is the release of an Alt pressed alone.
	bool altReleasedAlone(const KeyEvent& event) noexcept;
	/// Handles a mouse button on a built panel: press, release, click, double click, drop.
	/// @param panel The panel that holds the mouse.
	/// @param event The event.
	void mouseButton(Panel& panel, const MouseButtonEvent& event);
	/// Handles a press of the left button: it may become a click or a drag.
	/// @param panel The panel pressed.
	/// @param at Where.
	void pressed(Panel& panel, Vec2 at);
	/// Handles a release of the left button: a drop, or a release (wherever it is) and, over the panel pressed,
	/// a click (or a double click).
	/// @param panel The panel that holds the mouse.
	/// @param at Where.
	void released(Panel& panel, Vec2 at);
	/// Whether a panel keeps its clicks, as a toggle or a slider does (it changed its value), unless it has its
	/// own "onClick".
	/// @param panel The panel let go over.
	/// @return true if no click goes on.
	[[nodiscard]] bool keepsClick(Panel& panel) const;
	/// Runs "onDoubleClick" if this click is the second on the same handler soon after the first, else
	/// remembers it as a first.
	/// @param panel The panel let go over.
	/// @param clicked The panel whose "onClick" ran, or nullptr.
	/// @param at Where.
	void clickedAgain(Panel& panel, Panel* clicked, Vec2 at);
	/// Where a drag ends (land()).
	struct DropLanding {
		Panel* over = nullptr; ///< The drop target, or nullptr: nothing runs.
		Vec2 point{};          ///< Where it drops, in window units: the pointer, or where a carried part lands.
		bool carried = false;  ///< Its source was carried, so the drop's changes fly it (MorphCause::Drop).
		bool flick = false;    ///< It was thrown: `event.flick` and `event.at` are added.
	};
	/// Ends a drag: the source and the target lose their states, and the target gets "onDrop". A carried source is
	/// let go (Carry::release()): a flick drops on flickTarget()'s target with `event.flick` and `event.at`, or
	/// nowhere, and a drop of a carried source captures a Drop morph first, so the part flies to its new place.
	/// @param ended The press that became a drag.
	/// @param at Where it ended.
	void dropped(const Press& ended, Vec2 at);
	/// Lets go of a drag's carried part, if any, and finds where the drag drops: the target under the pointer, or for
	/// a flick flickTarget()'s, the target the pointer left losing its state.
	/// @param ended The press that became a drag.
	/// @param window The window it was pressed in.
	/// @return Where it drops.
	[[nodiscard]] DropLanding land(const Press& ended, Window& window);
	/// Where a flick drops: the target under where it lands, else the last one its path from the release crossed.
	/// The path is sampled at most maxFlickSamples times, so its cost is bounded whatever the throw.
	/// @param window The window it was thrown in; the target is always in it.
	/// @param released Where the pointer let go, in window units.
	/// @param landing Where the part lands, in window units.
	/// @return The target, or nullptr when the path crosses none: nothing runs and the part springs home.
	[[nodiscard]] Panel* flickTarget(Window& window, Vec2 released, Vec2 landing) const;
	/// The drop target at or above a panel: the nearest with "onDrop" that isn't disabled.
	/// @param panel The panel, or nullptr.
	/// @return It, or nullptr.
	[[nodiscard]] Panel* dropTargetFrom(Panel* panel) const;
	/// A drop target the drag left: its "dragOver" state, and a widget target's drop indicator, go.
	/// @param target The target, or nullptr.
	void leftTarget(Panel* target);
	/// Starts carrying the drag's source when it has momentum (Window::carry()), from where it was pressed.
	void startCarry();
	/// Cancels a carried drag (Escape, a tool turned on): the part springs home, the source and the target lose their
	/// states, and the release drops nothing. A drag that isn't carried goes on as before.
	/// @return true if a carried drag was cancelled.
	bool cancelCarriedDrag();
	/// Gives up the drag under way: the source and the target lose their states, and the release drops nothing.
	void giveUpDrag();
	/// Handles pointer moves while a panel holds the mouse: onDrag, drag and drop.
	/// @param panel The panel.
	/// @param event The event.
	void mouseMove(Panel& panel, const MouseMoveEvent& event);
	/// Starts a drag from the press's source once the pointer moved far enough: its "drag" data (or the widget's, for
	/// example a tab's), and its "dragging" state; no data from the widget, or an error, leaves nothing to drag.
	void startDrag();
	/// Updates the drop target under the pointer during a drag, and a widget target's drop indicator.
	/// @param at The pointer.
	void dragOver(Vec2 at);
	/// The panels the focus can move to inside a scope, in tab order: shown, with a record and not disabled,
	/// focusable or a text input, with a "tabIndex" of 0 or more (positive ones first).
	/// @param scope The scope.
	/// @param list true for an "arrows" scope: its nested "arrows" nodes are skipped; false for Tab: nested modal
	/// overlays are skipped.
	/// @return Them.
	std::vector<Panel*> focusables(Panel& scope, bool list);
	/// Where Tab moves: the last open modal overlay in the window of the key being delivered, else its root.
	/// @return It.
	Panel& modalScope();
	/// The window a panel is in: a portal's window for a portal's panel, else the main one.
	/// @param panel The panel, or nullptr for the window of the key being delivered.
	/// @return It; nullptr before the screen is built.
	[[nodiscard]] Window* windowOf(const Panel* panel) const noexcept;
	/// The window of the key being delivered: a portal's while one of its keys is, else the main one.
	/// @return It; nullptr before the screen is built.
	[[nodiscard]] Window* keyWindow() const noexcept;
	/// Resolves a key no panel resolved, against a window's focus: its "keys", the document's, the focus moves.
	/// @param window The window it was pressed in.
	/// @param event The event.
	void windowKey(Window& window, const KeyEvent& event);
	/// Moves the focus with the keyboard when no binding took the key: Tab and Shift+Tab, the arrows, Home
	/// and End inside an "arrows" node, Enter and Space on a focusable node, and mnemonics.
	/// @param from The focused panel, or nullptr.
	/// @param event The event.
	/// @return true if it did something.
	bool navigate(Panel* from, const KeyEvent& event);
	/// Moves the focus to the next or the previous tab stop, in the open modal overlay if any, wrapping round.
	/// @param from The focused panel, or nullptr.
	/// @param back true for Shift+Tab.
	/// @return true if there was a tab stop to move to.
	bool tabFocus(Panel* from, bool back);
	/// Handles Tab or Shift+Tab with no binding: the focus moves to the next or previous tab stop, unless a
	/// colour picker took it to move between its parts or a modifier keeps it for something else.
	/// @param from The focused panel, or nullptr.
	/// @param mods The modifier keys held.
	/// @return Whether it did something, or none if the key goes on as any other.
	std::optional<bool> tabKey(Panel* from, Mods mods);
	/// Opens a panel's context menu from the keyboard: its (or its nearest ancestor's) "onContextMenu", as a
	/// right click at its bottom start corner.
	/// @param from The focused panel.
	/// @return true if one ran.
	bool keyContextMenu(Panel& from);
	/// Handles any other key with no binding: Alt+letter is a mnemonic, and a key without modifiers acts on the
	/// focused panel (plainKey()).
	/// @param from The focused panel, or nullptr.
	/// @param key The key.
	/// @param mods The modifier keys held.
	/// @return true if it did something.
	bool letterKey(Panel* from, Key key, Mods mods);
	/// Clicks the node of a mnemonic letter (Alt+letter), anywhere in the open modal overlay if any, lists
	/// too.
	/// @param letter The letter.
	/// @return true if its "onClick" ran.
	bool pressMnemonic(char letter);
	/// Handles a key pressed without modifiers on the focused panel: Enter and Space click a focusable one, the
	/// other keys move in its list.
	/// @param from The focused panel.
	/// @param key The key.
	/// @param letter The key's letter, for a mnemonic, or '\0'.
	/// @return true if it did something.
	bool plainKey(Panel& from, Key key, char letter);
	/// Moves the focus inside the nearest "arrows" node above a panel with an arrow, Home or End, or clicks
	/// its item with a mnemonic.
	/// @param from The focused panel.
	/// @param key The key.
	/// @param letter The key's letter, for a mnemonic, or '\0'.
	/// @return true if the focus moved or a mnemonic's item was clicked.
	bool moveInList(Panel& from, Key key, char letter);
	/// The nearest panel, from a panel up, whose node declares "arrows".
	/// @param from The panel.
	/// @param record Receives its record.
	/// @return It, or nullptr if none.
	[[nodiscard]] Panel* arrowsList(Panel& from, const Record*& record) const;
	/// Clicks the item of an "arrows" node whose mnemonic is a letter.
	/// @param list The "arrows" node.
	/// @param letter The letter.
	/// @return true if an item's "onClick" ran.
	bool clickMnemonic(Panel& list, char letter);
	/// Focuses a panel after the update and its layout, if it still exists then.
	/// @param panel The panel, or nullptr for the first focusable node inside `scope`.
	/// @param scope The overlay to look in, when `panel` is nullptr.
	/// @param frames How many more frames to wait for `scope` to be laid out and shown.
	void focusLater(Panel* panel, Panel* scope, int frames = 2);
	/// Runs the focus change focusLater() scheduled, after the update: unless it was cancelled, gives way to a
	/// node that took the focus since, or the overlay is still to be laid out (then it waits another frame).
	/// @param frames How many more frames to wait for the overlay to be laid out and shown.
	/// @param focusedThen The panel focused when it was scheduled (compared, never used).
	void focusScheduled(int frames, const Panel* focusedThen);
	/// The node an overlay's focus goes to: its first "autofocus" focusable node, else its first focusable
	/// node, else itself.
	/// @param scope The overlay.
	/// @return It.
	Panel* firstFocus(Panel& scope);
	/// Where the focus was, and was going, when a "focus" step ran (compared, never used).
	struct FocusThen {
		const Panel* focused = nullptr;   ///< The panel focused.
		const Panel* returning = nullptr; ///< The one a closing menu or dialog was giving the focus back to.
	};
	/// Runs a "focus" step after the update: unless a later step, a node that took the focus since, or a focus
	/// scheduled after it elsewhere wins. The focus given back by what closed before the step doesn't.
	/// @param path The node's path.
	/// @param step Its number among the steps (focusSteps_).
	/// @param scheduled focusLater() calls before it (focusSchedules_).
	/// @param then Where the focus was when it ran.
	void focusStepNow(const std::string& path, std::uint64_t step, std::uint64_t scheduled, const FocusThen& then);
	/// Follows a modal overlay opening: it keeps who had the focus, and its first focusable node gets it unless
	/// a "focus" inside it is scheduled already.
	/// @param overlay The overlay.
	void modalOpened(Panel& overlay);
	/// Follows a modal overlay closing: the focus goes back where it was before it opened, if it was inside.
	/// @param overlay The overlay.
	void modalClosed(Panel& overlay);
	/// Lets a dialog opened from a closing one, in the same update, keep the focus that is coming to it: it will
	/// give it back where the closing one would have.
	/// @param overlay The closing overlay.
	/// @param previous Who had the focus before it opened.
	/// @return true if such a dialog has the focus coming.
	bool handOverFocus(const Panel& overlay, Panel* previous);
	/// Runs shortcuts ("keys") and "onKey" for a key pressed on a focused panel.
	/// @param panel The panel.
	/// @param event The event.
	void key(Panel& panel, const KeyEvent& event);
	/// Sets a visual flag on a panel and its ancestors (like CSS :active), refreshing them.
	/// @param from The innermost panel.
	/// @param flag Which flag.
	/// @param on Its value.
	void setFlagUpwards(Panel* from, bool Record::* flag, bool on);
	/// Sets a visual flag on one panel, refreshing it.
	/// @param panel The panel, or nullptr.
	/// @param flag Which flag.
	/// @param on Its value.
	void setFlag(Panel* panel, bool Record::* flag, bool on);
	/// Closes the open overlays that close on a click outside them.
	/// @param position The click, or nullptr for Escape (closes them all).
	/// @param window Only those in this window (a click or Escape there), or nullptr for every one.
	void dismissOverlays(const Vec2* position, const Window* window = nullptr);
	/// Whether a click or Escape closes an overlay: one open, shown, that closes on a click outside, in the window it
	/// happened in (where the app has portals), and that the click isn't inside (clickKeepsOpen()).
	/// @param panel The overlay's panel.
	/// @param record Its record.
	/// @param position The click, or nullptr for Escape.
	/// @param window The window it happened in, or nullptr for every one.
	/// @return Whether it closes.
	[[nodiscard]] bool dismissedBy(const Panel& panel, const Record& record, const Vec2* position,
	                               const Window* window) const;
	/// Sets an open overlay's "open" state to false, unmarked (dismissOverlays() marks them all once).
	/// @param record The overlay's record, which has an "open" state path.
	/// @return Where in the state it wrote, or std::nullopt when the path failed (reported).
	[[nodiscard]] std::optional<json::json_pointer> closeOverlay(const Record& record);
	/// Tells whether a click is on an overlay or on its anchor, which toggles it itself, so it stays open.
	/// @param panel The overlay.
	/// @param record Its record.
	/// @param position The click.
	/// @return true if the click leaves it as it is.
	[[nodiscard]] bool clickKeepsOpen(const Panel& panel, const Record& record, Vec2 position) const;

	ViewEngine& engine_;          ///< The runtime.
	Press press_;                 ///< The press in progress.
	Click lastClick_;             ///< For double clicks.
	std::string chord_;           ///< The chord in progress (chord()).
	ChordForms chordForms_;       ///< The document's chords, normalised (runDocumentKeys()).
	bool keyResolved_ = false;    ///< The focused panel resolved the press the window is about to get.
	bool keyUsed_ = false;        ///< See keyUsed().
	bool pressing_ = false;       ///< A key of press() is being delivered: no binding runs for it.
	Window* keyWindow_ = nullptr; ///< The portal's window whose key is being delivered, or nullptr (keyWindow()).
	/// An open modal overlay, and who had the focus before it.
	struct Modal {
		Panel* overlay = nullptr;  ///< The overlay.
		Panel* previous = nullptr; ///< The focus before it opened (nullptr: none, or destroyed since).
	};
	std::vector<Modal> modals_; ///< Open modal overlays, the last opened last.
	/// What focusLater() will focus (nullptr: forgotten, destroyed meanwhile).
	struct FocusLater {
		Panel* panel = nullptr; ///< The panel, or nullptr to look inside scope.
		Panel* scope = nullptr; ///< The overlay.
		bool pending = false;   ///< Scheduled.
		bool cancelled = false; ///< A target was destroyed meanwhile.

		/// What it will focus, or look inside.
		/// @return The panel, else the scope.
		[[nodiscard]] Panel* target() const noexcept { return panel ? panel : scope; }
		/// Tells whether it is scheduled and will run.
		/// @return true if pending and not cancelled.
		[[nodiscard]] bool live() const noexcept { return pending && !cancelled; }
	};
	FocusLater focusLater_;            ///< The focus change scheduled by focusLater().
	std::uint64_t focusSteps_ = 0;     ///< focusStep() calls so far.
	std::string focusPath_;            ///< The path of the latest focusStep().
	std::uint64_t focusSchedules_ = 0; ///< focusLater() calls so far.
	bool capsLock_ = false; ///< Whether caps lock was on at the latest key event: bindings update on a change.
	Mods modifiers_;        ///< The modifier keys held, from the latest key or button event: pointer events carry them.
	bool altAlone_ = false; ///< Alt is held, and nothing else was pressed since (altReleasedAlone()).
	/// The connections connect() made to the window's signals (0: none).
	struct WindowHooks {
		Connection resized = 0; ///< onResize.
		Connection key = 0;     ///< onKey.
		Connection button = 0;  ///< onMouseButton.
		Connection display = 0; ///< onDisplay.
		Connection device = 0;  ///< onDevice.
		Connection drop = 0;    ///< onDrop.
		Connection tool = 0;    ///< onToolChanged.
	} windowHooks_;             ///< See WindowHooks.
};

} // namespace affresco::format
