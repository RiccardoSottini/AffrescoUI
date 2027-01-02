# screen: the composition root

`screen` puts the modules together. `affresco::Screen` loads a screen file, gives it to `format::Rules` and
`vcs::Repository`, builds it with `format::Runtime`, keeps its history and its `persist` state on disk, connects the
`channels` it declares, and gives each peer a `channel::Session`. The modules only talk through the interfaces in
`core`; this is the one place that knows them all. An application that wants them put together differently uses the
modules directly. `affresco/affresco.hpp` is the umbrella header. Target: `affrescoui::affrescoui`, the whole library
(uses every module).

## Public headers (`include/affresco/`)

| Header | Offers |
|---|---|
| `Screen.hpp` | `Screen`: load (`fromFile`, `fromString`), build (`createWindow`, also as a second window sharing another's context, `build`, `instantiate`), extend (`registerType`, `onAction`, `onCall`, `setModel`, `services`, `network`, `setSignInOptions`), records (`setDataFile`, `data`, `dataJson`, `allowDataDirectory`), change (`submit`, `commit`, proposals, history, change sets, `installChanges` and `repairs` for self-repairing ones), peers (`connect`, `listen`, `listenWebSocket`, `startChannels`, `listenEditor`), lookup (`find`, `get<T>`, colours, fonts); images (`setImage`, `allowImageDirectory`, `waitForImages`); audio (`audio`, `setAudio`, `setAudioSource`, `allowAudioDirectory`), speech (`setSpeech`: what recognises it for `listen`); lenses (`collections`, `collectionAt`, `setLens`, `lenses`, `lensesJson`, `restoreLenses`, `onLensesChanged`); `defaultDataDirectory`, `defaultSocketDirectory` |
| `DeviceSync.hpp` | `DeviceHome` (a running screen shared with the devices connected to it) and `DeviceMirror` (that screen on a device), over any `Channel`; see "One app on several devices" |
| `affresco.hpp` | Every public header of every module |

**Assets** (VERSION_CONTROL.md, "Assets"): `assets()` (the version shown, `{name, type, size, sha256}`),
`assetBytes(name)` (nullptr if none), `attach(name, bytes)` (a file the host was given, as an `attach` step does:
type from the name, checked against the bytes, measured; returns `Attached{attachment, error}`), and `submitRevision`
takes `assets` and `run`. When a commit with `run` lands on main (a proposal merged), the screen runs its steps once,
after the update, as an action of the root panel. `asset:<name>` reads an asset wherever a screen reads a file: an
`image` node's `file`, a sound's `file`, an `image` step's `open` with `{"asset": name}`.

**Pointing at a node** (SCREEN_FORMAT.md): `picks()` (the records the person made with a `pick` step and has neither
sent nor removed) and `source(at)` (where a node is written), as a peer gets them with `getPicks` and `getSource`.
The screen tells the runtime which file holds each JSON entry, so a record's `source` names it; a peer whose reads are
limited gets requests without `picks`.

`Screen`'s callbacks take JSON as text (`Call`, `ApplyProperties`, `onEvent`), so an application can use the library
without including nlohmann/json; `versions()` gives the `VersionControl` to code that needs more.

## One app on several devices

`DeviceHome` shares a running screen, its **home**, with the person's other devices, and `DeviceMirror` is the screen on
one of them. The device runs the app itself, so its own size picks its form and touch answers at once; the home keeps
the only history, records and services. Both ends speak JSON over any `Channel` (`net/DeviceLink.hpp` gives the
network's), version `protocolVersion` in `src/devices/Messages.hpp`.

- **A device starts with a snapshot:** the document (a program as its source, with who wrote each definition), the whole
  state, every record with its id, times and place, the language, and the files the app names. The state is the home's
  the first time a device comes; later, what isn't shared begins as the app says. Whatever the document's data rules
  keep from `device` is in none of it, nor in what follows. A file goes by its SHA-256 in pieces, so a device that comes
  back, or that came with the same fonts, doesn't fetch it again.
- **What is shared** is the records, and the state places the document's `persist` and `devices` say
  (`format::sharedPlaces()`). Every other place starts as the home's and is then the device's own.
- **After it, only what changed.** The home numbers its changes and remembers, for each place and record, the number of
  the latest one and who made it, never the values (`ChangeLog`). A device that reads slowly gets the values as they are
  when there is room (8 messages on their way), so it costs the home nothing more. A new version of the app is a patch
  from the version the device shows, landed there with `Repository::commitFollowed()`: Morph, focus and typing behave as
  they do for a revision at home. A device that can't be told how to get there gets a snapshot.
- **A conflict is the home's.** A device's write names the change it was based on. If someone else changed one of its
  places since, or one around or inside it, or one of its records, that change is dropped and the device shows the home's
  value; the others of the message are taken. A list is one place: changed on both sides, the home's stays. The home
  sends again what a write lost or was refused, so a device whose link broke before the answer shows it too. Records
  written together are taken together, in any order (`data::Store::take()`), and each names its own base: that of the
  oldest unanswered write of it. A record two
  devices numbered the same (`devices.numbered`) is no conflict but two records: the home gives the later one the next
  free number (`DeviceHome::State::renumber()`), and knows it by that when the device, not told yet, sends it again.
- **Undo is each device's own.** A journal group keeps the device it was made on. `undoData` takes back the latest made
  where it is pressed, unless a record of it changed elsewhere since. The person at the home takes back what a device did
  with `DeviceHome::undo()` (the host's panel) or `{"undoData": "devices"}`.
- **The app's own work is done once.** `every`, `onLoad` and `watch` run on both sides, so a device sends only what its
  person caused, their input and what follows from it (`after`, a call's callbacks, a reply), and puts back what the app
  wrote to a shared place by itself (`format::Mirror`, `modules/ui/format/README.md`).
- **The device is treated as anyone's program** (`src/devices/HomeMessages.cpp`). It can say hello, fetch a file it was
  offered, write shared places (checked against `stateTypes`) and records (through their models), propose a change of the
  app and ask the assistant. A change of the app is authored `device`, goes through the home's permissions, and is
  always a proposal, whatever they and the mode say. There is no message to accept, reject, preview, restore, change a mode or read
  a proposal. Sizes, counts, rates and the time its messages take are bounded (`HomeLimits`), over all its connections, and a
  message longer than its kind allows is refused before it is parsed; a device that breaks one, or says anything else, is let go. While the home shows a proposal or a past version, its devices keep the app as it is and their messages wait.
- **What a write may touch and lead to** (`HomeRules.cpp`). The data rules for `device` hold for its writes, and it writes
  no key bindings. What it writes is marked as a device's (`format::DeviceMarks`), so it never names what runs or what is
  reached, now or after a restart: the state's marks are kept in the state file under `~devices`, the records' in their
  store. What follows at the home from a write (`watch`, `after`, a callback) has the authority of the author
  `device/write` (`format::DeviceWrites`), which runs no control step.
- **What a hidden place begins with** (`HomeReadable.cpp`). When a data rule keeps a key of the state from devices, its
  value is taken out of the program's `defstate`, in the snapshot and in each new version. An app whose program still
  gives the value then isn't sent, and the device is told why.
- **Steps that reach the computer** (services, folders, files, connections, channels, portals, review steps) are refused
  on a device: their `onError` gets `{code: "notAllowed", message}`. An `ask` goes to the home's agent, and its replies
  come back to that device alone. The device is told the names of the agents there, at the snapshot and when they change,
  and its `peers` variable lists them.
- **What can't be sent is taken back, and said.** Changes go in messages of about 2 MiB, one place of the state up to
  4 MiB; a larger one shows the home's value again, with a notice. The same happens to changes on which the link closed
  five times in a row: nothing is sent for ever.
- **Going on elsewhere** (`HomeViews.cpp`, `MirrorViews.cpp`). `continueOn()` sends `continue`: the places of the state each
  device has for itself (`ownState()`, less what holds a password), the field with the focus and the scroll positions, as
  `format::Handover` tells them. From a device it is an offer (`DeviceView::offer`), which `acceptContinue()` writes as a
  device's write: `stateProblem()` for each key of the state, `DeviceMarks` for the values and for the text of a field that
  isn't bound (`Record::handed`).
- **A part alone.** `showPart()` sends `show`, and the mirror shows the panels it has already, one of them filling the window
  (`format::Runtime::showAlone()`, `Window::showAlone()`): nothing is built twice. It is found again after each update, and in
  another form if the one shown doesn't have it; once it is nowhere, the mirror shows the whole app and says `left`. The home
  remembers the part for a device that comes back, and a device's `hello` says whether it still shows one.
- **What an end can do** is in its first message (`can`), since a home lets a device go that sends what it doesn't know:
  neither end sends `continue`, `show` or `left` to one that didn't say so.
- **Visitors rather than the person's own devices:** `setUseOnly(true)` has the home refuse changes of the app and requests to
  the assistant, `Screen::setWebOpener()` keeps an `openUrl` step from opening a browser at the home, and `Screen::allowReview(false)` has
  the app's own steps that decide on its versions and runs fail in a screen a visitor is in front of.
- **When the link breaks** the screen stays and keeps what the person does. `reconnect()` sends it if it is still based
  on what the home has; `onNotice` says what was dropped.

## Invariants

- **Construction order is dependency order:** the rules, then the repository that uses them, then the runtime, the
  pictures and the peers that use the repository. They are destroyed the other way round, and socket servers stop
  before their peers go.
- **A peer is authored by the name it was connected with,** whatever name it gives itself. Every peer hears about
  commits, proposals and `emit` events; `request` and `reply` go to the other peers.
- **Evidence is the host's:** `getEvidence` draws main and the proposal, plays the scenarios the host gave
  `setScenarioCheck` on the proposal's document, and lists its changed texts; a revision can't carry any of it.
- **Pictures show every image:** `render` waits for the image files still being decoded before it draws.
- **Image files stay in their folders:** a screen's `image` nodes read files only inside the screen file's folder
  and the folders the host allows with `allowImageDirectory`.
- **Pictures never show, and change nothing:** to draw a proposal for a peer, the screen first runs the tasks main
  had deferred, then previews the proposal with the runtime's handlers suspended, draws offscreen and puts the old
  preview back, within one call and without presenting a frame. Events the runtime emits meanwhile aren't sent, and
  no onShow, onHide or watch step runs.
- **A peer's command runs as the peer, and only after the checks** (`commands/ScreenCommands`): runs switched off
  (`allowCommandRuns(false)`); no window, a picture being drawn or a proposal previewed; no such command (with a "did
  you mean"); its arguments; disabled; then the run control's verdict. `allow` runs at once; `ask` waits (120 s) for
  a reviewer or the person; `person` waits for the window's own question (Run, Don't run), answered only by the
  person's click or key, never remembered. A run allowed later is checked again from the window on. A run is never
  allowed from its own channel, and a `personOnly` run only by the person. Undo is for the run's own channel or a
  reviewer. Only the command's name and the verdict are logged, never its arguments or the state.
- **Services are the host's grants:** `services()` is the screen's `services::ServiceRegistry`. The host grants
  folders (`addRoot`) and programs (`allowProcess`) and may add providers before building; the file's `services`
  section can only name them, and its services start at their first use. They stop when the screen is destroyed.
- **Origins are the host's grants too:** `network()` is the screen's `net::Client`, made at the first call. The
  file's `connections` reach only the origins the host allows (`network().allow("https://api.example.com")`); its
  results arrive through the screen's executor.
- **Sound is the host's grant too:** `audio()` is the screen's `audio::Engine`, made at the first call (the system's
  output, or none with `$AFFRESCOUI_AUDIO_OUTPUT=null`); until then the file's `audio` steps say the host plays
  no audio. Its sounds' files come only from the screen's folder and those `allowAudioDirectory` allows, its URLs
  only through `network()`. Built without the audio module (`AFFRESCOUI_AUDIO=OFF`), `audio()` returns nullptr.
- **Data stays with the user:** the history, the `persist` state and the records (`<name>.data.sqlite`) live under
  `defaultDataDirectory()`
  (`$AFFRESCOUI_DATA_DIR`, else `~/.affrescoui`), and sockets under `defaultSocketDirectory()`. Persisted values that
  no longer fit the `stateTypes` open as the document's own, kept in `<name>.state.rejected.json`; a model's
  `importFrom` brings an older version's records in from the state file once, after copying it.
- **A lens is the person's view, never the document's** (SCREEN_FORMAT.md, "Lenses"): `setLens` swaps one
  collection for a kit lens in what is drawn, while the repository, the history, diffs, `get_screen` and the pictures
  for peers keep the document as written. The host chooses lenses for the person and keeps them (`lensesJson`);
  nothing a peer sends can set one, and `restoreLenses` reads its text as untrusted (at most 64 entries, 64 KiB).
- **A form is a view of the same state** (SCREEN_FORMAT.md, "Forms"): `forms()` lists the document's forms in the
  order written (`FormInfo`: name, `when`, note), `form()` names the one shown (`"full"` for the root), `setForm(name)`
  pins one, `"full"` or `"auto"` (false for a name the document hasn't), and `onFormChanged` hears a switch. The
  switch changes what is built, never the document, its history or what peers read.
- **The window must outlive the `Screen`.** A screen destroyed first takes back its timers, deferred tasks, native menu bar and
  signal connections, so the window can go on receiving input (its panels stay, inert).
- **Only the person sculpts.** `Screen::sculpt()` turns a person's own gesture (a move or a tuck) into one revision
  authored `user`, planned where the part is written and landed as their other revisions are (deny rules holding, a
  proposal in the Plan mode), or refused with a reason, or handed back as a request for the app's assistant. No peer,
  protocol message or document step reaches it.

## Threads and ownership

Main thread only. Channels deliver messages through the `Executor` given to `listen` and `startChannels` (the
`Application`), and the screen cancels its reconnect timers when it is destroyed.

`Screen` owns one `Screen::Impl` (`src/ScreenImpl.hpp`), which owns every part: the services, the rules, the
repository, the runtime, the pictures, the peers with their sessions and the socket servers. They are declared so
that each is destroyed before what it uses. Tasks posted for later and slots of the declared channels also hold
`Impl::alive`, a flag set to false when the screen goes, and do nothing after. The window and the `Application`
are the host's, and must outlive it.

## Errors

- A malformed screen file throws `ScreenError` (the same type as `DocumentError`), naming the place.
- `submit` and the review calls return results or reasons, as `VersionControl` does.
- Problems while the screen runs don't stop it. A `persist` file that can't be written is logged; a declared channel
  that can't connect runs the screen's `<name>:closed` action and tries again if the file asks; errors in handlers
  go to the peers as `error` messages and to the log.
- The screen file's findings (what it refers to but doesn't define) are logged as warnings when it is first built.

## Extension points

`setLocale(tag)` gives screens whose `strings` name no `locale` the computer's (`format::systemLocale()`); the host
calls it at start. Everything `format::Runtime` offers, as text-based callbacks: `registerType`, `onAction`, `onCall`,
`onUnhandledAction`, `onEvent`; `setModel` for a `DataModel` the screen shows with `"in": "models.<name>"`; and
`onAsyncCall` for a slow function run on a worker thread (with `setExecutor` for a window the Screen didn't create;
destroying the Screen waits for the functions running). Plus the peers: `connect(channel, author)` for a channel you made, and
`listen(executor, path, author)` for a socket that accepts any number of them, and
`listenWebSocket(executor, "127.0.0.1:7420", verifier)` for remote peers, each authored as its token's verifier says
(`modules/shared/net/README.md`), and `listenEditor(executor)` for an nREPL client on 127.0.0.1, each connection paired by the
person's yes in the window's question and evaluating as the person (`src/ScreenEditor.cpp`; SECURITY.md, "Editors
(nREPL)"). `registerType` goes through the
runtime's type registry (`modules/ui/format/README.md`).

## Files

```
include/affresco/
  Screen.hpp             the Screen class
  affresco.hpp           the umbrella header
src/
  Screen.cpp             loading (files go through lisp::readDocument, so a screen or an include may be a program; with "include": resolveIncludes, mergeInclude; menus merge menu by menu, so
                         feature files add to one menu), the data and socket folders, building, lookups
  ScreenImpl.hpp / .cpp  Screen::Impl: the parts put together, the "persist" state file, the peers
  ScreenSculpt.cpp       Screen::sculpt(): a person's gesture as one revision, a refusal or a request to ask
  ScreenChannels.cpp     the channels a file declares, and the peers the screen connects or listens for
  ScreenVersions.cpp     revisions, proposals, history, change sets and modes, forwarded to the repository
  ScreenData.cpp         the records' database file, importFrom, and persisted values that no longer fit
  ScreenLenses.cpp       the collections, collectionAt and the lenses the person chose (setLens, lensesJson,
                         restoreLenses), over the runtime's lens layer
  ScreenCollections.cpp  the collections as peers read them (getDocument's "collections", with the lens seen)
  ScreenForms.cpp        the forms, the form shown, setForm and onFormChanged, over the runtime's form layer
  ScratchFolder.hpp      a new folder only this user can open, removed with what is in it
  Png.hpp / .cpp         a small PNG encoder and a PPM reader
  pictures/              what peers see of the screen
    OffscreenImages.hpp / .cpp   pictures of the screen or of a proposal, for "render" and "getEvidence"
    ProposalEvidence.hpp / .cpp  a proposal's evidence: the changed region of two pictures, its changed texts
    Inspector.hpp / .cpp   the inspector: the overlay on the panel under the pointer, its statistics and event trace
  commands/
    ScreenCommands.hpp / .cpp    the commands as tools for peers (CommandService): a run's checks in order, the run
                                 control's verdict, the window's question for the person, the run as its runner, its
                                 evidence; Screen's allowCommandRuns, allowRun, denyRun and commandsJson
  features/
    FeaturesService.hpp / .cpp   the `features` provider: the catalogues, installing a feature by revision
  devices/                one app on several devices
    DeviceHome.cpp         the devices connected; Home.hpp / .cpp what changed at the home and telling each device;
                           HomeMessages.cpp what devices send, each message checked; HomeRules.cpp what a device may
                           be sent and may write
    DeviceMirror.cpp       the connection to the home and the screen opened from it; MirrorState.hpp what it holds;
                           MirrorChanges.cpp bringing in the home's changes and sending what the person changed
    Messages.hpp / .cpp    the limits, long messages in parts, the rates, a record in a message
    Places.hpp / .cpp      the smallest places that differ between two states, and putting them in one
    ChangeLog.hpp / .cpp   when each place and record last changed, and who changed it
    AppFiles.hpp / .cpp    the files an app names, found at the home and kept on a device
  windows/
    SecondWindow.cpp     a screen in a second window sharing another's OpenGL context
    EmbeddedScreen.cpp   a screen built into the host's OpenGL context
CMakeLists.txt           the affrescoui target and its sources
```

## Recipes

**Run a screen with a native function.**

```cpp
affresco::Application app;
affresco::Screen screen = affresco::Screen::fromFile("board.screen.json");
screen.onCall("now", [](const std::string&) { return std::string("\"12:00\""); }); // returns JSON text
screen.createWindow(app);
screen.listen(app, affresco::Screen::defaultSocketDirectory() / "agent.sock", "agent"); // peers may join
return app.run();
```

**Open it on another device.** At the home, `affresco::DeviceHome home(screen);` then `home.add(channel, id)` for each
device; `home.onGone` says when one left. On the device:

```cpp
affresco::DeviceMirror mirror(std::move(channel), [&app](affresco::Screen& screen) { screen.createWindow(app); });
mirror.onClosed.connect([&] { /* later: mirror.reconnect(newChannel) */ });
```

**Add an application type.** Derive a panel (see the `render` README), then
`screen.registerType("chart", [] { return std::make_unique<Chart>(); }, {"series"}, applySeries)` before
`createWindow`. The document can then use `{"type": "chart", "series": [...]}`, with every property of the panel's
built-in type too.

**Embed it in the host's OpenGL.** `screen.embed(embedding)` instead of `createWindow`: the screen is built in an
`affresco::Embedding` (see the `render` README), whose frames the host draws (`src/windows/EmbeddedScreen.cpp`).

**Wire a module in differently.** Copy what `Screen::Impl` does with the parts you need: for example, a
`vcs::Repository` and a `channel::Session` without a window give a headless document server.
