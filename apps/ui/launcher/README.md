# The host

`affrescoui_launcher`, the stock host. An app is a folder of files, with an `app.json`
([SCREEN_FORMAT.md](../../../SCREEN_FORMAT.md), "Apps: app.json"), and the host runs it with nothing compiled for it.
It opens the app's screen, keeps its history, state and data in `<data folder>/apps/<id>`, and listens for the
person's client and agents on local sockets. It also opens a bare screen file. With nothing to open, it opens the
Launcher ([`../../examples/launcher`](../../../examples/launcher/README.md)), which lists the apps and opens them.

```sh
./build/affrescoui_launcher [app folder | app.json | screen.json] [--socket DIR] [--data DIR] [--grant KEY ...] [--nrepl [PORT]] [--device-site DIR]
./build/affrescoui_launcher --join LINK                                      # an app that runs on another computer
./build/affrescoui_launcher --permissions examples/tempo/lisp                # forget what the person allowed Tempo
AFFRESCOUI_SCREENSHOT=out.ppm ./build/affrescoui_launcher examples/flow/lisp # the first frame, then exit
```

Ctrl+Shift+D (Cmd+Shift+D on macOS), or *Review changes* on a card in the app's assistant, opens the host's window on a
change, file by file, with preview, accept, reject and undo
([`ChangesWindow.cpp`](ChangesWindow.cpp), [VERSION_CONTROL.md](../../../VERSION_CONTROL.md), "The changes, file by file").
An app's `{"call": "changes.open", "with": {"source": address, "line": n}}` opens it on its Source page instead: the
text that drew an element, read-only, its line marked, and the commit that last changed it.

The window follows the view the person chose for the assistant (`assistant.view`, kept in the data folder). In
*Simple* it says what a change affects in words, with every warning, and shows no file, path or commit id; asked for a
source, it shows the changes. That is the view until the person chooses *Advanced*, which shows the files.

Before an applied change is undone, the window shows what the undo would do. Its screen asks the host through three
calls, and the host decides only through version control, as the person (the channel `user`):

| Call | What it does |
|---|---|
| `changes.undoPlan {commit, drop?, keep?}` | The plan, worked out without changing anything (`VersionControl::undoPlan`, VERSION_CONTROL.md, "History"): which later changes were built on it, how many stay as they are, and what is left to choose |
| `changes.undo {commit, drop?, keep?, head?}` | Undoes it as one new commit by the person. `drop` takes out the later changes built on it, `keep` leaves them (that part is not undone), both `"all"` or a list of paths; `head` is the main head the plan was read on, so a choice made on changes nobody saw is refused. Without them, a plain undo that keeps everything after it |
| `changes.askUndo {commit, text}` | Runs the app's own action `assistant.start` with `{"text"}` (1 to 32 KiB), so its assistant asks the agents in the person's name; their proposal waits for review like any other. An app without that action answers "this app has no assistant" |

The window takes only `drop`, `keep` and `head` from its screen (never `then`, a patch applied with the undo), and a
malformed choice is an error it shows. `changes.list` also says `canAsk`: whether the app's document has the action
`assistant.start`. With a plan whose outcome is "clean", the window shows the Undo button as before, with a quiet line
for the later changes that stay, live data changed since that stays, and each warning. With "choose", it lists the
later changes built on it (number, message, author and the parts they changed) and offers *Undo, and take these out
too* (`drop: "all"`), *Undo the rest, leave these* (`keep: "all"`, shown off when that plan is blocked) and, with
`canAsk`, *Ask the assistant to keep them*. With "blocked", the reason, and the request to the assistant.

Ctrl+Shift+L (Cmd+Shift+L on macOS) over a list opens the lens chooser ([`Lenses.cpp`](Lenses.cpp)): the list is
highlighted, and a strip offers other ways to see it that its shape fits (a table, a board, a calendar, a gallery) next
to *Original*, with a chip for each role a lens uses (*Date: due ▾*) to pick the field that plays it. Left and Right
move between the lenses, Tab to the chips, Space or Enter cycles a chip, Enter chooses and Escape closes. The chord
opens it unless the app binds it itself, over the list under the pointer or else the focused one; a bare L is never the
chooser's, so typing never opens it.
After the pointer rests on a list for 600 ms, a small mark at its top-right corner opens it too (not in hidden runs,
`AFFRESCOUI_HIDDEN`); it takes only a press on itself, and a scroll, a resize or a key hides it. The choice is the
person's alone: it is kept in `lenses.json` in the app's data folder, the one bound to its place
(`<data folder>/apps/<id>/`, or `apps/<id>~<hash>/` for another app of the same id; a bare screen file is an app of its file's
name), beside its grants, never in the document, and nothing a peer, an agent or a document step sends can open the
chooser or choose a lens. A damaged or oversized file (more than 64 entries or 64 KiB) is ignored. Each write merges
with what the file holds then, address by address, so two windows of the same app each keep their own change, and goes
through a temporary file of its own.

An app with `forms` changes form as its window is resized (SCREEN_FORMAT.md, "Forms"), and the Toolbox offers it the
Forms tool (F), which opens the form chooser ([`Forms.cpp`](Forms.cpp)): *Auto*, each form with its note under its
name (cut at 200 bytes), and *Full*. The choice is the person's pin, kept in `<data folder>/apps/<id>/forms.json`
(`<data folder>/<screen>.forms.json` for a bare screen file) beside the lenses, never in the document, and *Auto*
removes it. No peer, agent or document can read or make it, and the pictures drawn for them show the form the
window's size picks. A damaged file, or one over 1 KiB, is ignored; a pin of a form the app no longer has waits in the
file until the form comes back. Each app the Launcher opened is
also drawn in its `tile` form, its own or one derived from its shapes ([`Tiles.cpp`](Tiles.cpp)): offscreen, at most
twice a second and only after the app changed, into the named image `tile:<app id>`, which the Launcher's grid shows
over the app's card while it is open. The tile is built from the app's look and its state as it is now, with nothing
that runs: no `onLoad`, `watch`, keys, menus, channels or data, and no input. The Launcher receives the picture only,
never the app's state or tree, and no tile is made of an app it didn't open.

The Toolbox offers Draw (D) while the app's document has the action `assistant.draw`, and choosing it runs that
action from the person's own press, as Ask runs `assistant.point`: the person draws on the app, and the drawing goes to
its assistant ([`Toolbox.cpp`](Toolbox.cpp)). While a proposal that answers a drawing is previewed, the drawing's ink
shows faintly over the app, and what the proposal adds grows out of the drawing's first box, ellipse or place; the ink
goes when the preview ends ([`Draw.cpp`](Draw.cpp), `Screen::sketchFor()`). The ink stays in the host: it never enters
the state or a request. A gesture Sculpt can't make a plain edit goes to the assistant (`assistant.start`) with its
parts kept as the engine's own picks (`Screen::keepPick()`), which show as chips and go with the request.

Where the person drags the Toolbox's strip is kept per app in `<data folder>/apps/<id>/toolbox.json` (`{"strip": [x,
y]}`, each 0 to 1 across the room the window leaves it), beside the lenses, and the strip goes there again when the app
opens ([`Toolbox.cpp`](Toolbox.cpp)). A damaged file, one over 4 KiB, a place out of range, a folder or a link is
ignored, and the strip opens where it always does. No tool is kept: each app opens with Use. A `layers.json` that a
host with the Layers tool kept there is neither read nor removed.

A part of an app can be cut out into a portal ([`Portals.cpp`](Portals.cpp)): Sculpt's Cut out (its bar's button, or
Mod+Enter, on the haloed part, and a drag past the window's edge) takes a part, the nearest one with an `id` (inside a
list, the row, which follows its item by its `id` or `ref`), and Alt-drag on a part that takes no press itself (no
`onClick`, `onPress`, drag or control in the way) does the same, the portal following the pointer until the release. The
part opens live in a borderless window exactly over it, above other apps' windows until its pin is turned off, with a
frame showing the app's name and the part's, the pin, *Open the app* and Close. Portals are the person's: kept in `<data
folder>/apps/<id>/portals.json` (where, which item, the window's place and size, the pin), written as they open, are
dragged, resize, pin and close, and as the app ends, and reopened at their places with the app; a damaged file, or one
over 16 KiB, is ignored. No peer, agent or document opens one, and the pictures drawn for them never show one. While
portals are open, closing the app's window hides it: the app, its timers and its sound keep running, and *Open the app*,
the Dock icon or the Launcher show it again. When the last portal closes with the window hidden, the app ends; Quit ends
everything. An app has at most 8 portals, the process 24, each at least 48×32 units. The Launcher has none.

An app can be opened on the person's other devices: a phone, a tablet, another computer ([`Devices.cpp`](Devices.cpp)).
Ctrl+Shift+Y (Cmd+Shift+Y on macOS; not Mod+Shift+O, which is Forge's "go to symbol" and a portal's "Open the app")
opens the host's own panel *Open on another device*, unless a binding of the app took the chord; an app with a menu bar of
the system's has it there too, under *Devices*. The panel shows:

- a QR code to scan with a phone's camera, and its link with *Copy link*, for a browser or another computer. Both work
  once, for two minutes; *New code* makes another. The device must be on the same network, and the panel says to share
  only on one you trust;
- each device with what it shows now: the whole app or one part, *Continue there* (it goes on with what the person is
  doing here), *Bring back here* for a part, and *Disconnect*;
- what a device offers: "Go on here with what you were doing on iPhone?", with the text being typed there, as plain text,
  *Go on here* and *Not now*. While the panel is closed, the mark over the app says it;
- *Undo what a device did last* and *Stop sharing*, always in reach.

A device's browser runs the same engine and draws the app itself ([`../../web/README.md`](../../../web/README.md), "On your
phone"). The rules:

- Nothing listens before the person opens the panel, nor after *Stop sharing*, nor once the app closes. Closing the panel
  (Escape) ends the code; devices that came stay, and with none the server ends too. While devices are connected or can
  come back, a small mark at the window's right edge leads back to the panel.
- Only the person's own press opens it, and only their own press in it does anything: no document step, peer, agent, timer
  or option does. The panel is a window of the host's, from its assets (`devices.screen.json`, or the `.screen.lisp`
  program), which nobody connects to: no app can open, read or draw over it. The code is in no picture made for a peer
  and in no log.
- Nothing about devices is kept on disk: quitting forgets them. The Launcher has no panel, and a hidden
  (`AFFRESCOUI_HIDDEN`) or screenshot run offers none. A build for tests (the CMake option `AFFRESCOUI_TEST_DEVICES`, off
  by default and never in a release) lets a hidden run with `AFFRESCOUI_DEVICES_TEST` set open it by itself, reachable
  from this computer alone, and print the code's address, then another's each time one is used.
- The device is given the browser build: the folder `--device-site DIR` names, else `device-site` beside the program, else
  `build-web/site` in the source tree (`tools/web/build.sh` makes it). Without one, the panel says so and nothing listens.

While a device is connected, Sculpt's Cut out asks where the part goes, once it is out: *This computer*, where it already
is (Escape, or a click elsewhere, leaves it there), or one of the devices, which shows it alone and live; its window here
then closes. Alt-drag and an app's own `portal` step stay on this computer. When a device can't show a part, the mark says
so and the panel says why.

`Devices.cpp` is what is shared and the panel, `DevicesLink.cpp` joins it to the server (`net::DeviceServer`) and to the
app's screen (`DeviceHome`), and in the browser build `Mirror.cpp` is the device's end, over
[`MirroredApp`](../shared/README.md).

This computer can be the other device ([`Joined.cpp`](Joined.cpp)): *Join a running app* in the Launcher (Mod+J), or
`affrescoui_launcher --join LINK`, opens an app that runs on another computer. The link is the one *Copy link* gives
there. The Launcher neither asks for it nor sees it: a window of the host's does (`join.screen.json`, or the
`.screen.lisp` program), which says at once what is wrong with a link (not one of ours, not on a local network, cut short,
used or older than two minutes), and while the other computer doesn't answer. Only the person's own press joins. Then:

- the app opens in a window of its own, titled "(on another computer)", and follows its computer: it has the app's
  document, state, records and files, and no file, program, channel, window or tool of this computer
  ([`../shared/MirrorLimits.hpp`](../shared/MirrorLimits.hpp));
- the mark at its bottom right, or Mod+Shift+Y, offers *Continue there* (the other computer asks first), *Whole app* while
  it shows one part, and *Leave*. A lost connection is tried again by itself, with growing waits;
- the link and the ticket that comes after it are in memory only: closing the window forgets them, and joining again needs
  a new link. On the command line, a link can be read by this computer's other programs while it is good: prefer the
  Launcher where others use the computer.

`Join.cpp` is a link's way to an app that shows, without a window or a network, over the same `MirroredApp` and
`MirrorLink` as the browser's page; `Joined.cpp` gives it both.

The app may use nothing its `app.json` declares (origins, folders, programs, sound, the microphone, the assistant) until
the person allows it. The host asks in a window of its own
([`../../examples/shared/host`](../../../examples/shared/host/permissions.screen.json), the `.screen.lisp` program for an app opened
from its Lisp version: `HostScreens.hpp`) the first time, for this app only,
and remembers the answer in `<data folder>/apps/<id>/grants.json`. `--grant KEY` (`network:https://api.example.com`,
`folder:workspace:write`, `program:git`, `audio`, `microphone`, `assistant`) allows one for a single run; a screenshot asks nothing
and allows only those. A script that starts an app this way gives one for each capability the manifest declares, or
the host waits for the person's answer.

In a page of a browser ([`../../web/README.md`](../../../web/README.md)) a site gives each app an address of its own, so the
Launcher's screen has one more call there: `page.open`, from the person's own press only, asks the page for an app by its
name ([`Page.cpp`](Page.cpp)). And a page can grant only the network, so the host opens the app without a question, and
asks for a declared server when the app first needs it: the window's own question names the server and why
([`FirstUse.cpp`](FirstUse.cpp)). What needed it fails with `refused` meanwhile; after a yes the server's connections
are back, and it is kept in `grants.json` as above. A no holds until the page is left.

An app that is a server and its clients (SCREEN_FORMAT.md, "Servers: a client of one") opens the first client its
`app.lisp` writes; `--client NAME` opens another. Each client keeps its own sign-in, in the system's secrets.

`--nrepl [PORT]` lets an nREPL client (CIDER, Calva, Conjure) evaluate in an app written as a program, as the person:
the host listens on 127.0.0.1 (the port given, or one the system picks), prints the port, and writes it to `.nrepl-port`
in the app's folder, removed when the host ends. Each connection waits until the person says yes in the window's
question ([LISP.md](../../../LISP.md), "Connecting an editor"; [SECURITY.md](../../../SECURITY.md), "Editors (nREPL)"). The
Launcher takes no editor: `--nrepl` without an app exits with 2.

The Launcher is granted the examples to read (`examples`), the person's apps folder to read and write (`apps`, `--apps
DIR`), the host's program to open each app (which the host opens itself, below), the open and save dialogs, and the `packages` service
([`PackagesProvider.hpp`](../../../modules/ui/screen/include/affresco/PackagesProvider.hpp)) on both folders, installing into
`apps` and reading the apps' histories and the trusted publishers in the data folder. With it the Launcher exports an
app the person changed as one `.affresco.json` file, and installs one someone gave them as a new app, once they have
reviewed it; its changes then wait in the new app as a proposal only the person accepts. No other screen gets the
service, and a screenshot of the Launcher gets none of these.

The Launcher opens every app in the Launcher's own process, as a window beside its own, the way an editor's windows
share one program and one icon in the Dock (the Launcher's: an app's own `window.icon` no longer changes it on macOS,
and stays its window's own on Windows and Linux). The Launcher's `launch` service is checked by the same rule as before, and the
host then opens the app itself instead of starting the program (`ProcessGrant::handle`, the call's result
`{handled: true}`); showing a folder still starts the file manager. Each app is a `Session`
([`Session.cpp`](Session.cpp)) with its own screen, grants, data folder, socket folder, changes window and assistant,
exactly as when it ran on its own; the person is asked for its capabilities in a window beside the others, and the app
opens once they answer. An app open already comes to the front instead of opening twice (with `--ask`, its assistant
gets the request). Closing an app's window closes the app and frees all of it; closing the Launcher's only hides it,
and a click on the Dock icon shows it again. The process ends with its last window. Apps share the process's memory:
a crash or a long freeze in one affects every window ([SECURITY.md](../../../SECURITY.md), "Apps the Launcher opens share
its process"). `affrescoui_launcher <app>` still runs one app in a process of its own.

`host.cpp` is the program and the apps it has open, `Session.cpp` one app, `Opened.cpp` what it opens, and
`Permissions.cpp` what the person allows. The helpers it shares with the other
programs are in [`../shared`](../shared/README.md).
