# RFC 0007: One app on every device

- **Issue:** none yet
- **Author:** the maintainer
- **Changes:** the modules (a second platform layer, a new module `html`, a phone player), the live link between a
  person's devices, the security model (what a device may receive); no new key in the screen format
- **Builds on:** SCREEN_FORMAT.md, "Devices" and "Forms"; RFC 0005 and RFC 0006 (the language)

## The problem

An app is one Lisp program or JSON document. Today it runs natively on macOS, Windows and Linux, and in a browser. A
phone can open a running app in its browser from a scanned code. What is missing:

- **No native phone.** Nothing runs on iOS or Android outside a browser. An app can't be on a phone when the computer is
  off.
- **The browser shows pixels only.** The whole engine draws on one canvas: a screen reader finds nothing in it, and the
  browser's own text fields, autofill, find and selection don't work.
- **One app, one window per device.** Two computers can't share a running app. What the person is in the middle of (a
  half-written text, a selection) stays on the device where it began, and a part of an app can leave its window but
  not its computer.

The aim: **write an app once, in Lisp or JSON, and use it natively on a computer, on a phone and in a browser, on
several of them at once, with no build step for each.**

Out of scope: publishing in an app store; a device that merges changes made while its home was away for days; an app's internet connections (`connections`) on a phone by itself, see "Open questions".

## The design

### One meaning, two outputs

The engine stays the only thing that understands an app: the language, the budgets, the permissions, the history and
the layout exist once, in C++, and are compiled for each system (WebAssembly in a browser). What comes out has two forms:

```
 Lisp or JSON  →  evaluate, reconcile  →  the panel tree, laid out  ─┬→  a picture: draw steps → OpenGL / OpenGL ES
                 (one engine, everywhere)                            └→  a meaning: roles, names, values, actions
                                                                          → screen readers, real text fields, HTML
```

- **The picture** is what every device shows: the same pixels, themes, Morph and golden images. It isn't tied to
  OpenGL: a frame is recorded as seven kinds of draw step with no OpenGL in them, so Metal, Vulkan or WebGPU can
  take its place when there is a reason.
- **The meaning** is a second output of the same tree. It exists today for desktop screen readers. This RFC takes it
  to the browser as HTML elements, and lets a browser show an app **as HTML instead of a canvas**.

A program is never compiled to JavaScript, Swift or Kotlin. That would be a second implementation of the language, with its
budgets and its security to build and keep equal.

### 1. Native on phones

**The platform layer becomes a choice.** `platform::Platform` has one implementation, GLFW. It gets a second, SDL 3, chosen by
`AFFRESCOUI_PLATFORM` (`glfw` or `sdl`; `sdl` is the only one on iOS and Android, and builds on a desktop too, which is
how most of it is tested):

| What | On a phone |
|---|---|
| Drawing | OpenGL ES 3.0, the backend the browser build already uses. iOS: the system's framework. Android: the system's driver |
| Touch | The engine's own gestures (tap, hold, scroll, pinch), fed with the system's fingers |
| Keyboard | The system's, of the kind the field asks for (`TextEntry`), with composition for Japanese, Chinese and Korean |
| Screen | `window.device`, `window.pointer` and `window.safeArea` hold the phone's, the keyboard's height included |
| Life | In the background nothing is drawn and no timer runs. Going there saves the state |
| What a phone doesn't have | Windows, native menus, processes, terminals: reported as missing, as in a browser |

**The player, `apps/mobile`.** One application, "AffrescoUI", for iOS 16.3 and Android 9 or later. It holds the example
apps and opens them natively: they run on the phone alone, with their records in the phone's own storage and their
history. Its first screen is itself an AffrescoUI app (the apps, "Join a running app"), in Lisp and JSON.

**Joining from the player.** On an iPhone the player reads the code on the computer's screen with the camera. On Android,
and on an iPhone that opened the page in its browser, the page offers "Open in AffrescoUI", which hands the code to the
player. Read by the player's camera, a code never goes through a web page, which closes the one gap of the browser
route: someone changing the network's traffic while the page loads.

**Every example app has a phone layout,** a form of its own (SCREEN_FORMAT.md, "Forms") chosen by the size and the pointer:
the same app as a phone would have it, not the wide one squeezed. It is the same in the player, in a phone's browser and in a narrow window.
Sign in, a single card, adapts to the width instead.

### 2. In a browser: the same picture, accessible, and as HTML

**The same picture as the desktop.** At one size and scale, an app in a browser shows what it shows on the desktop: same layout,
text and colours. A check draws every app both ways and compares. For that to be what a visitor sees:

- the app fills the page: no header, footer or status line around it; loading and errors show over it;
- the site's front page is the Launcher itself, with every example app; an app opens in the page with its own address, so back,
  reload, a bookmark and a new tab work as people expect;
- the browser build doesn't ask to allow what no browser can do (programs, terminals, local sockets): those are missing, and the
  app says so where it matters. What a browser can do is asked when the person first uses it, not before the app shows.

**A layer of elements over the canvas, always on.** Each part with a meaning gets an HTML element in its place, unseen,
with its role, name, value and state; pressing or focusing it acts on the app. Only what changed is updated. The rows of
lists, tables and tabs join the tree, on every platform. ARIA allows less nesting than an app does (nothing inside a button, an
option only in a list), so an element's place or role may differ from the app's own there.

**A real text field.** The field with the focus is a real `<input>` or `<textarea>` in its place: composition,
autofill, the phone's keyboard, dictation and paste are the browser's own. An edit there reaches the app's field as the keys and
pastes that would have made it, so its limits and events are the same, and the page then holds what the app made of it. Of a
long text the page has the lines around the caret. A password is dots there.

**The HTML view, `?view=html`.** The same engine runs without a canvas and writes the app as HTML elements and CSS:
text is text, so find, selection, translation and zoom work. It is a second *look*, not a copy: positions, colours and fonts come
from the engine's layout, while wrapping and scrolling are the browser's. RFC 0008 builds on it: the same HTML, made by a
server, shows an app before the engine has loaded.

| | Parts | In the HTML view |
|---|---|---|
| Clean | rows, columns, stacks, grids, labels, buttons, fields, switches, sliders, lists, images, overlays | elements |
| With loss | rich text, shadows and blurs of some kinds, some transitions | elements, simpler |
| Drawn only | canvas, code editor, 3D, timeline, node graph, terminal | a small canvas of their own, or a labelled box where that can't be |

In the example apps 3,019 of the 3,147 parts written are clean, 86 lose something and 42 are drawn only; but 11 of the 14
apps have at least one that is drawn only. So the canvas stays the default, and `affrescoui check --html` tells an author which
parts of an app would be drawn or simplified.

**A smaller download.** Each app loads its own assets instead of every app's, the files are compressed (Brotli over HTTPS, gzip on the local network), and the
features an app doesn't use stay out of the first download where that proves worth it.

### 3. One app, several devices

The home (where the app was opened) keeps the only history, records and services, as today. New:

- **Another computer joins.** The panel with the code also gives it as a link to copy. The Launcher's "Join a running app",
  or `affrescoui_launcher --join <link>`, opens the app in a native window on the other computer.
- **Continue there.** The panel lists the devices; "Continue there" sends what the person is in the middle of: the places of
  the state that are each device's own (`devices.own`), the field with the focus, its text and its caret, and where the lists
  are scrolled. On a device, "Continue at the computer" offers the same to the home, which takes it only once the
  person accepts it there.
- **A part on another device.** Sculpt's "Cut out", which puts a part of an app in a window of its own, asks where while a
  device is connected: this computer, or one of the devices. That device then shows the part alone, live, filling its screen, with a way
  back to the whole app.
- **Sounds play once.** What plays because of the state (a track) plays at the home. A sound a press makes plays where the
  person pressed.

These are acts of the person, in the host's own interface. **There is no step, key or message an app or an agent could use to
start any of them.**

### The messages

They are added to the devices' protocol. A home drops a device that sends a type it doesn't know, so each end says in its first
message what it can do (`can`), and nothing else is sent to it.

| Message | From | Fields |
|---|---|---|
| `continue` | either | `state` (own places and values), `focus` (`#id`, `text`, and an editor's `caret`), `scroll` (`#id` to offset) |
| `show` | home | `part`: `address` (`#id`), `item` (a record's id, optional), `name`; `null` for the whole app |
| `left` | device | the part shown was closed on the device |

## The alternatives

- **Translate every app to HTML and to native views, with no engine-drawn picture.** It gives the best text and accessibility for
  free. But canvases, editors and 3D need the engine anyway, so it adds three renderers and removes none, and every feature would be
  built four times. Systems that did it show the cost: one mature document-driven UI has 1,024 shared test cases, of
  which its renderers cover 1,010, 993, 921 and 296.
- **HTML as the only browser output.** One large toolkit had an HTML renderer beside its canvas and removed it: it imitated drawing
  commands in HTML. Ours starts from meaning, not from drawing, which is the reason to try it; but it can't show most of
  the example apps whole, so it is a second view, not the only one.
- **Compile the Lisp to JavaScript.** Tens of kilobytes instead of megabytes, and a second language implementation. It stays
  possible for exporting a frozen, read-only page.
- **Metal, Vulkan or WebGPU now.** OpenGL ES 3.0 works on both phones: it was tried on iOS 27 in the simulator, where a test app
  drew with ES 3.00 shaders. Apple has deprecated it since iOS 12. If it goes, ANGLE (ES 3.0 over Metal) takes its place
  with no change to the renderer; a native backend is a change to `render` alone.
- **A shell of our own for each phone, without SDL.** Less code to carry, and twice the code to write: windows, contexts,
  fingers, keyboards, rotation and the background, in Swift and in Kotlin.
- **Do nothing.** A phone keeps working through its browser, near its computer, unreadable to a screen reader.

## The cost in tokens

None for agents: no new key, node or step, and nothing they read changes. An app that shares more or less with its devices
uses `devices`, which exists. `affrescoui check --html` prints one line for each part it can't show as an element.

## Performance

Measured before the change, on one machine: the browser build is 9.63 MB with gzip (program 7.58, assets 1.99), 6.7 MB with
Brotli. The drawing code and its text libraries are about 8% of the program, so the HTML view doesn't make the first download small by
itself; slimming the engine does, for both views.

The accessible layer, in headless Chromium on a Mac, in milliseconds of the page's main thread for a frame, with it and
without it: 1.4 and 1.0 when one text changes, 1.8 and 0.9 when a list of a thousand rows scrolls by ten, the same when
nothing changes. It is always on.

After the change, a first visit to one app is 8.7 to 9.5 MB with gzip and 6.0 to 6.7 MB with Brotli, the engine included
([web/README.md](../web/README.md) has every page). Loading only an app's own assets made up for what the program gained
with this change; the program itself isn't slimmer yet.

The same picture: in headless Chromium at 1280 by 800, the Launcher and the example apps differ from the desktop in 1.3% of the
pixels at most (`tools/web/compare.mjs`), and most of them in less than 0.02%.

Not measured yet:

- the time to the first frame of an app in a browser, on a phone's connection;
- a phone: startup, frames while a list scrolls, and that no frame is drawn when nothing changes. The player has run in the
  iPhone simulator only: on no real phone, and on no Android emulator.

## Security review

- **New input.** The three messages above come over the encrypted link and have the limits of the others (size, places,
  rate). The two ends' fuzz targets learn them. A `show`'s address is looked up in the tree and never evaluated. A link pasted or
  handed over by the system is parsed by the check that exists: private IPv4 addresses only, one use, two minutes.
- **Capabilities.** The phone asks its system for the camera (iPhone, only to read a code) and the local network, each when the
  person first presses what needs it. No document can: neither is a step. The player grants its apps their own storage and nothing else.
- **What a device wrote stays content, never a name.** What `continue` brings from a device is marked as a device's, like any
  of its writes, and the home takes it only after the person accepts it at the home.
- **`permissions.data`** applies to `continue` and `show`: a place hidden from devices is never in either.
- **HTML.** The view is built with element and text calls, never from strings of HTML, so nothing an app or a device wrote is
  parsed as markup. Addresses go through the checks of `openUrl`. Styles are set by property from typed values. A strict content
  security policy goes on the page.
- **Password fields** never put their text in the accessible layer, in `continue` or in a log.
- **The `affrescoui:` link.** Another app on the phone could claim it and read a code. A code works once, for two minutes, and
  the computer shows who joined. The camera in the player avoids it. The page a code opens offers "Open in AffrescoUI" only
  before it has connected: from then on its code is spent, and it hands over no other.
- **`--join LINK`** puts a link where the computer's other programs can read it while it is good. Pasting it in the window doesn't:
  the window is the host's own, so the link is in no app's state, history or picture.
- **Timers and callbacks** end with their owner: the page's elements with the window, the camera with its view, a part with
  its device's connection.

## Compatibility

Additive, within format version 1. Existing apps, saved state and history are unchanged. A desktop build keeps GLFW and its
pixels. An older device page or home ignores the new messages. The public C++ API gains `AFFRESCOUI_PLATFORM`, the module `html` and
functions of `DeviceHome` and `DeviceMirror`; nothing is removed. SDL 3 (zlib licence) becomes a dependency of the phone builds
only.

## Open questions

- **ANGLE on iOS before a release,** or the system's OpenGL ES until Apple removes it? This needs a real iPhone, for size and speed.
- **`connections` on a phone alone.** The desktop uses libcurl. A phone should use its system's network, behind the same checks.
  Until then they report that they are offline.
- **Screen readers on phones.** The tree is there, and its bridge library has adapters for both systems. A later step.
- **When the HTML view becomes the default** for apps that fit it. The research suggests: once the engine without its
  drawing is about 1 MB to download.
- **App stores.** Apple's rules restrict apps that run code they didn't ship with. A store version would hold a fixed set
  of apps. Nothing here needs a store: one's own iPhone through Xcode, an Android phone directly.
