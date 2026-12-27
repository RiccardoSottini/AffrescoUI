# Accessibility

Every AffrescoUI window hands its screen to the platform's accessibility API, so VoiceOver (macOS), Narrator
(Windows) and Orca (Linux) read and drive it like a native application, and in a browser to the page itself, so any
screen reader there reads it as a page. This page says how, what the automated tests
check through each platform's API, and what the maintainer checks by ear before a release.

## What a screen exposes

A node with a `role` (given, or one from its type: see `SCREEN_FORMAT.md`, "Every type: focus and accessibility")
becomes an element of the window's tree:

| What | From |
|---|---|
| Role | `role`, or the type's: `button`, `checkbox`, `slider`, `textbox`, `text`, `img`, `tab`, `tree`, `dialog`, ... |
| Name and description | `label` (else the node's text, the labels inside it, its `tooltip`) and `description` |
| Value | a slider's number with its minimum, maximum and step; a toggle's checked state; a field's text |
| States | `isOpen` (expanded), `selected`, `disabled`, and whether it has the focus |
| Live region | `live: "polite"` (toasts: the built-in `toast` is one) or `"assertive"`: new text is read without moving the focus |
| Text field | its text (never a secret's), its placeholder, the caret and the selection |
| Rows, cells and tabs | a list's rows as options, a tree's as tree items with their level, a table's as rows of cells under column headers with how they are sorted, a strip's tabs: each with its name, its place among the others, whether it is selected, and its actions |
| Actions | press (its `onClick`), increment and decrement (a slider), expand and collapse (an `isOpen` node), focus |
| Bounds | in screen points: the platform scales them on HiDPI displays |

A list, a tree or a table shows only the rows in view, so only those, with the few just out of view, are elements, each
told as "12 of 1,000". Moving on brings the next ones into view and into the tree.

Updates are incremental: after a frame that changed something, the window sends only the elements whose role, name,
value, state or bounds changed (`modules/render/src/platform/AccessKitTree.cpp`). They are bounded (at most 20,000
elements and 16 KiB of text per element) and never wait for the assistive technology: AccessKit answers it from the
last tree it was given. Actions it asks for are queued and run on the UI thread in the next frame, as a click would.

## In a browser

An app in a browser is drawn in a canvas, which a screen reader can't look into. So the page holds, over the canvas, an
element for each one of the window's tree: not seen, but in its place, with its role, name, value and state in ARIA's
terms (`modules/render/src/platform/web/Access.js`). It is there from the start, in every page, with nothing to turn on.

- **Reading.** Headings, landmarks, lists, tables and live regions are the browser's own to a screen reader, so its
  shortcuts work. Where the screen's nesting isn't what ARIA allows (a button in a button, an option in no list), the
  element's place or role changes for the page only (`PageTree.hpp`).
- **Acting.** A press, a new value, opening and closing go through the same input as a click or a key. The focus is one:
  when the window's moves by keyboard the page's follows it, and the other way round.
- **Typing.** A text field is a real `<input>` or `<textarea>`, which has the page's focus while the app's field has the
  window's. So the browser's correction, composition, dictation, paste and password managers work, and a phone shows the
  keyboard the field asks for. The app's field still decides: its `maxLength`, `accept` and its own `onChange` apply to
  what arrives, and the page then holds what it made of it (`PageField.hpp`).
- **Secrets.** A secret field is a password field that holds dots, as many as its characters: the text itself never goes
  back to the page.
- **Its cost.** Only the elements that changed are touched, and the browser gets at least nine tenths of the time. In
  headless Chromium on a Mac, a frame that changes one text takes 1.4 ms of the page's main thread with the layer and
  1.0 ms without; one that scrolls ten rows of a list of a thousand, 1.8 and 0.9 ms; one that changes nothing, the same
  (`check_access.mjs --cost`). A page that doesn't want the layer sets `Module.accessibility = false` before the program starts.

`node tools/web/check_access.mjs` reads and drives two apps through it in Chromium and WebKit, and checks the page
against axe's rules when axe-core is installed.

## Pointing with the keyboard

When an app asks the person to point at part of the screen (`Window::pick()`), the keyboard does all the mouse does.
It starts on the focused panel (else the first one offered), outlined with its name in a caption beside it:

| Key | Does |
|---|---|
| Up | the panel holding it |
| Down | its first panel inside |
| Left, Right | the panel before or after it, at the same level (it stops at the ends) |
| Tab, Shift+Tab | the next or previous panel in the screen's order (it wraps) |
| Enter, Space | picks it (when let go) |
| Shift+Enter, Shift+Space | adds it and goes on, when the app lets the person point at several (`Window::pickMany()`); again takes it off |
| Escape, right click | cancels (when let go) |

The caption is a polite live region, read as it changes; for now only the window's own layer carries it, so a screen
reader doesn't read it yet, as for a `confirm` question.

## Seeing a list another way

People think of the same things in different layouts: one finds tasks by their day, another by their stage, another
in a sorted table. A lens lets the person see any list of any app in the layout they think in, without the app being
written for it and without changing it ([Lenses](SCREEN_FORMAT.md#lenses-any-list-seen-another-way)).

The person rests the pointer on a list and presses Mod+Shift+L. It works everywhere the app doesn't bind that chord
itself, over the list under the pointer, else the one that holds the focus, so the keyboard alone reaches it. A bare L
is never the chooser's: it stays the app's, or the text's in a text field or terminal. The list is outlined and a strip opens beside it:

| Key | Does |
|---|---|
| Left, Right | the lens before or after (Original, then the ones the list fits), wrapping at either end |
| Tab, Shift+Tab | the next or previous chip (which field plays a role: "Date: due") |
| Space, Enter, Left, Right on a chip | the chip's next field |
| Enter | shows the list through the selected lens |
| Escape, a click outside | closes the strip, changing nothing |

The strip opens on the lens the list shows now (Original when none), and each chip on the field that plays its role now.
Keys act when they are let go, and only presses the person made while the strip was open count. While it is open, the
app hears no key or pointer. The strip is a `toolbar`, its lenses a `listbox` of `option` elements (the current one
`selected`), and each chip a `combobox`. As with a `confirm` question, they are in the window's own layer, which a
screen reader doesn't read yet.

When the pointer rests on a list for 600 ms, a small mark in its top-right corner says a lens can be chosen there; it
goes when the pointer leaves. It never takes a click from the list. A lens's own drawing (its table, board, calendar
or gallery) is made of ordinary nodes, with the roles and names of any screen; the calendar starts its weeks on the
locale's first day. When the lens changes, the items fly to their new places with Morph; with reduced motion
(below) the new layout shows at once.

## Changing an app by hand

The person can change any app while it runs: move a part, put parts away, make a field filter a list
([The Toolbox](SCREEN_FORMAT.md#the-toolbox-changing-an-app-by-hand)).

The Toolbox's keys are chords of Mod (Cmd on macOS, Ctrl on Windows and Linux) and a letter, so typing never switches
a tool: a bare letter does nothing to it. Mod+T shows the Toolbox when the app takes no Mod+T itself and no text field
or editor has the keys; Mod+Shift+T shows or hides it unless the app binds that key itself (with a tool on, always).
While it shows:

| Key | Does |
|---|---|
| Mod+V, Mod+A, Mod+S, Mod+L, Mod+F, Mod+D, Mod+P | Use, Ask, Sculpt, Lens, Forms, Draw, Style (each only when the strip shows it, even while a text field or editor has the keys). No tool is on C, so Mod+C always copies |
| Escape | back to Use; from Use, closes the strip |
| Mod+/ | shows or hides the line of every chord the strip takes |
| Mod+T | closes the strip |

Outside the strip, Mod and a letter keep their usual meaning (copy, paste, save, find). The strip and the corner mark
show each chord the platform's way: "⌘L" on macOS, "Ctrl+L" elsewhere.

In Sculpt, every gesture has its keys:

| Key | Does |
|---|---|
| Tab, Shift+Tab | moves the halo to the next or the previous part |
| Alt and an arrow | moves the haloed part one place among its siblings: Left or Up earlier, Right or Down later |
| Alt+Shift and an arrow | moves the haloed part into the previous or the next container of the same kind (row, column, grid or stack) |
| Delete, Backspace | removes the haloed part (a tucked one comes back instead) |
| Shift+Delete | puts the haloed part away into its parent's More drawer |
| Mod+Enter | cuts the haloed part out into a window of its own |
| Escape | drops a drag, a resize or a stroke under way |

The halo carries a bar with the part's name and three buttons, "Put away", "Remove" and "Cut out" (the last only when
the part can be cut out), each a `button` named with the part ("Remove sidebar") and described by its keys, in a
`toolbar` named "Sculpt". A part whose size the document sets has resize handles at its edges and corners, each a
`separator` named by its edge ("Resize from the right edge", "Resize from the bottom right corner"). A gesture Sculpt can't make, or one with nothing
to do, says why in the note ("Already last in its row.", "The top part can't move: it is the app itself.").

A tucked part stays reachable: its parent's More button is an ordinary button in the focus order, and its menu lists
each tucked part by its name. While Sculpt is on, the app hears no key or pointer, so a key meant for the Toolbox never
reaches the app by mistake; Use gives them back. The strip is a `toolbar` named "Tools", of `radio` buttons named by
their tool with the description "Command S" (macOS) or "Control S" and the like, the current one checked; the corner
mark is a `status` that says which tool is on ("Sculpt is on. Command T: tools"), and Sculpt's note, which says why a
gesture was refused, is a live region. Like the lens chooser, they are in the window's own layer, which a screen reader
doesn't read yet. Each gesture is a revision with a message that says what it did ("Sculpt: moved …"), read in the
Changes window and undone there.

## Drawing with the keyboard

A person can draw on an app to ask for a change there ([Drawing to ask](SCREEN_FORMAT.md#drawing-to-ask)): the
Toolbox's Draw (Mod+T, then Mod+D), when the app's assistant takes a drawing. Saying *here* needs no pointer: the
keyboard marks a place in a container without a stroke, and the words are typed in the assistant as for any request.

| Key | Does |
|---|---|
| Tab, Shift+Tab | the next or previous container the app offers, outlined with its caption |
| Left, Right (a row) or Up, Down (a column) | moves the line where a new part would go between the container's parts |
| Enter | marks that place; Enter again ends the drawing, and the assistant opens with it |
| Backspace | takes back the last mark or stroke |
| Escape, right click | cancels the drawing, always |

The caption says where the place is ("In Sidebar · after Archive (5 of 5)") and is a polite live region, read as it
changes; like a pick's, it is in the window's own layer, which a screen reader doesn't read yet. While drawing, the app
hears no key or pointer, so a key meant for the drawing never reaches the app. The drawing becomes a chip in the
assistant's composer ("Drawing · 2 marks") whose description lists the marks in words, and which can be removed like
any other. A proposal that answers it says on its card, in words, whether it landed where the person drew.

## An app in another form

Some people find a full app hard: too many parts at once, text too small to find the one control they need. Others work
in a narrow window beside another app, or at a large zoom where the full layout no longer fits. An app can be written
in more than one form ([Forms](SCREEN_FORMAT.md#forms-one-app-many-shapes-of-itself)): a mini player with only the
cover, the title and play, a single column instead of a board. Narrowing the window, or zooming in, changes it by
itself into the form written for that size, with the same data and the same actions: nothing is lost by choosing the
simpler one.

The person can also keep a form whatever the window's size. The Toolbox's Forms tool (Mod+T, then Mod+F;
Mod+Shift+T opens the Toolbox even while a text field has the keys) is offered when the app has forms, and opens a
chooser:

| Key | Does |
|---|---|
| Left, Right | the choice before or after: *Auto* (by size), each form, *Full*, wrapping at either end |
| Mod+Alt+Left, Mod+Alt+Right | the same, in any chooser, even while a text field has the keys; the form chosen shows at once, a look |
| Enter | shows the app in the chosen form, and keeps it for this app |
| Escape, a click outside | closes the chooser and puts back the form that was showing, changing nothing |

Each form is listed with its note, which says what it keeps, and the window sizes it is shown at ("compact · ≤ 640
wide") when its `when` asks only for sizes. While the window shows a pinned form, the corner mark names it ("Pinned
form: compact"), and the option marked in the chooser is the pinned one. As with the lens strip, keys act when they are let go,
and the app hears no key or pointer while the chooser is open. The choice is kept for the app, on this computer, and
comes back when it opens; *Auto* gives the choice back to the window's size. A form is made of ordinary nodes, with
the roles and names of any screen. When the form changes, the focus stays on the same part if the new form has it,
and parts fly to their new places with Morph; with reduced motion (below) the new form shows at once.

## A part in a window of its own

The control a person uses most can sit in a small window of its own, always at hand, instead of in a large window they
must find, scroll and zoom: a player's transport, one card, the lights of one room
([Portals](SCREEN_FORMAT.md#portals-any-part-in-a-window-of-its-own)). In Sculpt (Mod+T, then Mod+S), the halo
outlines a part, and Cut out on its bar, or Mod+Enter, opens it in a portal, live: the same part, with the same roles,
names and keys.
The app's window can then be closed: the app runs on behind its portals.

A portal is a window with its own accessibility tree, whose root is the part, and its own focus: Tab moves through the
part's controls, and a key goes to the focused one, then to the part's ancestors' keys, then to the app's. A portal
never takes the focus when it opens, so typing elsewhere goes on where it was; the person gives it the focus by
clicking it or with the system's own way of moving between windows. Its frame has a keyboard path:

| Key | Does |
|---|---|
| Mod+W | closes the portal (the frame's Close) |
| Mod+Shift+O | shows the app's window again (the frame's "Open the app") |

The frame's bar, with the app's and the part's names, "Keep on top", "Open the app" and Close, shows while the pointer
rests on the portal or it has the focus; each control has its role and name. Like the Toolbox, it is in the window's own
layer, which a screen reader doesn't read yet; the keys above reach its actions without it. A part that is gone from the
app (a revision removed it, or its record left the list) says so in its portal: "This part is no longer in the app".

## Backdrop, elevation and momentum

A part can blur what is behind it, stand raised on a shadow, or move on a spring when it is dragged
([Backdrop, elevation and momentum](SCREEN_FORMAT.md#backdrop-elevation-and-momentum)). Each is chosen so that it
never costs anyone the app:

- **Reduced transparency.** When the system asks for less transparency, a part with a backdrop draws its colour
  opaque: nothing behind it shows through. A screen reads the same setting as `window.reducedTransparency`, and the
  window follows it while it runs.

  | Where | The setting read |
  |---|---|
  | macOS | System Settings, Accessibility, Display, "Reduce transparency" |
  | Windows | Settings, Personalization, Colors, "Transparency effects" off |
  | The web | the browser's `prefers-reduced-transparency: reduce` |
  | Linux, BSDs | none, as for reduced motion: a backdrop stays translucent |

- **Contrast.** The checker warns when text on a translucent part with a backdrop falls under a contrast of 4.5:1
  (WCAG AA) over a black and over a white background, the two extremes of what can be behind it. The Style tool makes
  a part 80% opaque, so text on it stays readable over anything.
- **Momentum and reduced motion.** With reduced motion (below), a part with momentum follows the pointer exactly while
  it is dragged, and lands at once, with no spring, lag or flight. A flick still lands where it is thrown: it is the
  person's input, not an animation. Momentum changes no key: a card moved with the keyboard moves as it does without.
- **Styling is a picture.** The accessibility tree, roles, names, bounds and focus are the same with any backdrop,
  elevation or momentum, or none.

**Style by hand.** The Toolbox's Style (Mod+T, then Mod+P) outlines the part under the pointer, and a click opens its
chooser. Both are the window's own: the keyboard points as in
[Pointing with the keyboard](#pointing-with-the-keyboard), and the chooser has the lens chooser's keys: Tab and
Shift+Tab move between Apply and the chips (Translucent, Elevation, Momentum for a part that can be dragged, Corners,
Opacity, and the theme's padding, gap, text size and text colour where they apply), Left and Right change the chip,
Enter on Apply applies, Reset takes the part's own style off, Escape closes changing nothing. The caption names what
a choice changes, and how many parts it reaches ("All 12 cards").

Each choice is one revision with a message that says what it did ("Style: made card translucent"), read in the
Changes window and reverted there. Mod+Z undoes the latest choice, unless the app binds Mod+Z itself. Like the other
choosers, it is in the window's own layer, which a screen reader doesn't read yet.

## Reduced motion

Changes to a running app animate by themselves ([Morph](SCREEN_FORMAT.md#morph-changes-that-move-by-themselves)).
When the system asks for less motion, nothing moves: every change shows at once, as its final frame. A screen reads
the same setting as `window.reducedMotion`, for its own `animate` steps. The window follows the setting while it
runs.

| Where | The setting read |
|---|---|
| macOS | System Settings, Accessibility, Display, "Reduce motion" |
| Windows | Settings, Accessibility, Visual effects, "Animation effects" off |
| The web | the browser's `prefers-reduced-motion: reduce` (which follows the system's own setting) |
| Linux, BSDs | none: reading it needs the desktop's settings portal over D-Bus, so motion stays full |

`AFFRESCOUI_MORPH=0` turns Morph off for a whole process on every system, Linux included, and `"morph": false` turns
it off for one part of a screen. Morph never changes what assistive technology reads: the accessibility tree, the
bounds and the focus are those of the final layout from the first frame of a change.

## The backend (decision D8)

| OS | API | How | Why |
|---|---|---|---|
| macOS | NSAccessibility | AccessKit's subclassing adapter on the GLFW content view | One tree-to-API mapping kept by the AccessKit project (used by egui, Slint, Bevy); writing an `NSAccessibilityElement` per node by hand would duplicate it |
| Windows | UI Automation | AccessKit's adapter; the window's procedure is subclassed (`SetWindowSubclass`) to answer `WM_GETOBJECT`, so GLFW is untouched | A native UIA provider is several COM interfaces per pattern; AccessKit implements them |
| Linux, BSDs | AT-SPI over D-Bus | AccessKit's unix adapter, which runs on its own thread: it reads the last tree handed over and queues actions | AT-SPI over D-Bus by hand means a D-Bus binding and the AT-SPI protocol; AccessKit brings both |

| Browsers | The page's own elements, with ARIA | An element per node over the canvas, changed by a script of the module's | A page has no other API; AccessKit has no library for it |

AccessKit's C bindings ship prebuilt static libraries for each platform and architecture, so no Rust toolchain is
needed: CMake downloads the release pinned by its SHA-256 (`cmake/AffrescoUIAccessibility.cmake`).
`-DAFFRESCOUI_ACCESSIBILITY=OFF` builds without it, and windows then expose nothing.

## Checked through the API (automated)

| Test | What it reads | Where it runs |
|---|---|---|
| `tests/unit/accessibility_os.cpp` | the tree the platform gets: ids that last, values and ranges, a field's selection, bounds, `isOpen`, `selected`, `disabled`, `live`, the actions allowed, and running them | every platform, headless |
| `tests/unit/accessibility_rows.cpp`, `accessibility_reader.cpp` | the rows, cells and tabs, their places and actions, and what changed since the tree was last read | every platform, headless |
| `tests/unit/page_tree.cpp`, `page_field.cpp` | what a browser's page is told, and what an edit of its field does | every platform, headless |
| `tools/web/check_access.mjs` | the page's elements, as a browser reads them: roles, names and places; a press, typing and axe's rules | Chromium and WebKit, by hand |
| `tests/unit/window/accessibility_mac.cpp` | NSAccessibility, as VoiceOver reads it: roles (`AXStaticText`, `AXButton`, `AXCheckBox`, `AXSlider`, `AXTextField`), names, help, values, the caret, frames in screen points, press and increment, updates after a change, a disabled element, a hidden panel leaving the tree | macOS: `ctest -R window` locally; CI builds it |
| `tests/unit/window/accessibility_windows.cpp` | UI Automation, as Narrator reads it: control types, names, the RangeValue pattern, bounds in physical pixels, Invoke and Toggle | Windows: compiled in CI; it runs on a desktop with OpenGL 4.1 (`ctest -R window`), which CI's runners lack |
| `tests/unit/window/accessibility_linux.cpp` | AT-SPI, as Orca reads it: roles, names, the Value interface, a press through the Action interface | Linux CI under Xvfb with at-spi2-core (`AFFRESCOUI_ATSPI=1`); skipped where no accessibility bus is up |

The focus moving between elements isn't asserted through the platform's API: a hidden test window is never the key
window, and the platforms report focus only for that one. The tree's focus is checked in `accessibility_os.cpp`.

## Checked by ear (the maintainer, before a release)

With VoiceOver (Cmd+F5), Narrator (Ctrl+Win+Enter) and Orca (Super+Alt+S), on the Kanban template and on Forge:

1. Tab through the window: each control is announced once, with its role and name, in tree order.
2. The activity bar's views are read as tabs, the selected one as selected; the editor tabs likewise.
3. In the explorer tree, an item reads expanded or collapsed, and the screen reader's expand command opens it.
4. A slider reads its value and changes by one step with the screen reader's increment.
5. In a text field, moving the caret and selecting text are read.
6. A toast (Forge: run "Reindex Folder") is read without the focus moving.
7. A dialog (Forge: delete a file) is announced with its title, and its buttons are reachable.
8. On a HiDPI display, the screen reader's highlight lines up with each element.
9. Disabled elements are read as dimmed or unavailable.
