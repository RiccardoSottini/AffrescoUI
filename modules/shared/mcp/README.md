# The `mcp` module: agents over the Model Context Protocol

The module has two parts, and `affrescoui mcp` is the program made of them:

- **the protocol** ([Model Context Protocol](https://modelcontextprotocol.io), JSON-RPC in and out, apart from any
  transport): a `Server` to which an application adds tools, resources, resource templates and prompts, and a `Session`
  for each client ("The protocol", below);
- **the bridge**: the server that connects an AI agent to a running AffrescoUI app, **in both directions**:

```
requests   the app's chat ──"request"──▶ affrescoui_launcher ──agent.sock──▶ affrescoui mcp ──channel event──▶ AI agent
                                                                                (or wait_for_request)
changes    AI agent ──tools──▶ affrescoui mcp ──agent.sock──▶ affrescoui_launcher ──revision──▶ rendering engine
                                                                       └──review, reply──▶ the app's chat
```

- **Into the agent:** a person types a request in the app itself ("add a dark theme"; a screen's `ask` step, e.g. the
  assistant add-on's chat), or in any client connected on the host's `studio.sock`. The host passes it on to this
  server, which pushes it into the agent's session as a Claude Code **channel event**, and also keeps it for the
  `wait_for_request` tool (for any MCP client). A request may carry `picks`, what the person pointed at with the
  Point button of the app's assistant or the Toolbox's Ask, Shift+click adding more (at most 4, cleaned to the keys of a pick record: node, type, pointer, bounds,
  bindings as written, source; never a value from the app's data; only on a request from inside the app); the channel
  event lists them after the text, one `Pointed at: ...` line each (without line breaks or control characters), and
  holds them in its `picks` meta. It may carry a drawing too (`"kind": "sketch"`, one at most, cleaned to its keys:
  marks, the places each marks and the parts it covers; never its ink): the event says one `Drew <n>: ...` line per
  mark (a box, an ellipse, an arrow, a line, a cross that asks to remove what it crosses, a tick that asks to keep
  what it ticks, a place, writing), and the meta's `picks` holds the record after the picks. A request from inside the app gets a "working" note right away, and a request is never an approval:
  the person still reviews the agent's proposals.
- **Out of the agent:** the agent reads the screen and sends revisions (JSON Patch) with the tools. They go through
  the host's permission rules: for the templates they become proposals the person accepts or rejects on their card in
  the app's chat, unless the mode is `acceptEdits` or the reviewer said "don't ask again" for that kind of change. The
  agent answers the person with `reply`.

The program connects to the host's `agent.sock`, so its changes are authored as `agent/<client name>`. The socket directory is found the way the host finds it:
1. `--socket DIR`;
2. else `$AFFRESCOUI_SOCKET_DIR`;
3. else `/tmp/affrescoui-<uid>` on macOS and Linux, and `%LOCALAPPDATA%\affrescoui\sockets` on Windows.

## Connecting an agent

Build the library (or take a release's download, which holds the same programs) and open an app; with no file
the host opens the Launcher, which lists every app:

```sh
cmake -S . -B build && cmake --build build
./build/affrescoui_launcher examples/flow/lisp/index.screen.lisp &   # a board; its assistant's chat asks and reviews
```

Then tell the agent's client to start `affrescoui mcp`. One line each, with the path of your own build:

| Client | The command |
|---|---|
| Claude Code | `claude mcp add affrescoui -- /path/to/build/affrescoui mcp` |
| Codex | `codex mcp add affrescoui -- /path/to/build/affrescoui mcp` |
| Gemini CLI | `gemini mcp add affrescoui /path/to/build/affrescoui mcp` |
| VS Code | `code --add-mcp '{"name":"affrescoui","command":"/path/to/build/affrescoui","args":["mcp"]}'` |

Any other client takes a JSON configuration (in it, double a Windows path's backslashes):

```json
{ "mcpServers": { "affrescoui": { "command": "/path/to/build/affrescoui", "args": ["mcp"] } } }
```

**Requests from the app reach the agent** in one of two ways. Claude Code can take them as they come (its channels are a
research preview; a server you add yourself needs the development flag):

```sh
claude --dangerously-load-development-channels server:affrescoui
```

They arrive as `<channel source="affrescoui" request_id="request-1" sender="studio" origin="studio">` (`origin="app"` for
a request typed inside the app). Without channels, or with another client, ask the agent to use the `serve_studio`
prompt, or tell it to "wait for requests from the AffrescoUI app and handle them": it loops on `wait_for_request`.

| Option | What it does |
|---|---|
| `--socket DIR` | Where the host listens, when it was started with `--socket DIR` too. The folder must be the user's own and closed to others (`0700`) |
| `--launch PROGRAM` | Starts the host if none is running, e.g. `/path/to/build/affrescoui_launcher` |
| `--launch-arg ARG` | One argument of that program, never split; repeat it for more |
| `--root DIR` | A folder outside the repository and the working folder whose screens and scenarios the tools may read; repeat it for more |
| `--guide FILE` | Another format guide than the one built in |
| `--outline-map N`, `--source-depth N` | What large reads give ("The outline map", below) |

The tools that prove a feature or play scenarios run `$AFFRESCOUI_CLI` if it is set, else the program itself. On Windows
the host and the program meet in `%LOCALAPPDATA%\affrescoui\sockets`, a folder in your profile that only you (and
administrators) can open; Windows 10 version 1803 or later has the sockets they use. What the program logs goes to its
standard error: its output is the client's.

## Tools

| Tool | What it does |
|---|---|
| `wait_for_request` | The next request from inside the app or from a client on `studio.sock` (`request_id`, `from`, `text`, `origin`: `"app"` or `"studio"`), waiting for it if needed |
| `reply` | Answer a request where it was asked; `done: false` sends a progress note and keeps it open |
| `answer_repair` | Answer a repair request (a change set that no longer applies, or whose scenarios fail, on a new template) with the request redone as one JSON Patch: always a proposal, and the scenarios in `repair.proof` must pass on it |
| `get_screen` | The document (with its permission rules), live state, revision and head commit, open proposals, mode, grants and the agent's author name. Later calls return only what changed (`full` for everything). `outline` gives the node tree, one line per node: its address, type, text, `bind`, `onClick`, `repeat` and `when`, without the styling. `at` gives one node (`"#id"` or a JSON Pointer). A screen's forms (its other shapes, such as a mini player) show on a `forms:` line, with the one the window's size shows; their trees follow the root's, a node inside one addressed by its JSON Pointer, `/forms/mini/node/children/0`, since ids repeat across forms
(`#play` names the full form's), and `at="/forms/mini"` reads one. `depth` limits both: outline lines say `+12` for what is below, and a node's deeper children become their addresses. `notation: "lisp"` writes the document or the node in the Lisp notation (SCREEN_FORMAT.md, "The Lisp notation"), converted by the host; what changed since a read stays a JSON Patch. A program reads as its definitions, each at `/program/<file>/<name>` as exact text with its comments, and the outline lists them; `built` adds the tree they build, which `outline`, `at` and `find_nodes` read anyway |
| `find_nodes` | Nodes by `type` (or component), `text` (in their text, placeholder or tooltip, any case) or `property` (with a `value`), one outline line each with its parent; a program's definitions by their form (`type: "defn"`) or their text |
| `get_models` | The data layer: each collection's model (its version and typed fields), how many records it holds, and the declared queries; never a record |
| `get_contributions` | What an app offers to features from other apps (its contribution points and typed exports) and the installable parts it ships, one line each |
| `check_composition` | Proves that a feature from another app (its folder: a `feature.json`, or a `feature.lisp` with the program files it lists) fits the running screen (needs bound to exports, kinds, slots, ids, permissions, the composed document, its scenarios), changing nothing |
| `install_feature` | Installs a feature once `check_composition` proves it: one revision, reviewed like any other; for a program, both prove on its source (the host's `source`), so its definitions stay open to change |
| `get_catalog` | What the screen's format offers: node types and properties, events, steps, functions, and the app's registered types |
| `get_format_guide` | The screen format specification (`SCREEN_FORMAT.md`), a part at a time: its introduction and topics, or one `topic` (a heading or a word of one), or `"all"` |
| `submit_revision` | A JSON Patch change: applied (a commit), proposed (a branch for review), or rejected with the reason. In a program it sets a definition's text (`/program/<file>/<name>`) or one keyword's value in it (`.../<name>/:title`), and rules judge what that builds. `proposal` pushes onto the agent's open proposal. With `notation: "lisp"`, `revision` holds the change as Lisp text (`{:set {:"#title/text" Hello}}`), which the host converts to the same JSON before it is submitted: the history stays JSON |
| `render_screen` | A picture (PNG image block) of main, or of an open proposal applied (`proposal`), at `scale` 1 or 2, laid out at `width` (160 to 2560, which picks the form a window that wide shows) or showing a `form`, perhaps with the person's drawing over it (`sketch`, the drawing's id: a request's, or get_pick's): the agent checks its work before the reviewer does. Drawn offscreen, so the person's window doesn't change, and from the document as written, so never through a lens the person chose. Read-only |
| `get_evidence` | An open proposal's evidence, gathered by the host (VERSION_CONTROL.md, "Evidence"): the pictures before and after (PNG image blocks, at `scale` 1 or 2), then one line of JSON with the changed `region`, the `behaviour` lines, the `scenarios` results and the changed `texts`. Read-only |
| `run_scenarios` | Plays the screen's own scenarios (`file`: a `*.scenario.lisp` or `*.scenarios.json` shipped next to the screen, and no other file; SCREEN_FORMAT.md, "Scenarios") on main as it runs now, or with an open proposal applied (`proposal`), or the agent's own `scenarios` on that screen; `only` picks one. Answers in a few lines: the totals, then `FAILED <scenario>, step <n>: <what>`. Runs the `affrescoui` tool (`$AFFRESCOUI_CLI`, the `PATH`, or `build/`) headless on a copy: nothing changes. Read-only |
| `list_commands` | The app's commands, a line each: `name(arguments)  description  [badge]`, the badge `[ask]`, `[person]`, `[deny: why]` or `[disabled now]` (none when it runs at once); `<n> commands` first, at most 200 lines (`filter` narrows them; `all` adds the commands the agent may never run and each argument's description). Read-only |
| `run_command` | Runs a command (`name`, `arguments`) under the agent's own name and the app's run rules: what it changed in the state (one JSON Patch operation a line, at most 20), its errors, the records it wrote and `undo: undo_run(<n>)`; `picture` puts a picture of the app after it first. A run that waits for a yes is waited for up to `wait` seconds (60 by default, at most 600), then its outcome comes in `get_events`. A refusal is `refused: <why>` |
| `undo_run` | Puts back what a run changed in the state and the records (`run`): `undone run <n>` and the changes put back, or refused if something changed them since |
| `get_history` | main's commits, like `git log`: number, short id, author, committer (who approved it), message, parents |
| `get_diff` | A JSON Patch between two revisions (`HEAD~1`, ids, numbers), or what an open proposal would change; with `files`, the change file by file (`file` for a file's text, `notation` for JSON or Lisp) |
| `get_blame` | Who last changed a node (`"#board"`, `"#board/text"`) or a path (`"/colors/accent"`), and when, like `git blame`: the commit's revision, id, author, committer, message and time |
| `get_pick` | What the person pointed at or drew and has not sent yet: each element's node, type, and the definition or file that builds it, and a drawing with its marks and its ink (SVG path data) (the host's `getPicks`). Refused to a connection whose reads are limited. Read-only |
| `get_source` | Where a node is written (`at`: `"#id"`, a JSON Pointer or a definition's address): one line of JSON (address, file, line, notation, ...), then the definition's text in a program, or the node as JSON in a JSON document (the host's `getSource`). Refused to a connection whose reads are limited. Read-only |
| `revert_revision` | Undo one earlier revision and keep the later ones that don't depend on it, in one new revision, like `git revert` (follows the permissions). `dry_run` returns the plan (the host's `undoPlan`) and changes nothing: its `outcome` (`clean`, `choose`, `ready`, `blocked`), `head`, the `conflicts` (later changes built on it), the `later` commits they come from, the live `state` it undoes and keeps, and its `warnings`. Each conflict's `path` goes in `drop` (the later change is lost there) or `keep` (it stays, and that part is not undone), or `"all"`, with `head` from the plan; `then` is a JSON Patch applied after the undo, to keep what a later change built in another place. With `drop` or `then`, the undo is always a proposal the person reviews. A refusal on a conflict says to dry-run first |
| `restore_revision` | Bring the whole screen back to an earlier revision, like `git restore`, and the live state the commits of this run changed since (follows the permissions) |
| `get_events` | What happened since the last call: decisions on proposals, commits by anyone, mode and grant changes, emitted events, the outcome of runs that waited (`{"run", "command", "outcome", "detail"}`), `{"commands": "may have changed"}` once after commits, errors |
| `export_changes` | The revisions after a point as a change set ("plugin") |
| `lease_part` | Claims a part of the screen (`"#id"` or a JSON Pointer) for `seconds`: other authors' revisions that touch it are refused until it ends |
| `renew_lease` | Makes a lease the agent holds last `seconds` from now |
| `release_part` | Ends a lease the agent holds |
| `get_usage` | The screen's usage summaries (counts per node and action, screens visited, controls never used), when the host switched them on with the person's consent and the connection may review. Read-only |

Prompt: `serve_studio` (work through the people's requests one after another; the name is kept for existing clients).

**Pictures show the settled app.** In the person's window a change animates for a moment
([Morph](../../../SCREEN_FORMAT.md#morph-changes-that-move-by-themselves)), but every picture an agent gets
(`render_screen`, `get_evidence`, a command's pictures) is drawn after it, as the app is once it has settled: never a
frame in flight. A node's own `transition` (a colour that fades, say) is not Morph: a picture shows it as far as it
has gone. Reading and checking a change never wait for its animation.

**Undoing an earlier change** without losing what was built on it: look first, then undo with the choices.

```text
revert_revision {"revision": 12, "dry_run": true}                      -> {"outcome":"choose","head":"9f3c2a1","conflicts":[{"path":"#title/size",...}],...}
revert_revision {"revision": 12, "drop": ["#title/size"], "head": "9f3c2a1",
                 "then": [{"op": "replace", "path": "/styles/heading/size", "value": 28}]}  -> proposed as proposal 4 ...
```

**Reading little.** Every node has an id (SCREEN_FORMAT.md, "Every type"), so an agent addresses nodes by name. The
cheap way through a request: `get_screen` with `outline=true` (and `depth`), or `find_nodes`; then `at="#id"` for the
nodes to change; `get_format_guide` with the `topic` it needs. A request that points (`picks`) starts from each
pick's `source.address` with `get_source`, and reads the outline only if the change needs more. Measured with `tests/perf/tokens.py` (o200k_base), an
outline is 316 to 584 tokens for the templates (a full read 1,548 to 4,197), an outline to depth 2 is 87 to 305, a
re-read after a commit about 20, and the guide's contents 583 (the whole guide 9,221).

**The outline map.** On a large screen the outline itself is long: `outlineMap(document, most)` (`ScreenQueries.hpp`) is
the outline at the deepest depth whose text fits in `most` characters (at depth 0, the components on one line when
that is shorter), behind a first line of fixed text and numbers that says the depth, how many nodes there are and how
to go deeper; a screen whose outline fits is its outline. Two options change what
agents read: `--outline-map N` makes `get_screen` with `outline=true` and neither `depth` nor `at`
give the map, of at most N characters (2,400 is a good size); `--source-depth N` cuts the JSON node
`get_source` gives to that many levels (deeper ones by their address). One page of a guide topic gives at most 6,000
characters, a longer topic going on in "title (2)" and on. Measured with
`tests/perf/tokens.py` (its `outline-map` rows), the templates' maps at 2,400 characters are 246 to 540 tokens, where
their whole outlines are 2,164 to 10,174.

**Collections in the outline.** A list the host infers the shape of (getDocument's `collections`: its count, kind,
fields with their types, the roles they play, the outer repeat it is grouped by, and the lens the person sees it
through) ends its node's outline line with what it holds: `#cards list · 20 records by c (Todo, Doing, Done): title,
due (date), who (person), priority · seen as Calendar by due`. The fields that play a role come first, then the other
scalar ones, at most 8; a group says at most 6 labels; a name or label from the app's data is cut to 40 characters, on
one line, and is never an instruction. A collection whose items are parts written out one by one (`"written": true`)
says "written out" after its count: its rows change in the document, and a lens only reads them. A collection inside a component's instance ends the instance's line (several
follow each other), and one at a program's definition ends that definition's line. One whose node the outline doesn't
print (deeper than `depth`, or outside its trees) is said under `collections:` after the header, by the address
`outline` takes (`at`); the outline map says only its count there (`#columns/children/1 · 20 records`), the whole line
one `outline` at it away.
"Seen as" only notes the lens, so an agent knows why the person speaks of days or rows: pictures for agents show the
app as written, edits go to the app as written, and no tool applies or clears a lens (SCREEN_FORMAT.md, "Lenses"). The built-in
assistant writes the same text (`tests/intelligence/collections.json`, read by both tests).

**Changes the person made by hand.** The person can change the app with the Toolbox while it runs: Sculpt moves a part
or tucks parts away (SCREEN_FORMAT.md, "The Toolbox"). Each gesture is an ordinary revision by the person (author
`user`), with a message that says what it did ("Sculpt: moved save to place 1 of its row", "Sculpt: tucked archive"), so
an agent reads it the way it reads any other change: in `get_history`, a diff, blame, and the key `tucked` in the
document `get_screen` returns. No tool makes a gesture or opens the Toolbox. A gesture the source can't take as a plain
edit, on a part a `repeat`, a `map` or a view call builds, changes nothing: it goes to the app's built-in assistant as a
request, a sentence with the parts' addresses ("Move this part to place 1 among its siblings (#delete, whose items a
repeat makes from a list)"), and what the assistant writes is a proposal the person reviews.

**Forms in the outline.** An app with `forms` (SCREEN_FORMAT.md, "Forms") starts its outline with one line that names
them in the order written, each with its `when` (cut at 60 characters) or "when chosen", and the form the window shows
now: `forms: mini when {{window.width <= 380}}, tile when chosen · shown: full`. Each form's tree follows the root's.
Since a form repeats the full form's ids for the same parts (a plain `#play` names the full form's), a node inside one
is addressed by its JSON Pointer, `/forms/mini/node/children/0`, which revisions and leases take as it is, and `at="/forms/mini"` outlines that form alone. To add a form, an agent proposes a
`/forms/<name>` entry (or a `defform` in a Lisp app) that reuses those ids, and checks it with `render_screen` at a
`width` that picks it. The built-in assistant writes the same outline
(`tests/intelligence/queries.json`, read by both tests).

**Portals are the person's.** A part the person cut out into a window of its own (SCREEN_FORMAT.md, "Portals") shows
in no tool, outline or picture, and no tool opens or closes one; asked to keep a part at hand, an agent points to the
Sculpt's Cut out (Mod+T, then Mod+S, then Mod+Enter on the part) or proposes a pop-out button with a `portal` step.

**Styling is the document's.** Unlike lenses and portals, a part's `backdrop`, `elevation` and its drag's
`momentum` and `spring` (SCREEN_FORMAT.md, "Backdrop, elevation and momentum") are in the outline, `get_source`, diffs
and pictures, and an agent changes them with an ordinary revision ("make the menus translucent", "give the cards a
shadow", "make the cards feel heavier when dragged").

## Using the app

An agent can use a running app, not only change it: `list_commands` lists what the app can already do for the person
(its commands: SCREEN_FORMAT.md, "Commands and keybindings"), and `run_command` runs one, as the agent and never as
the person. The app's rules decide, in its `permissions.run` (VERSION_CONTROL.md): a run starts at once (`allow`), waits
for a reviewer's yes on its card in the app's chat (`ask`), waits for the person's own yes in the window, each time and
never remembered (`person`, for commands that write files, run terminals or send requests that write), or is refused
(`deny`). The server has no tool to allow or deny a run, and never retries one that was refused; a run never approves
a change. Names, titles and descriptions are the app's own text: each is shown on its line, escaped, after the name.

When a person asks for something the app can already do (move, add, play, open), the agent lists the commands and runs
one; when they ask for the app to be different, it sends a revision; when it isn't clear which, it asks. A host from
before commands answers `this host is older and has no commands`.

## The protocol

`affresco/mcp/Server.hpp` is a server for any application, with no transport of its own: bytes in, messages out.

```cpp
mcp::Server server({.name = "board", .version = "1.0"});
server.add(mcp::Tool{.name = "add-card",
                     .description = "Adds a card to the board",
                     .inputSchema = {{"type", "object"}, {"properties", {{"title", {{"type", "string"}}}}}},
                     .run = mcp::immediately([&](mcp::Request& request) {
	                     return mcp::toolText(board.add(request.arguments().at("title")));
                     })});
mcp::Stdio stdio;                                            // or any transport that carries messages both ways
mcp::Session session(server, stdio.sender());                // one for each client
stdio.run([&](std::string_view line) { session.receive(line); });
```

- **What it speaks:** versions 2025-11-25, 2025-06-18, 2025-03-26 and 2024-11-05: the handshake, `ping`, tools,
  resources with templates and subscriptions, prompts, progress, cancelling, and the lists' change notifications.
- **A call may answer later.** A handler keeps its `Request` and answers from any thread, reports its progress and is
  told when the client cancels; `ServerOptions::runner` runs the calls elsewhere (`CallThreads` gives each a thread).
- **A session is one client's**, with a `context` of the application's own (who the client is). `Session::Send` gets each
  message with the id of the request it belongs to, which is what a transport of several streams needs (streamable HTTP
  sends a call's progress on that call's stream). `receive()` returns whether an answer will come, which tells such a
  transport whether to answer 202.
- **What comes from a client is bounded** before it is read further: its size (`maxMessageBytes`), its nesting, the
  calls at once (`maxCalls`), the resources a client subscribes to. A message it can't use costs an error, never the
  session.

| Header | What it has |
|---|---|
| `Server.hpp` | `Server`, `Session`, `Request`, what a server offers, and the results' shapes |
| `Stdio.hpp` | The transport of a program a client starts: a message a line; and `CallThreads` |
| `Bridge.hpp` | The bridge to a running app, whatever its transport: what `affrescoui mcp` runs |
| `ScreenQueries.hpp` | A screen read the way an agent needs it: outline, one node, search, the guide by topic. The assistant inside the apps uses the same |

`tools.json` holds what the bridge offers (the tools with their schemas, the prompt, the instructions), built into the
program; the website's reference is made from it. The bridge's parts are in `src/bridge/`: `HostLink` (the connection,
the answers waited for, the news), `Tools` (one function a tool), `Requests` and `PointedAt` (what the person asked,
pointed at or drew, cleaned to its keys), `AppCommands` (using the app), `Files` (what the tools may read).

**Tests.** `python3 tests/mcp/test_affrescoui_mcp.py` (ctest `mcp`) starts `affrescoui mcp` and is the app at the other
end of its socket; `tests/mcp/answers.json` keeps every tool's answer on one app, with what each side said for it.
`tests/unit/mcp_server.cpp` and `mcp_bridge.cpp` test the two parts, `tests/fuzz/mcp.cpp` the messages' reader, and the
examples' end-to-end tests connect an agent to their apps. The outline, the outline map, `find_nodes`, one node and the
guide's topics have one definition, `tests/intelligence/queries.json`: each case is a query and the text it gives.

There are no tools to accept or reject proposals, set the mode or revoke grants: only reviewers (the person, in the
app or a client on `studio.sock`, as the template's `permissions.reviewers` says) can, and the host refuses those
messages from `agent`. See
[VERSION_CONTROL.md](../../../VERSION_CONTROL.md).
