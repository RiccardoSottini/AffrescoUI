/// @file
/// format::sectionKeys(), definitions(): the reference of the sections and the shared values (the steps' are in
/// ReferenceSteps.cpp).
///
/// Each entry is a key: the schema of its value and its row in SCREEN_FORMAT.md (Reference.hpp). Which keys exist,
/// and in what order, the registries decide; ReferenceTest checks this table against them.

#include "Reference.hpp"

#include <array>

namespace affresco::format {

namespace {

/// The top-level sections, in the order of the table.
constexpr auto sectionTable = std::to_array<KeyReference>({
    {"version", R"json({"const": 2})json",
	 "Required. `2` (a file of version 1 is read by migrating it: \"Migrating from version 1\").", "sections"},
    {"root", R"json({"$ref": "#/$defs/v2/node",
		"description": "The window's root panel: it always fills the window"})json",
	 "Required. The window's root node. It always fills the window, so layout properties aren't allowed on it, and "
	 "it is a `panel` whatever its type: a `row`, `column` or `grid` goes inside it, with `\"fill\": true` "
	 "(`affrescoui check` reports a container root).",
	 "sections"},
    {"forms", R"json({"type": "object", "maxProperties": 16,
		"description": "Other roots of the same screen: the first whose when holds is shown in place of root",
		"propertyNames": {"pattern": "^[A-Za-z_][A-Za-z0-9_-]{0,63}$", "not": {"enum": ["full", "auto"]}},
		"additionalProperties": {"type": "object", "required": ["node"], "additionalProperties": false,
		"properties": {"node": {"$ref": "#/$defs/v2/node"}, "when": {"type": "string"},
		"note": {"type": "string"}}}})json",
	 "`name → {\"when\": \"{{window.width <= 380}}\", \"node\": {...}, \"note\": \"...\"}`: other forms of the app, "
	 "views of the same state. After every update and resize, the first form (in the order written) whose `when` "
	 "holds is shown in place of `root`, else `root` (the form `full`); a form without `when` is shown only when "
	 "chosen (the `form` step, or the person's pin). Its `node` follows `root`'s rules. An id may come once in `root` "
	 "and once in each form: parts with the same id fly into each other as the form changes. At most 16 forms, "
	 "named by a letter or `_` then letters, digits, `_` and `-`, at most 64 bytes; `full` and `auto` are reserved. "
	 "The `form` variable names the form shown.",
	 "sections"},
    {"format", R"json({"const": "affrescoui-screen"})json", "`\"affrescoui-screen\"`, for tools.", "sections"},
    {"note", R"json({"type": "string"})json", "A comment.", "sections"},
    {"window", R"json({"type": "object", "additionalProperties": false, "properties": {"title": {"type": "string"},
		"width": {"type": "integer", "minimum": 1}, "height": {"type": "integer", "minimum": 1},
		"minWidth": {"type": "integer", "minimum": 0}, "minHeight": {"type": "integer", "minimum": 0},
		"menuBar": {"type": "array", "description": "The native menu bar: menus of the menus section",
		"items": {"type": "object", "required": ["menu"], "additionalProperties": false,
		"properties": {"menu": {"type": "string"}, "title": {"type": "string"}}}},
		"focusRing": {"description": "The ring around the node the keyboard focused: a colour, or its look, or false",
		"anyOf": [{"type": "string"}, {"const": false}, {"type": "object", "additionalProperties": false,
		"properties": {"color": {"type": "string"}, "width": {"type": "number", "minimum": 0},
		"offset": {"type": "number", "minimum": 0}}}]}, "icon": {"type": "string",
		"description": "The window's icon (the app's in the macOS Dock): a PNG, JPEG or SVG file, as an image's file"},
		"keyLabels": {"enum": ["platform", "mac", "pc", "letters", "emacs"],
		"description": "How keys are labelled in menus, commands and keybindings"}}})json",
	 "`title`, `width`, `height`, `minWidth`, `minHeight` (integers); `menuBar`: the native menu bar, a list of "
	 "`{ \"menu\": \"file\", \"title\": \"File\" }` naming menus of the `menus` section (macOS, Windows; elsewhere "
	 "none, and `window.nativeMenuBar` is false so the screen can draw its own); `focusRing`: the ring around the "
	 "node the keyboard focused: a colour, `{ \"color\": \"#2563EB\", \"width\": 2, \"offset\": 2 }` (the "
	 "defaults), or `false` (none); `icon`: the window's icon (on macOS the app's, in the Dock; none on Wayland), a "
	 "PNG, JPEG or SVG file under the rules of an image's `file`; "
	 "`keyLabels`: the notation of `keyLabel`s, `\"platform\"` (the default), `\"mac\"`, `\"pc\"` or "
	 "`\"letters\"` (`C-x`, `M-<`; `\"emacs\"` is its older name).",
	 "sections"},
    {"fonts", R"json({"type": "object",
		"description": "Fonts by name; \"default\" is used by text without a \"font\"",
		"additionalProperties": {"type": "object", "required": ["file", "size"],
		"additionalProperties": false, "properties": {"file": {"type": "string"},
		"size": {"anyOf": [{"type": "number", "exclusiveMinimum": 0}, {"$ref": "#/$defs/v2/tokenName"}]}, "fallback": {"type": "array",
		"description": "Other fonts in \"fonts\", asked in order for characters this one lacks; drawn at this font's size",
		"maxItems": 8, "items": {"type": "string"}}, "bold": {"type": "boolean",
		"description": "Thickened outlines, for a file that has only a regular weight"}, "italic": {"type": "boolean",
		"description": "Slanted outlines, for a file that has only an upright style"}}}})json",
	 "`name → { \"file\", \"size\", \"fallback\", \"bold\", \"italic\" }`, paths relative to the screen file (TrueType "
	 "or OpenType, a collection's first font). `default` is used by text without a `font`. Text is UTF-8, shaped per "
	 "script "
	 "(kerning, ligatures, Arabic, Indic; right-to-left runs), colour emoji from COLR fonts. `\"fallback\": "
	 "[\"symbols\"]` names other fonts asked in order for a character this one lacks; a character none has shows as "
	 "`?` (macOS menu key labels use ⌘ ⇧ ⌥ ⌃, which JetBrains Mono has). `\"bold\": true` and `\"italic\": true` "
	 "thicken or slant the outlines, for headings from a file with one weight: `\"heading\": { \"file\": "
	 "\"Roboto-Regular.ttf\", \"size\": 20, \"bold\": true }`; a label's `runs` keep its font's style unless they "
	 "set their own.",
	 "sections"},
    {"languages", R"json({"type": "object", "maxProperties": 64,
		"description": "Code languages an editor's \"language\" names: patterns whose scopes the @syntax.* tokens colour, and editing rules",
		"additionalProperties": {"type": "object", "additionalProperties": false, "properties": {
		"title": {"type": "string"}, "aliases": {"type": "array", "maxItems": 64, "items": {"type": "string"}},
		"files": {"type": "array", "maxItems": 64, "items": {"type": "string"}},
		"comments": {"type": "object", "additionalProperties": false, "properties": {"line": {"type": "string"},
		"block": {"type": "array", "minItems": 2, "maxItems": 2, "items": {"type": "string"}}}},
		"brackets": {"$ref": "#/$defs/v2/characterPairs"}, "pairs": {"$ref": "#/$defs/v2/characterPairs"},
		"indent": {"type": "object", "additionalProperties": false, "properties": {"increase": {"type": "string"},
		"decrease": {"type": "string"}}}, "wordPattern": {"type": "string"},
		"patterns": {"type": "array", "items": {"type": "object"}},
		"repository": {"type": "object", "additionalProperties": {"type": "object"}}}}})json",
	 "`name → language`: the code languages that an editor names in `language` (by name, alias or file name): their "
	 "patterns, scopes and editing rules (see Code languages).",
	 "sections"},
    {"colors", R"json({"type": "object",
		"description": "Named colors (\"@name\"), or per theme: {\"light\": ..., \"dark\": ...}",
		"additionalProperties": {"anyOf": [{"$ref": "#/$defs/v2/hexColor"}, {"type": "object",
		"minProperties": 1, "additionalProperties": {"$ref": "#/$defs/v2/hexColor"}}]}})json",
	 "`name → \"#rrggbb\"`, or per theme `name → { \"light\": \"#fff\", \"dark\": \"#111827\" }`. Used as `\"@name\"`.",
	 "sections"},
    {"tokens", R"json({"type": "object", "maxProperties": 4096,
		"description": "Design tokens (\"@name\"): numbers and colors, aliases (\"@other\"), or per theme: {\"light\": ..., \"dark\": ...}",
		"propertyNames": {"pattern": "^[A-Za-z_][A-Za-z0-9_.-]*$"},
		"additionalProperties": {"anyOf": [{"$ref": "#/$defs/v2/tokenValue"}, {"type": "object",
		"minProperties": 1, "additionalProperties": {"$ref": "#/$defs/v2/tokenValue"}}]}})json",
	 "`name → value`: a number (spacing, a radius, a type size), a colour (`\"#rrggbb\"`, `\"transparent\"`), an alias "
	 "(`\"@other\"`, of a token or of `colors`), or per theme `{ \"light\": ..., \"dark\": ... }` of those. Used as "
	 "`\"@name\"` wherever a number or a colour fits (`\"padding\": \"@space.m\"`, a font's `\"size\"`). Switched by "
	 "`theme` like `colors`; a name in both is an error. Aliases go at most 16 deep.",
	 "sections"},
    {"theme", R"json({"description": "Which color variant is shown, e.g. \"{{state.theme}}\""})json",
	 "Which variant of the colors and tokens is shown, usually bound: `\"{{state.theme}}\"`. Without a match, the "
	 "first variant.",
	 "sections"},
    {"strings", R"json({"type": "object", "maxProperties": 68,
		"description": "Translations per locale for t(): {\"default\": \"en\", \"locale\": \"{{state.locale}}\", \"en\": {key: message}}",
		"properties": {"default": {"type": "string"}, "locale": {"type": "string"}, "required": {"type": "boolean"},
		"keep": {"type": "array", "items": {"type": "string"}}},
		"additionalProperties": {"type": "object", "maxProperties": 10000, "additionalProperties": {"type": "string",
		"maxLength": 4096}}})json",
	 "`locale → { key → message }`, with `\"default\"` (the locale a key falls back to) and `\"locale\"` (the locale "
	 "shown, usually bound: `\"{{state.locale}}\"`; else the host's, from the system), `\"required\"` and `\"keep\"` "
	 "(what `affrescoui strings` holds to). `t(\"key\", {params})` "
	 "looks a key up in the locale, then its parents (`fr-CA`, then `fr`), then the default; a key found nowhere shows "
	 "as itself. See Strings and locales.",
	 "sections"},
    {"styles", R"json({"type": "object", "additionalProperties": {"$ref": "#/$defs/v2/node"}})json",
	 "`name → properties`, applied with `\"style\": \"name\"` or `[\"a\", \"b\"]`. A style may itself have a `style`.",
	 "sections"},
    {"components", R"json({"type": "object", "additionalProperties": {"type": "object", "required": ["node"],
		"additionalProperties": false, "properties": {"params": {"type": "object"},
		"node": {"$ref": "#/$defs/v2/node"}, "runsActions": {"type": ["string", "boolean"]},
		"note": {"type": "string"}}}})json",
	 "`name → { \"params\": {defaults}, \"node\": node }`: reusable nodes with parameters; `runsActions` names the "
	 "parameter whose items' `run` it runs (see Components).",
	 "sections"},
    {"screens", R"json({"type": "object", "description": "Screens an \"outlet\" shows; {\"navigate\": name} switches",
		"additionalProperties": {"$ref": "#/$defs/v2/node"}})json",
	 "`name → node`: the screens an `outlet` shows; `{\"navigate\": \"name\"}` switches. The first is shown first.",
	 "sections"},
    {"templates", R"json({"type": "object", "additionalProperties": {"$ref": "#/$defs/v2/node"}})json",
	 "`name → node`, built by code on demand (`Screen::instantiate`).", "sections"},
    {"overlays", R"json({"type": "object", "additionalProperties": {"$ref": "#/$defs/v2/node"}})json",
	 "`name → node`: laid over the window, above the root and its own overlays, e.g. from an `include`d add-on. Each "
	 "is an `overlay` placed in the window by its own anchors unless it says otherwise; it may `use` a component, and "
	 "isn't built while its `when` doesn't hold.",
	 "sections"},
    {"state", R"json({"type": "object"})json", "The app's data, any JSON object.", "sections"},
    {"assets", R"json({"type": "object", "maxProperties": 1000,
		"description": "The files revisions brought, kept with the history, read as asset:<name>",
		"additionalProperties": {"type": "object", "required": ["type", "size", "sha256"], "additionalProperties": false,
		"properties": {"type": {"type": "string"}, "size": {"type": "integer", "minimum": 0},
		"sha256": {"type": "string", "pattern": "^[0-9a-f]{64}$"}}}})json",
	 "`name → {type, size, sha256}`: files revisions brought, kept with the history, read as `\"asset:<name>\"` "
	 "(see Assets).",
	 "sections"},
    {"program", R"json({"type": "object", "maxProperties": 1024,
		"description": "A program's definitions, as text: file -> definition's address -> its form, with its comments",
		"additionalProperties": {"type": "object", "additionalProperties": {"type": "string", "maxLength": 1048576}}})json",
	 "`file → { definition → text }`: a program, each top-level form its exact text with its comments, addressed "
	 "`/program/<file>/<definition>`. It builds the sections it defines (see The Lisp language).",
	 "sections"},
    {"stateTypes", R"json({"type": "object",
		"description": "A type per state key, written as JSON Schema: type, enum, const, properties, required, additionalProperties, items, minimum, maximum, minLength, maxLength, minItems, maxItems",
		"additionalProperties": {"$ref": "#/$defs/v2/stateType"}})json",
	 "`key → type`: what each state key holds, written as JSON Schema (see Typed state).", "sections"},
    {"models", R"json({"type": "object", "maxProperties": 256,
		"description": "The records' collections: collection -> {version, fields, seed, migrations, importFrom}",
		"additionalProperties": {"type": "object", "required": ["fields"], "properties": {
		"version": {"type": "integer", "minimum": 1}, "fields": {"type": "object"}, "seed": {"type": "array"},
		"migrations": {"type": "array"}, "importFrom": {}, "title": {"type": "string"},
		"description": {"type": "string"}, "note": {}}, "additionalProperties": false}})json",
	 "`collection → { \"version\", \"fields\", \"seed\", \"migrations\" }`: the records' models (see Data).",
	 "sections"},
    {"queries", R"json({"type": "object", "maxProperties": 256,
		"description": "Named queries of the records, read as data.<name>",
		"additionalProperties": {"type": "object", "required": ["from"], "properties": {
		"from": {"type": "string"}, "where": {}, "sort": {}, "limit": {}, "offset": {}, "count": {},
		"with": {"type": "object"}, "pull": {"type": "array"}, "note": {}},
		"additionalProperties": false}})json",
	 "`name → { \"from\", \"where\", \"sort\", \"limit\" }`: records read as `data.<name>`. A server's query is "
	 "`{ \"from\": \"shop/menu\", \"with\": {\"course\": \"{{state.course}}\"}, \"pull\": [\"name\", \"price\"] }`: "
	 "kept up "
	 "to date by its connection; `with` are its arguments (one that is needed and null makes it wait), `pull` the part "
	 "of the answer wanted.",
	 "sections"},
    {"topics", R"json({"type": "object", "maxProperties": 64,
		"description": "What the screen does when a server says that something happened (RFC 0009)",
		"additionalProperties": {"type": "object", "required": ["from", "run"], "properties": {
		"from": {"type": "string"}, "run": {"type": "string"}, "with": {"type": "object"}, "note": {}},
		"additionalProperties": false}})json",
	 "`{\"ready\": {\"from\": \"shop/lineReady\", \"run\": \"dishIsReady\", \"with\": {\"dish\": "
	 "\"{{event.dish}}\"}}}`: a "
	 "server's topic runs one of the screen's own commands; `event` is what the server says.",
	 "sections"},
    {"computed", R"json({"type": "object", "description": "Values derived from the state, read as computed.name"})json",
	 "`name → expression`: values derived from the state, read as `computed.name` (see Values).", "sections"},
    {"watch", R"json({"type": "object", "additionalProperties": {"$ref": "#/$defs/v2/handler"},
		"description": "\"state.path\" -> handler, run when it changed"})json",
	 "`\"state.path\" → handler`: runs after an update in which that value changed (`event.value`, `event.previous`).",
	 "sections"},
    {"actions", R"json({"type": "object", "additionalProperties": {"anyOf": [{"$ref": "#/$defs/v2/steps"},
		{"$ref": "#/$defs/v2/command"}]}})json",
	 "`name → steps`, run by handlers, `run` steps, shortcuts and channels; or a command `{ \"title\", "
	 "\"category\", \"icon\", \"enablement\", \"description\", \"do\" }`, listed by the `commands` variable "
	 "(see Commands and keybindings).",
	 "sections"},
    {"keys", R"json({"type": "object", "additionalProperties": {"$ref": "#/$defs/v2/keyHandler"},
		"description": "Screen-wide shortcuts: \"mod+k\" -> handler"})json",
	 "Screen-wide shortcuts: `\"mod+k\" → handler` (see Events).", "sections"},
    {"keyBindings", R"json({"type": "string", "pattern": "^state\\.",
		"description": "The state path of the person's own key bindings, [{keys, command}], run before keys"})json",
	 "`\"state.keyBindings\"`: where the person's own key bindings are, `[{ \"keys\": \"mod+alt+t\", \"command\": "
	 "\"toggleTheme\" }]`, each running a command (an action with a title) by name. They are read before `keys`, so "
	 "one can rebind a key; a disabled command doesn't run. A screen lets people edit them, e.g. as a JSON file.",
	 "sections"},
    {"menus", R"json({"type": "object", "description": "menu -> item key -> item, listed by the menus variable",
		"additionalProperties": {"type": "object", "additionalProperties": {"type": "object",
		"additionalProperties": false, "properties": {"run": {"type": "string"}, "submenu": {"type": "string"},
		"title": {"type": "string"}, "icon": {"type": "string"}, "group": {"type": "string"},
		"order": {"type": "number"}, "when": {"type": "string"}, "with": {"type": "object"}}}}})json",
	 "`menu → { key → { \"run\" or \"submenu\", \"group\", \"order\", \"when\", \"title\", \"icon\" } }`, "
	 "listed by the `menus` variable (see Menus and settings).",
	 "sections"},
    {"settings", R"json({"type": "object", "description": "\"group.name\" -> a schema with a required default",
		"additionalProperties": {"type": "object", "required": ["default"]}})json",
	 "`\"editor.fontSize\" → { \"type\", \"default\", \"title\", \"description\", \"minimum\", ... }`: "
	 "the user's settings, stored in `state.settings` (see Menus and settings).",
	 "sections"},
    {"onLoad", "handler", "A handler run once after the first update.", "sections"},
    {"channels", R"json({"type": "object",
		"description": "Programs the screen talks to; messages run \"name:type\" actions. Revisions can't change it.",
		"additionalProperties": {"type": "object", "required": ["socket"],
		"additionalProperties": false, "properties": {"socket": {"type": "string"},
		"note": {"type": "string"}, "reconnect": {"anyOf": [{"type": "boolean"}, {"type": "number"},
		{"type": "object", "properties": {"after": {"type": "number"}}}]}}}})json",
	 "Programs the screen talks to (see Channels). A capability: revisions can't change it.", "capabilities"},
    {"services", R"json({"type": "object", "maxProperties": 64,
		"description": "Services the screen uses (RFC 0002), each {\"provider\": ...}. Revisions can't change it.",
		"additionalProperties": {"type": "object", "required": ["provider"],
		"properties": {"provider": {"type": "string"}}}})json",
	 "`{\"files\": {\"provider\": \"fs\", \"root\": \"workspace\"}}`: services that `invoke` and `subscribe` "
	 "steps talk to, read by the application's providers (`jsonrpc`, `process`, `fs`); their status is the `services` "
	 "variable. A capability: revisions can't change it.",
	 "capabilities"},
    {"connections", R"json({"type": "object", "maxProperties": 64,
		"description": "Servers the screen talks to over HTTP or WebSocket (RFC 0003), and what it may ask them. Revisions can't change it.",
		"additionalProperties": {"type": "object", "anyOf": [{"required": ["url"]}, {"required": ["server", "contract"]}],
		"additionalProperties": false, "properties": {"url": {"type": "string"},
		"server": {"type": "string"}, "contract": {"anyOf": [{"type": "string"}, {"type": "object"}]},
		"client": {"type": "string"}, "auth": {"anyOf": [{"type": "string"},
		{"type": "object", "required": ["tokenUrl", "clientId"], "additionalProperties": false, "properties": {
		"flow": {"enum": ["browser", "device"]}, "signInUrl": {"type": "string"}, "deviceUrl": {"type": "string"},
		"tokenUrl": {"type": "string"}, "clientId": {"type": "string"}, "issuer": {"type": "string"},
		"scopes": {"type": "array", "maxItems": 32, "items": {"type": "string"}}, "note": {"type": "string"}}}]},
		"headers": {"type": "object", "additionalProperties": {"type": "string"}},
		"timeout": {"type": "integer", "minimum": 1, "maximum": 600000},
		"retry": {"type": "object", "additionalProperties": false, "properties": {"times": {"type": "integer",
		"minimum": 0, "maximum": 5}, "after": {"type": "integer", "minimum": 1, "maximum": 60000}}},
		"reconnect": {"anyOf": [{"type": "boolean"}, {"type": "object", "properties": {"after": {"type": "integer"}}}]},
		"operations": {"type": "object", "maxProperties": 256, "additionalProperties": {"type": "object",
		"additionalProperties": false, "properties": {"method": {"enum": ["GET", "HEAD", "POST", "PUT", "PATCH", "DELETE"]},
		"path": {"type": "string"}, "query": {"type": "object"}, "body": {}, "form": {"type": "boolean"},
		"headers": {"type": "object", "additionalProperties": {"type": "string"}},
		"effect": {"enum": ["read", "write"]}, "stream": {"enum": ["events", "lines"]},
		"result": {"type": "string"}, "timeout": {"type": "integer", "minimum": 1, "maximum": 600000},
		"mock": {"type": "object", "properties": {"status": {"type": "integer"}, "body": {}}}}}},
		"messages": {"type": "object", "maxProperties": 256}, "note": {"type": "string"}}}})json",
	 "`{\"api\": {\"url\": \"https://api.example.com/v1\", \"operations\": {\"getProject\": {\"path\": "
	 "\"/projects/{id}\"}}}}`: servers that `request` and `subscribe` steps talk to, each request built from its "
	 "declared operation (method, `path` with `{name}` segments from `with`, `query`, `body`, `headers`, `effect`, "
	 "`stream`, `result`, `timeout`, `mock`); a `ws://`/`wss://` connection has `messages` and runs the actions "
	 "`name:open`, `name:<type>`, `name:error`, `name:closed`. The host allows the origins (`network.allow`). "
	 "`connections.<name>` is `{online, pending, state, error}`. `auth` signs its requests in: an object declares an "
	 "OAuth 2 provider (`flow` `browser` or `device`, `signInUrl` or `deviceUrl`, `tokenUrl`, `clientId`, `scopes`), "
	 "a string names another connection's; the `signIn` step signs in, the host adds the token, and `auth.<name>` is "
	 "`{state, account, expires, error}`, never a token. A server written with AffrescoUI (RFC 0009) is `{\"server\": "
	 "\"https://shop.example\", \"contract\": \"guest.contract.lisp\"}`: one live connection, whose queries, "
	 "commands and "
	 "topics are the contract's; `connection.<name>` is `{state, signedOut, viewer, waiting, error, refusal, refused, "
	 "undo, outdated, may}`, with `state` `live`, `behind` or `offline`; `outdated` is `{message, parts}` once the "
	 "server has changed so that part of this screen no longer fits. A capability: revisions use its operations, never "
	 "add them.",
	 "capabilities"},
    {"persist", R"json({"type": "array", "items": {"type": "string", "pattern": "^state\\."},
		"description": "State paths kept on disk. Revisions can't change it."})json",
	 "`[\"state.habits\", ...]`: state paths kept on disk across restarts. A capability: revisions can't change it.",
	 "capabilities"},
    {"devices", R"json({"type": "object", "additionalProperties": false,
		"description": "What the devices the app is open on share. Revisions can't change it.",
		"properties": {"own": {"type": "array", "maxItems": 256, "items": {"type": "string", "pattern": "^state\\."}},
		"shared": {"type": "array", "maxItems": 256, "items": {"type": "string", "pattern": "^state\\."}},
		"numbered": {"type": "array", "maxItems": 256, "items": {"type": "string", "minLength": 1}}}})json",
	 "`{\"own\": [\"state.filter\"], \"shared\": [\"state.board\"]}`: which state places every device the app is open "
	 "on shares. Without it the records and the `persist` places are shared, and every other place is each device's "
	 "own. `numbered` lists the models whose records the app numbers by their ids (`FLO-21`): one made on two devices "
	 "at once is two. A capability: revisions can't change it.",
	 "capabilities"},
    {"include", R"json({"anyOf": [{"type": "string"}, {"type": "array", "items": {"type": "string"}}]})json",
	 "`[\"parts/sidebar.lisp\", ...]`: files merged in at load, section by section (this file's entries win; `menus` "
	 "menu by menu, so several files add to one menu; `persist` lists join).",
	 "sections"},
    {"permissions", R"json({"type": "object", "additionalProperties": false,
		"description": "Who may change the running screen (VERSION_CONTROL.md). Revisions can't change it.",
		"properties": {"allow": {"type": "array", "items": {"$ref": "#/$defs/v2/permissionRule"}},
		"ask": {"type": "array", "items": {"$ref": "#/$defs/v2/permissionRule"}},
		"deny": {"type": "array", "items": {"$ref": "#/$defs/v2/permissionRule"}},
		"reviewers": {"type": "array", "items": {"type": "string"}},
		"run": {"type": "object", "additionalProperties": false,
		"description": "Who may run which of the commands as a peer (rules of their own: no change rule covers a run).",
		"properties": {"allow": {"$ref": "#/$defs/v2/runRules"}, "ask": {"$ref": "#/$defs/v2/runRules"},
		"deny": {"$ref": "#/$defs/v2/runRules"}}},
		"review": {"type": "object", "additionalProperties": false,
		"description": "What a proposal needs before it merges.",
		"properties": {"approvals": {"type": "integer", "minimum": 1, "maximum": 20},
		"behaviourApprovals": {"type": "integer", "minimum": 1, "maximum": 20},
		"owners": {"type": "object", "additionalProperties": {"type": "array", "minItems": 1, "items": {"type": "string"}}},
		"grantsLast": {"type": "string", "pattern": "^[1-9][0-9]{0,5}[mhd]$"}}},
		"budgets": {"type": "array", "maxItems": 64, "description": "The most nodes an author changes in one revision.",
		"items": {"type": "object", "additionalProperties": false, "required": ["author"],
		"properties": {"author": {"type": "string"}, "added": {"type": "integer", "minimum": 0, "maximum": 100000},
		"removed": {"type": "integer", "minimum": 0, "maximum": 100000},
		"changed": {"type": "integer", "minimum": 0, "maximum": 100000}, "over": {"enum": ["ask", "deny"]}}}},
		"data": {"type": "array", "maxItems": 64, "description": "The paths an author may read, write or never touch.",
		"items": {"type": "object", "additionalProperties": false, "required": ["author"],
		"properties": {"author": {"type": "string"},
		"read": {"type": "array", "maxItems": 64, "items": {"type": "string", "pattern": "^/"}},
		"write": {"type": "array", "maxItems": 64, "items": {"type": "string", "pattern": "^/"}},
		"never": {"type": "array", "maxItems": 64, "items": {"type": "string", "pattern": "^/"}}}}}}})json",
	 "Who may change the running screen (see [Version control](VERSION_CONTROL.md)). Revisions can't change it.",
	 "capabilities"},
    {"features", R"json({"type": "object", "description": "Installed features, one record each (rfcs/0004-features.md)",
		"additionalProperties": {"type": "object", "required": ["release", "enabled", "provides"]}})json",
	 "`{\"wordCount\": {\"release\": \"1.0.0\", \"enabled\": true, \"order\": 10, \"requires\": {...}, "
	 "\"provides\": {...}}}`: installed features, each kept whole in its record (with `title`, `source`, `digest` and "
	 "`publisher`). The runtime merges the enabled ones in `order`, under their names (`state.wordCount`, "
	 "`wordCount.toggle`); views join the nodes whose `point` they name. Install, enable, disable and remove are "
	 "revisions on `/features/<name>`. A feature can't bring a capability or a control step.",
	 "capabilities"},
    {"exports", R"json({"type": "object", "description": "Values features read as app.<name>",
		"additionalProperties": {"type": "object", "required": ["type", "value"]}})json",
	 "`{\"editor.text\": {\"type\": \"string\", \"value\": \"{{state.text}}\"}}`: values features read as "
	 "`app.editor.text`.",
	 "capabilities"},
    {"imports", R"json({"type": "object", "description": "Aliases for installed features",
		"additionalProperties": {"type": "string"}})json",
	 "`{\"ui\": \"workbench@^1.0.0\"}`: `\"use\": \"ui.panel\"` builds the feature's `workbench.panel`, if its "
	 "release is in the range.",
	 "capabilities"},
    {"images", R"json({"type": "object", "maxProperties": 16,
		"description": "Raster images the image step edits, with their tools and lowered limits",
		"additionalProperties": {"type": "object", "required": ["width", "height"],
		"properties": {"width": {"type": "integer", "minimum": 1}, "height": {"type": "integer", "minimum": 1},
		"format": {"enum": ["rgba8", "rgba16f"]}, "background": {"type": "string"},
		"into": {"type": "string", "pattern": "^state\\."}, "tool": {"type": "string"},
		"tools": {"type": "object", "maxProperties": 64, "additionalProperties": {"type": "object",
		"required": ["gesture"], "properties": {"gesture": {"type": "string"}}}},
		"limits": {"type": "object", "additionalProperties": {"type": "integer", "minimum": 1}}}}})json",
	 "`{\"canvas\": {\"width\": 800, \"height\": 600, \"into\": \"state.canvas\", \"tools\": {\"brush\": "
	 "{\"gesture\": \"paint\", \"size\": 12}}}}`: the images the `image` step edits; `tools` names the "
	 "library's gestures with their settings, and `limits` only lowers the library's (see Images). Revisions can't "
	 "change it.",
	 "capabilities"},
    {"audio", R"json({"type": "object", "maxProperties": 32,
		"description": "Sounds the audio step plays, each from one source. Only the person accepts a change to it.",
		"additionalProperties": {"type": "object", "additionalProperties": false,
		"properties": {"file": {"type": "string"}, "url": {"type": "string", "pattern": "^https?://"},
		"source": {"type": "string"}, "tone": {"type": "object", "required": ["frequency", "seconds"],
		"additionalProperties": false, "properties": {"frequency": {"type": "number", "minimum": 1, "maximum": 20000},
		"seconds": {"type": "number", "minimum": 0.001, "maximum": 86400},
		"amplitude": {"type": "number", "minimum": 0, "maximum": 1}}},
		"into": {"type": "string", "pattern": "^state\\."}, "volume": {"type": "number", "minimum": 0, "maximum": 4},
		"pan": {"type": "number", "minimum": -1, "maximum": 1}, "rate": {"type": "number", "minimum": 0.25, "maximum": 4},
		"loop": {"type": "boolean"}, "updates": {"type": "number", "minimum": 50, "maximum": 5000},
		"bands": {"type": "integer", "minimum": 1, "maximum": 64},
		"maxBytes": {"type": "integer", "minimum": 1024, "maximum": 67108864}, "note": {"type": "string"}}}})json",
	 "`{\"song\": {\"file\": \"sounds/song.mp3\", \"into\": \"state.song\", \"loop\": true}}`: the sounds the `audio` "
	 "step plays, each from one source: a `file` (WAV, FLAC or MP3) in the screen's folder or one the host allows, a "
	 "`url` the host's network allows (streamed), a `source` the host names (`Screen::setAudioSource`), or a `tone` "
	 "(`frequency`, `seconds`, `amplitude`); with `volume`, `pan`, `rate`, `loop`, `updates` (ms between position "
	 "updates), `bands` (a spectrum of 1 to 64 bands) and a URL's `maxBytes`. `into` gets `{status, playing, position, "
	 "duration, progress, volume, pan, rate, loop, level, underruns, error}`, and `spectrum` with `bands`; the actions "
	 "`name:started`, `name:ended`, `name:underrun` and `name:error` run "
	 "(see Audio). A `file` may be `asset:<name>`, also a sound description. A revision may give a sound a `file` or a "
	 "`tone` (never a `url` or a `source`), and only the person accepts it (Assets).",
	 "capabilities"},
    {"windows", R"json({"type": "object", "maxProperties": 4,
		"description": "The screen's other windows, each showing a named image. Revisions can't change it.",
		"propertyNames": {"pattern": "^[a-zA-Z][a-zA-Z0-9_-]{0,63}$", "not": {"const": "main"}},
		"additionalProperties": {"type": "object", "required": ["image"], "additionalProperties": false,
		"properties": {"title": {"type": "string", "maxLength": 200},
		"width": {"type": "integer", "minimum": 100, "maximum": 8192},
		"height": {"type": "integer", "minimum": 100, "maximum": 8192},
		"image": {"type": "string", "maxLength": 200}, "background": {"type": "string", "maxLength": 200},
		"fullscreen": {"type": "boolean"}, "keys": {"type": "boolean"},
		"onClick": {"$ref": "#/$defs/v2/handler"}, "onClose": {"$ref": "#/$defs/v2/handler"}}}})json",
	 "`{\"audience\": {\"title\": \"Slide show\", \"image\": \"slide\", \"background\": \"#000000\"}}`: up to four "
	 "more windows, each showing a named image fitted on its `background` (a node's `snapshot`, so a slide show or a "
	 "mirror is part of the screen drawn again), opened by `openWindow` (see Windows). Its key presses run the "
	 "screen's `keys` (unless `keys` is false), a press of the mouse runs `onClick`, and closing it runs `onClose`; it "
	 "closes with the screen. The `windows` variable is `{main: {fullscreen}, <name>: {open, fullscreen}}`. Revisions "
	 "can't change it.",
	 "capabilities"},
    {"points", R"json({"type": "object", "description": "Contribution points another app's features may fill",
		"additionalProperties": {"type": "object", "required": ["slot"],
		"properties": {"slot": {"enum": ["dock", "panel", "menu", "toolbar"]},
		"receives": {"type": "array", "maxItems": 32, "items": {"type": "string"}},
		"description": {"type": "string"}, "note": {"type": "string"}}}})json",
	 "`{\"panels.dock\": {\"slot\": \"dock\", \"receives\": [\"doc.layers\", \"layers.move\"]}}`: where a feature "
	 "from another app may put its views (the node whose `point` has the name) and the exports it receives; the "
	 "action exports a point receives are the host actions such features may run. Revisions can't change it.",
	 "capabilities"},
    {"$schema", R"json({"type": "string"})json", "", ""},
});

/// The shared values: "$defs/v2" entries the other schemas refer to.
constexpr auto definitionTable = std::to_array<KeyReference>({
    {"permissionRule", R"json({"type": "string", "pattern": "^[^() ]+(\\((#|/)[^ ]*\\))?$",
		"description": "\"author\" or \"author(pattern)\", e.g. \"agent(#board)\""})json",
	 "", ""},
    {"runRules", R"json({"type": "array", "maxItems": 64, "items": {"type": "string", "maxLength": 256,
		"pattern": "^[^() ]+(\\([^()/# ][^() ]*\\))?$",
		"description": "\"author\" or \"author(command)\": a name, or a prefix ending in *: \"agent(moveCard)\""}})json",
	 "", ""},
    {"characterPairs", R"json({"type": "array", "maxItems": 32, "items": {"type": "array", "minItems": 2, "maxItems": 2,
		"items": {"type": "string", "minLength": 1, "maxLength": 1}}})json",
	 "", ""},
    {"hexColor", R"json({"type": "string", "pattern": "^#([0-9a-fA-F]{3}|[0-9a-fA-F]{6}|[0-9a-fA-F]{8})$"})json", "",
	 ""},
    {"stateType",
	 R"json({"description": "A type, written as JSON Schema (the subset the runtime reads), or true (anything) or false (nothing)",
		"type": ["object", "boolean"], "additionalProperties": false,
		"properties": {"type": {"oneOf": [{"$ref": "#/$defs/v2/stateTypeName"}, {"type": "array",
		"minItems": 1, "items": {"$ref": "#/$defs/v2/stateTypeName"}}]}, "enum": {"type": "array",
		"minItems": 1}, "const": {}, "properties": {"type": "object",
		"additionalProperties": {"$ref": "#/$defs/v2/stateType"}}, "required": {"type": "array",
		"items": {"type": "string"}}, "additionalProperties": {"$ref": "#/$defs/v2/stateType"},
		"items": {"$ref": "#/$defs/v2/stateType"}, "minimum": {"type": "number"},
		"maximum": {"type": "number"}, "minLength": {"type": "integer", "minimum": 0},
		"maxLength": {"type": "integer", "minimum": 0}, "minItems": {"type": "integer", "minimum": 0},
		"maxItems": {"type": "integer", "minimum": 0}, "description": {"type": "string"},
		"title": {"type": "string"}, "note": {"type": "string"}, "default": {},
		"examples": {"type": "array"}}})json",
	 "", ""},
    {"stateTypeName", R"json({"enum": ["string", "number", "integer", "boolean", "object", "array", "null"]})json", "",
	 ""},
    {"color", R"json({"description": "\"#rgb\", \"#rrggbb\", \"#rrggbbaa\", \"@name\" or \"transparent\"",
		"anyOf": [{"type": "string",
		"pattern": "^(#([0-9a-fA-F]{3}|[0-9a-fA-F]{6}|[0-9a-fA-F]{8})|@[A-Za-z_][A-Za-z0-9_.-]*|transparent)$"},
		{"$ref": "#/$defs/v2/dynamic"}]})json",
	 "", ""},
    {"length", R"json({"description": "Pixels (120 or \"120px\") or a percentage of the parent (\"50%\")",
		"anyOf": [{"type": "number"}, {"type": "string", "pattern": "^-?[0-9]+(\\.[0-9]+)?(px|%)?$"},
		{"$ref": "#/$defs/v2/dynamic"}]})json",
	 "", ""},
    {"edge", R"json({"description": "A length from the parent's edge, or another node's edge: \"#header.bottom + 8\"",
		"anyOf": [{"$ref": "#/$defs/v2/length"}, {"type": "string",
		"pattern": "^#[A-Za-z0-9_-]+\\.(top|bottom|left|right)( *[-+] *[0-9]+(\\.[0-9]+)?)?$"}]})json",
	 "", ""},
    {"align", R"json({"anyOf": [{"enum": ["start", "center", "end"]}, {"$ref": "#/$defs/v2/dynamic"}]})json", "", ""},
    {"crossAlign",
	 R"json({"anyOf": [{"enum": ["start", "center", "end", "stretch"]}, {"$ref": "#/$defs/v2/dynamic"}]})json", "", ""},
    {"track",
	 R"json({"description": "A grid column or row: pixels (120), a percentage of the grid (\"25%\"), a fraction of the room left (\"1fr\"), \"auto\" (its largest child) or \"minmax(minimum, maximum)\"",
		"anyOf": [{"type": "number", "minimum": 0}, {"type": "string",
		"pattern": "^(auto|[0-9]+(\\.[0-9]+)?(px|%|fr)?|minmax\\( *(auto|[0-9]+(\\.[0-9]+)?(px|%|fr)?) *, *(auto|[0-9]+(\\.[0-9]+)?(px|%|fr)?) *\\))$"},
		{"$ref": "#/$defs/v2/dynamic"}]})json",
	 "", ""},
    {"stateBlock", R"json({"type": "object",
		"description": "Properties shown in that state (any visual property, or a style)"})json",
	 "", ""},
    {"dynamic",
	 R"json({"description": "A {{binding or expression}}, an operator ({\"$clamp\": [...]}), or a \"@token\"",
		"anyOf": [{"type": "string", "pattern": "\\{\\{.*\\}\\}"}, {"$ref": "#/$defs/v2/expression"},
		{"$ref": "#/$defs/v2/tokenName"}]})json",
	 "", ""},
    {"cellIndex", R"json({"description": "A grid cell's place or span, counted from 1, or a binding that gives one",
		"anyOf": [{"type": "integer", "minimum": 1, "maximum": 1000}, {"$ref": "#/$defs/v2/dynamic"}]})json",
	 "", ""},
    {"paneSize", R"json({"description": "A split pane's size in pixels, or a binding that gives one",
		"anyOf": [{"type": "number", "minimum": 0}, {"$ref": "#/$defs/v2/dynamic"}]})json",
	 "", ""},
    {"tokenName", R"json({"description": "\"@name\" of a token of \"tokens\"", "type": "string",
		"pattern": "^@[A-Za-z_][A-Za-z0-9_.-]*$"})json",
	 "", ""},
    {"tokenValue", R"json({"anyOf": [{"type": "number"}, {"$ref": "#/$defs/v2/hexColor"}, {"const": "transparent"},
		{"$ref": "#/$defs/v2/tokenName"}]})json",
	 "", ""},
    {"pixels", R"json({"description": "A number of pixels, 0 or more", "anyOf": [{"type": "number", "minimum": 0},
		{"$ref": "#/$defs/v2/dynamic"}]})json",
	 "", ""},
    {"flag", R"json({"anyOf": [{"type": "boolean"}, {"$ref": "#/$defs/v2/dynamic"}]})json", "", ""},
    {"handler", R"json({"description": "An action name, a step, or steps", "anyOf": [{"type": "string"},
		{"$ref": "#/$defs/v2/steps"}]})json",
	 "", ""},
    {"command", R"json({"type": "object", "additionalProperties": false,
		"description": "An action that describes itself; \"enablement\" is checked for keys, menus and palettes",
		"properties": {"title": {"type": "string"}, "category": {"type": "string"}, "icon": {"type": "string"},
		"enablement": {}, "description": {"type": "string"}, "do": {"$ref": "#/$defs/v2/handler"},
		"arguments": {"description": "Its arguments: names, or a type for each (the state's types)",
		"anyOf": [{"type": "array", "items": {"type": "string"}}, {"type": "object", "maxProperties": 32,
		"propertyNames": {"pattern": "^[A-Za-z0-9_-]{1,64}$"},
		"additionalProperties": {"$ref": "#/$defs/v2/stateType"}}]}}})json",
	 "", ""},
    {"binding", R"json({"type": "object", "required": ["do"], "additionalProperties": false,
		"description": "A key binding: runs \"do\" (an action name or steps) when \"when\" is true",
		"properties": {"when": {}, "do": {"$ref": "#/$defs/v2/handler"}, "with": {"type": "object"}}})json",
	 "", ""},
    {"keyHandler", R"json({"description": "A handler, a binding, or bindings (the first that applies runs)",
		"anyOf": [{"$ref": "#/$defs/v2/handler"}, {"$ref": "#/$defs/v2/binding"},
		{"type": "array", "minItems": 1, "items": {"$ref": "#/$defs/v2/binding"}}]})json",
	 "", ""},
    {"steps", R"json({"anyOf": [{"$ref": "#/$defs/v2/step"}, {"type": "array",
		"items": {"$ref": "#/$defs/v2/step"}}]})json",
	 "", ""},
});

} // namespace

std::span<const KeyReference> sectionKeys() { return sectionTable; }

std::span<const KeyReference> definitions() { return definitionTable; }

} // namespace affresco::format
