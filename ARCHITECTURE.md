# Architecture

AffrescoUI renders what it is told to. An application is a program in Lisp (`LISP.md`), which builds a screen document
(`SCREEN_FORMAT.md`), plus whatever native code the application registers; people and agents change the document while
it runs, and version control (`VERSION_CONTROL.md`) decides which changes land. The library is general: it offers
building blocks and extension points for large apps such as IDEs and creative tools, and anything only one application
needs lives in that application (the templates and `examples/`).

This page is the map: the layers, the path of a revision and of an event, where capabilities are checked, and how the
library is extended. Each module's `README.md` has the details: its headers, invariants, threads, errors, files and
recipes.

## Apps, themes, engine

Three layers, each made only of the one below it:

```text
apps     folders of files: programs in Lisp, an app.lisp, seed data, assets  (examples/, run by the Launcher)
themes   kits' components and themes' design tokens, in Lisp              (modules/ui/themes)
engine   mechanisms only: the format, layout, rendering, version control  (every other module)
```

The engine knows no kit, theme or app: a document's `"use"` of a component it doesn't define, or its `@kit.surface`,
is looked up in the `ComponentLibrary` a program installs (`core`), which `modules/ui/themes` fills from its Lisp files.
Neither `document` nor `view` links `themes`; `screen` (the composition root) and the other entry points (the command-line tool, the
server, the C API through `screen`, the tests) install it. A kit or a theme is more Lisp in `modules/ui/themes`, never C++
in the engine, and an app's own components win over the kits'.

## The modules

Each module is one CMake target, in one of three folders: `modules/shared` (what both sides are made of, with no window),
`modules/ui` (what draws, or needs something drawn) and `modules/server` (what serves more than one person). `shared`
reaches neither side, and the sides never reach each other. The diagram shows the main ones, and the table lists them
all. They depend on each other only as the arrows and the table's last column show, and anything else crossing a module
boundary goes through an interface in `core`. `automation`, on top, plays a screen's scenarios through the public API (plus the render
module's headless window, which isn't public yet).

```mermaid
%%{init: {"theme": "base", "flowchart": {"nodeSpacing": 30, "rankSpacing": 40, "padding": 14}, "themeVariables": {"fontFamily": "Helvetica, Arial, sans-serif", "fontSize": "14px", "lineColor": "#94A3B8", "primaryTextColor": "#0F172A", "edgeLabelBackground": "#FFFFFF"}}}%%
flowchart TB
    automation["<b>automation</b> · scenarios<br/>a screen's own checks, played headless"]
    screen["<b>screen</b> · affresco::Screen<br/>puts the modules together"]
    format["<b>format</b> · Rules, Checker, Runtime<br/>the screen format"]
    themes["<b>themes</b> · kits and themes<br/>components and tokens, in Lisp"]
    data["<b>data</b> · Store<br/>models, records, migrations (SQLite)"]
    vcs["<b>vcs</b> · Repository<br/>commits, proposals, permissions"]
    channel["<b>channel</b> · sockets, processes, Session<br/>peers and the live protocol"]
    notation["<b>notation</b> · read, write<br/>the Lisp notation"]
    render["<b>render</b> · Application, Window, Panel<br/>layout, text, input, OpenGL"]
    core["<b>core</b> · interfaces<br/>Executor · Channel · VersionControl · DocumentRules · ScreenImages · ComponentLibrary · Signal · Json · Log"]

    automation --> screen
    screen --> format & themes & vcs & channel
    format --> render & data
    screen & channel --> notation
    format & screen --> lisp
    lisp --> notation
    format & themes & vcs & channel & render & data & notation --> core

    classDef root fill:#EEF2FF,stroke:#6366F1,stroke-width:1.5px,color:#1E1B4B
    classDef c_channel fill:#E0F2FE,stroke:#0284C7,stroke-width:1.5px,color:#0C4A6E
    classDef c_vcs fill:#FEF3C7,stroke:#D97706,stroke-width:1.5px,color:#78350F
    classDef c_format fill:#D1FAE5,stroke:#059669,stroke-width:1.5px,color:#064E3B
    classDef c_render fill:#EDE9FE,stroke:#7C3AED,stroke-width:1.5px,color:#4C1D95
    classDef c_core fill:#FFFFFF,stroke:#CBD5E1,stroke-width:1px,color:#0F172A
    class screen root
    class automation c_core
    class channel c_channel
    class vcs c_vcs
    class format c_format
    class data c_format
    class themes c_format
    class notation c_format
    class render c_render
    class core c_core
```

| Module | Target | Role | Implements | Uses |
|---|---|---|---|---|
| [`core`](modules/shared/core/README.md) | `affrescoui::core` | The interfaces between modules (headers only) | | |
| [`render`](modules/ui/render/README.md) | `affrescoui::render` | Windows, the panel tree, layout, text, input, OpenGL | `Executor` (`Application`) | |
| [`document`](modules/shared/document/README.md) | `affrescoui::document` | A built document with no window: validation, the checker, expressions and functions, sections, features, manifests, and running it: state, data, commands, steps, programs | `DocumentRules` (`Rules`), `VersionObserver` (the runtime) | `VersionControl`, `data`, `lisp`, `notation` |
| [`view`](modules/ui/view/README.md) | `affrescoui::view`; `affrescoui::format` is both | The nodes of a screen, their types, properties and events, and the runtime that builds a document in a window | | `document`, `VersionControl`, `render`, `data`, `lisp`, `services`, `audio`, `export`, `imaging`, `scene3d` |
| [`themes`](modules/ui/themes/README.md) | `affrescoui::themes` | The kits' components and the themes' design tokens, as Lisp files built in | `ComponentLibrary` | |
| [`notation`](modules/shared/notation/README.md) | `affrescoui::notation` | The notations documents are written in: JSON, and Lisp (S-expressions spelling the same tree); reading and writing either | | |
| [`lisp`](modules/shared/lisp/README.md) | `affrescoui::lisp` | The Lisp language: reader, compiler, machine, its own functions, programs split into definitions and built purely into a tree, documents holding them; its one way out is the primitives a host registers | | `notation` |
| [`services`](modules/ui/services/README.md) | `affrescoui::services` | Local programs and folders a screen may use, each granted by the host: files, watches, processes, terminals, JSON-RPC and debug adapters | `Services` (`ServiceRegistry`) | |
| [`net`](modules/shared/net/README.md) | `affrescoui::net` | HTTP(S), server-sent events and WebSocket clients, sign-in, remote peers and the person's other devices | `network::Network` (`Client`) | |
| [`export`](modules/ui/export/README.md) | `affrescoui::export` | What a window shows, as a vector PDF | | `render` |
| [`imaging`](modules/ui/imaging/README.md) | `affrescoui::imaging` | Layered images on tiles, composited on the CPU or the GPU | | `render` |
| [`scene3d`](modules/ui/scene3d/README.md) | `affrescoui::scene3d` | 3D scenes: meshes, materials, animation, glTF files and their renderer | | `render` |
| [`data`](modules/shared/data/README.md) | `affrescoui::data` | The records: typed models, a SQLite store per app, queries, the journal, migrations, CSV import | | |
| [`remote`](modules/shared/remote/README.md) | `affrescoui::remote` | A client of a server: the contract it is offered, what it uses of it, and one connection that watches, runs commands and comes back | | `core` |
| [`telemetry`](modules/shared/telemetry/README.md) | `affrescoui::telemetry` | What a server says about itself, from its program's names: spans, trace ids, measurements, log lines, and the sinks they leave through | | |
| [`vcs`](modules/shared/vcs/README.md) | `affrescoui::vcs` | Version control of any JSON document | `VersionControl` (`Repository`) | `DocumentRules` |
| [`channel`](modules/shared/channel/README.md) | `affrescoui::channel` | Transports and the live protocol | `Channel` | `Executor`, `VersionControl`, `ScreenImages`, `notation` |
| [`mcp`](modules/shared/mcp/README.md) | `affrescoui::mcp` | The Model Context Protocol, for any server, and the bridge from an agent to a running app (`affrescoui mcp`) | | `core`, `channel` |
| [`screen`](modules/ui/screen/README.md) | `affrescoui::affrescoui` | The composition root, `affresco::Screen` | `ScreenImages` | every module above, `audio` included |
| [`audio`](modules/ui/audio/README.md) | `affrescoui::audio` | Sound: an output that mixes voices of files, bytes, streams and generators (miniaudio); optional (`AFFRESCOUI_AUDIO`) | | `Executor` |
| [`speech`](modules/ui/speech/README.md) | `affrescoui::speech` | What the person says as text: a speech-to-text server on their own computer, or macOS's recogniser on the device, behind the `microphone` capability | `speech::Recogniser` | `core`, `net`, `audio` |
| [`automation`](modules/ui/automation/README.md) | `affrescoui::automation` | Scenarios: the checks a screen ships with, played headless, pictures against golden images | | `screen` |
| [`intelligence`](modules/ui/intelligence/README.md) | `affrescoui::intelligence` | The providers an app's assistant asks (APIs, or a command line the person has), configured by JSON, behind the `assistant` capability | | `screen`, `net`, `services`, `speech` |
| [`capi`](modules/ui/capi/README.md) | `affrescoui::capi` | The C API, `affresco/affresco.h`, for C hosts and other languages (`bindings/python`) | | `screen` |

The server side, whose modules never use the interface's. Each binding carries calls to `server` and decides nothing
itself:

| Module | Target | Role | Uses |
|---|---|---|---|
| [`server`](modules/server/server/README.md) | `affrescoui::server_core` | A server in Lisp: its document, its checks and its runtime | `lisp`, `data`, `notation`, `telemetry` |
| [`contract`](modules/server/contract/README.md) | `affrescoui::contract` | What a server offers one role: derived from its program, compared, and as OpenAPI | `server`, `notation` |
| [`live`](modules/server/live/README.md) | `affrescoui::live` | The live binding: every verb over one WebSocket | `server`, `signin`, `http`, `telemetry` |
| [`api`](modules/server/api/README.md) | `affrescoui::api` | A server program over HTTP: its queries, commands, topics and routes, for the listener | `server`, `http`, `contract`, `telemetry` |
| [`graphql`](modules/server/graphql/README.md) | `affrescoui::graphql` | A server program in GraphQL: a schema for each role, documents read, checked and answered, registered operations | `server`, `contract`, `api`, `http`, `data` |
| [`agents`](modules/server/agents/README.md) | `affrescoui::agents` | A server program for assistants, over the Model Context Protocol | `server`, `http`, `contract`, `ask`, `mcp`, `net` |
| [`signin`](modules/server/signin/README.md) | `affrescoui::signin` | Who is who: codes, tokens, sessions, and grants that hand on a part | `server`, `data`, `http`, `net` |
| [`work`](modules/server/work/README.md) | `affrescoui::server_work` | Work that waits: queues, workflows, jobs, and the calls to other systems | `server`, `data`, `telemetry`, `net`, `notation` |
| [`ask`](modules/server/ask/README.md) | `affrescoui::ask` | A server asked in words, answered by a model | `server`, `contract`, `work`, `data`, `telemetry` |
| [`change`](modules/server/change/README.md) | `affrescoui::change` | A program changed while it runs: proposals, what each would do, signed decisions | `server`, `contract`, `vcs`, `lisp`, `data`, `remote` |
| [`evidence`](modules/server/evidence/README.md) | `affrescoui::evidence` | How strong the case for a program is: cases, states, recorded calls, work done twice | `server`, `work`, `data`, `notation` |
| [`spaces`](modules/server/spaces/README.md) | `affrescoui::spaces` | People's own programs beside a server's, which run as them | `server`, `work`, `data` |
| [`infrastructure`](modules/server/infrastructure/README.md) | `affrescoui::infrastructure` | Where a server runs, as a document: what it gives, a plan, a provider's files | `server`, `lisp`, `notation`, `data`, `telemetry`, `net` |
| [`conform`](modules/server/conform/README.md) | `affrescoui::conform` | Recorded exchanges with a server, and playing them against one | `core` |
| [`http`](modules/server/http/README.md) | `affrescoui::http` | The listener: HTTP/1.1, WebSockets and event streams for declared routes | `core`, `net` |
| [`postgres`](modules/server/postgres/README.md) | `affrescoui::postgres` | A PostgreSQL under a `data::Store`, for several processes on the same records; optional (`AFFRESCOUI_POSTGRES`) | `data` |
| [`documents`](modules/server/documents/README.md) | `affrescoui::documents` | The document server: documents and their history on disk, shared live | `document`, `vcs`, `channel`, `net`, `lisp`, `notation` |

[`pages`](modules/ui/pages/README.md) (`affrescoui::pages`) runs an app for each visitor and gives their browser elements;
it listens on nothing, and `apps/server` joins it to `http`.

Outside the library: `apps/ui/launcher` (the stock host, which opens an app's folder), `apps/server` (the server's programs: `affrescoui_server`, and `affrescoui_serve`, which has
no graphics),
`examples/` (the apps, each a folder with an `app.lisp`, the Launcher among them), `tools/` (the
`affrescoui` command-line tool, whose `mcp` command is a peer like any other), and `tests/` (`unit`, `render`,
`server`, `exchanges`, `fuzz`, `perf`, `package`). The rendering check (`tests/render`) is scenarios whose expectations are pictures.

Rules that hold across the layers:
- **No public header exposes OpenGL or GLFW.** The panels' OpenGL calls are in `modules/ui/render/src/gl/`; `imaging` and
  `scene3d` draw their own content into `surface` nodes. The library's GLFW calls are in `modules/ui/render/src/platform/`.
  `Window` and `Application` reach them through the platform layer and the renderer interface, so a window's logic also
  runs headless, without either.
- **One thread runs the UI.** Everything runs on the main thread, inside `Application::run`. Threads that read sockets
  or child processes only `post` what they read to the `Executor`. Each class documents the thread that owns it.
  No thread polls: the event loop waits for input, a posted task or a timer, so an idle app uses no CPU.
- **Owners are explicit.** `std::unique_ptr` owns; references and raw pointers never do, and each says how long it
  must live ("must outlive the session"). Callbacks that capture `this` are cancelled when their owner goes away.
- **Errors name the place.** Document errors are `DocumentError`s like `root.children[1].anchors: unknown edge
  'lefft'`; refused changes come back as results with a reason, never as a crash.

## View, logic, model and data

An app is four layers (SCREEN_FORMAT.md, "Data: models and records"): the **view** (nodes, styles, bindings) and the
**logic** (actions, `computed`, `queries`, the short-lived state) are the document; the **model** (`models`:
collections, typed fields, a version) is the document too, changed with a migration when the records must change; the
**data** (the records) is a store of its own (`data::Store`, SQLite, one file per app), changed by write steps,
never by a revision. The runtime keeps the store in step with the document as versions land
(`modules/shared/document/src/data/`, `DataLayer`): a version whose models the records don't fit is refused and rolled back, like one that can't be built.
`format::Rules` classifies every change by the layers it touches (`impact`: view, logic, model, data), requires a
migration for a transforming model change, and dry-runs it on a copy of the store; a proposal carries its impact.

## The path of a revision

A revision is a change to the document or its live state, written as compact edits or JSON Patch, from a peer (the
person's client, an agent through `affrescoui mcp`, any socket client), from a `patch` step, or from the application
(`Screen::commit`).
This is the path of one from a peer:

```mermaid
%%{init: {"theme": "base", "themeVariables": {"fontFamily": "Helvetica, Arial, sans-serif", "fontSize": "14px"}}}%%
sequenceDiagram
    participant Peer
    participant Session as channel::Session
    participant Repo as vcs::Repository
    participant Rules as format::Rules
    participant Runtime as format::Runtime
    participant Window as render::Window

    Peer->>Session: {"type": "revision", "patch": [...]} (one line)
    Session->>Session: parseUntrusted, author = the channel's name
    Session->>Repo: submit(revision)
    Repo->>Repo: apply the patch to a copy (#id paths, /state)
    Repo->>Rules: checkChange(before, after), validate(after)
    Rules-->>Repo: refused: capability, control step, new finding
    Repo->>Repo: judge by effect: deny, ask, allow, grants, mode
    alt allowed
        Repo->>Repo: commit on main (SHA-256)
        Repo->>Runtime: documentChanged()
        Runtime->>Window: reconcile panels in place, invalidate()
        Window->>Window: layout, draw, present (next frame)
        Repo-->>Session: Applied
        Session-->>Peer: {"type": "applied"} and, to every peer, "committed"
    else asks for review
        Repo->>Repo: open a proposal (a branch)
        Repo-->>Session: Proposed
        Session-->>Peer: {"type": "proposed"} and, to every peer, "review"
    else denied, or invalid
        Repo-->>Session: Rejected, with the reason
        Session-->>Peer: {"type": "rejected", "error": ...}
    end
```

- **Atomic.** The patch is applied to a copy; if any operation, the format's checks or the build fails, nothing
  changes. If the runtime can't build a version that version control accepted, it refuses it and version control
  rolls it back.
- **Judged by effect.** Permission rules look at what changed between the document before and after, not at the
  paths the patch used. Deny beats ask beats allow, and what no rule allows asks.
- **Reviewed as seen.** A reviewer accepts a proposal by naming the head they saw; if the branch moved since, the
  approval is refused. An author never approves its own change. `preview` shows a proposal live before anyone
  decides; while it is previewed, control steps run only from the user's own input.
- **Stored as RFC 6902.** Compact edits are normalised to JSON Patch before they are committed, and the history can
  be kept on disk (`vcs`, `openHistory`), verified by hash when it is loaded.

## The path of a server call

A server ([`SERVER.md`](SERVER.md)) is a program too, and it has no window and no document on screen. Whatever carries a
call, it is the same `Request` from the same kind of `Viewer`, and one function answers it:

```mermaid
%%{init: {"theme": "base", "themeVariables": {"fontFamily": "Helvetica, Arial, sans-serif", "fontSize": "14px"}}}%%
sequenceDiagram
    participant Caller
    participant Binding as live, api, graphql, agents
    participant Home as server::Home
    participant Server as server::Server
    participant Store as data::Store

    Caller->>Binding: a message, or a request (the listener's thread)
    Binding->>Binding: who it is, from the connection; its shape and size
    Binding->>Home: a job
    Home->>Server: call(viewer, request) (the server's own thread)
    Server->>Server: arguments, middleware, the rules that say who may
    Server->>Server: the command's body, in one unit of writes
    Server->>Server: the rules that must hold
    Server->>Store: the records, a note of the run, the messages it left
    Server-->>Home: the answer, and the watches it changed
    Home-->>Caller: the answer, then the patches (a second thread)
```

- **One thread owns a server.** `Home` gives it jobs one at a time and sends what they say from another thread, so a slow
  client holds nobody. Work that waits has a thread, a `Server` and a store connection of its own.
- **A run is a function of what it was given.** The program reads no clock and opens no socket: an `Environment` hands it the
  stores, the time and new ids. So a recorded call can be asked again, and a case plays in memory.
- **`apps/server/serve` joins the modules.** `Serving` opens the infrastructure, the listener and the home; each binding, the
  work, the spaces and the changes is a `Part` that adds its routes and its verbs. Another host may join others.
- **A client is an app.** `modules/shared/remote` keeps one connection to a server, and `document` reads its queries as it reads
  local ones, so a screen doesn't know where its records live.

## The path of an event

Input reaches the panels through the window, and the screen's handlers turn it into steps:

```mermaid
%%{init: {"theme": "base", "flowchart": {"nodeSpacing": 26, "rankSpacing": 34, "padding": 12}, "themeVariables": {"fontFamily": "Helvetica, Arial, sans-serif", "fontSize": "14px", "lineColor": "#94A3B8", "primaryTextColor": "#0F172A"}}}%%
flowchart LR
    os(["OS input<br/>platform layer"]) --> window["<b>Window</b><br/>hit-test, focus,<br/>hover, capture"]
    window --> panel["<b>Panel</b><br/>event hook,<br/>signal"]
    panel --> events["<b>Runtime events</b><br/>handler, bubbling<br/>to parents"]
    events --> steps["<b>Steps</b><br/>set, run, emit,<br/>call, send, ..."]
    steps --> state[("live state")]
    state --> reconcile["<b>Reconcile</b><br/>once, after<br/>the event"]
    reconcile --> frame["<b>Frame</b><br/>layout, draw"]
    steps -. "emit, send" .-> peers(["peers,<br/>channels"])
    steps -. "call" .-> native(["native<br/>functions"])
```

1. `Window` receives the OS event (from the platform layer, or from a test calling its `route...` methods on a
   headless window), finds the panel (the deepest shown panel under the pointer, the focused panel for
   keys, or the panel holding the mouse during a drag) and calls its event hook, which fires its signal.
2. The runtime connected to those signals when it built the panel. It looks for the handler (`onClick`, `onKey`,
   ...) on the panel, then on its parents for events that bubble, and runs its steps with the event as `event`.
3. Steps change the live state, run actions, start timers and animations, emit events to peers, send to channels or
   call native functions. Expressions in them read the state and never change it.
4. Every state change during the event is batched: after the event has been delivered (`Window::defer`), the runtime
   reconciles the panels once and the window draws one frame.

Timers (`every`, `after`, `debounce`, animations) and channel messages (`<channel>:<type>` actions) enter at step 3
the same way, on the main thread.

## The capability boundary

Some things reach outside the document: talking to programs, writing to disk, deciding on proposals, running native
code. The **host grants them, and a revision never widens them.**

| Capability | Granted by | Guarded by |
|---|---|---|
| Connecting to programs | the screen file's `channels`; `Screen::listen` and `connect` in the host | `channels` can't be changed by a revision |
| Writing state to disk | the screen file's `persist`; the data folder | `persist` can't be changed by a revision |
| Keeping records | the screen file's `models`; the store the host opens (`Screen::setDataFile`, the data folder) | no revision writes records; a write step, or a model change that transforms or drops records, is always reviewed; a transforming one needs its migration and dry-runs on a copy of the store |
| Who may change what, and who reviews | the screen file's `permissions`; the host's mode | `permissions` can't be changed by a revision; `deny` holds even in `acceptEdits` |
| Native code | the application's `onCall`, `onAction` and `registerType` | a revision can't add, change or move a `call`, `send`, `connect` or `patch` step, nor a way to run one |
| Deciding on proposals, history | review steps in the screen file; reviewer peers | a revision can't add review or history steps (`accept`, `reject`, `preview`, `restore`, `revert`, `undo`, ...); an author can't approve itself |
| Playing sound | the screen file's `audio`; `Screen::audio()` in the host, and the folders and network it allows | `audio` can't be changed by a revision: a revision plays only the sounds declared |
| Peers | a socket only this user may open | each peer is authored by the name it was connected as |

All of it is enforced in one place for revisions, `format::Rules::checkChange`, called by version control on every
change, so a new capability is safe once it is checked there. `SECURITY.md` has the threat model, the limits on
untrusted input, and the known gaps.

A server has boundaries of its own: who may ask and do what is its rules', and which systems it may call is its
infrastructure's (`SERVER.md`).

## Registries and extension points

Today an application extends the library at these points:
- **Node types:** `Screen::registerType(name, factory, properties, apply)`, through the same type registry as the
  built-in types (a name the format has replaces that type). The type gets the properties of the built-in widget its
  panel derives from, plus its own (`tests/unit/registries.cpp` registers one).
- **Native behaviour:** `onAction` and `onCall`, and listeners on `onEvent`.
- **Widgets:** `Panel` subclasses (`paint`, `prepareLayout`, `arrange`, the event hooks); `TextEditor`'s colouring hook.
- **Transports and backends:** a `Channel`, a `VersionControl` or a `DocumentRules` of your own (`core`).
- **A server:** a binding or a worker as a `Part` (`apps/server/serve/Serving.hpp`), a store as `server::Records`, a model that
  answers questions as `ask::Model`, and a provider of infrastructure as an `Adapter` (`modules/server/infrastructure`).
- **The log:** `setLogSink`.

Inside the library, the format grows by registration: node types (`TypeRegistry`), steps
(`StepRegistry`) and document sections (`SectionRegistry`) register from their own files, so a new widget, step
group or section is a new file (`modules/ui/view/README.md` has the recipes). The runtime itself is a composition
root, `format::Engine`, with eight subsystems: document context, builder, reconciler, properties, events, steps,
scheduler and catalog. The catalog agents read is built from the registries.

A window's logic runs without a display: the platform layer (`platform::Platform`, `NativeWindow`) and the
renderer (`detail::Renderer`) are internal interfaces, and a window built without them is headless. Every window
reads one `Clock`; the tests use a headless window and a manual clock (`modules/ui/render/src/Headless.hpp`, internal
for now).

Layout and drawing follow the change. A setter marks its panel dirty and its ancestors as having a dirty
descendant; a layout pass skips each subtree whose inputs are the same and where nothing changed, and rows, columns
and grids are pure functions of measured sizes (`modules/ui/render/src/layout/`). Each panel keeps what it drew; a frame
records again only the panels that changed or moved, and draws only where they were and are, into a canvas that keeps
its pixels, with a full frame as the fallback. Every capture of the rendering check is also drawn from scratch and must
be the same.

Expressions are lowered once into typed nodes and run on small values that read the state in place
(`modules/ui/view/README.md`). Each version of a document is compiled once into nodes whose properties are typed slots
with compiled bindings: an update evaluates only the dynamic values, and leaves alone a panel whose values,
compiled node and theme are those it applied last.

An update costs what it touches (`modules/ui/view/README.md`, "Cost follows the change"). Every value a panel
shows, every list of children, computed value, query, `watch` and scope variable is a reader that records the places
of the state it read; an index keeps the readers by place. A step records the places it wrote, and the update after
the event looks them up and runs only their readers, in the order of the panels: a computed value whose new value is
the same stops there, a keyed list inserts or removes only the rows that changed, and the layout and the frame then
follow the panels that moved. A revision keeps compiled what it didn't change and runs the lists and places it
touched. Reads no change announces (a panel's geometry, the clock) run on every update, and a change with no place to
look up (a resize, a new theme, a revision of styles or components) updates everything; verify mode
(`AFFRESCOUI_VERIFY_UPDATES=1`) checks every partial update against a full one.

A history keeps each commit as a delta from its parent, with a snapshot every 64
commits, and packs its files on disk (`modules/shared/vcs/README.md`).

Text is shaped with HarfBuzz and rasterised with FreeType (`modules/ui/render/README.md`): runs of one face and
one script, each character from the first font of a `fonts` fallback list that has it, colour emoji on colour atlas
pages in the same batch as the text, and shaped text cached by line and by word. A screen's fonts live in a bounded
`FontCache`, which drops the least recently used fonts nothing holds.

## Scaling

Large apps such as IDEs and creative tools have documents, histories, texts and lists many times the size of the
templates, so what matters is how a cost grows with n, not its value at one size. Each area has its n and a target
class in `tests/perf/scaling-baseline.json`: work that touches one thing (a state change, a damage frame, a commit, a
key in the editor, a re-read after one commit) should be O(1); work over the whole of something (a full layout,
loading, the checker, blame, text, an outline) O(n); a sort O(n log n). `tests/perf/scaling.py` measures each area at
sizes that double, fits the exponent, and CI fails when one rises more than 0.15 above the recorded baseline
(`tests/perf/README.md`, "Scaling"). The areas that miss their target today are listed in each run's summary.

## The build

The root `CMakeLists.txt` holds the options, the pinned dependencies (GLFW, nlohmann/json, and FreeType and HarfBuzz
in `cmake/AffrescoUIText.cmake`; doctest for the tests),
the warnings and `affrescoui_module()`, and adds the modules in dependency order. `cmake/AffrescoUIModules.cmake`
declares each module on one line, with its group and what it needs, and decides which are built: `AFFRESCOUI_MODULES`
names modules (`"render;audio"`) or a group, and the presets `ui`, `server` and `everything` (the default) name one. A
module brings what it needs and nothing else, and a dependency is downloaded only for a module that uses it: the
`server` preset needs no window library and no fonts. The `directions` test (`tools/quality/directions.py`) fails when
an include or a link crosses the groups. Each module lists its own sources
in `modules/<group>/<name>/CMakeLists.txt`. The unit tests and the window tests are found by a glob (`tests/unit/*.cpp`,
`tests/unit/window/*.cpp`), and the rendering check reads every `tests/render/scenarios/*.json`, so a new test file
or scenario file needs no edit to a shared list. `cmake/AffrescoUIInstall.cmake` installs the libraries and the
`find_package(AffrescoUI)` package, whose components are the modules: `COMPONENTS vcs` asks for no GLFW and no libcurl. The API reference is built with Doxygen (`doxygen Doxyfile`, into
`build/api-reference/`).
