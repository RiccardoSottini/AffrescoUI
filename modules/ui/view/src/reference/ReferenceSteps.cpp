/// @file
/// format::stepKeys(): the reference of the steps.
///
/// Each entry is a key: the schema of its value and its row in SCREEN_FORMAT.md (Reference.hpp). Which keys exist,
/// and in what order, the registries decide; ReferenceTest checks this table against them.

#include "Reference.hpp"

#include <array>

namespace affresco::format {

namespace {

/// The keys of a step: the steps, then the keys they read.
constexpr auto stepTable = std::to_array<KeyReference>({
    {"set", "", R"(`{ "set": "state.current", "to": "{{index}}" }`)", "steps"},
    {"push", "", R"(`{ "push": "state.columns[c].cards", "value": "{{state.draft}}" }`)", "steps"},
    {"remove", "", R"(`{ "remove": "state.items", "at": 0 }`, or without `at` to delete a key of an object)", "steps"},
    {"toggle", "", R"(`{ "toggle": "state.dark" }`; a setting not set yet flips from its default)", "steps"},
    {"increment", "", R"(`{ "increment": "state.clicks", "by": 1 }`)", "steps"},
    {"if", "", R"(`{ "if": "{{length(state.draft) == 0}}", "then": [...], "else": [...] }`)", "steps"},
    {"forEach", "", R"(`{ "forEach": "state.items", "as": "item", "index": "i", "do": [...] }`)", "steps"},
    {"while", "", R"(`{ "while": "{{state.n < 10}}", "do": [...] }` (at most 10,000 iterations))", "steps"},
    {"run", "",
	 "`{ \"run\": \"moveCard\", \"with\": { \"from\": \"{{c}}\", \"to\": \"{{c + 1}}\" } }`: an action with variables; "
	 "the name may be computed, and `with` too (`\"{{item.with}}\"`, an object or null)",
	 "steps"},
    {"call", "",
	 "`{ \"call\": \"pickFile\", \"with\": {...}, \"into\": \"state.file\", \"onError\": [...] }`: a native function "
	 "(`Screen::onCall`); `error` in `onError`, `result` in `then`. A slow one (`Screen::onAsyncCall`) runs on a "
	 "worker thread: "
	 "`\"loading\": \"state.busy\"` is true while it runs, `\"progress\": \"state.done\"` goes from 0 to 1, partial "
	 "results stream into `into`, `\"timeout\": 5000` ends it with the error `timeout`, `then` runs with `result`",
	 "outsideSteps"},
    {"cancel", "", R"(`{ "cancel": "search" }`: stop the running slow calls of a function; they change nothing more)",
	 "outsideSteps"},
    {"invoke", "",
	 "`{ \"invoke\": \"files.read\", \"with\": {\"path\": \"a.txt\"}, \"into\": \"state.text\" }`: a method of "
	 "a declared service, answered later; `loading`, `progress`, `timeout` (ms, default 30000), `id` (a new call with "
	 "the same id cancels it), `onDone` with `result`, `onError` with `error` (`{code, message, data}`); a stream's "
	 "events go to `append` (the last `keep`) or run `onEvent` once per event, with it as `event`",
	 "outsideSteps"},
    {"request", "",
	 "`{ \"request\": \"api.getProject\", \"with\": {\"id\": \"{{state.id}}\"}, \"into\": \"state.project\", "
	 "\"loading\": \"state.busy\" }`: an operation (or a WebSocket message) of a declared connection, built from its "
	 "declaration; the keys of `invoke`, with `error` as `{code, message, status, body}`. In a preview only a read "
	 "without a `mock` reaches the server: the others answer with their mock, or fail with `preview`",
	 "outsideSteps"},
    {"subscribe", "",
	 "`{ \"subscribe\": \"build.output\", \"append\": \"state.log\", \"keep\": 500, \"id\": \"build\" }`: a "
	 "stream of a declared service or connection until `cancel` or its node goes; `do` runs once per event, with it "
	 "as `event`",
	 "outsideSteps"},
    {"respond", "",
	 "`{ \"respond\": \"{{state.answer}}\" }` or `{ \"respond\": null, \"error\": \"no\" }`: answers the "
	 "service request that ran the action `service:method` (its `request`); a control step",
	 "outsideSteps"},
    {"signIn", "",
	 "`{ \"signIn\": \"api\", \"onDone\": [...], \"onError\": [...] }`: signs in to the provider a connection's "
	 "`auth` declares (OAuth 2: the browser with PKCE, or a device code), then its requests carry the token. The "
	 "token never reaches the document or the state: the `auth` variable shows `{state, account, expires}`, and "
	 "`error` in `onError` is `{code, message}`. To a server (a connection with a `contract`) it takes the `code` or "
	 "the "
	 "`token` the person typed: `{ \"signIn\": \"osteria\", \"code\": \"{{state.code}}\" }`. A control step",
	 "outsideSteps"},
    {"signOut", "", R"(`{ "signOut": "api" }`: forgets the sign-in and its kept token; a control step)",
	 "outsideSteps"},
    {"chooseFolder", "",
	 "`{ \"chooseFolder\": \"workspace\", \"onDone\": [...] }`: after the event, "
	 "the person chooses the folder a root names in the OS's dialog (if the host lets them); its services start again "
	 "on it. `result` is `{name}` (never where it is), `error` `{code, message}`, a cancel runs nothing. A control "
	 "step",
	 "outsideSteps"},
    {"saveFile", "",
	 "`{ \"saveFile\": \"{{state.deck}}\", \"name\": \"{{state.deck.title}}.json\", \"onDone\": [...] }`: after the "
	 "event, writes the value as a JSON file (at most 16 MB) where the person chooses in the OS's save dialog. "
	 "`result` is `{name, bytes}` (never where it is), `error` `{code, message}`, a cancel runs nothing. A control "
	 "step",
	 "outsideSteps"},
    {"openFile", "",
	 "`{ \"openFile\": \"state.deck\", \"extensions\": [\"json\"], \"onDone\": [...] }`: after the event, "
	 "reads a JSON file (at most 16 MB) the person chooses in the OS's open dialog into the state path. `result` is "
	 "`{name, bytes}`, `error` `{code, message}` (not JSON, too large), a cancel runs nothing. With `\"comments\": "
	 "true` it also reads the comments and trailing commas settings and theme files have. With `\"as\": \"image\"` "
	 "it reads a PNG or JPEG picture (at most 8 MB; `png`, `jpg` and `jpeg` by default) as a data URI that an "
	 "`image` node's `source` shows and a saved document carries, and `result` is `{name, bytes, width, height}`. A "
	 "control step",
	 "outsideSteps"},
    {"export", "",
	 "`{ \"export\": \"pdf\", \"pages\": [\"page-1\", \"page-2\"], \"size\": [960, 540], \"title\": \"Deck\" }`: "
	 "draws nodes as a file the person saves after the event: a vector PDF of one page per node (`size` in points, "
	 "else each node's own), `\"png\"` of each node (`scale` pixels a unit, 2 by default; several nodes are "
	 "written as numbered files beside the chosen name, `Deck-1.png`, `Deck-2.png`..., at most 500, and `result.files` "
	 "names them), or `\"gltf\"` of one `scene` "
	 "node: what it shows, as a `.gltf` file with its buffer embedded, and the clips given as `animations` (textures "
	 "aren't written: `result.warnings` names them). Snapshot nodes make good pages. `result` is `{name, pages, "
	 "bytes}`, `error` `{code, message}`. A control step",
	 "outsideSteps"},
    {"runInTerminal", "",
	 "`{ \"runInTerminal\": \"t1\", \"text\": \"make\" }`: types the line (at most 64 KiB) and a newline into the "
	 "session of a `terminal` node, once a node first shows it if none has yet. A control step",
	 "outsideSteps"},
    {"clearTerminal", "",
	 "`{ \"clearTerminal\": \"t1\" }`: clears a terminal session's scrollback and asks its program to redraw. A "
	 "control step",
	 "outsideSteps"},
    {"closeTerminal", "",
	 R"(`{ "closeTerminal": "t1" }`: ends a terminal session's program and forgets the session. A control step)",
	 "outsideSteps"},
    {"emit", "", R"(`{ "emit": "saved", "data": {...} }`: an event for every connected peer)", "outsideSteps"},
    {"send", "", R"(`{ "send": "host", "data": {...} }`: a message on a declared channel)", "outsideSteps"},
    {"connect", "", R"(`{ "connect": "host" }`: connect a declared channel now)", "outsideSteps"},
    {"ask", "",
	 "`{ \"ask\": \"{{state.draft}}\", \"into\": \"state.asked\" }`: asks the agents in plain words, with "
	 "`options` (an object) passed on to them, and `picks` (at most one a drawing); replies run `ask:reply`, with "
	 "`drawn` if a drawing went, never as the person's decision (Asking the agents). A control step",
	 "outsideSteps"},
    {"cancelAsk", "",
	 "`{ \"cancelAsk\": \"{{state.asked}}\" }`: stops requests of `ask` still in progress (an id or a list): they "
	 "become `cancelled`, the agents are told, and their later replies are dropped. A control step",
	 "outsideSteps"},
    {"attach", "",
	 "`{ \"attach\": { \"accept\": [\"audio/*\"] }, \"into\": \"state.files\" }`: the person's files as "
	 "attachments (Assets). A control step",
	 "outsideSteps"},
    {"pick", R"json({"enum": ["node", "sketch"]})json",
	 "`{ \"pick\": \"node\", \"hint\": \"Point at what to change\", \"into\": \"state.pointed\" }`: after the "
	 "person's own press, they point at an element (at several with `\"many\": true`, Shift adding each, `result` "
	 "then a list), or draw on the window with `\"sketch\"`; the engine keeps its record (where it is written, never "
	 "its data; a drawing's marks, places and parts, its ink kept apart) and runs `onDone` with `result`, or "
	 "`onCancel` (Pointing at a node). A control step",
	 "outsideSteps"},
    {"unpick", "",
	 "`{ \"unpick\": \"{{state.pointed.id}}\" }`: forgets pick records (an id or a list); an unknown id is "
	 "ignored. A control step",
	 "outsideSteps"},
    {"listen", R"json({"enum": ["start", "stop", "cancel", "toggle"]})json",
	 "`{ \"listen\": \"toggle\", \"into\": \"state.draft\" }`: turns the microphone on, from the person's own press "
	 "only, and writes what they say into a state path as they speak, where the caret of the `editor` bound to it is; "
	 "`language` (a tag) is the screen's locale without it. `stop` keeps the words, `cancel` puts the text back; "
	 "`onDone` gets `result`, the words, `onError` gets `error`, `{code, message}`, and `onCancel` runs when the "
	 "person "
	 "gave up (Speaking into a field). A control step",
	 "outsideSteps"},
    {"patch", "", R"(`{ "patch": [JSON Patch ops], "message": "..." }`: the app revises its own document)", "steps"},
    {"navigate", "", R"(`{ "navigate": "settings" }` or `"back"`)", "steps"},
    {"focus", "",
	 R"(`{ "focus": "#input" }` (a container gives it to its first focusable node), `{ "scrollTo": "#row7" }` )"
	 R"((after the update, waiting up to two frames for a node that is still being laid out); `"#form #input"`: the )"
	 R"(`input` inside `form`, for a component's node)",
	 "steps"},
    {"scrollTo", "", "", "steps"},
    {"edit", "",
	 R"(`{ "edit": "sortLines", "in": "#code" }`, `{ "edit": "type", "text": "hi" }`, `{ "edit": "cut", "span": "word", )"
	 R"("into": "state.kill" }`: an editor's command, in "in" or the focused one; a cut's "span" is "lineEnd", )"
	 R"("word", "selection" or "line"; a "type" with "line", "column", "toLine" and "toColumn" (from 1) types over )"
	 R"(that range; "recenter", "recenterTop" and "recenterBottom" scroll the caret's row to the middle, the top or the bottom)",
	 "steps"},
    {"in", "", "", ""},
    {"line", "", "", ""},
    {"column", "", "", ""},
    {"toLine", "", "", ""},
    {"toColumn", "", "", ""},
    {"prefix", "", "", ""},
    {"span", "", "", ""},
    {"press", "", R"(`{ "press": "ctrl+x ctrl+s", "in": "#ed" }`: keys as typed, unheard by bindings)", "steps"},
    {"dismiss", R"json({"const": true})json",
	 "`{ \"dismiss\": true }`: closes the open overlays, e.g. a menu once an item is chosen", "steps"},
    {"form", R"json({"type": "string"})json",
	 "`{ \"form\": \"mini\" }`: shows that form of `forms` (or `\"full\"`, the root) whatever its `when`, until "
	 "`{ \"form\": \"auto\" }` lets the forms' `when` choose again; a view, never a change of the document",
	 "steps"},
    {"after", "", R"(`{ "after": 2000, "do": [...] }`: later)", "steps"},
    {"debounce", "", R"(`{ "debounce": 300, "do": [...] }`: later, unless run again in the meantime (search boxes))",
	 "steps"},
    {"animate", "",
	 R"(`{ "animate": "state.progress", "to": 100, "ms": 300, "easing": "out" }` (`linear`, `in`, `out`, `inOut`))",
	 "steps"},
    {"copy", "", R"(`{ "copy": "{{state.link}}" }`: to the clipboard)", "steps"},
    {"paste", R"json({"enum": ["text", "image"]})json",
	 R"(`{ "paste": "text", "into": "state.clip", "onDone": [...] }`: the clipboard's text (at most 1 MiB), into a state path, and to `onDone` as `result`; only on the person's own click or key, never a timer, a reply or a revision's step. `{ "paste": "image", "as": "clip", "into": "state.pasted" }` takes the clipboard's image instead (macOS for now; a 64 MiB PNG and 4,096 by 4,096 pixels at most): an `image` node with `"source": "clip"` shows it, and the value is `{ "image", "width", "height" }`, or null when the clipboard holds none. A control step)",
	 "steps"},
    {"copyImage", "",
	 R"(`{ "copyImage": "chart" }`: puts a named image of the screen (a `snapshot`'s, one pasted or set by the host) on the clipboard, where the system takes one (macOS for now). A control step)",
	 "steps"},
    {"lisp", "",
	 R"(`{ "lisp": "kill-line" }` or `{ "lisp": "move", "with": ["{{item.id}}", 2] }`: a function of the document's program, its parameters by name from the variables, or given in order (RFC 0005; `"run"` names one too))",
	 "steps"},
    {"only", "", "", "steps"},
    {"evaluate", "",
	 R"(`{ "evaluate": "{{state.text}}", "file": "init.lisp", "then": "shown" }`: Lisp text, on the person's own press, never a timer or a handler that fires by itself. What they typed themselves: each definition becomes an entry in one revision of theirs, then the other forms run for their values as their code. Anything else: its definitions are a proposal in the name `plugin:evaluated`, and if it holds anything else, nothing happens; with `"confirm": true`, the window asks the person first, showing the whole text, and only their own yes runs it as theirs, once. `then` gets `result`, the last one's value as Lisp, `error` and `proposal`)",
	 "steps"},
    {"propose", "",
	 R"(`{ "propose": "{{state.text}}", "as": "init.lisp", "file": "init.lisp", "then": [...], "onError": [...] }`: Lisp text of definitions, or a change set, as a proposal in the name `plugin:<as>`, whatever the rules would let it do; `then` gets `proposal`, `onError` gets `error`)",
	 "steps"},
    {"exportChanges", "",
	 R"(`{ "exportChanges": "my init", "only": "/program/init.lisp", "from": 0, "into": "state.changes" }`: the commits on main after `from`, those that only touch what starts with `only`, as a change set)",
	 "steps"},
    {"runHooks", "",
	 R"(`{ "runHooks": "after-save", "with": ["{{item.name}}"] }`: runs a program's functions added to that hook point (`defhook`, `add-hook`), each under its own author's authority)",
	 "steps"},
    {"log", "", R"(`{ "log": "n is {{state.n}}" }`, a comment, `{ "stop": true }` (end the action))", "steps"},
    {"note", "", "", "steps"},
    {"stop", "", "", "steps"},
    {"preview", "",
	 "Review and history, e.g. `{ \"accept\": \"{{proposals[0].id}}\", \"head\": \"{{proposals[0].head}}\" }` "
	 "(`accept` names the head the user reviewed; refused if the proposal moved since). `revert` undoes an earlier "
	 "commit and keeps the later ones; where a later change conflicts, it carries the person's choice: "
	 "`{ \"revert\": \"{{c.id}}\", \"drop\": \"all\", \"head\": \"{{state.plan.head}}\" }`, `drop` (those later "
	 "changes are taken out too) and `keep` (they stay, and that part is not undone) each a list of conflict paths or "
	 "`\"all\"`, `head` the head of main the plan was worked out on (refused if main moved since)",
	 "steps"},
    {"endPreview", R"json({"const": true})json", "", "steps"},
    {"accept", "", "", "steps"},
    {"reject", "", "", "steps"},
    {"restore", "", "", "steps"},
    {"revert", "", "", "steps"},
    {"undo", R"json({"const": true})json", "", "steps"},
    {"allowRun", "",
	 R"(`{ "allowRun": "{{item.id}}", "always": true, "for": "8h" }`: the person allows a command run a peer asked for that waits (`runs`); `always` also lets that channel run that command without asking, for `for` or as long as the review policy says)",
	 "steps"},
    {"denyRun", "", R"(`{ "denyRun": "{{item.id}}", "reason": "not now" }`: the person refuses a run that waits)",
	 "steps"},
    {"undoRun", "",
	 R"(`{ "undoRun": "{{item.id}}" }`: puts back what a run changed, refused when that was changed since)", "steps"},
    {"undoPlan", "",
	 R"(`{ "undoPlan": "{{c.id}}", "into": "state.plan" }`: what undoing that commit would do, without doing it )"
	 R"((`of`, `head`, `outcome`, `conflicts`, `later`, `state`, ...: see "Live protocol"), from any handler; `drop` )"
	 R"(and `keep` ask what that choice would do; `then` gets `result`, the plan, `onError` gets `error`)",
	 "steps"},
    {"to", "", "", ""},
    {"value", "", "", ""},
    {"at", "", "", ""},
    {"by", "", "", ""},
    {"as", "", "", ""},
    {"index", "", "", ""},
    {"with", "", "", ""},
    {"into", "", "", ""},
    {"attachments", "", "", ""},
    {"picks", "", "", ""},
    {"code", "", "", ""},
    {"token", "", "", ""},
    {"hint", "", "", ""},
    {"language", "", "", ""},
    {"loading", "", "", ""},
    {"progress", "", "", ""},
    {"timeout", "", "", ""},
    {"options", R"json({"anyOf": [{"type": "object"}, {"$ref": "#/$defs/v2/dynamic"}]})json", "", ""},
    {"image", "", R"(`{ "image": "undo", "of": "canvas" }`: runs an image operation (see Images))", "steps"},
    {"of", "", "", ""},
    {"audio", R"json({"anyOf": [{"enum": ["play", "pause", "toggle", "stop", "seek", "volume", "pan", "rate", "loop",
		"eq", "master"]}, {"$ref": "#/$defs/v2/dynamic"}]})json",
	 R"(`{ "audio": "play", "of": "song" }`: see Audio)", "steps"},
    {"insert", "",
	 R"(`{ "insert": "songs", "value": { "title": "{{state.draft}}" }, "into": "state.added" }`: stores a record, )"
	 R"(checked against its model; `result` in `then` is the record, `error` in `onError` is `{code, message}` (see )"
	 R"(Data: models and records))",
	 "steps"},
    {"update", "",
	 R"(`{ "update": "songs", "id": "{{song.id}}", "fields": { "rating": 5 } }`: changes fields of records (an `id`, )"
	 R"(a list of them, or a `where`))",
	 "steps"},
    {"delete", "", R"(`{ "delete": "songs", "id": "{{song.id}}" }`: deletes records (an `id`, a list, or a `where`))",
	 "steps"},
    {"undoData", R"json({"enum": [true, "devices"]})json",
	 R"(`{ "undoData": true }`, `{ "redoData": true }`: undoes or redoes the last write step's records, of those made on this device; `{ "undoData": "devices" }`: takes back what another device did to them last)",
	 "steps"},
    {"redoData", R"json({"const": true})json", "", "steps"},
    {"importCsv", "",
	 R"(`{ "importCsv": "songs", "file": "songs.csv", "columns": { "title": "Title" }, "into": "state.report" }`: )"
	 R"(imports a CSV's rows as records (`file` in the screen's folder, or `text`); `result` is )"
	 R"(`{imported, failed, failures}`)",
	 "steps"},
    {"where", "", "", ""},
    {"fields", "", "", ""},
    {"values", "", "", ""},
    {"file", "", "", ""},
    {"text", "", "", ""},
    {"columns", "", "", ""},
    {"separator", "", "", ""},
    {"atomic", "", "", ""},
    {"from", "", "", ""},
    {"openWindow", "",
	 R"(`{ "openWindow": "audience", "fullscreen": true }`: opens a window of the `windows` section, or shows it again; )"
	 R"(`{ "closeWindow": "audience" }` closes it; `{ "closeWindow": "main" }` closes the screen's own window, which )"
	 R"(ends the app (Quit, Exit): only from the person's own click or key, never from a load, a timer, a message or )"
	 R"(a revision)",
	 "steps"},
    {"closeWindow", "", "", "steps"},
    {"openUrl", R"json({"anyOf": [{"type": "string", "pattern": "^[Hh][Tt][Tt][Pp][Ss]?://", "maxLength": 2048},
		{"$ref": "#/$defs/v2/dynamic"}]})json",
	 R"(`{ "openUrl": "https://example.com/help" }`: opens an http:// or https:// web address in the person's browser, )"
	 R"(only after asking them in a question the window draws itself (the whole address shown; Enter or Open says yes, )"
	 R"(Escape or Cancel no). Nothing a screen runs can answer it, so a timer, a message or a revision's code never )"
	 R"(opens one without the person's yes. Any other scheme is an error. A control step)",
	 "steps"},
    {"fullscreen", R"json({"anyOf": [{"type": "boolean"}, {"const": "toggle"}, {"$ref": "#/$defs/v2/dynamic"}]})json",
	 R"(`{ "fullscreen": "toggle" }`: makes the screen's window fill its display, or not (`true`, `false` or )"
	 R"(`"toggle"`); with `of`, a window of the `windows` section. It starts filling the display only from the )"
	 R"(person's own click or key, and Esc always leaves. A control step)",
	 "steps"},
    {"portal", R"json({"anyOf": [{"type": "string", "pattern": "^(#|/program/|close$)", "maxLength": 256},
		{"type": "object", "required": ["of"], "additionalProperties": false,
		 "properties": {"of": {"type": "string", "maxLength": 256}, "item": {}}},
		{"$ref": "#/$defs/v2/dynamic"}]})json",
	 R"(`{ "portal": "#controls" }`: asks the host to show that part of the app live in a window of its own (a pop )"
	 R"(out), the person's view only; `{ "portal": { "of": "#card", "item": "{{item.id}}" } }` names a part inside a )"
	 R"(row of a repeat by its item's `id`, else its `ref` (a text or a number, at most 128 bytes); )"
	 R"(`{ "portal": "close", "of": "#controls" }` asks to close it. The address is an `#id` or a program address )"
	 R"((`/program/<file>/<name>`), at most 256 bytes. Only from the person's own click or key; a host that opens no )"
	 R"(portals does nothing and says so in the log. A control step)",
	 "steps"},
    {"item", "", "", ""},
    {"camera", "",
	 R"(`{ "camera": "#viewport", "view": "front" }`: moves a scene's camera (`view`, `frame`, `projection`, `orbit`, )"
	 R"(`zoom`: see `scene`))",
	 "steps"},
    {"view", R"json({"anyOf": [{"enum": ["front", "back", "left", "right", "top", "bottom"]},
		{"$ref": "#/$defs/v2/dynamic"}]})json",
	 "", ""},
    {"frame", "", "", ""},
    {"projection", R"json({"anyOf": [{"enum": ["perspective", "orthographic", "toggle"]},
		{"$ref": "#/$defs/v2/dynamic"}]})json",
	 "", ""},
    {"orbit", "", "", ""},
    {"zoom", "", "", ""},
    {"transform", "",
	 R"(`{ "transform": "#viewport", "mode": "translate" }`: a scene's modal move of its selection, after the )"
	 R"(pointer until a click; `axis` locks it, `value` types its amount (units, degrees or a factor; null follows )"
	 R"(the pointer again), `end` (confirm, cancel) ends it)",
	 "steps"},
    {"mode", R"json({"anyOf": [{"enum": ["translate", "rotate", "scale"]}, {"$ref": "#/$defs/v2/dynamic"}]})json", "",
	 ""},
    {"axis",
	 R"json({"anyOf": [{"enum": ["x", "y", "z", "xy", "yz", "zx", "view"]}, {"$ref": "#/$defs/v2/dynamic"}]})json", "",
	 ""},
    {"end", R"json({"anyOf": [{"enum": ["confirm", "cancel"]}, {"$ref": "#/$defs/v2/dynamic"}]})json", "", ""},
    {"append", "", "", ""},
    {"confirm", R"json({"anyOf": [{"type": "boolean"}, {"type": "string"}]})json", "", ""},
    {"keep",
	 R"json({"anyOf": [{"type": "integer", "minimum": 1, "maximum": 10000}, {"type": "boolean"}, {"type": "string"},
		{"type": "array", "maxItems": 256, "items": {"type": "string", "maxLength": 1024}}]})json",
	 "", ""},
    {"drop", R"json({"anyOf": [{"type": "string"}, {"type": "array", "maxItems": 256,
		"items": {"type": "string", "maxLength": 1024}}]})json",
	 "", ""},
    {"times", R"json({"anyOf": [{"type": "integer", "minimum": 1, "maximum": 1000}, {"type": "string"}]})json", "", ""},
    {"id", "", "", ""},
    {"error", "", "", ""},
    {"data", "", "", ""},
    {"message", "", "", ""},
    {"title", "", "", ""},
    {"name", "", "", ""},
    {"extensions", "", "", ""},
    {"comments", R"json({"type": "boolean"})json", "", ""},
    {"many", R"json({"type": "boolean"})json", "", ""},
    {"pages", "", "", ""},
    {"size", "", "", ""},
    {"scale", "", "", ""},
    {"ms", "", "", ""},
    {"easing", R"json({"enum": ["linear", "in", "out", "inOut"]})json", "", ""},
    {"head", "", "", ""},
    {"reason", "", "", ""},
    {"always", "", "", ""},
    {"for", "", "", ""},
    {"then", "steps", "", ""},
    {"else", "steps", "", ""},
    {"do", "steps", "", ""},
    {"onError", "steps", "", ""},
    {"onEvent", "steps", "", ""},
    {"onDone", "steps", "", ""},
    {"onCancel", "steps", "", ""},
});

} // namespace

std::span<const KeyReference> stepKeys() { return stepTable; }

} // namespace affresco::format
