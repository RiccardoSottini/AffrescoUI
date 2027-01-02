# AffrescoUI Screen Format

A JSON format for describing a user interface that AffrescoUI builds and shows at runtime: **what is on screen**, plus the
app's **state, bindings and behaviour**, so a whole app can live in the file. Application code can add more (native
functions, custom types), and the catalog tells agents what it added.

Screens are **live**: the UI follows the state, and **revisions** (compact edits or JSON Patch) can change the document,
layout and behaviour while the app runs. A revision can come from the app itself or from a program connected over a
channel, for example an AI agent through the MCP server.

**Current version: 2.** Every file declares `"version"`. The schema keeps each version's definition separately
(`$defs/v2`; `$defs/v1` only says to migrate) and the loader checks the version first. A file of version 1 still
loads: it is migrated in memory, with one notice ("Migrating from version 1").

- File extension: `.screen.json`, or `.screen.lisp` for the same document in the Lisp notation ("The Lisp
  notation"). JSON Schema (editor completion and validation):
  [`schema/affrescoui-screen.schema.json`](schema/affrescoui-screen.schema.json), referenced with `"$schema"`.
- Try any file without writing code: `./build/affrescoui_launcher path/to/file.screen.json`

```json
{
	"$schema": "../schema/affrescoui-screen.schema.json",
	"format": "affrescoui-screen",
	"version": 2,
	"window": { "title": "Hello", "width": 600, "height": 400 },
	"fonts": { "default": { "file": "Roboto-Regular.ttf", "size": 16 } },
	"colors": { "accent": "#6366f1" },
	"state": { "clicks": 0 },
	"root": {
		"color": "#f8fafc",
		"children": [
			{ "type": "label", "text": "Clicked {{state.clicks}} times", "anchors": { "left": 24, "top": 24 }, "width": 200,
			  "height": 44, "align": "center", "color": "@accent", "textColor": "#ffffff", "cursor": "hand",
			  "onClick": { "increment": "state.clicks" } }
		]
	}
}
```

## Design rules

Every part of the format follows these, and so should every extension:

1. **Words, not codes.** Full English keys (`textColor`, `left`, `minWidth`); no abbreviations.
2. **Familiar notation.** CSS-style layout names, `{{ }}` bindings, JS-style expressions inside them.
3. **One key, one meaning** for each type of node.
4. **Named arguments beyond two.** Steps take objects: `{"animate": "state.x", "to": 1, "ms": 300}`.
5. **Locality first, names for reuse.** Behaviour sits on the node that triggers it; an action, style or component gets
   a name once it is used twice.
6. **Reviewable changes.** Edits address nodes by id (`#statusBar/color`), and reviewers see each change as a line:
   `set #statusBar/color to @topBar`. Give every node an agent may edit an `id`.
7. **Comments.** `"note"` is allowed on the document, any node, style, component, channel, and as a step. It is ignored.
8. **Errors name the place**: `root.children[0].anchors: unknown edge 'lefft'`.

## Top level

<!-- generated: sections -->
| Key | Meaning |
|---|---|
| `version` | Required. `2` (a file of version 1 is read by migrating it: "Migrating from version 1"). |
| `root` | Required. The window's root node. It always fills the window, so layout properties aren't allowed on it, and it is a `panel` whatever its type: a `row`, `column` or `grid` goes inside it, with `"fill": true` (`affrescoui check` reports a container root). |
| `forms` | `name → {"when": "{{window.width <= 380}}", "node": {...}, "note": "..."}`: other forms of the app, views of the same state. After every update and resize, the first form (in the order written) whose `when` holds is shown in place of `root`, else `root` (the form `full`); a form without `when` is shown only when chosen (the `form` step, or the person's pin). Its `node` follows `root`'s rules. An id may come once in `root` and once in each form: parts with the same id fly into each other as the form changes. At most 16 forms, named by a letter or `_` then letters, digits, `_` and `-`, at most 64 bytes; `full` and `auto` are reserved. The `form` variable names the form shown. |
| `format` | `"affrescoui-screen"`, for tools. |
| `note` | A comment. |
| `window` | `title`, `width`, `height`, `minWidth`, `minHeight` (integers); `menuBar`: the native menu bar, a list of `{ "menu": "file", "title": "File" }` naming menus of the `menus` section (macOS, Windows; elsewhere none, and `window.nativeMenuBar` is false so the screen can draw its own); `focusRing`: the ring around the node the keyboard focused: a colour, `{ "color": "#2563EB", "width": 2, "offset": 2 }` (the defaults), or `false` (none); `icon`: the window's icon (on macOS the app's, in the Dock; none on Wayland), a PNG, JPEG or SVG file under the rules of an image's `file`; `keyLabels`: the notation of `keyLabel`s, `"platform"` (the default), `"mac"`, `"pc"` or `"letters"` (`C-x`, `M-<`; `"emacs"` is its older name). |
| `fonts` | `name → { "file", "size", "fallback", "bold", "italic" }`, paths relative to the screen file (TrueType or OpenType, a collection's first font). `default` is used by text without a `font`. Text is UTF-8, shaped per script (kerning, ligatures, Arabic, Indic; right-to-left runs), colour emoji from COLR fonts. `"fallback": ["symbols"]` names other fonts asked in order for a character this one lacks; a character none has shows as `?` (macOS menu key labels use ⌘ ⇧ ⌥ ⌃, which JetBrains Mono has). `"bold": true` and `"italic": true` thicken or slant the outlines, for headings from a file with one weight: `"heading": { "file": "Roboto-Regular.ttf", "size": 20, "bold": true }`; a label's `runs` keep its font's style unless they set their own. |
| `languages` | `name → language`: the code languages that an editor names in `language` (by name, alias or file name): their patterns, scopes and editing rules (see Code languages). |
| `colors` | `name → "#rrggbb"`, or per theme `name → { "light": "#fff", "dark": "#111827" }`. Used as `"@name"`. |
| `tokens` | `name → value`: a number (spacing, a radius, a type size), a colour (`"#rrggbb"`, `"transparent"`), an alias (`"@other"`, of a token or of `colors`), or per theme `{ "light": ..., "dark": ... }` of those. Used as `"@name"` wherever a number or a colour fits (`"padding": "@space.m"`, a font's `"size"`). Switched by `theme` like `colors`; a name in both is an error. Aliases go at most 16 deep. |
| `theme` | Which variant of the colors and tokens is shown, usually bound: `"{{state.theme}}"`. Without a match, the first variant. |
| `strings` | `locale → { key → message }`, with `"default"` (the locale a key falls back to) and `"locale"` (the locale shown, usually bound: `"{{state.locale}}"`; else the host's, from the system), `"required"` and `"keep"` (what `affrescoui strings` holds to). `t("key", {params})` looks a key up in the locale, then its parents (`fr-CA`, then `fr`), then the default; a key found nowhere shows as itself. See Strings and locales. |
| `styles` | `name → properties`, applied with `"style": "name"` or `["a", "b"]`. A style may itself have a `style`. |
| `components` | `name → { "params": {defaults}, "node": node }`: reusable nodes with parameters; `runsActions` names the parameter whose items' `run` it runs (see Components). |
| `screens` | `name → node`: the screens an `outlet` shows; `{"navigate": "name"}` switches. The first is shown first. |
| `templates` | `name → node`, built by code on demand (`Screen::instantiate`). |
| `overlays` | `name → node`: laid over the window, above the root and its own overlays, e.g. from an `include`d add-on. Each is an `overlay` placed in the window by its own anchors unless it says otherwise; it may `use` a component, and isn't built while its `when` doesn't hold. |
| `state` | The app's data, any JSON object. |
| `assets` | `name → {type, size, sha256}`: files revisions brought, kept with the history, read as `"asset:<name>"` (see Assets). |
| `program` | `file → { definition → text }`: a program, each top-level form its exact text with its comments, addressed `/program/<file>/<definition>`. It builds the sections it defines (see The Lisp language). |
| `stateTypes` | `key → type`: what each state key holds, written as JSON Schema (see Typed state). |
| `models` | `collection → { "version", "fields", "seed", "migrations" }`: the records' models (see Data). |
| `queries` | `name → { "from", "where", "sort", "limit" }`: records read as `data.<name>`. A server's query is `{ "from": "osteria/menu", "with": {"course": "{{state.course}}"}, "pull": ["name", "price"] }`: kept up to date by its connection; `with` are its arguments (one that is needed and null makes it wait), `pull` the part of the answer wanted. |
| `topics` | `{"ready": {"from": "osteria/lineReady", "run": "dishIsReady", "with": {"dish": "{{event.dish}}"}}}`: a server's topic runs one of the screen's own commands; `event` is what the server says. |
| `computed` | `name → expression`: values derived from the state, read as `computed.name` (see Values). |
| `watch` | `"state.path" → handler`: runs after an update in which that value changed (`event.value`, `event.previous`). |
| `actions` | `name → steps`, run by handlers, `run` steps, shortcuts and channels; or a command `{ "title", "category", "icon", "enablement", "description", "do" }`, listed by the `commands` variable (see Commands and keybindings). |
| `keys` | Screen-wide shortcuts: `"mod+k" → handler` (see Events). |
| `keyBindings` | `"state.keyBindings"`: where the person's own key bindings are, `[{ "keys": "mod+alt+t", "command": "toggleTheme" }]`, each running a command (an action with a title) by name. They are read before `keys`, so one can rebind a key; a disabled command doesn't run. A screen lets people edit them, e.g. as a JSON file. |
| `menus` | `menu → { key → { "run" or "submenu", "group", "order", "when", "title", "icon" } }`, listed by the `menus` variable (see Menus and settings). |
| `settings` | `"editor.fontSize" → { "type", "default", "title", "description", "minimum", ... }`: the user's settings, stored in `state.settings` (see Menus and settings). |
| `onLoad` | A handler run once after the first update. |
| `include` | `["parts/sidebar.json", ...]`: files merged in at load, section by section (this file's entries win; `menus` menu by menu, so several files add to one menu; `persist` lists join). |
<!-- end generated -->

### Capabilities and features

The sections the host grants and revisions can't widen, and the installed features.

<!-- generated: capabilities -->
| Key | Meaning |
|---|---|
| `channels` | Programs the screen talks to (see Channels). A capability: revisions can't change it. |
| `services` | `{"files": {"provider": "fs", "root": "workspace"}}`: services that `invoke` and `subscribe` steps talk to, read by the application's providers (`jsonrpc`, `process`, `fs`); their status is the `services` variable. A capability: revisions can't change it. |
| `connections` | `{"api": {"url": "https://api.example.com/v1", "operations": {"getProject": {"path": "/projects/{id}"}}}}`: servers that `request` and `subscribe` steps talk to, each request built from its declared operation (method, `path` with `{name}` segments from `with`, `query`, `body`, `headers`, `effect`, `stream`, `result`, `timeout`, `mock`); a `ws://`/`wss://` connection has `messages` and runs the actions `name:open`, `name:<type>`, `name:error`, `name:closed`. The host allows the origins (`network.allow`). `connections.<name>` is `{online, pending, state, error}`. `auth` signs its requests in: an object declares an OAuth 2 provider (`flow` `browser` or `device`, `signInUrl` or `deviceUrl`, `tokenUrl`, `clientId`, `scopes`), a string names another connection's; the `signIn` step signs in, the host adds the token, and `auth.<name>` is `{state, account, expires, error}`, never a token. A server written with AffrescoUI (RFC 0009) is `{"server": "https://osteria.example", "contract": "guest.contract.lisp"}`: one live connection, whose queries, commands and topics are the contract's; `connection.<name>` is `{state, signedOut, viewer, waiting, error, refusal, refused, undo, may}`, with `state` `live`, `behind` or `offline`. A capability: revisions use its operations, never add them. |
| `persist` | `["state.habits", ...]`: state paths kept on disk across restarts. A capability: revisions can't change it. |
| `devices` | `{"own": ["state.filter"], "shared": ["state.board"]}`: which state places every device the app is open on shares. Without it the records and the `persist` places are shared, and every other place is each device's own. `numbered` lists the models whose records the app numbers by their ids (`FLO-21`): one made on two devices at once is two. A capability: revisions can't change it. |
| `permissions` | Who may change the running screen (see [Version control](VERSION_CONTROL.md)). Revisions can't change it. |
| `features` | `{"wordCount": {"release": "1.0.0", "enabled": true, "order": 10, "requires": {...}, "provides": {...}}}`: installed features, each kept whole in its record (with `title`, `source`, `digest` and `publisher`). The runtime merges the enabled ones in `order`, under their names (`state.wordCount`, `wordCount.toggle`); views join the nodes whose `point` they name. Install, enable, disable and remove are revisions on `/features/<name>`. A feature can't bring a capability or a control step. |
| `exports` | `{"editor.text": {"type": "string", "value": "{{state.text}}"}}`: values features read as `app.editor.text`. |
| `imports` | `{"ui": "workbench@^1.0.0"}`: `"use": "ui.panel"` builds the feature's `workbench.panel`, if its release is in the range. |
| `images` | `{"canvas": {"width": 800, "height": 600, "into": "state.canvas", "tools": {"brush": {"gesture": "paint", "size": 12}}}}`: the images the `image` step edits; `tools` names the library's gestures with their settings, and `limits` only lowers the library's (see Images). Revisions can't change it. |
| `audio` | `{"song": {"file": "sounds/song.mp3", "into": "state.song", "loop": true}}`: the sounds the `audio` step plays, each from one source: a `file` (WAV, FLAC or MP3) in the screen's folder or one the host allows, a `url` the host's network allows (streamed), a `source` the host names (`Screen::setAudioSource`), or a `tone` (`frequency`, `seconds`, `amplitude`); with `volume`, `pan`, `rate`, `loop`, `updates` (ms between position updates), `bands` (a spectrum of 1 to 64 bands) and a URL's `maxBytes`. `into` gets `{status, playing, position, duration, progress, volume, pan, rate, loop, level, underruns, error}`, and `spectrum` with `bands`; the actions `name:started`, `name:ended`, `name:underrun` and `name:error` run (see Audio). A `file` may be `asset:<name>`, also a sound description. A revision may give a sound a `file` or a `tone` (never a `url` or a `source`), and only the person accepts it (Assets). |
| `windows` | `{"audience": {"title": "Slide show", "image": "slide", "background": "#000000"}}`: up to four more windows, each showing a named image fitted on its `background` (a node's `snapshot`, so a slide show or a mirror is part of the screen drawn again), opened by `openWindow` (see Windows). Its key presses run the screen's `keys` (unless `keys` is false), a press of the mouse runs `onClick`, and closing it runs `onClose`; it closes with the screen. The `windows` variable is `{main: {fullscreen}, <name>: {open, fullscreen}}`. Revisions can't change it. |
| `points` | `{"panels.dock": {"slot": "dock", "receives": ["doc.layers", "layers.move"]}}`: where a feature from another app may put its views (the node whose `point` has the name) and the exports it receives; the action exports a point receives are the host actions such features may run. Revisions can't change it. |
<!-- end generated -->

### Code languages

`languages` names the code languages an editor's `language` names (by name, alias or file name). Each has `title`,
`aliases`, `files` (`["*.py", "CMakeLists.txt"]`), `comments` (`{ "line": "//", "block": ["/*", "*/"] }`), `brackets`
and `pairs` (`[["(", ")"], ...]`: Enter between brackets indents, typing an opener of a pair adds its closer), `indent`
(`{ "increase": regex, "decrease": regex }`), `wordPattern` (regex), and TextMate-style `patterns` with a
`repository`: `{ "match": regex, "scope": "keyword" }`, `{ "begin": regex, "end": regex, "scope", "contentScope",
"patterns" }` (an `end` may use the begin's groups, `\1`), `captures` / `beginCaptures` / `endCaptures`
(`{ "1": { "scope": "type" } }`) and `{ "include": "#name" }` or `"$self"`. A scope is coloured by `@syntax.<scope>`,
or its parent's (`keyword.control` by `@syntax.keyword`). Regular expressions are PCRE2, each find limited in steps and
each line in time; a language has at most 2,048 rules. Ready-made languages are data files to `include`
(`examples/shared/languages/`).

## Nodes

A node is a panel: a rectangle positioned relative to its parent and clipped to it. Children are drawn on top of their
parent, later siblings on top of earlier ones.

### Values
- **Length:** pixels (`120`, `"120px"`) or a percentage of the parent's matching dimension (`"50%"`).
- **Color:** `"#rgb"`, `"#rrggbb"`, `"#rrggbbaa"`, `"@name"` (from `colors`, in the current theme) or `"transparent"`.
- **Align:** `"start"`, `"center"` or `"end"`.

### Every type
<!-- generated: node -->
| Key | Meaning |
|---|---|
| `type` | `panel` (default), `label`, `textarea`, `editor`, `diff`, `stack`, `row`, `column`, `grid`, `toggle`, `checkbox`, `slider`, `image`, `surface`, `raster`, `split`, `tabs`, `list`, `tree`, `table`, `path`, `colorPicker`, `gradient`, `curves`, `canvas`, `graph`, `timeline`, `calendar`, `codeInput`, `carousel`, `scene`, `terminal`, `outlet`, or a type the application registers. |
| `id` | A name to address the node (`#id` in edits, `nodes.id`, anchors, `focus`). Every node should have one, and no two nodes the same (the checker reports a duplicate). `affrescoui ids` gives readable ones to a file's nodes (`label-blocked`, `panel-top-bar`), and a node a revision adds without one gets one in the commit. A `use` keeps its own id over its component's. |
| `style` | Style name or list of names; may be computed: `"{{on ? 'chipOn' : 'chip'}}"`. |
| `children` | Array of nodes. |
| `x`, `y` | Position inside the parent (used when the matching edge isn't anchored). |
| `width`, `height`, `minWidth`, `minHeight` | Size. The minimum wins over a smaller size. |
| `maxWidth`, `maxHeight` | The largest size (a length, or `"none"`, the default). The minimum wins over the maximum, as in CSS. |
| `aspectRatio` | Width divided by height, `1.5` or `"16/9"`: the height follows the width, unless only the height is set (a non-zero `height`, opposite anchors, or a container's stretch), then the width follows the height. With both set, it is ignored, as in CSS. |
| `anchors` | `{ "top", "bottom", "left", "right" }`: keep that edge this far from the parent's same edge. Anchoring opposite edges stretches the node. A value `"#id.edge + 8"` puts the edge at another node's edge (`"top": "#header.bottom + 12"`, `"bottom": "#footer.top - 8"`). The same as text: edge names, each at 0 or at a length after a colon, `"left right:12 top:8"` is `{ "left": 0, "right": 12, "top": 8 }`. |
| `fill` | Anchor all four edges this far in (`0` or `true` to cover the parent). |
| `grow` | In a `row`/`column`: the share of the spare room it takes, like CSS flex-grow. |
| `shrink` | In a `row`/`column`: how much of an overflow it gives up, in proportion to `shrink` times its size, down to its minimum (CSS flex-shrink). Default `0`: it keeps its size and the children overflow, as they always have (CSS's default is 1). |
| `basis` | In a `row`/`column`: its size along it before growing or shrinking (CSS flex-basis), a length; `"auto"` (the default) for its own `width` or `height`. |
| `alignSelf` | In a `row`/`column`/`grid`: where it sits across (`start`, `center`, `end`, `stretch`), over the container's `alignItems`. |
| `justifySelf` | In a `grid`: where it sits along its cell's row (`start`, `center`, `end`, `stretch`), over the grid's `justifyItems`. |
| `cell` | In a `grid`: `{ "column": 2, "row": 1, "columnSpan": 2, "rowSpan": 1 }`, counted from 1 (each key optional). Without `column` and `row`, it takes the next free cell, row after row. |
| `dir` | Which way its children and text run, inherited: `"ltr"`, `"rtl"`, `"auto"` (the locale's: Arabic and Hebrew are right to left) or `"inherit"` (the default; the root is left to right). Right to left mirrors row order, grid columns, left and right anchors, `x`, padding and scrolling, swaps a label's `align` start and end, and draws an icon marked `mirror` mirrored. |
<!-- end generated -->

### Every type: look
<!-- generated: look -->
| Key | Meaning |
|---|---|
| `color` | Background. Default: light grey for panels, transparent for labels, stacks and controls. |
| `radius` | Rounds the corners, in pixels: one number for all four (`8`), or `{ "topLeft", "topRight", "bottomRight", "bottomLeft" }` (corners left out are square). A radius larger than half the shorter side is clamped to it, so `999` makes a pill or a circle. Edges are anti-aliased. An `image`'s picture is drawn inside the rounded corners; other children are still clipped to the square bounds, and the corners still take clicks. Default: `0`. |
| `borderWidth`, `borderColor` | A border drawn inside the node's edges (it doesn't change the layout), over the background and under the children, following `radius`. Default: no border; `borderColor` defaults to black. |
| `shadow` | `{ "x": 0, "y": 4, "blur": 12, "color": "#00000040" }`, like CSS box-shadow: the node's shape, moved by `x` and `y` and blurred by `blur` (a Gaussian with a standard deviation of `blur / 2`), drawn under the node. Every key is optional; `color` defaults to `#00000040`. A shadow can fall outside the node, but it is clipped by the parent, like the node itself. |
| `backdrop` | `{ "blur": 20, "saturation": 1.2 }`: what the app's window draws behind the node is blurred (`blur`, 0 to 48) and its saturation changed (`saturation`, 0 to 2, 1 keeps it), then covered by the node's `color`: a translucent colour (`"#1e293bcc"`) lets it show through, as CSS's `backdrop-filter`. A frame blurs at most 8 parts; the rest, and every part while the system asks for reduced transparency, draw their colour alone, opaque. `null` for none. Bindable, and in `hover` and the other states. `affrescoui check` reports text under 4.5:1 contrast on the node's colour. |
| `elevation` | `8`: the node stands raised, casting a soft shadow straight down (half the elevation down, one and a half times it soft); 0 to 24, 0 for none. The node's own `shadow` wins. Bindable, and in `hover` and the other states (`"hover": { "elevation": 8 }` lifts a card under the pointer). |
| `gradient` | The background as a gradient, painted over `color` within the corners, like CSS `linear-gradient()` and `radial-gradient()`: `["#1e3a5f", "#0b1220"]` (colours spread evenly from top to bottom), or `{ "kind": "linear", "angle": 90, "stops": ["@accent", { "at": 0.6, "color": "#00000000" }] }`. `angle` is in degrees (0 up, 90 right, 180 down, the default); the line reaches the corners, as in CSS. A `radial` gradient spreads from the centre to the farthest corner. A stop is a colour, spread evenly, or `{ "at": 0..1, "color" }`; two stops at one place change colour sharply. At most 32 stops. It can be set in `hover` and the other states. |
| `visible` | `false` hides the node and its children. |
| `cache` | `true` keeps the node and its children drawn in a texture, drawn as one quad each frame until something in them changes. Worth it for a large part of a screen that rarely changes (a sidebar, a chart); it looks the same (a pixel of its own translucent edge, such as a rounded corner, may be one level of 255 off). Default: `false`. |
| `overflow` | `"visible"` lets the children draw and be hit outside the node, clipped to what clips the node instead, as CSS `overflow: visible`: a line whose arrowhead passes its box, text longer than its frame. A cached or scrolling node still clips. Default: `"clip"`. |
| `snapshot` | `"thumb"` or `{ "image": "thumb", "scale": 0.25 }`: the node and its children are drawn into the image of that name instead of on the screen, again each time something in them changes, and an `image` node with `"source": "thumb"` shows it (a thumbnail, a preview, a slide sorter). Out of the layout: laid out at its own `width` and `height` from the window's top left, and never hit, focused or read. `scale` is the image's pixels per layout pixel (above 0, at most 4; default `1`). Overlays inside it are left out. Not on the root or with `overlay`; an empty name draws the node in place. |
| `rotate` | Draws the node and its children turned, in degrees clockwise, about `transformOrigin`: `"rotate": 8`. Like every transform key it only changes how the node is drawn and hit: its place in the layout, and its siblings', stay. Bind it to a number in the state and an `animate` step turns it. Default: `0`. |
| `scale` | Draws the node scaled about `transformOrigin`: one factor (`0.9`) or `[x, y]`. Default: `1`. |
| `skew` | Draws the node skewed, `[x, y]` in degrees, as CSS `skew()`: `[-12, 0]` slants it. Default: `[0, 0]`. |
| `translate` | Draws the node moved by `[x, y]` pixels after layout. The keys compose as CSS does: `translate`, `rotate`, `scale`, then `skew`. Default: `[0, 0]`. |
| `transformOrigin` | The point `rotate`, `scale` and `skew` turn about: `"center"` (the default), an edge or a corner (`"top"`, `"bottomRight"`), or `[x%, y%]` of the node's size (`[0, 100]` is the bottom-left corner). |
| `opacity` | How opaque the node and its children are, from `0` to `1` (the default), like CSS `opacity`: the subtree is drawn into a texture and that drawn translucent, so overlapping children don't show through each other. Layout and clicks don't change (a node at `0` still takes them: add `disabled` or `visible`). Below 1 the children are clipped to the node, as with `cache`; a transformed node is drawn at full opacity. Bind it to the state and an `animate` step fades it. |
| `cursor` | `arrow`, `ibeam`, `hand`, `resize-horizontal`, `resize-vertical`. |
| `tooltip` | Text shown after the pointer rests on the node. |
| `disabled` | `true`: no events (hover styling still applies). |
| `scroll` | `"vertical"`, `"horizontal"`, `"both"` or `"none"`: the wheel or trackpad scrolls the children; a bar shows where, and scrolls when its thumb is dragged or the track beside it pressed. |
| `overlay` | `{ "anchor": "#id", "placement": "below", "open": "state.menuOpen", "dismiss": "outside" }`: drawn above everything, unclipped, next to its anchor (default: its parent). Placements: `below`, `below-end`, `above`, `above-end`, `right`, `left`, `center` (in the window), `window` (placed by its own x, y, anchors in the window). `open` is a state path (or a value); with `"dismiss": "outside"`, a click outside it or Escape sets it to false. `"modal": true` traps the focus inside while it is open (Tab cycles in it, the first focusable node inside gets the focus unless one inside already has it) and gives it back when it closes. `"flip": true` places it on the other side when only that side has room, its children mirrored on that axis. |
| `hover`, `focused`, `dragging`, `dragOver`, `pressed` | Properties shown in that state (later ones win: pressed over drag over over dragging over focused over hover). Any visual property: `{ "color", "textColor", "borderColor", "shadow", "style", ... }`. A node counts as hovered and pressed while one of its children is. |
| `transition` | `{ "color": 150, "textColor": 150, "borderColor": 150 }`: changes of these colours animate over that many milliseconds. |
| `morph` | Whether changes to this part animate by themselves (Morph). `true` (the default): changes to the document and the theme. `"all"`: the app's own changes too. `false`: never; it moves with its parent. The object form sets `ms` (0 to 2000) and `easing` (`settle`, `out`, `inOut`, `linear`), and `on` one of the three (without it, as its parent). |
<!-- end generated -->

### Every type: focus and accessibility
<!-- generated: access -->
| Key | Meaning |
|---|---|
| `focusable` | `true`: Tab reaches the node, and Enter or Space on it runs its `onClick` (text inputs are always focusable). |
| `role` | What the node is to assistive tools and to scenarios (ARIA's names: `button`, `checkbox`, `textbox`, `dialog`, `list`, `listitem`, `menu`, `menuitem`, `tab`, ...). Default: `textbox` for inputs and editors, `text` for labels, `checkbox` for toggles, `slider` for sliders, `img` for images, `listbox`, `tree` and `grid` for a `list`, a `tree` and a `table` (their rows and cells are elements too), `tablist` for `tabs`, `button` for a focusable node with an `onClick`; other nodes have none and are skipped in the accessibility tree. |
| `label` | The node's accessible name. Default: its text, else the texts of the labels inside it, else its `tooltip` (an input's or a slider's text is its value, not its name). |
| `description` | A longer accessible description, read after the name. |
| `isOpen` | Whether the node is expanded (a tree item, a disclosure, a menu button: `expanded` to assistive tools); leave it out for one that doesn't expand. Screen readers say it, and offer to expand or collapse it (a click). |
| `selected` | Whether the node is selected (a tab, a list item, a menu's check); leave it out, or bind it to `null`, for one that can't be. |
| `live` | A live region: changes to its text are read without moving the focus, `polite` when the person is idle (a toast), `assertive` at once (an error). Default: `off`. |
| `tabIndex` | The tab order: positive ones first, in increasing order, then the others in tree order; `-1` leaves it out. |
| `arrows` | The arrow keys, Home and End move the focus between the focusable nodes inside (a list, a menu, a toolbar), wrapping; Tab moves past them in one step. A letter key clicks the node inside whose `mnemonic` it is. |
| `mnemonic` | A letter: Alt with it clicks the node (the first one, in the open modal overlay if any); inside an `arrows` node, the letter alone does. |
<!-- end generated -->

The window hands these to the platform's accessibility API (VoiceOver, Narrator, Orca; see `ACCESSIBILITY.md`): every
node with a role becomes an element with its name, description, value (a slider's number and range, a toggle's
checked state, a text field's text, caret and selection), states (`isOpen`, `selected`, `disabled`) and bounds in
screen points. Assistive tools can press a node (its `onClick`), step a slider, expand or collapse an `isOpen` node,
and move the focus; the action runs on the UI thread in the next frame. Changes go out after the frame that shows them,
only for the elements that changed.

### Every type: behaviour
<!-- generated: behaviour -->
| Key | Meaning |
|---|---|
| `repeat` | `{ "for": "card", "in": "state.cards", "index": "i", "key": "{{card.id}}" }`: one node per list item. With `key`, a node follows its item when the list is reordered (keeping focus and scroll). |
| `shape` | On a repeat, or a `list`, `table` or `tree` (or the node a repeat fills): what the collection's items hold, where the engine's guess is wrong. Each role (`title`, `description`, `date`, `start`, `end`, `status`, `priority`, `person`, `place`, `image`, `amount`, `progress`, `tags`, `reference`) names a field of the item (`"due"`) or an expression over it (`"{{'covers/' + it.id + '.svg'}}"`). `false` keeps the collection out of lenses; an object makes a list of the app's commands (a menu, a bar, a palette) a collection. A description only: it changes nothing drawn. |
| `tucked` | On a child of a row, a column, a grid or a stack: `true` puts the part away in a "More" drawer at the end of its parent, never removing it (a person's Sculpt gesture writes it). The drawer's menu offers it by its name and runs its click; with the tool Sculpt the drawer is open, its parts placed after it, ghosted. |
| `filter` | On a repeat, or a `list`, `table` or `tree` (or the node a repeat fills): a text, usually bound to an input (`"{{state.search}}"`); when not empty, only the items whose title, description or tags (their `shape`) contain it, ignoring case, are shown. |
| `when` | Build the node only if the value is truthy. |
| `let` | `{ "on": "{{tag == state.filter}}" }`: named values for the node and its children, evaluated in order. |
| `use`, `with` | Build a component: `{ "use": "chip", "with": { "label": "{{tag}}" } }` (see Components). |
| `point` | `"point": "statusBar.right"`: features' views for that point become the node's last children. |
| `check` | `{ "rule": "{{length(value) >= 3}}", "message": "Too short", "value": ... }`: `value` defaults to the node's bound value; gives the node and its children `valid` and `error`. |
| `every` | `{ "ms": 1000, "do": steps }`: runs while the node exists. |
| `drag` | `{ "data": {...} }`: the node can be dragged; a node with `onDrop` receives `event.data`. With `"momentum": true` it moves as a physical object: it is carried under the pointer on a spring, a quick throw (a flick) sends it on to land where it slows down (`event.flick`, and `event.at` where the pointer let go), and a drop that moves it springs it to its new place. `spring` gives the feel: `smooth` (the default), `gentle` (slower, heavier), `snappy` (quick, tight) or `bouncy` (overshoots). |
| `context` | `{ "editorFocus": true }`: keys added to the `context` variable while the node or a child has the focus (an inner node wins); `when` clauses read them. |
| `keys` | Shortcuts while the node or a child has the focus: `"enter" → handler`; `"*"` takes any other press (`event.key`). |
| `locked` | `true`: no revision may change this node or anything inside it. Needs an `id`. |
| `note` | A comment. |
| `on…` | Event handlers (see Events). |
<!-- end generated -->

### `label`
<!-- generated: label -->
| Key | Meaning |
|---|---|
| `text` | The text. |
| `textColor` | Default black. |
| `font` | Font name. Default: `default`. |
| `padding` | Pixels between the edges and the text. |
| `align` | One value for both axes, two for horizontal then vertical (`"start center"`), or `{ "horizontal", "vertical" }`. Horizontally, `"justify"` stretches each wrapped line but a paragraph's last to the full width, sharing the room left between its spaces (plain text and `runs`, left to right; `"justify center"` centres the block vertically). |
| `wrap` | Break lines that don't fit the width. |
| `fitText` | `true` or `{ "maxWidth" }`: the label sizes itself to its text (plus padding). |
| `icon` | An icon before the text, by name: `"search"`, `"arrow-left"`. A glyph of that name in the label's font or its fallbacks, drawn in `textColor` with a space before the text (alone if there is no text). A name no font has shows nothing. Give the text font an icon font as a fallback (`"fallback": ["icons"]`) and icons are drawn at the text's size, in the same batch; or give an icon-only label the icon font itself, at its own size. The examples ship Lucide (`examples/shared/fonts/Lucide.ttf`, 1,890 icons: https://lucide.dev/icons). Not on text areas. |
| `mirror` | Right to left (`dir`), draw the icon mirrored: `left` and `right` swap in its name (`"chevron-left"` draws `"chevron-right"`), when the font has that one. For arrows and chevrons that point the reading way. |
| `runs` | Rich text instead of `text`: a list of parts, each text or `{ "text", "bold", "italic", "size", "font", "color", "underline", "strike", "background", "shadow", "link", "icon" }`. `font` names a font of `fonts` (default: the label's); `bold`, `italic` and `size` (4 to 256 pixels) make a variant of it (at most 32 per document). `underline` draws a line under the part, `strike` one through it, and `background` a highlight behind it as tall as its line, `shadow` a copy of it in that colour moved down and right by a sixteenth of its size (null: none). A part with `link` is underlined and a press on it runs `onLink`; `icon` draws a named glyph inline, as `icon` does. Lines wrap at spaces across parts. At most 256 parts and 65,536 characters. Not on text areas. |
| `selectable` | The user can select the text with the mouse and copy it with Cmd/Ctrl+C (Cmd/Ctrl+A selects it all); icons are left out of the copy. |
| `selectionColor` | The selection's colour (default `#b4d5fe`). |
| `letterSpacing` | Extra pixels between the characters of plain text (a heading, small capitals, a spaced paragraph), as CSS's `letter-spacing`; negative tightens. Counted in `align`, `fitText`, `wrap` and justified lines; `runs` keep the font's spacing. |
<!-- end generated -->

```json
"fonts": { "default": { "file": "Roboto-Regular.ttf", "size": 15, "fallback": ["icons"] },
           "icons": { "file": "Lucide.ttf", "size": 15 } },
...
{ "type": "label", "icon": "trash-2", "text": "Delete", "textColor": "@danger" }
```

### `textarea`
Everything `label` has, plus `placeholder`, `placeholderColor`, `bind` (a state path kept in sync both ways, or
`"{{...}}"` giving one), `onChange` (`event.value`), `onSubmit` (Enter, `event.text`) and `autofocus`. Single line.
Cmd+A (Ctrl+A elsewhere) selects the whole text, in `selectionColor`: typing or pasting replaces it, Backspace or
Delete clears it, Cmd+C copies and Cmd+X cuts it (never a `secret` one); a caret key or a click leaves it.

### `editor`
A multi-line text editor (Cmd on macOS, Ctrl elsewhere): click, drag, double and triple click select; arrows,
Home/End, Page Up/Down, Alt+arrows (words), Cmd+arrows (line and document ends), Shift to extend; Enter keeps the
indentation; Tab/Shift+Tab indent; Cmd+A/C/X/V/Z, Cmd+Shift+Z. The caret's line is highlighted; the wheel scrolls.
Tabs become `tabSize` spaces (4 unless set). With a `language` it is a code editor; its events, `onType`, `onTextHover` and
`onPopupKey`, are in Events.

<!-- generated: editor -->
| Key | Meaning |
|---|---|
| `bind` | A state path holding the text (lines joined by `"\n"`), kept in sync both ways. Without it, `text` sets the text. |
| `caret` | A state path the editor writes its caret to: `{ "line", "column", "selected" }`, counted from 1. |
| `viewport` | A state path the editor writes what it shows to: `{ "first", "last", "rows", "lines", "rowHeight" }`: the lines of its first and last visible rows (from 1), how many rows fit, how many lines there are, and a row's height. For "Top", "Bot" and "42%" indicators, and scroll bars. |
| `font`, `textColor` | Font and text colour. |
| `lineNumbers` | `true` shows line numbers in a gutter. |
| `lineNumberColor`, `activeLineNumberColor` | Line numbers, and the caret's line number. |
| `lineColor`, `selectionColor`, `caretColor` | The caret's line background, the selection, the caret. |
| `autofocus`, `onChange` | Focus when built, and when a modal overlay holding it opens; `event.value` is the new text. |
| `wrap` | `true` wraps lines at the width (at spaces, else anywhere); the gutter numbers each line once. |
| `folds` | Folded ranges, `[{ "line", "endLine" }]` from 0: the lines after `line` up to `endLine` are hidden behind it. The user folds and unfolds with the gutter or Cmd+Alt+[ and ]; the document's folds replace theirs only when they change, and leaving the key out keeps them. At most 10,000. |
| `decorations` | `[{ "line", "endLine", "column", "endColumn", "kind", "color", "icon", "text" }]`, lines and columns from 0: `background` tints the lines, `squiggle` underlines the columns (or the whole lines) with a wave, `gutter` draws `icon` (its first character) beside the line, `inline` writes `text` after the line's end. At most 10,000 and 8 on a line; inline text is cut at 256 characters. |
| `find` | `{ "text", "regex", "wholeWord", "caseSensitive" }` or `null` (none): highlights the matches of `text` (plain, or a PCRE2 pattern with `regex`, matched line by line within match and depth limits); Cmd+G and Cmd+Shift+G select the next and previous. A pattern that doesn't compile highlights nothing. `inSelection` limits it to the selection as it is when turned on. A find bar asks for a step with `step` (`first` from the selection's start, `next`, `previous`, `replace` or `replaceAll`, with `replace` as the replacement) and a `request` number from 1, run once per new number. While a pattern is set, `caret` also gets `matches`, the count. |
| `brackets` | `true` highlights the bracket that pairs with the one at the caret. |
| `bracketStyle` | How the paired brackets are shown, in `bracketColor`: `fill` (the default) behind them, or `underline`. |
| `indentGuides` | `true` draws a line at each indentation level. |
| `whitespace` | `true` draws a small dot in each space, in `guideColor`, so blanks can be seen. |
| `foldMarkers` | `true` draws a chevron in the gutter beside each line that folds (pointing down) and each folded line (pointing right); a click on it folds or unfolds the line. |
| `tabSize` | Spaces per indentation level, from 1 to 16 (default 4): what Tab inserts up to, Shift+Tab removes, a tab in the text becomes and the indentation guides step by. |
| `rulers` | Columns, counted from 0 in spaces, to draw a thin vertical line at, in `guideColor` (e.g. `[80]`). |
| `minimap` | `true` shows a minimap at the right: an overview of the rows, with the visible ones marked; pressing or dragging it scrolls. |
| `minimapStyle` | How the minimap draws a row: `bars` (the default), one bar from its first to its last character, or `text`, each character a pixel in its syntax colour. |
| `minimapWidth` | The minimap's width in pixels, 20 to 240 (default 60). |
| `minimapViewport` | When the minimap marks the visible rows: `always` (the default), or `hover`, while the pointer is over it. |
| `scrollMarks` | `true` marks the scroll bar where the whole text has decorations, find's matches and the caret, each in its colour, so they can be found again. |
| `matchStyle` | How find's matches are shown, in `matchColor`: `fill` (the default) behind them, or `outline`. |
| `composition` | Text an input method is composing, shown underlined at the caret without editing (empty: none). |
| `caretStyle` | The caret: `line` (the default) a bar before the character, `block` a box over it, `underline` a bar under it. |
| `readOnly` | `true`: the user can select, find and fold, but not edit. |
| `guideColor`, `matchColor`, `bracketColor` | The indentation guides, find's matches and the paired brackets. |
| `grammar` | The language parsed for syntax colours, folds and bracket pairs: `c`, `cpp`, `json`, `python`, `javascript`, `typescript`, `markdown` or an alias (`c++`, `js`, `ts`, `py`, `md`), or a file name whose extension says it. Each capture is coloured by the theme's `@syntax.<capture>` token (e.g. `@syntax.keyword`; `keyword.return` falls back to `@syntax.keyword`). Left out or empty, plain text. |
| `commands` | Keys bound to code commands, each one undo step: `{ "mod+/": "toggleComment", "alt+up": "moveLinesUp" }` (`mod` is cmd on macOS, ctrl elsewhere). `toggleComment` (the language's line comment), `moveLinesUp`, `moveLinesDown`, `deleteLines`, `copyLine` and `cutLine` (the caret's line, when nothing is selected), `indentLines`, `outdentLines`, `insertLineAfter`, `insertLineBefore`. A bound key isn't typed. |
| `popup` | `true` while the document shows a popup over the editor (completions): up, down, page up, page down, enter, tab and escape without modifiers go to `onPopupKey` instead of the text. |
| `goTo` | `{ "line", "column", "request" }` (from 0): moves the caret there, once per `request` number (a new number moves it again). |
| `insert` | `{ "text", "before", "request" }`: replaces the selection and the `before` characters just before it with `text` (a completion), once per `request` number; one undo step. |
| `tokens` | `[{ "line", "column", "length", "style" }]` (from 0): runs coloured by `@syntax.<style>` over the colours of `language` or `grammar`, e.g. a language server's semantic tokens. They move with edits until the next list. |
<!-- end generated -->

### `diff`
Two texts compared line by line (Myers' algorithm, within a cost limit: past it, a longer but still correct script),
then character by character on the lines changed, in read-only editors that number each text's lines. `font` and
`textColor` are the editor's.

<!-- generated: diff -->
| Key | Meaning |
|---|---|
| `original` | The text compared from (lines split at `\n`, a `\r` before it dropped). |
| `modified` | The text compared to. |
| `mode` | `split` (default): the original on the left, the modified text on the right, rows aligned with blank rows and scrolled together; `inline`: one editor, the deleted lines above the lines inserted for them. |
| `language` | A language id given to the application's editor factory (syntax colours); left out, or without one, plain text. On an `editor`: a language of the `languages` section, by name, alias or file name (`main.py`). It colours the text unless a `grammar` does, and its rules apply to typing: an opener of `pairs` adds its closer (typed over, or wrapping the selection), Backspace between an empty pair deletes both, Enter between `brackets` or after an `indent.increase` line indents a level, and a line that comes to match `indent.decrease` goes back one. Unknown, plain text. |
| `deletedColor`, `insertedColor` | Behind deleted and inserted lines (the changed characters in the same colour, twice as strong). |
<!-- end generated -->

### `row`, `column`, `stack`, `grid`
`column` (also `stack`) places its children one below the other, `row` side by side, like a CSS flex container; they
manage their children's positions along that direction and leave the other direction to the children's own anchors,
unless `alignItems` or a child's `alignSelf` places them across too. Each child starts at its `basis` or its own size,
within its minimum and maximum; children with `grow` share the room left over, and children with `shrink` give up an
overflow.

<!-- generated: stack -->
| Key | Meaning |
|---|---|
| `gap` | Pixels between children (and between lines, when it wraps). |
| `rowGap`, `columnGap` | Pixels between rows and between columns, over `gap`: in a column `rowGap` is between children, in a wrapping row between lines. |
| `justify` | How the children are spread along it: `start` (default), `center`, `end` (a column from the bottom, like a chat: overflow is clipped at the top), `space-between`, `space-around` or `space-evenly`, as in CSS. |
| `alignItems` | Where the children sit across: `start`, `center`, `end` or `stretch` (as tall as a row, as wide as a column, within their maximum). Left out, they keep their own anchors across. |
| `fitContent` | `true`, `"width"` or `"height"`: that size comes from the children instead of `width` and `height` (within the minimum and maximum), as a CSS `fit-content` box: along the direction their sizes and the gaps (one line, even when it wraps), across it the largest. A toolbar of buttons, a tab with its underline, a card that grows with its text. A child that grows or is stretched by its anchors adds only its own size. |
| `padding` | Room inside the edges around the children, as CSS padding: one number for every edge, `[vertical, horizontal]` or `[top, right, bottom, left]`. The children are placed, and their percentages and anchors resolved, within the rest; `fitContent` adds it to the children's size, and a scrolling container scrolls it with them. A number token works (`"@space.m"`). Default: `0`. |
| `direction` | On a `stack`: `"row"` or `"column"`. |
| `wrap` | Continue on a new line (in a column, a new column) when a child doesn't fit; each line grows, shrinks and is spread on its own, and sits at the start of its line unless aligned. |
<!-- end generated -->

**Direction.** A node's `dir` (`"ltr"`, `"rtl"`, `"auto"` for the locale's, or `"inherit"`, the default) says which
way its children and text run. Right to left, a `row` places its first child at the right, a `grid` its first column
at the right, and `left` and `right` anchors, `x`, padding and scrolling are mirrored; a label's `align` `start` and
`end` swap, and an icon marked `mirror` is drawn mirrored. Text is shaped by its own direction either way (Arabic and
Hebrew runs right to left, numbers left to right). `"dir": "auto"` on the root makes a whole screen follow `locale`.

`grid` places its children in columns and rows, like a CSS grid: each in its `cell`, or in the next free cell, row
after row. A child is as wide as its cell and keeps its own height at the top of it, unless `justifyItems`,
`alignItems`, or its own `justifySelf` and `alignSelf` say otherwise.

<!-- generated: grid -->
| Key | Meaning |
|---|---|
| `columns` | A number of equal columns (default `2`), or a list of tracks: pixels (`200`), a percentage of the grid (`"25%"`), a share of the room left (`"1fr"`), `"auto"` (as wide as its widest child) or `"minmax(100, 1fr)"`. `"1fr"` is `minmax(0, 1fr)`, so equal fractions stay equal whatever their content; write `"minmax(auto, 1fr)"` to keep a track as wide as its content. At most 1,000. On a `table`: the columns, left to right: a string (its id and title), or `{ "id", "title", "width" }` (pixels, default 120, at least 24). Column i shows each item's cell i. Dragging a header's right edge resizes it and runs `onColumnResize`; keep the width in state there to keep it over a change of columns. |
| `rows` | Tracks for the rows, as `columns`. Rows past them, and every row without `rows`, are as tall as their tallest child. |
| `gap`, `rowGap`, `columnGap` | Pixels between cells; `rowGap` and `columnGap` over `gap`. |
| `padding` | Room inside the edges around the cells, as on a `row` (a number or a CSS-style list). |
| `justifyItems` | Where children sit across their cells: `stretch` (default), `start`, `center` or `end`. |
| `alignItems` | Where children sit down their cells: `start` (default), `center`, `end` or `stretch`. |
<!-- end generated -->

### `toggle`, `checkbox`, `slider`
Value controls. `bind` keeps the value in a state path; without it, `checked` (toggle, checkbox) or `value` (slider)
shows a value and `onChange` (`event.value`) reacts. A control keeps its own clicks (they don't bubble).

<!-- generated: control -->
| Key | Meaning |
|---|---|
| `trackColor` | The empty or off part. |
| `activeColor` | The filled or on part. |
| `knobColor` | The knob (or the inside of the checkbox). |
| `min`, `max`, `step` | Slider range (default 0 to 100) and snapping. |
<!-- end generated -->

### `colorPicker`, `gradient`, `curves`
Creative controls, bound like `slider`: `bind` keeps the value in a state path; without it, `value` shows one and
`onChange` (`event.value`) reacts. They keep their own clicks, work from the keyboard alone (with `"focusable": true`)
and draw from cached bitmaps.

`colorPicker`: a saturation-value square and a hue strip, or a hue wheel and a value strip (`mode`), an alpha strip,
fields for hex, RGB, HSL, HSV and OKLCH, swatches and the last colours picked. The arrows move the marker of the part
the keyboard is on, Tab goes to the next part, typing in a field and Enter applies it. Pressing on the preview and
letting go elsewhere in the window picks the colour there (an eyedropper limited to the window).

<!-- generated: colorPicker -->
| Key | Meaning |
|---|---|
| `value` | The colour, `"#rrggbbaa"` (`bind` keeps it in a state path); picking one runs `onChange` with it. |
| `mode` | `"square"` (the default: saturation across, value down, a hue strip) or `"wheel"` (hue around, saturation out, a value strip). |
| `alpha` | Whether the alpha strip shows (default true); hidden, the colour is opaque. |
| `fields` | Whether the typed fields show (default true): hex, RGB, HSL, HSV and OKLCH. |
| `swatches` | Colours to pick from: hex colours or design tokens (`"@accent"`), at most 32. The last 8 colours picked follow them. |
| `textColor`, `accentColor` | The fields' text and the accent of the part the keyboard is on. |
<!-- end generated -->

`gradient`: colour stops on a bar over a preview. Click the bar to add a stop, drag one to move it (off the bar to
remove it), click one to edit its colour in a picker. Keys: Left and Right select a stop, Shift with the arrows moves
it, Insert or `=` adds one, Delete removes it, Enter edits its colour (Escape closes), K switches linear and radial,
`[` and `]` turn the angle.

<!-- generated: gradient -->
| Key | Meaning |
|---|---|
| `value` | `{ "kind": "linear" or "radial", "angle": 90, "stops": [{ "at": 0, "color": "#000000ff" }] }`: the angle in degrees (0 up, 90 right, as in CSS), the stops' positions 0 to 1, at most 32 stops. `bind` keeps it in a state path; a change runs `onChange` with it. `gradientColor(value, at)` gives its colour at a position. |
| `accentColor` | The selected stop's outline, and the accent of the colour popover. |
<!-- end generated -->

`curves`: control points on a 0 to 1 square, over an optional histogram. Click to add a point, drag one to move it
(out of the square to remove it). Keys: Left and Right select a point, Shift+Left and Shift+Right move it across, Up
and Down move it (Shift for larger steps), Insert or `=` adds one, Delete removes it, C switches the channel.

<!-- generated: curves -->
| Key | Meaning |
|---|---|
| `value` | `{ "points": [[0, 0], [1, 1]] }`: the control points, 0 to 1, at most 32; with `channels`, also `"red"`, `"green"` and `"blue"` lists. `bind` keeps it in a state path; a change runs `onChange` with it. `curve(value, x)` gives the curve's output at `x`. |
| `interpolation` | `"monotone"` (the default: smooth through the points, never overshooting), `"linear"` or `"bezier"` (the points as a Bézier curve's control polygon). |
| `channels` | Whether the RGB, R, G and B tabs show (default false: the RGB curve only). |
| `histogram` | Counts from dark to light drawn behind the curve, e.g. `"{{state.histogram}}"`; at most 1,024. |
| `accentColor` | The selected point and tab. |
<!-- end generated -->

### `image`
A PNG or JPEG picture, fitted to the node. Transparent until it arrives: files are decoded on a worker thread, and the
picture appears when it is ready (a picture of the screen, `render`, waits for every one).

<!-- generated: image -->
| Key | Meaning |
|---|---|
| `file` | A PNG, JPEG or SVG file, relative to the screen file. It must be inside the screen file's folder (or the folders inside it), or a folder the host allows (`Screen::allowImageDirectory`): a revision naming any other file is refused. At most 64 MiB, 8,192 pixels a side and 4,096 × 4,096 pixels in all. A file that can't be read or decoded shows nothing (and is logged). `"asset:<name>"` shows an asset of the screen instead (Assets), which only the person accepts. |
| `source` | Instead of `file`: a named image, which a node draws (its `snapshot`: a thumbnail of it) or the host sets (`Screen::setImage("chart", …)`, e.g. a picture it made); the node shows each new one. |
| `fit` | `"contain"` (the default: all of it, as large as fits, centred), `"cover"` (the whole node, the image's edges cut off) or `"fill"` (stretched), like CSS `object-fit`. |
| `highlight` | `null` (the default) or `[x, y, width, height]` in the image's pixels: a region outlined over the image, e.g. a picture's changed part. A source starting `data:image/png;base64,` or `data:image/jpeg;base64,` is decoded inline, within the same limits as a file. |
| `highlightColor` | The outline's colour. |
<!-- end generated -->

```json
{ "type": "image", "id": "avatar", "file": "images/avatar.png", "width": 48, "height": 48, "fit": "cover" }
```

Small images (up to 256 pixels a side) share textures, so a list of thumbnails draws in one batch with its text.

### `surface`
Native GPU drawing the host registered with `Screen::registerSurface`: a shader, a 3D view, a video. The host's code
draws into a framebuffer of the node's size in pixels, with its own OpenGL state, and the node shows the result like an
image: clipped, transformed and redrawn only when it changes. The pointer's moves, presses and scrolls on the node reach
the surface in its own pixels. A surface that raises an OpenGL error is disabled (and logged once); the rest of the
window draws as before.

<!-- generated: surface -->
| Key | Meaning |
|---|---|
| `surface` | The name of a GPU surface the host registered (`Screen::registerSurface("cube", …)`). A document can only name one: it never supplies shader source. A name that isn't registered is an error at the node. |
| `params` | An object the surface reads each time it draws, e.g. `{ "speed": 2 }`: bind its values to the state and it draws again when they change. |
| `continuous` | `true` draws it every frame (an animation), with the time since the screen started. Default: `false`, drawn only when `params`, its size or its input change. |
<!-- end generated -->

```json
{ "type": "surface", "surface": "cube", "params": { "speed": "{{state.speed}}" }, "continuous": true,
  "width": 240, "height": 240, "rotate": 6 }
```

A document can't supply shader source: it only names what the host registered (see `SECURITY.md` for the limits on
a surface's passes and memory).

### `raster`
An image the screen edits (see Images), shown at its view: its layers flattened over a checkerboard where it is
transparent, on the node's `color`. Over it, the node draws what the tools are doing: the selection's marching ants,
the quick mask's tint, the crop being dragged (its rule-of-thirds lines, the rest shaded), the marquee or lasso being
drawn, and the brush's outline under the pointer (painting, erasing, cloning). The first raster node to show an image
fits it to the node.

The pointer on the node plays the image's current tool exactly as the `pointer` operation does: presses, moves,
releases and the wheel, with their modifier keys. While the node has the focus, the space bar held pans whatever the
tool; the wheel zooms about the pointer. Every node showing an image draws again when it changes, whoever changed it
(a node, a step, an agent's scenario), and the image's snapshot is published to its `into` path after each press,
release, pan and zoom (a drag's moves only draw). To assistive technology the node is an image named after its image,
unless the node has its own `label`.

<!-- generated: raster -->
| Key | Meaning |
|---|---|
| `image` | The name of an image the `images` section declares, made the first time a node or an `image` step names it. A name the section doesn't declare is an error at the node. |
| `checker` | A checkerboard where the image is transparent. Default: `true`. |
| `overlayColor` | The outlines of what the tools are doing (the marquee, the lasso, the crop and its thirds, the brush). Default: white, over a dark line. |
| `shadeColor` | Over what the crop being dragged leaves out. Default: black at half opacity. |
<!-- end generated -->

A profile-picture cropper: the person drags the crop, and a button keeps the square it shows.

```json
"images": { "avatar": { "width": 512, "height": 512, "into": "state.avatar",
                        "tools": { "crop": { "gesture": "crop" }, "hand": { "gesture": "pan" } } } },
"root": { "type": "column", "children": [
  { "type": "raster", "image": "avatar", "grow": 1, "color": "#1f2937", "shadeColor": "#000000aa" },
  { "type": "row", "children": [
    { "text": "Move", "onClick": [{ "image": "setTool", "with": { "tool": "hand" } }] },
    { "text": "Crop", "onClick": [{ "image": "setTool", "with": { "tool": "crop" } }] },
    { "text": "Undo", "disabled": "{{!state.avatar.canUndo}}", "onClick": [{ "image": "undo" }] } ] } ] }
```

### `split`
Its children are panes laid side by side (or one above the other), with a sash between each two: drag a sash to
resize, double-click it to go back to the default sizes. With the split focused, the arrow keys move the chosen sash
by 8 pixels (32 with Shift), Page Up and Page Down choose another, Home resets. A pane never gets smaller than its
`minSize`; the last pane takes what is left.

<!-- generated: split -->
| Key | Meaning |
|---|---|
| `direction` | `"row"` (the default: panes side by side, vertical sashes) or `"column"` (one above the other). |
| `value` | The panes' sizes in pixels, in order (`bind` keeps them in a state path). The last pane takes what is left; missing sizes share it equally. Moving a sash runs `onChange` with the new sizes. |
| `defaultSizes` | The sizes a double click on a sash (or Home on the focused split) goes back to; left out, equal panes. |
| `minSize` | The smallest size of every pane (a number), or of each in order (a list; its last one is used for the rest). |
| `sashSize` | Pixels between two panes (default 4); the pointer finds a thin sash a little either side. |
| `sashColor`, `sashActiveColor` | The sash (default transparent) and the sash being dragged or chosen by keyboard. |
<!-- end generated -->

```json
{ "type": "split", "id": "workbench", "bind": "state.layout.sizes", "minSize": [160, 240], "defaultSizes": [240],
  "children": [ { "type": "panel", "id": "side" }, { "type": "panel", "id": "editors" } ] }
```

### `tabs`
A strip of tabs, one of them active. The tabs come from the node (`tabs`, usually bound to state), and the strip
reports what the user does, so the state stays the one source: picking a tab changes `value` (and `onChange`), the
close button or Delete runs `onClose`, and dragging a tab along the strip runs `onMove` (`event.from`, `event.to`,
counted without the tab). The arrow keys, Home and End pick tabs; the strip scrolls with the wheel when they don't fit.
With `"drag": {}` on the node, a tab dragged onto another `tabs` drops there: that strip's `onDrop` gets
`event.data` (`{ "id", "index" }`) and `event.index`, the place it goes, shown by a line while dragging.

<!-- generated: tabs -->
| Key | Meaning |
|---|---|
| `tabs` | The tabs, in order (or a binding such as `"{{state.open}}"`): a string (its id and label), or `{ "id", "label", "marker", "closable", "icon", "iconColor", "italic" }`. `marker` shows a dot (e.g. unsaved changes) where the close button goes; `closable` defaults to true; `icon` names a glyph of the strip's font or its fallbacks, drawn before the label in `iconColor` (a hex colour; default the label's), as a list item's; `italic` slants the label, e.g. a preview tab that the next file opened replaces. At most 10,000; the strip scrolls sideways when they don't fit. Each tab is an element of its own to assistive tools and scenarios (role `tab`, its label as its name, `selected` when active; pressing it picks it), for the first 1,000. |
| `value` | The active tab's id (`bind` keeps it in a state path); picking a tab runs `onChange`. |
| `textColor`, `activeTextColor`, `activeBackground`, `accentColor` | The labels' colour (default muted), the active tab's, its background and its line. |
| `accentEdge` | The edge of the active tab its accent line is on: `bottom` (default) or `top`. |
| `markerColor` | The markers' colour (default `accentColor`). |
| `keepMarker` | A marked tab keeps its marker while active, and shows its close button only while hovered (default false). |
| `tabRadius` | The active tab's top corner radius, in pixels (default 0, square), e.g. a card that joins the content below. |
| `tabGap` | Pixels before each tab (default 0: the tabs touch). |
| `tabInset` | Pixels between the strip's top and the active tab's (default 0: the full height), so it rises from the strip. |
<!-- end generated -->

```json
{ "type": "tabs", "id": "editor-tabs", "height": 32, "tabs": "{{state.open}}", "bind": "state.active",
  "onClose": [ { "set": "state.open", "to": "{{filter(state.open, it.id != event.id)}}" } ] }
```

### `list`, `tree` and `table`
Rows of items, one or more of them selected, drawn only where they are in view: a list of a million items scrolls
and selects as fast as one of ten. The items come from the node (`items`, usually bound to state) and the selection
goes back to it (`value`, `bind`, `onChange`). A click selects a row, Shift a range, Cmd or Ctrl one more; the arrow
keys, Page Up and Page Down, Home and End move the selection, and typing a row's first letters finds it. Enter or a
double click runs `onOpen`. A right click on a row not selected selects it first, so the node's `onContextMenu` acts on
the row under the pointer (or on all the selected rows, when it is one of them). A `tree` nests its items' `children` with indent guides: a click on the chevron, or Right
and Left, open and close a node (`onExpand`), and Left goes to the parent. With `"drag": {}` on the node, rows drag
(`event.data` is `{ "id", "ids" }`: the row, and every selected one if it is selected) and drop onto any `list` or
`tree`, whose `onDrop` gets the row and the place (a line between rows, or an outline around a tree's node). With
`stickyRows`, a tree pins the open folders of the top row while their children scroll by. A `table` shows each item's
`cells` under its `columns`, with a header: a click on a title sorts by it (`sort`, `onSort`), and dragging a title's
right edge resizes the column (`onColumnResize`). When the items change after the view has scrolled, the row at the
top stays in place.

<!-- generated: list -->
| Key | Meaning |
|---|---|
| `items` | The rows, in order (or a binding such as `"{{state.files}}"`): a string (its id and label), or `{ "id", "label", "icon", "iconColor" }` (an icon before the label, by name, as a label's `icon`, in a hex colour or the text's); in a `tree`, also `"children"` (a list of items) and `"expandable"` (a closed node whose children aren't loaded yet: `onExpand` can load them); in a `table`, `"cells"`: the texts of the row's columns, in order (at most 256). `"marks"`: parts of the label drawn highlighted, each `[first, count]` in characters (at most 64), such as a search's matches in a line. Only the rows in view are drawn, so a list scrolls through a million items as fast as through ten. At most 1,000,000 items, nested at most 256 deep. |
| `expanded` | On a `tree`: the ids of the open nodes. Opening or closing one runs `onExpand`; keep the ids in state there to keep them over a rebuild. A state path (`"expanded": "state.files.open"`) does that itself: the ids are read from there, and kept there before `onExpand` runs. |
| `stickyRows` | On a `tree`: how many open folders stay pinned at the top while their children scroll by, nearest the root first (default 0, at most 16). A click on a pinned folder moves the cursor to it. |
| `guides` | On a `tree`: a line per level left of the nested rows (default true). |
| `sort` | On a `table`: the rows' order, `{ "column": id, "descending": false }` (or null for the items' order). A click on a header sorts by its column, ascending then descending, and runs `onSort`: numbers by value before text, equal cells in the items' order. A state path (`"sort": "state.files.sort"`) keeps the order there. |
| `selection` | `"single"` (the default), `"multiple"` (Shift adds a range, Cmd or Ctrl one row) or `"none"`. |
| `value` | The selected id, or with `"multiple"` the list of them (`bind` keeps it in a state path); a change runs `onChange`. |
| `rowHeight` | Each row's height in pixels (default 24). |
| `font`, `textColor`, `selectedTextColor`, `selectedBackground`, `accentColor` | The rows' font and colours: their text, the selected rows' text and background, and the accent (the keyboard cursor, the drop line, a tree's guides). |
<!-- end generated -->

```json
{ "type": "tree", "id": "explorer", "items": "{{state.files}}", "expanded": "{{state.open}}", "bind": "state.chosen",
  "onExpand": [ { "set": "state.open", "to": "{{event.expanded ? concat(state.open, [event.id]) : filter(state.open, it != event.id)}}" } ] }
```

### `graph`
A node editor: boxes with input and output ports, joined by curves, over a grid, with a minimap. The nodes and links
come from the node (`nodes`, `links`, usually bound to state) and the graph changes nothing itself: what the user does
runs the node's handlers, whose steps change the state. Dragging from a port draws a curve to the pointer and rings the
ports it may join (the same `kind`, or `"any"`; not a link already there, nor past a port's `links`; a cycle only with
`"cycles": true`): letting go on one runs `onConnect`, on empty space `onLinkDrop`. Dragging a linked input picks its
last link up: `onDisconnect` runs, then `onConnect` if it is dropped on another port. Nodes drag, with Shift for more
and a marquee from empty space (`onSelect`, `onMove`); Delete runs `onDelete`. The keyboard does it all: Page Up and
Page Down pick a node, the arrows move the selection, `[` and `]` pick a port, Enter on two ports links them, Shift+
Delete removes a port's links, + and - zoom, Home puts the view back. Off-screen nodes aren't drawn or laid out, so a
graph of thousands drags as fast as one of ten. The colours are `nodeColor`, `headerColor`, `textColor`,
`accentColor` (the selection) and `kindColors`, the font `font`.

<!-- generated: graph -->
| Key | Meaning |
|---|---|
| `nodes` | The nodes, usually from state: `{ id, title, x, y, width, bodyHeight, inputs, outputs }` (at most 10,000, ids unique). A port is an id, or `{ id, label, kind, links }`: links join ports of the same `kind` (or either `"any"`, the default), and `links` is how many it takes (0, the default, for any number); at most 64 inputs and 64 outputs. The node's children, made with `repeat` like the nodes, are their bodies: child i sits under node i's ports, `bodyHeight` tall (0, the default, for none), hidden when the node is off screen or the zoom below 0.5. |
| `links` | The links, `{ from, output, to, input }`: a node's output to a node's input (at most 50,000). The graph changes nothing itself: its handlers change the state. |
| `cycles` | Whether a link may close a cycle (a node linked to itself included); `false`, the default, refuses it. |
| `kindColors` | Each kind's colour, `{ "float": "#a3e635" }` (at most 64): its ports and the links from them. |
| `nodeColor`, `headerColor` | The nodes' box and header; their text and the selection's colours are `textColor` and `accentColor`. |
| `minimap` | Whether the minimap shows, at the bottom right (the default): a press or a drag there moves the view. |
| `zoom`, `pan` | The camera: the zoom (0.1 to 4, the default 1) and where the graph's origin is in the view, `[x, y]`. They are applied when they change, so the user's own zoom (+ and -) and pan (the wheel, or a drag with the right or middle button) stay until then. |
| `selectedIds` | The selected nodes' ids (applied when it changes); a click, Shift and a click, or a marquee changes the selection and runs `onSelect`. |
<!-- end generated -->

```json
{ "type": "graph", "id": "material", "nodes": "{{state.nodes}}", "links": "{{state.links}}",
  "kindColors": { "color": "#f472b6", "float": "#a3e635" },
  "onConnect": [ { "set": "state.links", "to": "{{concat(state.links, [{ from: event.from, output: event.output, to: event.to, input: event.input }])}}" } ],
  "onDisconnect": [ { "set": "state.links", "to": "{{filter(state.links, index != event.index)}}" } ],
  "onMove": [ { "set": "state.nodes", "to": "{{map(state.nodes, contains(event.ids, it.id) ? merge(it, { x: it.x + event.dx, y: it.y + event.dy }) : it)}}" } ] }
```

### `timeline`
Tracks of keyframes and clips under a time ruler, with a playhead: an animation or a video editor's timeline. Like
`graph`, it changes nothing itself: scrubbing runs `onScrub`, dragging a keyframe `onKeyframeMove`, moving or trimming
a clip (by its edges) `onClipChange`, and their steps change the state. The ruler's ticks follow the zoom, in frames,
seconds or timecode; the play range is shaded and markers cross the lanes. Drags snap to frames and, within a few
pixels, to keyframes, clip edges, markers and the playhead (Alt held at the press leaves it off). A clip dragged up or
down moves to another track. Keyframes show their easing: a square for step, a diamond for linear, a circle for
Bézier. Items select with a click, Shift and a click, or a marquee from an empty lane (`onSelect`). Groups of tracks
open and close; a track's M and L buttons mute and lock it. The keyboard does it all: Left and Right move the
playhead a frame (Shift: a second), Comma and Period jump to the previous or next edit, Up and Down pick a track,
Page Up and Page Down an item on it, Alt and the arrows move the selection, Enter opens a group, M and L mute and lock,
+ and - zoom. Only the rows on screen are laid out and drawn. `keyframeValue(track, time)` reads a track's value at a
time, as it is drawn.

<!-- generated: timeline -->
| Key | Meaning |
|---|---|
| `tracks` | The tracks, usually from state: `{ id, label, keyframes, clips, tracks, expanded, muted, locked }` (at most 10,000 in all, ids unique). A track with `tracks` is a group (at most 16 deep) that its chevron or Enter opens and closes (`onExpand`); its M and L buttons, or the keys, mute and lock it (`onChange`, `event.type` `"track"`): a locked track's items don't move. A keyframe is `{ time, value, easing }`, `easing` being `"step"` (drawn as a square), `"linear"` (a diamond, the default) or `"bezier"` (a circle; CSS's ease-in-out, or `[x1, y1, x2, y2]` for others). A clip is `{ id, label, start, duration, color }` (ids unique across tracks). At most 10,000 keyframes and 10,000 clips a track, 100,000 in all. The node's children, made with `repeat`, are the headers: child i is the i-th track (a group's tracks following it), placed in its row and hidden while the row is scrolled away or closed. |
| `duration`, `fps` | Its length, in seconds (default 10), and its frames per second (`fps`, 1 to 1000, default 30): times snap to frames. |
| `time` | The playhead, in seconds, usually `{{state.time}}` (applied when it changes). A press or a drag on the ruler, Left and Right (a frame; a second with Shift), Comma and Period (the previous or next keyframe, clip edge or marker), Home and End (the play range's ends) move it and run `onScrub`. |
| `timeFormat` | The ruler's labels: `"frames"` (the default), `"seconds"`, `"timecode"` (`HH:MM:SS:FF`) or `"none"` (ticks only, for markers that name the times, as a roadmap's months). Its ticks follow the zoom. |
| `playRange` | `[start, end]`, shaded on the ruler, the rest of the lanes dimmed (without it, the whole duration). |
| `markers` | Times, or `{ time, label }`, marked on the ruler and across the lanes (at most 1,000). |
| `snap` | Whether drags snap (the default): to frames, and within a few pixels to keyframes, clip edges, markers, the play range and the playhead. Alt held at the press leaves it off for that drag. |
| `trackButtons` | Whether each track shows its M and L buttons, and the M and L keys mute and lock it (the default); `false` for tracks that are never muted or locked, such as a roadmap's projects. |
| `pixelsPerSecond`, `offset` | The camera: window units per second (1 to 10,000, the default 100) and the time at the lanes' left edge, `offset`. They are applied when they change, so the user's own zoom (+ and -) and scroll (the wheel sideways, or a drag with the right or middle button) stay until then. |
| `selectedKeys` | The selected items' keys (applied when it changes): a clip's id, or a track's id, `:` and a keyframe's index (`"pos:2"`). A click, Shift and a click, a marquee, or Page Up and Page Down on the keyboard's track changes it and runs `onSelect`; dragging the selection (or Alt and the arrows) runs `onKeyframeMove` and `onClipChange` for each item. |
| `headerWidth`, `trackHeight` | The headers' column (default 160) and a row's height (`trackHeight`, 12 to 400, default 28). |
| `headerColor`, `clipColor`, `textColor`, `accentColor`, `font` | The ruler and headers, the clips (a clip's own `color` first), the text and the selection. |
<!-- end generated -->

```json
{ "type": "timeline", "id": "anim", "tracks": "{{state.tracks}}", "time": "{{state.time}}", "duration": 4, "fps": 24,
  "timeFormat": "seconds", "markers": [ { "time": 2, "label": "beat" } ],
  "onScrub": [ { "set": "state.time", "to": "{{event.time}}" } ],
  "onKeyframeMove": [ { "set": "state.tracks", "to": "{{map(state.tracks, it.id == event.track ? merge(it, { keyframes: map(it.keyframes, index == event.index ? merge(it, { time: event.time }) : it) }) : it)}}" } ] }
```

### `calendar`
A month of days to pick a date from. A header shows the month and year between a previous and a next button, a row
names the days of the week, and six weeks of days follow; days outside the range show disabled, today is outlined and
marked days carry a dot. The keyboard does it all: the arrows move a day or a week (mirrored right to left), Page Up
and Page Down a month (with Shift, a year), Home and End to the week's ends, and Enter or Space picks the day. Its role
is `grid`. Dates are ISO 8601 texts, `"YYYY-MM-DD"` (see Dates).

- `value` (or `bind`): the picked date; a pick runs `onChange` with `event.value`.
- `min`, `max`: the first and last days that can be picked; `today`: the day outlined (the document gives it, so a
  screenshot doesn't change from day to day; `today()` is the system's).
- `marked`: the days with a dot. `firstDayOfWeek`: 0 for Sunday to 6 for Saturday (default 1, Monday).
- `monthNames` (twelve, January first) and `dayNames` (seven, short, Sunday first): the locale's words, usually from
  `t()`; missing ones stay English.
- `font`, `textColor`, `accentColor` (the picked day, the keyboard's ring and the dots), `pickedTextColor` (the picked day's number; a name starting with `on` would read as an event).

```json
{ "type": "calendar", "bind": "state.due", "today": "2026-10-22", "min": "2026-01-01", "focusable": true,
  "dayNames": "{{split(t('calendar.days'), ',')}}", "onChange": [ { "log": "due {{event.value}}" } ] }
```

### `path`
A vector shape from SVG path data, filled and stroked, fitted to the node (like an icon or a chart line). It is
drawn anti-aliased in the same batch as the panels and text around it, and its meshes are built again only when its
data or its size changes.

<!-- generated: path -->
| Key | Meaning |
|---|---|
| `d` | SVG path data: `M L H V C S Q T A Z`, upper case absolute and lower case relative, e.g. `"M 0 0 L 10 0 L 5 8 Z"`. At most 64 KiB and 16,384 commands, coordinates within a million: a revision with data that can't be read is refused, naming the place of the problem. |
| `viewBox` | The area of the data's coordinates fitted to the node, `"x y width height"` like SVG's. Without it the data is in the node's own pixels, from its top-left corner. |
| `fit` | How the view box fills the node: `"contain"` (the default), `"cover"` or `"fill"`, as for images. |
| `fillColor` | The inside's colour; without it the path isn't filled. |
| `fillRule` | Which points are inside: `"nonzero"` (the default) or `"evenodd"` (a shape inside another is a hole). |
| `fillGradient` | The inside as a gradient across the node's box, in place of `fillColor`: the `gradient` node's value, `{ "kind": "linear" or "radial", "angle": 90, "stops": [{ "at": 0, "color": "@accent" }] }` (1 to 32 stops; a radial one is centred, reaching the corners). |
| `feather` | How wide the inside's edge fades out past the path, in window units: `1` (the default) anti-aliases it, `0` is a hard edge, and up to `64` a soft edge or a blurred shadow. |
| `stroke` | The outline's colour; without it there is no outline. |
| `strokeWidth` | The outline's width (default 1), in the view box's units (pixels when stretched by `"fill"`). |
| `strokeJoin` | Corners: `"miter"` (the default, bevelled past 4 widths), `"round"` or `"bevel"`. |
| `strokeCap` | Ends: `"butt"` (the default), `"round"` or `"square"`. |
| `strokeDash` | Dash and gap lengths, repeated, e.g. `[6, 3]` (at most 64); without it the outline is solid. |
<!-- end generated -->

```json
{ "type": "path", "id": "check", "d": "M 4 12 L 9 17 L 20 6", "viewBox": "0 0 24 24", "width": 24, "height": 24,
  "stroke": "@accent", "strokeWidth": 2.5, "strokeCap": "round", "strokeJoin": "round" }
```

An `image` can also show an SVG file (`.svg`, at most 1 MiB): paths and basic shapes with solid fills and strokes,
rasterised at twice the size it declares. Gradients, text, masks, filters and rotations aren't drawn.
`examples/shared/components/charts.json` has line, bar and area charts built on `path`, to `include`.

### `canvas`
An infinite canvas, as in whiteboards and design tools: its children and its `items` are placed in world units and
seen through a camera. Drag the background (or hold Space, or use the middle button) and scroll to pan; pinch, or Ctrl
or Cmd with the wheel, zooms at the pointer, as do `+` and `-` (`0` resets the zoom, Shift+1 fits everything, Shift+2
the selection). Click, Shift-click and a marquee select; the handles move, resize (eight of them) and rotate; arrow
keys nudge (Shift: 10). Shift held as a drag starts keeps a corner resize's proportions and a move along one axis.
Moves and resizes snap to the grid, to other items' edges and centres and to guides, with smart guides drawn while
dragging; a move also snaps to the gaps its row (or column) already has, or to the middle between two items, and
distance indicators show the equal gaps. Rulers along the top and left follow the zoom; dragging out of one makes a guide,
dragging a guide back onto it removes it. The canvas doesn't move anything itself: it runs `onTransform` with where
the items should go, and the document applies it. `items` are drawn by the canvas, only those in view, so thousands
cost what is on screen; an application with more (up to a million) gives them through a model. The selection is
announced as a state of the canvas ("3 selected"). With `scaleChildren` the children are drawn at the camera's zoom,
text included, like a slide or a page in a drawing app, and a single selected child can be rotated by its handle.

<!-- generated: canvas -->
| Key | Meaning |
|---|---|
| `view` | The view (`bind` keeps it in a state path, both ways): `{ "camera": { "x", "y", "zoom" }, "selection": [ids], "guides": { "vertical": [x], "horizontal": [y] } }`, each part only if given. The camera's x and y are the world point at the top-left; the zoom (screen units per world unit) stays within 0.01 and 256. Panning, zooming, selecting and dragging guides out of the rulers run `onChange`; `animate` on `state.<bind>.camera.zoom` (or x, y) moves the camera smoothly. |
| `items` | Items the canvas draws itself, in world units, in drawing order (at most 10,000; an application gives more through a model): `{ "id", "x", "y", "width", "height", "rotate", "color", "borderColor", "borderWidth", "radius", "text", "textSize", "textColor" }`. Only those in view are drawn; text too small to read draws as a bar. Children are placed in world units too, by their `x`, `y`, `width` and `height`. |
| `lod` | Levels of detail: `[{ "for": "card", "below": 0.25, "use": "cardSmall" }]`: below that zoom the child `use` (a lighter sibling, by id) is drawn in place of the child `for`. |
| `grid` | World units between grid lines (default 0: none); drawn when the lines are far enough apart, and snapped to. |
| `snap` | Moves and resizes snap to the grid, other items' edges and centres, and guides (default true). |
| `rulers` | Rulers along the top and left, in world units; dragging out of one makes a guide (default true). |
| `scaleChildren` | Children are drawn at the camera's zoom, text and all, like a page in a drawing app, and can be rotated by their handle (default false: their rectangles scale while their text keeps its size). |
| `font` | The items' text font (default `default`), in a few sizes. |
| `accentColor` | The selection, the marquee, the handles and the guides. |
<!-- end generated -->

```json
{ "type": "canvas", "id": "board", "bind": "state.board", "grid": 20,
  "items": "{{state.cards}}", "onTransform": { "run": "moveCards", "with": { "moved": "{{event.items}}" } },
  "lod": [{ "for": "chart", "below": 0.25, "use": "chartSmall" }] }
```

`{ "animate": "state.board.camera.zoom", "to": 2, "ms": 300 }` moves the camera smoothly. Until panels can be
transformed, a child's text keeps its size while its box, images and paths scale with the zoom.

### `scene`
A 3D scene: primitive meshes (`cube`, `sphere`, `cylinder`, `cone`, `torus`, `plane`) and glTF models, placed by
transforms, lit by point, sun and spot lights and drawn with PBR materials, over a ground grid and axes. The middle
button orbits, Shift with it pans and the wheel zooms at the pointer (`controls`); a click picks, a drag over nothing
draws a box, and the selection is outlined. A finger's drag over nothing orbits instead (unless `orbit` is
`"none"`), and two fingers pan and zoom. A `gizmo` moves, rotates and scales the selection by its handles; the
scene doesn't move the nodes itself, the document applies `onTransform`. glTF models (with their buffers and
textures) are checked and bounded (64 MiB a file, 4,096 nodes and meshes, two million vertices); a model that fails
to load is left out and named in the log.

<!-- generated: scene -->
| Key | Meaning |
|---|---|
| `bind` | A state path keeping the view (camera and selection), both ways. |
| `view` | The view, if there is no `bind`: `{ "camera": { "target": [x, y, z], "yaw", "pitch", "distance", "fieldOfView", "orthographic" }, "selection": [ids] }`, each part only if given. Angles are in radians; the pitch stays within ±90°, the distance within 0.01 and 100,000, the field of view within 0.05 and 3. Orbiting, panning, zooming and selecting write it back and run `onChange`. |
| `scene` | The scene, usually `{{state.scene}}`: `{ "nodes": [...], "materials": [...] }`. A node: `{ "id", "name", "parent", "translation": [x, y, z], "rotation": [x, y, z, w] (or `"rotationDegrees": [x, y, z]`), "scale", "mesh", "material", "light", "camera", "visible", "display", "asset" }`; `display` is `"solid"` (the default), `"wire"` (its edges) or `"bounds"` (the box around it), and a node is picked by its surfaces however it is drawn; `mesh` is `"cube"`, `"sphere"`, `"cylinder"`, `"cone"`, `"torus"`, `"plane"` or a mesh of an asset; `light` is `{ "type": "directional" | "point" | "spot", "color", "intensity", "range", "innerCone", "outerCone", "castsShadow" }`. A material (PBR): `{ "id", "name", "baseColor": [r, g, b, a], "metallic", "roughness", "emissive", "alphaMode", "alphaCutoff", "doubleSided" }`. Read when it changes, checked and bounded. |
| `assets` | glTF models (`.gltf` or `.glb`) by name: `{ "robot": "models/robot.glb" }`, at most 64, each read with the `reader.imageFile` permission and checked. A node with `"asset": "robot"` holds the model's nodes (ids `"<its id>/<id>"`); a click on them selects that node. |
| `animations` | Animation clips: `[{ "name", "tracks": [{ "node", "path": "translation" | "rotation" | "scale", "interpolation": "linear" | "step" | "cubic", "times", "values" }] }]`, played at `time`. |
| `time` | The animations' time, in seconds (default 0). |
| `shading` | `"material"` (the default: lit, with the lights and materials), `"solid"` (one grey, a studio light) or `"wireframe"`. |
| `grid` | A ground grid (default true). |
| `axes` | The X (red) and Z (blue) axes on the floor (default true); with `"up": "z"`, X and Y (green). |
| `glyphs` | Lights and cameras drawn as a modeller draws them (default false: a small cross): a camera's frustum with its up triangle, a light's circle with a line down to the floor (a sun's rays, a spot's cone); the selected ones in `outlineColor`. |
| `extras` | Lights and cameras drawn at all, as crosses or `glyphs` (default true); false leaves them out, as a rendered image does, while the lights still light. |
| `up` | Which way is up in the scene's frame: `"y"` (the default, as glTF) or `"z"` (as CAD and modelling tools): then the nodes' transforms, the world gizmo's axes, the picked `point`, the `cursor3d` and the pivot are Z up, and the floor is the XY plane. |
| `cursor3d` | A 3D cursor drawn at `[x, y, z]` (none without it): a ring of red and white dashes facing the eye; e.g. set from a pick's `point`, and used as the gizmo's `pivot` or where new nodes go. |
| `background` | Behind the scene (default the theme's). |
| `gridColor` | The grid's lines. |
| `outlineColor` | The selection's outline (default orange). |
| `exposure` | The light's multiplier, before tone mapping (default 1). |
| `xray` | How see-through the surfaces are, so that what is behind them shows (an X-ray): 0 (the default) opaque, up to 1 (kept at 0.95, so they still show). |
| `lighting` | `"scene"` (the default: the scene's lights, a soft studio light if it has none) or `"studio"` (the studio light only, the scene's lights left out: a material preview). |
| `gizmo` | A gizmo on the selection (none without it): `{ "visible", "mode": "translate" | "rotate" | "scale", "space": "world" | "local" | "view", "pixels" (its size), "pivot": [x, y, z] (where it turns and scales about, if not the selection's centre), "individual" (each node about its own origin), "snap": { "translate", "rotate" (degrees), "scale" } }`. Dragging a handle runs `onTransform`. |
| `controls` | The pointer's gestures: `{ "orbit": "middle", "pan": "shift+middle", "select": "left", "zoom": true, "selects": true, "minimumDistance", "maximumDistance" }` (these are the defaults); a binding is `"left"`, `"middle"` or `"right"` after any of `"shift+"`, `"control+"` and `"alt+"`, or `"none"`. A click picks, a drag on nothing draws a box; `selects` false leaves the selection to the handlers. |
| `onSelect` | A click (`event.type` `"pick"`: `id`, or null on nothing, `button`, `shift`, `x`, `y`, the world `point`) or a box (`"boxSelect"`: `ids`, `shift`, `box`), with the `selection` after it. |
| `onTransform` | A gizmo drag: `event.phase` (`"preview"`, `"end"` or `"cancel"`), `mode`, `axis`, and `nodes`: `[{ "id", "translation", "rotation", "rotationDegrees", "scale" }]`, and `text` (e.g. `"Move 1, 0, 0"`). |
<!-- end generated -->

```json
{ "type": "scene", "id": "viewport", "bind": "state.view", "scene": "{{state.scene}}",
  "assets": { "robot": "models/robot.glb" }, "shading": "{{state.shading}}",
  "gizmo": { "mode": "translate", "snap": { "translate": 0.5 } },
  "onSelect": { "set": "state.view.selection", "to": "{{event.selection}}" },
  "onTransform": { "run": "moveNodes", "with": { "nodes": "{{event.nodes}}" } } }
```

`{ "camera": "#viewport", "view": "top", "frame": "selection" }` snaps the camera to a view (front, side, top) and
frames the selection; `"projection": "toggle"` switches between perspective and orthographic, `"orbit": [15, 0]`
turns it as a drag would and `"zoom": 1` comes one wheel step closer. Scenarios and `affrescoui render` capture a
scene like any other node.

### `outlet`
Shows the current screen from `screens`, filling the outlet unless the screen places itself.

### Components
```json
"components": {
	"chip": { "params": { "label": "", "on": false },
	          "node": { "type": "label", "text": "{{label}}", "style": "{{on ? 'chipOn' : 'chip'}}" } }
}
...
{ "use": "chip", "with": { "label": "{{tag}}", "on": "{{tag == state.filter}}" }, "onClick": "..." }
```
The use's other properties override the component's node; `with` values are evaluated where it is used and become
variables of the node and its children. A child `{ "slot": true }` in the component is replaced by the use's
`children`; with several slots, each gets them, and they see the variables where they are placed (a slot inside a
`repeat` shows them once per item). Changing a component changes every use: one edit restyles a whole list. Nodes built inside each other
(components and outlets included) nest at most 256 deep, so a component or a screen inside itself is an error.

A component that runs the actions its parameters name (a menu running its items' `run`) says which parameter with
`"runsActions"`: `"runsActions": "items"`, or `true` when it also runs actions it keeps in the state. A revision may
then not feed that parameter from the state or other computed values, as for the built-in components below
(VERSION_CONTROL.md, Protected controls). Declaring it can only make review stricter.

### Built-in components
These need no definition (a screen's own component of the same name wins). They are the kits AffrescoUI ships
(`modules/ui/themes`), defined in JSON exactly as a screen's own components are and offered to every screen; a program
can offer others instead. They are written in the format, take their colours and sizes as parameters whose defaults are the kit's tokens (see The kit's tokens), and
keep their open state where `open` says (a state path):
- `menu` (below its parent), `submenu` (to its right) and `contextMenu` (where `x`, `y` say): `items` of
  `{ "title", "keyLabel", "mnemonic", "enabled", "checked", "icon", "separator", "submenu", "run", "with" }`. The
  arrows, Home, End and the items' first letters move and choose; Enter or a click runs the item's action and closes
  the menus; a click outside or Escape closes them. A `checked` item shows a check (and is selected for screen
  readers), and with `"icons": true` the items show their `icon`. A submenu's state is `open + 'Sub'`, one key per
  item (`.m0`, `.m1`, ...). Open a context menu from `onContextMenu`, which a right click and, on the focused node,
  Shift+F10 or the Menu key send.
- `menuBar`: `menus` of `{ "name", "title", "items" }`, or of `{ "menu", "title" }` naming a menu of `source` (the
  `menus` variable); by default `window.menuBar`, so one list feeds the native bar and the drawn one. A menu's `width`
  sizes its heading (by default, from the title's length). Alt with a menu's first letter opens it, and `open` is an
  object with one flag per menu name.
- `toolbar`: a row of `items` (`{ "title", "icon", "keyLabel", "tooltip", "checked", "enabled", "run", "with" }`, or
  `{ "separator": true }`) as wide as `width`; the arrows move between them, a `checked` one is a pressed toggle, the
  tooltip names the shortcut, and those that don't fit go into a "more" menu (open at `open + '.more'`).
- `statusBar`: a row of `items` (`{ "text", "icon", "tooltip", "color", "run", "with", "side" }`), `"side": "end"`
  putting one at the end; an item with a `run` is a button.
- `dialog`: a modal `title`, `message` and `buttons` (`{ "title", "run", "with", "keepOpen", "default" }`) over a
  backdrop; the focus is trapped in it, the `"default": true` button is drawn as primary (else the first) and
  takes the focus, Enter choosing the focused button, Alt with a letter a button, Escape cancels.
  A `"keepOpen": true` button doesn't close it (its action does, setting `open` false). Its `children` go between the
  message and the buttons.
- `toast`: a `message` in the bottom right corner, a `progress` bar (0 to 1, or null) and `actions`; its × is a
  button named `closeLabel`.
- `toasts`: a stack of notifications in the bottom corner from the list at `state[name]` (`name` is `toasts`), each
  `{ "message", "progress", "color", "actions" }`: the last `limit` show, the newest at the bottom, and screen
  readers announce them. A toast's × or action removes it from the list (an action then runs its `run`).
- `hoverCard`: shows a card with `title` and `text` while the pointer is over its `children`.
- `popover`: a card with `title`, `text` and its `children`, `width` by `height`, below its parent (or `anchor`;
  `placement` `below-end` lines it up with the end) with an arrow `arrowAt` from its start pointing at it; it flips
  above when only that side has room, and a click outside or Escape closes it.
- `settingsPage`: the document's settings with a search field (see Menus and settings).
- `quickPick`: a search field over `providers` of `{ "prefix", "items", "key", "placeholder", "run", "filter" }` (the
  one whose `prefix` starts the query, else the one without), matched with `fuzzySort` on each item's `key` (`title`)
  and the matching letters highlighted; a provider with `"filter": false` shows its items as given (already matched
  by the document, such as a search inside the file the query names). Its state is `state[name]` (`name` is
  `quickPick`): `open`, `query`, `index`, `top` and `recent` (the default provider's last `recentLimit` choices, shown
  first). Only the visible `rows` are built; the arrows move, Enter or a click runs the item's `run` (with its
  `with`), or else the provider's `run` with the item as `item`. Open it with `{ "set": "state.quickPick.open", "to": true }`, and a prefix with `query`.
  With `"stacked": true`, each row's `detail` goes on a second line under its title (in `detailFont`, if given):
  give it a `rowHeight` of about 44. An item's `badge` (a letter or two, e.g. the kind of a symbol) shows in a small box
  before its title, coloured `badgeColor`.

```json
{ "use": "dialog", "with": { "open": "state.confirm", "title": "Save changes?",
  "buttons": [{ "title": "Save", "run": "save" }, { "title": "Cancel" }] } }
{ "use": "popover", "with": { "open": "state.share", "title": "Share", "text": "Anyone with the link can view." } }
{ "use": "toasts", "with": { "name": "notes" } }
{ "push": "state.notes", "value": { "message": "Export finished", "actions": [{ "title": "Open", "run": "open" }] } }
{ "label": "Document", "focusable": true,
  "onContextMenu": { "set": "state.ctx", "to": { "open": true, "x": "{{event.x}}", "y": "{{event.y}}" } },
  "children": [{ "use": "contextMenu", "with": { "open": "state.ctx.open", "x": "{{state.ctx.x}}",
    "y": "{{state.ctx.y}}", "items": [{ "title": "Word wrap", "checked": "{{state.wrap}}", "run": "toggleWrap" }] } }] }
{ "use": "toolbar", "with": { "items": [{ "title": "Undo", "icon": "undo", "keyLabel": "Ctrl+Z", "run": "undo" },
  { "separator": true }, { "title": "Grid", "icon": "layout-grid", "checked": "{{state.grid}}", "run": "toggleGrid" }] } }
```

### Built-in controls
Controls of a desktop app's window, built in the same way as the built-in components (see Built-in components):
- `segmentedControl`: a row of `items`, each `{ "id", "title", "icon", "tooltip", "enabled", "width", "run",
  "with" }`; the chosen `id` is `state[name]`, a click or Space picks one (then runs its `run`), and the arrows move.
  Screen readers hear a group of radio buttons.
- `searchField`: a text box over `state[name]` with a search icon and a × that clears it (as Escape does); Enter runs
  `run` with the text as `query`. Its border lights while it has focus, and it stays left to right.
- `breadcrumbs`: a path of `items`, each `{ "title", "icon", "run", "with" }`, with chevrons between them; each but the
  last is a link that runs its `run`.
- `tabStrip`: the tabs at `state[name]` as `{ "tabs", "active" }`, each tab `{ "id", "label", "marker", "closable" }`
  (`marker` draws a dot, for unsaved changes). A click activates one, its × closes it (running `onClose` with its
  `id`, or else removing it and activating its neighbour), and a drag or Ctrl+Shift+Page Up/Down moves it. The tabs
  that don't fit in `width` are listed under an "All tabs" button (`more` in its state).

```json
{ "use": "tabStrip", "with": { "name": "files", "onClose": "closeFile" } }
{ "push": "state.files.tabs", "value": { "id": "notes", "label": "notes.txt", "closable": true } }
{ "use": "breadcrumbs", "with": { "items": [{ "title": "Projects", "icon": "folder", "run": "openProjects" },
  { "title": "main.cpp" }] } }
{ "use": "segmentedControl", "with": { "name": "view", "label": "View",
  "items": [{ "id": "list", "title": "List" }, { "id": "grid", "title": "Grid", "icon": "layout-grid" }] } }
{ "use": "searchField", "with": { "name": "find", "run": "search" } }
```

### Built-in panels
The larger parts of a desktop app's window, built in the same way (see Built-in components):
- `dock`: a window's panels in tabbed areas: `left`, `right` and `bottom` around the `center`. `panels` names them
  (`{ "explorer": { "title": "Explorer", "icon": "folder" } }`) and `state[name]` places them: each area
  `{ "tabs", "active", "collapsed" }`, plus `sizes`, `maximized` (an area or null) and what is being done (`resizing`,
  `menu`). The use's children are shown in every area, with `area` and `panel` (its active panel, `""` in a centre
  without tabs), so each says which panel it is with `when`. A tab dragged to another area's tabs or body moves there,
  as from an area's "Move to" menu (the keyboard's way); a side area collapses to a strip of its panels' icons, the
  bottom one to its tabs, and one maximises over the others. An area without panels goes. An area resizes by dragging
  its inner edge, or from it with the arrows (`dir`: the dock's writing direction, for which way they go; `sizes`,
  `minSize`, `maxSize`). The areas mirror right to left.

```json
{ "fill": true, "use": "dock", "with": { "dir": "{{state.dir}}", "panels": {
    "explorer": { "title": "Explorer", "icon": "folder" }, "terminal": { "title": "Terminal", "icon": "terminal" } } },
  "children": [
    { "when": "{{panel == ''}}", "fill": true, "type": "editor", "bind": "state.text" },
    { "when": "{{panel == 'explorer'}}", "fill": true, "type": "tree", "items": "{{state.files}}" },
    { "when": "{{panel == 'terminal'}}", "fill": true, "type": "label", "text": "{{state.output}}" }
  ] }
{ "set": "state.dock", "to": { "left": { "tabs": ["explorer"] }, "bottom": { "tabs": ["terminal"] },
  "center": { "tabs": [] } } }
```

- `inspector`: a property sheet editing an object in the state, in collapsible `groups`
  (`[{ "id", "title", "rows" }]`). A row is `{ "key", "label", "type", "unit", "min", "max", "step", "decimals",
  "options", "axes", "enabled", "tooltip" }` and edits `values[key]` at `bind + "." + key`: a `number` (the default)
  changes by dragging its label, typing or the arrows, rounded to `decimals` (from `step` when not given) and kept
  within `min` and `max`, a text that isn't one changing nothing; a `slider`, a `color` (a swatch opening a picker), a
  `select` (`options`: ids or `{ "id", "label" }`), a `toggle`, a `checkbox`, a `text`, or a `vector`, a list of
  numbers with a field for each of `axes` (default `["x", "y", "z"]`). Every change runs the action `onChange` names
  with `{ key, value }`. `state[name]` keeps the closed groups (`closed`) and the open picker or list (`open`).

```json
{ "use": "inspector", "with": { "bind": "state.shape", "values": "{{state.shape}}", "onChange": "shapeChanged",
  "groups": [{ "id": "transform", "title": "Transform", "rows": [
    { "key": "width", "label": "Width", "unit": "px", "min": 0 },
    { "key": "position", "label": "Position", "type": "vector", "step": 0.5 },
    { "key": "fill", "label": "Fill", "type": "color" },
    { "key": "blend", "label": "Blend", "type": "select", "options": ["normal", "multiply"] } ] }] } }
```

- `ribbon`: tabs of groups of buttons across a window's top. `tabs` is `[{ "id", "title", "groups" }]`, a group
  `{ "id", "title", "icon", "items" }` and an item a toolbar's (`title`, `icon`, `tooltip`, `keyLabel`, `checked`,
  `enabled`, `run`, `with`) plus `size`: `"large"` (an icon over its title) or small (an icon beside it, three to a
  column). Groups that don't fit its `width` fold, from the last, into a button each that opens a menu of their items.
  A tab's double click or the end button collapses it to its tabs, and a tab opens it again. `largeFont` names a
  bigger icon font for the large buttons. `state[name]` keeps `tab`, `collapsed` and the open menus (`menus`).

```json
{ "use": "ribbon", "with": { "largeFont": "largeIcons", "tabs": [{ "id": "home", "title": "Home", "groups": [
  { "id": "clipboard", "title": "Clipboard", "items": [
    { "title": "Paste", "icon": "clipboard", "size": "large", "run": "paste" },
    { "title": "Cut", "icon": "scissors", "run": "cut" }, { "title": "Copy", "icon": "copy", "run": "copy" } ] }] }] } }
```

### Chat components
The parts of a conversation with an assistant (see Asking the agents) are built-in components too. They run the actions they are given with
  `with`: `chatBubble` (`text`, `from`, `mine`, `time`, `error`; `padding` and `radius`, so a `color` of
  `transparent` draws a reply as plain text), `typingIndicator` (`label`; its active dot is
  `phase % 3`), `proposalCard` (`title`, `summary`, up to three `lines` such as a proposal's `changes`, in the font
  `lineFont`, a `status`, and `preview`, `accept`, `reject` buttons until the status is `accepted`, `rejected` or
  `closed`; `review`, an action for a link to the change's files, in every status), `chatComposer` (a card: an editor bound to `bind`, showing `value`, above a bar with the use's `children`
  at its start, such as an attach button or a model picker, and a round send button at its end. Enter runs `send`
  unless the draft is blank, Shift+Enter breaks the line, Escape runs `close`; while `working` is true, a `stop`
  action turns the send button into a stop button. It lays out left to right, as the editor starts its lines at the
  left) and `chatLauncher` (a round button that toggles `open`, or runs `run`, with an `unread`
  badge; `size` is its diameter, 56 by default, its icon scaled with it).

### The kit's tokens
The built-in components draw with these design tokens, used as `"@kit.surface"`. A screen restyles every
built-in at once by setting them in `tokens` or `colors`. The colours are the dark ones unless the screen names a
`kit.` token itself (`"tokens": { "kit.radius": 4 }` is enough): then each has a light variant too, chosen by `theme`
like the screen's own (`"theme": "{{window.colorScheme}}"` follows the system). The sizes include a type scale
(`kit.fontCaption` to `kit.fontDisplay`, 13 pixels for body text at 1x) and one icon size, `kit.iconSize`, for a font's
`size` and an icon font's (`"fonts": { "default": { "file": "...", "size": "@kit.fontBody" } }`).

<!-- generated: kitTokens -->
| Token | Dark | Light | For |
|---|---|---|---|
| `kit.background` | `#1e1e1e` | `#ffffff` | Pages and the settings page. |
| `kit.surface` | `#252526` | `#ffffff` | Menus, dialogs, toasts, cards and popovers. |
| `kit.bar` | `#3c3c3c` | `#f3f4f6` | Menu bars, toolbars and status bars. |
| `kit.barHover` | `#505050` | `#e5e7eb` | A bar's item under the pointer, focused or open. |
| `kit.field` | `#3c3c3c` | `#ffffff` | Text fields. |
| `kit.text` | `#cccccc` | `#1f2328` | Text. |
| `kit.dim` | `#8b8b8b` | `#6e7781` | Secondary text: shortcuts, hints, disabled items. |
| `kit.body` | `#a0a0a0` | `#57606a` | A dialog's message and a card's text. |
| `kit.selection` | `#04395e` | `#ddf4ff` | The highlighted item of a menu or a list. |
| `kit.border` | `#454545` | `#d0d7de` | Borders and separators. |
| `kit.primary` | `#0e639c` | `#0969da` | The main button and progress. |
| `kit.onPrimary` | `#ffffff` | `#ffffff` | Text on `kit.primary`. |
| `kit.secondary` | `#3a3d41` | `#eaeef2` | Other buttons, tracks, a pressed or checked item. |
| `kit.onSecondary` | `#ffffff` | `#1f2328` | Text on `kit.secondary`. |
| `kit.accent` | `#2aaaff` | `#0969da` | Matched letters, links and the focused item's mark. |
| `kit.focus` | `#ffffff` | `#0969da` | The ring of the focused button. |
| `kit.backdrop` | `#00000088` | `#00000040` | Behind a modal dialog. |
| `kit.info` | `#3794ff` | `#0969da` | Information. |
| `kit.warning` | `#cca700` | `#9a6700` | Warnings. |
| `kit.error` | `#f14c4c` | `#cf222e` | Errors. |
| `kit.success` | `#89d185` | `#1a7f37` | Success. |
| `kit.radius` | 4 | 4 | The corners of menus, buttons and fields. |
| `kit.cardRadius` | 6 | 6 | The corners of dialogs, toasts, cards and popovers. |
| `kit.borderWidth` | 1 | 1 | Borders. |
| `kit.fontCaption` | 11 | 11 | The type scale: captions, badges and shortcut hints. |
| `kit.fontSmall` | 12 | 12 | The type scale: secondary text, status bars and metadata. |
| `kit.fontBody` | 13 | 13 | The type scale: body text, controls and lists (a font's `size`). |
| `kit.fontSubheading` | 15 | 15 | The type scale: a group's or a card's heading. |
| `kit.fontHeading` | 18 | 18 | The type scale: a panel's or a dialog's heading. |
| `kit.fontTitle` | 24 | 24 | The type scale: a page's title. |
| `kit.fontDisplay` | 32 | 32 | The type scale: large figures and hero text. |
| `kit.iconSize` | 16 | 16 | Icons in bars, buttons, lists and menus: one size per row. |
| `kit.morphMs` | 260 | 260 | How long a change takes to animate (Morph), in milliseconds. |
<!-- end generated -->

## Values, expressions and state

Wherever a value is expected it can be computed:

| Form | Example | Meaning |
|---|---|---|
| Binding | `"{{state.threads[state.current].title}}"` | The value of an expression, keeping its JSON type. |
| Template | `"Clicked {{state.clicks}} times"` | Text with values inserted. |
| Operator | `{ "$clamp": ["{{event.x}}", 180, 520] }` | The same thing as JSON; expressions compile to these. |

**Expressions** are JS-like, compiled once and cached:
- literals: `12`, `1.5`, `'text'` or `"text"`, `true`, `false`, `null`, `@accent` (a colour name), `[1, 2]`,
  `{ key: value }`;
- paths: `state.items[state.current].title`, `card.tags.length`; a missing value is `null`; a name with `-` goes in
  brackets, `state['my-list']`, because `state.my-list` is `state.my - list`;
- `!`, `-`, `* / %`, `+ -` (`+` joins text when either side is text), `< <= > >=`, `== !=`, `&&`, `||`,
  `a ?? b` (b when a is null), `c ? a : b`; `&&` and `||` give an operand, as in JavaScript: `user && user.name` is the
  name (or `user` when it is false or null), `title || 'Untitled'` is the title unless it is empty;
- functions: `empty(value)`, `type(value)`, `round(number)`, `floor(number)`, `ceil(number)`, `abs(number)`,
  `min(a, b, ...)` (numbers or a list), `max(a, b, ...)` (numbers or a list), `clamp(value, low, high)`, `sin(radians)`,
  `cos(radians)`, `tan(radians)`, `asin(number)`, `acos(number)`, `atan(number)`, `atan2(y, x)`, `radians(degrees)`,
  `degrees(radians)`, `pi()`, `sqrt(number)`, `pow(base, exponent)`, `exp(number)`, `log(number, base?)`,
  `hypot(a, b, ...)` (numbers or a list), `sign(number)`, `upper(text)`, `lower(text)`, `trim(text)`,
  `split(text, separator)`, `number(value)`, `text(value)`, `slug(text, most?)` (most from 1 to 256),
  `fixed(number, digits)`, `pad(value, width, fill?)` (width up to 10000), `plural(count, word, plural?)`,
  `parseJson(text)`, `parseJsonc(text)`,
  `shellLine(words, variables?)` (up to 1000 words and 1000 variables of 4096 bytes, a line up to 60000), `json(value)`,
  `applyEdits(text, edits)`, `length(value)`, `concat(a, b, ...)`, `flat(list)`, `join(list, separator)`,
  `slice(list or text, from, to?)`, `contains(list or text or object, value)`, `indexOf(list or text, value)`,
  `keys(object)`, `values(object)`, `entries(object)`, `fromEntries(list)`, `merge(a, b, ...)`, `reverse(list or text)`,
  `range(count)` (count up to 10000), `now()`, `time(milliseconds, 'ddd D MMM HH:mm')`, `fuzzy(query, text)`,
  `fuzzySort(list, query, key?, limit?)`, `curve(points, x, interpolation?)`, `gradientColor(gradient, at)`,
  `hexColor(value)`, `colorList(value)`, `keyframeValue(track, time)`, `t('key', {params})`,
  `formatNumber(n, fewest?, most?)`, `formatPercent(ratio, decimals?)`, `formatCurrency(amount, 'EUR')`,
  `formatDate(milliseconds, style?, zone?)`, `formatTime(milliseconds, style?, zone?)`, `formatRelative(value, 'day')`,
  `formatList(list, 'and' | 'or')`, `compareText(a, b)`, `sortText(list)`, `today()`, `addDays(date, days)`,
  `addMonths(date, months)`, `daysBetween(from, to)`, `weekday(date)`, `daysInMonth(date)`, `dateOf(milliseconds)`,
  `dateMs(date)`, `isDate(text)`, `passwordStrength(text)`, `isEmail(text)`, `pathTree(list, key?)`,
  `keyLabel(chord, notation?)`, `qrCode(text, level?)`, `diffLines(original, modified, options?)`,
  `atPointer(value, pointer)`, `applyPatch(value, patch)`, `formatJson(value, indent?)`,
  `gitStatus(output)` (up to 10000 files), `gitBranches(output)` (up to 10000 branches),
  `formBefore(text, line, column)`, `formAround(text, line, column)`, `printForm(value)`, `formKeyword(text, keywords)`,
  `setFormKeyword(text, keywords, value)`, `meshPrimitive(name)`, `meshExtrude(mesh, faces, distance)`,
  `meshInset(mesh, faces, amount)`, `meshDeleteFaces(mesh, faces)`, `meshDeleteVertices(mesh, vertices)`,
  `meshLoopCut(mesh, edge)`, `meshBevel(mesh, edge, amount?)`, `meshMove(mesh, vertices, delta, radius?)`,
  `meshScale(mesh, vertices, factor, radius?)`, `meshRotate(mesh, vertices, rotation, radius?)`,
  `meshFaceVertices(mesh, faces)`, `meshFaces(mesh, faces, offset?)`, `meshCentre(mesh, vertices)`,
  `meshModifiers(mesh, modifiers)`, `meshEdges(mesh, thickness, edges?)`, `meshFlip(mesh)`, `meshMirror(mesh, axis)`,
  `meshArray(mesh, count, offset)`, `meshSubdivide(mesh, levels)`, `meshPick(mesh, point, mode, node?)`,
  `meshStats(mesh)`, `gltfScene(gltf, prefix)`, `transformCompose(outer, inner)`, `transformRelative(transform, outer)`;
- per item, with the item as `it` and its position as `index`: `filter(list, condition)`, `map(list, expression)`,
  `count(list, condition?)`, `sum(list, expression?)`, `find(list, condition)`, `some(list, condition)`,
  `every(list, condition)`, `sort(list, key?, 'desc'?)`, `groupBy(list, key)`, `distinct(list, key?)`,
  `reduce(list, expression, initial?)`, `scan(list, expression, initial?)`.

**Variables:** `state`; `computed`; `event` (what triggered a handler); `window` (`width`, `height`, `scale`: the
display's pixels per unit, `colorScheme`: the system's `"light"` or `"dark"`, `menuBar`: the screen's `window.menuBar` list
(or `[]`), `nativeMenuBar`: whether it is shown natively, `reducedMotion`, `reducedTransparency`: whether the person
asked the system for less transparency (a backdrop then draws its part's colour opaque), `capsLock`: whether caps lock was on at the
latest key, `pointer`: what the person pointed with last, `"mouse"` or `"touch"`, `device`: `"desktop"`, `"tablet"` or
`"phone"`, `browser`: whether the person sees the app in a page of a browser, which has no other programs, windows or
folders of the computer, `safeArea`: `{top, right, bottom, left}`, the edges the device covers, in units: see
[Devices](#devices-the-same-app-on-a-phone)); `theme`; `screen` (the screen an outlet shows); `form` (the form shown:
a name of `forms`, or `"full"` for the root); `nodes` (`nodes.sidebar.width`: a built node's `x`, `y`, `width`, `height`,
`visible`, from the last layout); `revision` (the current commit: `number`, `id`, `short`, `author`, `committer`,
`message`, `time`); `history`; `proposals` (`id`, `author`, `message`, `base`, `head`, `short`, `commits`, `operations`,
`touches`, `changes`, `remember`, `reason`, `time`; and for a review in words: `behaviour`, `person`, `conflicts`, `leftOut`,
`assets`, `run`, `approvals`, `policy`, `impact`, as in VERSION_CONTROL.md) (an entry of `history` or `proposals` made by an undo that keeps
later changes has `undo`: `{"of", "drop", "then"}`, what it undid and the later changes it took out or rebuilt);
`preview`; `mode`; `peers` (`author`, `role`; on a device the agents at the desktop, by name only);
`windows` (see Windows);
`requests` (the `ask` requests, see "Asking the agents"); `listening` (`state`, `level`, `into`, `available`, `reason`,
`message`: the microphone, see "Speaking into a field"); and the names given by `repeat`, `let`,
`with`, `forEach`, a component's params, `it`/`index` inside list functions.

**`computed`** values are evaluated when first read after the state changed, then cached; they may use each other
(not in a circle, and at most 32 deep). Prefer them to actions that recount things by hand.

**When a binding is evaluated again:** when a place it read changes. A binding that reads `state.items[5].title`
is evaluated again when that title changes, not when another item does, and a `computed` value whose new value is
the same as before changes nothing that reads it. `nodes.<id>`, `now()` and `today()` say nothing when they change,
so a binding that reads one is evaluated on every update. A `repeat` with a `key` makes an item inserted or removed
cost one row; without a `key`, the rows after it are evaluated again with their new items.

**Truthy** means anything except `false`, `null`, `0`, `""`, `[]` and `{}`.

### Functions

`reduce` and `scan` fold a list: the expression also sees the value so far as `acc` (first `initial`, else null),
and its result is the next one; `reduce` gives the last, `scan` every one (`scan(days, it ? acc + 1 : 0, 0)` gives the
running streak). `groupBy` gathers a list's items by a key into `[{ key, items }]`, and `distinct` keeps each value
(or each item's key) once, both in the order the items first show it: `groupBy(cards, 'status')` gives a board's
columns. The key is a field's name written as text, or an expression of `it` and `index`, and keys meet as `==` says
(`2` meets `2.0`, `1` and `'1'` stay apart). Each function is also an operator: `length(x)` is `{"$length": x}`, `filter(l, c)` is `{"$filter": [l, c]}`. Texts
are UTF-8: `length`, `indexOf` and `slice` count bytes, `split(text, '')` and `reverse` keep characters whole.
`fuzzy` matches the query's characters in order, in any case, and gives null or `{ score, ranges, parts }`: `ranges`
are the matched `[start, end]` character spans, `parts` the text cut into `{ text, match }` for highlighting.
`fuzzySort` keeps a list's matches (on each item's `key`, or the item itself) as `{ item, score, ranges, parts, index }`,
the best first (an empty query keeps the order), at most `limit` of them.
`diffLines` compares two texts line by line, as a unified diff does: `{ hunks, added, removed, same, hiddenAfter,
truncated }`, each hunk `{ header, oldStart, oldLines, newStart, newLines, hiddenBefore, lines }` with a header such as
`@@ -2,7 +2,7 @@` and lines `{ kind: 'context' | 'delete' | 'insert', old, new, text }` numbered from 1 (null on the
side a line isn't on). Its options: `context` (3 lines around each change; -1 shows the whole text), `ignoreWhitespace`,
`split` (adds `rows`, `{ left, right }` pairs `{ n, text, kind }` or null, for a side-by-side view) and `limit` (5000
lines at most; past it `truncated` is true). `atPointer` reads a JSON Pointer (`/nodes/0/id`, `~1` for `/`), and
`applyPatch` applies a JSON Patch such as the host's `diff` message carries; both give null when the path or the patch
doesn't fit. `formatJson` writes a value as indented JSON, to diff it line by line.

### Work budget
An event (a handler, a timer, `onLoad`, `watch`) or an update may run 100,000 steps, evaluate
10,000,000 expression operations (each item a list function visits counts) and write 64 MiB into the state. Past
one, what is running stops with an error that names its place (`actions.spin[0]: the event ran more than 100000
steps, its work budget: the action stopped`), and the screen goes on. An update that stops refuses the version that
caused it. A revision may have 100,000 operations and 16 MiB; a document may have 32 MiB, and so may its state
(SECURITY.md, "Limits").

### Typed state
`stateTypes` declares what a state key holds, one JSON Schema per key:

```json
"stateTypes": {
	"filter": { "enum": ["all", "bug", "feature"] },
	"volume": { "type": "number", "minimum": 0, "maximum": 100 },
	"cards": { "type": "array", "items": { "type": "object", "properties": { "title": { "type": "string" } } } }
}
```

- **Keywords:** `type` (`string`, `number`, `integer`, `boolean`, `object`, `array`, `null`, or a list of them),
  `enum`, `const`, `properties`, `required`, `additionalProperties` (`true`, `false` or a type), `items`, `minimum`,
  `maximum`, `minLength`, `maxLength` (characters), `minItems`, `maxItems`; notes: `description`, `title`, `default`,
  `examples`, `note`. `true` is any value, `false` none. Another keyword is an error that names its place.
- **The screen's own `state`** must match: a mismatch is an error when the screen is read
  (`state.volume: expected at most 100, got 120 (stateTypes.volume)`).
- **A revision** may not bring a state value that doesn't match, nor a type the state doesn't match; mismatches that
  were there before don't block it. A value kept on disk (`persist`) that no longer matches opens as the document's
  own, and the file's is kept in `<file name>.state.rejected.json`, beside it.
- **The checker** reports a `set` whose value can't match (a value written as it is is matched in full, enums and
  limits too; an expression by the kind of value it gives), a `toggle` of something that isn't a boolean, an
  `increment` or `animate` of something that isn't a number, a `push` onto something that isn't a list or of an item
  that doesn't match, a `bind` whose widget writes another kind of value (a toggle or checkbox writes true or false,
  a slider a number, a text area or editor text), and `a == b` or `a != b` comparing a state path that has an `enum`
  with a value it never takes. A declared key or property can be read even before the state holds it; an object's
  other keys are read only if its type says `"additionalProperties": true` or a type.
- **While the screen runs,** steps and widgets aren't stopped by the types: they are a contract for revisions and a
  description for agents and tools.

### Strings and locales

A screen's text can come in several languages. The `strings` section holds, per locale, keys and their messages;
`t("key", {params})` gives the message of the shown locale with its parameters filled:

```json
"strings": {
  "default": "en",
  "locale": "{{state.locale}}",
  "en": { "files": "{n, plural, =0 {No files} one {# file} other {# files}}", "hello": "Hello, {name}" },
  "it": { "files": "{n, plural, =0 {Nessun file} one {# file} other {# file}}", "hello": "Ciao, {name}" }
},
"text": "{{t('files', {n: state.count})}}"
```

- **The locale** is `strings.locale` (usually bound to the state, so a setting can change it), else the host's, from
  the system (`Screen::setLocale`), else `default`, else `"en"`. Expressions read it as `locale` (`"fr-CA"`).
- **Fallback:** a key is looked up in the locale (`fr-CA`), then its parents (`fr`), then `default`, then `en`; a key
  found nowhere shows as itself, so a missing translation is visible but never blank. `strings` may come from an
  `include`d file, whose locales and keys merge into the screen's.
- **Messages** are a subset of ICU MessageFormat: `{name}` (a number in the locale's way), `{n, number}` (also
  `integer` or `percent`), `{t, date}` and `{t, time}` (milliseconds; `short`, `medium`, `long` or `full`),
  `{n, plural, =0 {...} one {...} other {...}}` with the locale's categories (`zero`, `one`, `two`, `few`, `many`,
  `other`), `offset:1` and `#` for the number, and `{kind, select, a {...} other {...}}`. `other` is required;
  `'{'` writes a brace and `''` a quote. Plurals and selects nest at most 8 deep; a message has at most 4,096 bytes.
- **Formatting functions** use the locale's CLDR data: `formatNumber(n, fewest, most)`, `formatPercent(ratio)`,
  `formatCurrency(amount, "EUR")`, `formatDate(ms, style)`, `formatTime(ms, style)` (a style or a CLDR pattern
  such as `"EEEE d MMMM"`, in local time or `"utc"`), `formatRelative(-1, "day")` ("yesterday"), `formatList(list)`
  ("a, b and c"), and `compareText(a, b)` and `sortText(list)`, which order text for people (letters, then accents,
  then case). The data covers en, it, fr, de, es, pt, ja, zh, ar and he; another language formats as English.
- **Direction:** Arabic and Hebrew are right to left; nodes with `"dir": "auto"` follow it.
- **Titles** outside the nodes can be messages too: a command's `title`, `category` and `description`, a menu item's
  `title`, a setting's `title` and `description`, and `window.title` and `window.menuBar`'s titles are evaluated when
  they hold `{{...}}`, so `"title": "{{t('file.save')}}"` follows the language. Text without `{{` shows as written.
- **The checker** reports a `t()` key no locale has and parameters a message doesn't read or that aren't given.
- **One file per language:** with `"include": ["locales/en.json", "locales/fr.json"]`, each file holding
  `{ "strings": { "fr": { ... } } }`, a new language is one new file and touches no screen. `affrescoui strings split`
  and `extract` move a screen's text there, and `report` lists what is left (`tools/affrescoui/README.md`).
- **Holding a screen to it:** `"strings": { "required": true, "keep": ["Streak"] }` makes `affrescoui check` fail on
  visible text written in place and on a key a language misses. The library itself doesn't mind: a screen in one
  language can write its text in place. `keep` lists the texts that stay as written, such as product names. What
  counts as visible is the `text` list of each type in the catalog, what a component passes on to those properties, the
  items of a list property, and the titles above. Text in the state, in steps' values and in larger expressions isn't
  looked at.

### Dates

Calendar dates are ISO 8601 texts, `"YYYY-MM-DD"`, from year 1 to 9999, so they sort as text, compare with `<` and
are stored in the state as they are shown to a `calendar`. The functions give null for a text that isn't a date:
- `today()`: the local date. Screens that must render the same every day give "today" in the state instead.
- `addDays(date, n)` and `addMonths(date, n)` (the day kept within the month: January 31 plus one month is the last
  day of February); `daysBetween(from, to)`, negative if `to` is earlier.
- `weekday(date)` (0 for Sunday to 6 for Saturday) and `daysInMonth(date)`.
- `dateOf(ms)` (the UTC date a time falls on) and `dateMs(date)` (its midnight, UTC), to use `formatDate(ms, style,
  'utc')`; `isDate(text)`.

## Events

A handler is an action name, a step, or a list of steps. Pointer events get `event.x`/`y` (in the window),
`event.left`/`top` (in the handling node) and its `width`/`height`. Pointer events (press, release, click, double
click, context menu, drag, drop and scroll) also get the modifier keys held: `event.shift`, `ctrl`, `alt`, `cmd` and
`mod` (Cmd on macOS, Ctrl elsewhere, as in shortcuts), e.g. `{{event.shift ? 'extend' : 'replace'}}` or
`(if event.shift ...)` in a handler.

<!-- generated: events -->
| Handler | When |
|---|---|
| `onClick`, `onDoubleClick`, `onContextMenu` | Left click, two clicks on the same node, right click (or Shift+F10 or the Menu key on the focused node; `event.data` is the item under the pointer that a drag would carry, as a tab's `{ "id", "index" }` or a list row's `{ "id", "ids" }`, when there is one). |
| `onPress`, `onRelease` | Left button down, up (the release reaches the node pressed wherever it is let go: `event.inside` says whether over it; a click needs it over). |
| `onDrag` | The pointer moves while pressed: `event.dx`, `event.dy` since the press. |
| `onDrop` | A dragged node was dropped here: `event.data` (on `tabs`, also `event.index`, where it goes; on a `list` or `tree`, `event.index`, `id` and `place`: `"before"`, `"inside"` or `"after"` that row); or files from the OS: `event.files` (their paths). |
| `onHover`, `onLeave` | The pointer enters or leaves the node (or a child). |
| `onFocus`, `onBlur` | Keyboard focus. |
| `onScroll` | `event.dx`, `event.dy`. |
| `onKey` | A key on the focused node: `event.key`, `shortcut`, `shift`, `ctrl`, `alt`, `cmd`, `capsLock`. |
| `onChange` | A bound or value control changed: `event.value`; a timeline's track muted or locked: `event.type` `"track"`, `id`, `muted`, `locked`. |
| `onSubmit` | Enter in a text area: `event.text`. |
| `onLink` | A press on a part of `runs` with a link: `event.link`. |
| `onShow`, `onHide` | The node was built, or removed (by `when`, `repeat` or a revision). |
| `onClose` | A tab's close button or Delete: `event.id`. |
| `onMove` | A tab dragged along its strip: `event.id`, `from`, `to`; a graph's nodes dragged or moved with the arrows: `event.ids`, `dx`, `dy` (in graph units) and `nodes`, each `{ id, index, x, y }`. |
| `onExpand` | A tree row or a timeline's group opened or closed: `event.id`, `expanded`. |
| `onOpen` | Enter or a double click on a tree, list or table row: `event.id`. |
| `onSort` | A table header clicked: `event.column`, `descending`. |
| `onColumnResize` | A table column's edge dragged and let go: `event.column`, `width`. |
| `onTransform` | Canvas items moved, resized, rotated or nudged: `event.items`, each `{ "id", "x", "y", "width", "height", "rotate" }`, where they should go; the document applies them. |
| `onConnect` | A graph's link made, by a drag from a port or Enter on two ports: `event.from`, `output`, `to`, `input`. |
| `onDisconnect` | A graph's link removed (Shift+Delete on its port) or its end picked up: `event.index`, `from`, `output`, `to`, `input`. Moving an end runs `onDisconnect` then `onConnect`. |
| `onLinkDrop` | A graph's link dropped on empty space: `event.node`, `port`, `output` (whether it started at an output), `x`, `y` (in graph units), e.g. to add a node there. |
| `onSelect` | A graph's or a timeline's selection changed: `event.ids` (a timeline's item keys). |
| `onDelete` | Delete or Backspace on a graph: `event.ids`, the selected nodes. |
| `onScrub` | A timeline's playhead moved by the user: `event.time` (seconds), `frame`. |
| `onKeyframeMove` | A timeline's keyframe dragged or moved with Alt and the arrows: `event.track` (its id), `index`, `time`, `from`, `value`. |
| `onClipChange` | A timeline's clip moved or trimmed: `event.id`, `track` (where it is now), `fromTrack`, `index` (in `fromTrack`), `start`, `duration`, `from` (the start before) and `edge` (`"move"`, `"start"` or `"end"`). |
| `onGutterClick` | A press in an editor's gutter: `event.line` (from 0), `shift`, `alt`, `control`, `super`. While a node has one, the press doesn't move the caret. |
| `onWordHover` | The pointer moved onto a word of an editor, or off one: `event.word`, `line`, `column` (where it starts, from 0); off a word, `word` is empty and `line` null. |
| `onType` | Typing in an editor that has a `language` or not: `event.text` (what was typed; `""` for a deletion), `word` (the word that now ends at the caret, by the language's `wordPattern`), `line`, `column` (the caret, from 0), and `x`, `y`, `top` (the caret's box, for a popup). |
| `onTextHover` | The pointer moved over an editor's text: `event.over` (`false` when it left the text), `line`, `column` (from 0), and `x`, `y`, `top` (the place's box). For hover cards, e.g. a language server's. |
| `onPopupKey` | A popup key while an editor's `popup` is `true`: `event.key` is `up`, `down`, `pageUp`, `pageDown`, `enter`, `tab` or `escape`. |
<!-- end generated -->

**Bubbling:** click, double click, context menu, press, release, drag, scroll and key events go to the node or, if it
has no handler, its nearest ancestor with one. A row with `onClick` needs no invisible overlay above its labels.

**Shortcuts:** `"keys"` on the document (anywhere) or on a node (while it or a child is focused): `"mod+k"`,
`"cmd+shift+p"`, `"escape"`, `"up"`, `"f5"`. `mod` is Cmd on macOS, Ctrl elsewhere. Besides letters, digits and
`f1` to `f25`, the keys are `enter`, `escape`, `tab`, `backspace`, `delete`, `space`, the arrows, `home`, `end`,
`pageup`, `pagedown`, `minus`, `equal`, `comma`, `period`, `slash`, `backslash`, `semicolon`, `apostrophe`,
`leftbracket`, `rightbracket`, `grave`, and the keypad's `numpad0` to `numpad9`, `numpadperiod`, `numpadplus`,
`numpadminus` and `numpadmultiply` (its Enter is `enter`). A key may also be written as its character (`"mod+/"`,
`"ctrl+["`, but not `+`), `grave` as `backquote`, `enter` as `return` and `escape` as `esc`. While a text area is focused, keys
without Cmd, Ctrl or Alt go to the text (Escape still works). A node's `"*"` takes every press its other keys don't
name or begin, before the document's keys and the text, with the press in `event.key` (`"ctrl+x"`): a key recorder, or
a keymap that owns the keyboard while its node has the focus.

### Touch

A finger runs the same handlers as a mouse, so an app needs nothing new to answer one:

| The finger | What happens |
|---|---|
| A tap | A left click where it lifts: `onPress`, `onRelease`, `onClick`; two taps are an `onDoubleClick` |
| A move | Scrolls the scroller under it, which goes on by itself when the finger leaves it moving |
| A move on a part that takes one (a slider, a canvas, an editor's selection, a divider, a node with `onDrag`) | Drags it, as a pressed mouse does |
| A long press, then a move, on a node with `drag` | Picks it up, to be dropped on an `onDrop`; without the long press the list it is in scrolls |
| A long press on anything else | A right click: `onContextMenu` |
| Two fingers apart or together | Zooms what Ctrl and the wheel zoom |

A finger never hovers: `onHover`, `hover` and `tooltip` are for a mouse, so what only they show needs another way in
too. The system can take a finger away (a call comes in): nothing it was doing then happens. A text field that gets
the focus on a device with an on-screen keyboard shows the keyboard, and `window.safeArea.bottom` grows by its height.

### Commands and keybindings

**Commands:** an action may be an object that describes itself: `{ "title": "Save", "category": "File", "icon":
"save", "enablement": "{{state.dirty}}", "description": "...", "do": "write" }`. `do` is an action name or steps. An
object with both step keys and command keys is an error. `enablement` is checked only when a key, a menu or a palette
runs the command; a `run` step and the application's code ignore it.

**Arguments:** `arguments` is a list of names, or an object from a name to its type, which a peer reads and its runs
are checked against (Commands as tools):

```json
"moveCard": { "title": "Move card", "description": "Moves a card to another column.",
	"arguments": { "card": { "type": "string", "description": "The card's id" },
	               "to": { "enum": ["todo", "doing", "done"] } },
	"do": [{ "run": "move", "with": { "id": "{{card}}", "status": "{{to}}" } }] }
```

A type is one of Typed state's, with `description` and `default` (which must match it). At most 32 arguments, each
named with 1 to 64 letters, digits, `-` and `_`. For a command whose `do` runs a function of the program, each typed
argument must be one of the function's parameters. Each is checked when the document is read and on every revision,
and the error names `actions.<name>.arguments.<argument>`.

**Chords and bindings:** a key may be a chord of up to 4 presses separated by spaces: `"mod+k mod+s"`. A key's value
is a handler, a binding `{ "when": "{{...}}", "do": "save", "with": { "tab": 2 } }` (`with` gives the steps local
variables), or a list of bindings, where the first that applies runs. The key `"alt"` (or `"option"`) alone is Alt
pressed and released with no other key, modifier or click between: key hints, a menu bar's letters.

**Resolution:** one walk per press.
1. A focused text area keeps plain keys, except Escape, the function keys (F1 to F25) and the keys of the focused
   node and its ancestors.
2. During a chord, a press that doesn't continue it ends it and is dropped; Escape ends it.
3. The scopes go from the focused node to the root, then to the document's `keys`.
4. A binding is skipped when its `when` is false or its command is disabled.
5. A press that starts a chord waits for the next one.
6. If nothing matched, `onKey` bubbles.

**Gamepads:** a connected gamepad presses keys in the focused window, so every keyboard path works with it: the D-pad
and the left stick press the arrows (held, they repeat), A presses Enter, B Escape, X Space, the right bumper Tab and the
left one Shift+Tab. While one is connected the desktop loop looks at it 30 times a second; the web build has none.

**Variables:**
- `context`: `focus` (the focused node's id), `focusPath` (the ids from the root), `textInputFocus`, `overlay` (one is
  open), `chord` (the presses so far, or null), `platform` (`"mac"`, `"windows"` or `"linux"`), and the keys of the
  node `context` of the focused node and its ancestors (an inner node wins).
- `commands`: `{ name, title, category, icon, description, enabled, key, keyLabel }`, sorted by category, then title.
- `runs` and `runGrants`: the runs of commands peers asked for, waiting or done, oldest first (`{ id, author,
  command, title, arguments, state, reason, time, changes, errors, undoable, personOnly }`), and the grants an
  `allowRun` with `always` added; a screen's person decides with the `allowRun`, `denyRun` and `undoRun` steps.
- `keybindings`: `{ key, keyLabel, command, title, when, scope }`, the document's first (`"screen"`), then by node
  (`"#id"`) and key.

The checker reports a key bound twice in a scope with the same `when`, a single press that a chord starting with it
shadows, an unknown action in `do`, and a `when` it can't read.

### Menus and settings

**Menus:** `menus` names menus, each a map of keyed items. An item runs an action (`"run"`, with `"with"`) or opens
another menu (`"submenu"`), and may have a `group`, an `order` within it, a `when`, a `title` and an `icon`:
```json
"menus": { "file": { "save": { "run": "save", "group": "2_save" },
                     "new": { "run": "add", "title": "New", "group": "1_new", "order": 1 } } }
```
The `menus` variable gives each menu as a list ready for the `menu` and `menuBar` components: items sorted by group,
then order, then key, a `{ "separator": true }` between groups, items whose `when` is false left out. An item that runs
a command takes its title, icon, `enabled` and `key`/`keyLabel` from the command, and a submenu is a nested `submenu`
list. Extensions add items to a menu by key, so a key is the item's identity.

**The native menu bar:** `"window": { "menuBar": [{ "menu": "file", "title": "File" }] }` shows those menus in the
system's menu bar, kept up to date as the `menus` variable changes; choosing an item runs it like the drawn menus.
macOS shows them at the top of the screen (after the app's own menu; shortcuts are shown by the drawn menus only, and
run through the keybindings), Windows in the window with their key labels. Elsewhere there is no native bar:
`window.nativeMenuBar` is false, so a screen can draw its own with `"when": "!window.nativeMenuBar"`.

**The desktop:** files dropped on the window from the OS reach the node under the pointer with `onDrop` (or its
nearest ancestor with one) as `event.files`, their paths. `window.colorScheme` follows the system's light or dark mode
(macOS and Windows; `"light"` elsewhere) and `window.scale` the display the window is on; both update while the app
runs. Several windows are several screens, one per window.

**Settings:** `settings` maps a key such as `"editor.fontSize"` to a schema (the subset of Typed state) with a
required `default`, and `title` and `description` for people. Values the user changed are stored flat in
`state.settings` (`{ "editor.fontSize": 18 }`), so the defaults stay in the document. The variables:
- `settings`: every value, nested by the dots (`settings.editor.fontSize`), the default where unchanged;
- `settingsList`: `{ key, title, description, type, value, default, modified, enum, minimum, maximum }` by key.

Steps write `settings.editor.fontSize` (`set`, `toggle`, `bind`, ...); a value that doesn't match the schema is an
error and isn't stored. `remove` resets a setting to its default. The checker knows the settings' types and reports
writes to unknown settings. The built-in `settingsPage` component lists them with a search field (`search`, a
state path for its text in `query`), a control per type and a "Reset" on modified ones.

## Actions

An action is a list of steps. Each step is an object whose first key says what it does:

<!-- generated: steps -->
| Step | Example |
|---|---|
| `set` | `{ "set": "state.current", "to": "{{index}}" }` |
| `push` | `{ "push": "state.columns[c].cards", "value": "{{state.draft}}" }` |
| `remove` | `{ "remove": "state.items", "at": 0 }`, or without `at` to delete a key of an object |
| `toggle` | `{ "toggle": "state.dark" }`; a setting not set yet flips from its default |
| `increment` | `{ "increment": "state.clicks", "by": 1 }` |
| `if` | `{ "if": "{{length(state.draft) == 0}}", "then": [...], "else": [...] }` |
| `forEach` | `{ "forEach": "state.items", "as": "item", "index": "i", "do": [...] }` |
| `while` | `{ "while": "{{state.n < 10}}", "do": [...] }` (at most 10,000 iterations) |
| `run` | `{ "run": "moveCard", "with": { "from": "{{c}}", "to": "{{c + 1}}" } }`: an action with variables; the name may be computed, and `with` too (`"{{item.with}}"`, an object or null) |
| `patch` | `{ "patch": [JSON Patch ops], "message": "..." }`: the app revises its own document |
| `navigate` | `{ "navigate": "settings" }` or `"back"` |
| `focus`, `scrollTo` | `{ "focus": "#input" }` (a container gives it to its first focusable node), `{ "scrollTo": "#row7" }` (after the update, waiting up to two frames for a node that is still being laid out); `"#form #input"`: the `input` inside `form`, for a component's node |
| `edit` | `{ "edit": "sortLines", "in": "#code" }`, `{ "edit": "type", "text": "hi" }`, `{ "edit": "cut", "span": "word", "into": "state.kill" }`: an editor's command, in "in" or the focused one; a cut's "span" is "lineEnd", "word", "selection" or "line"; a "type" with "line", "column", "toLine" and "toColumn" (from 1) types over that range; "recenter", "recenterTop" and "recenterBottom" scroll the caret's row to the middle, the top or the bottom |
| `press` | `{ "press": "ctrl+x ctrl+s", "in": "#ed" }`: keys as typed, unheard by bindings |
| `dismiss` | `{ "dismiss": true }`: closes the open overlays, e.g. a menu once an item is chosen |
| `form` | `{ "form": "mini" }`: shows that form of `forms` (or `"full"`, the root) whatever its `when`, until `{ "form": "auto" }` lets the forms' `when` choose again; a view, never a change of the document |
| `after` | `{ "after": 2000, "do": [...] }`: later |
| `debounce` | `{ "debounce": 300, "do": [...] }`: later, unless run again in the meantime (search boxes) |
| `animate` | `{ "animate": "state.progress", "to": 100, "ms": 300, "easing": "out" }` (`linear`, `in`, `out`, `inOut`) |
| `copy` | `{ "copy": "{{state.link}}" }`: to the clipboard |
| `paste` | `{ "paste": "text", "into": "state.clip", "onDone": [...] }`: the clipboard's text (at most 1 MiB), into a state path, and to `onDone` as `result`; only on the person's own click or key, never a timer, a reply or a revision's step. `{ "paste": "image", "as": "clip", "into": "state.pasted" }` takes the clipboard's image instead (macOS for now; a 64 MiB PNG and 4,096 by 4,096 pixels at most): an `image` node with `"source": "clip"` shows it, and the value is `{ "image", "width", "height" }`, or null when the clipboard holds none. A control step |
| `copyImage` | `{ "copyImage": "chart" }`: puts a named image of the screen (a `snapshot`'s, one pasted or set by the host) on the clipboard, where the system takes one (macOS for now). A control step |
| `lisp`, `only` | `{ "lisp": "kill-line" }` or `{ "lisp": "move", "with": ["{{item.id}}", 2] }`: a function of the document's program, its parameters by name from the variables, or given in order (RFC 0005; `"run"` names one too) |
| `evaluate` | `{ "evaluate": "{{state.text}}", "file": "init.lisp", "then": "shown" }`: Lisp text, on the person's own press, never a timer or a handler that fires by itself. What they typed themselves: each definition becomes an entry in one revision of theirs, then the other forms run for their values as their code. Anything else: its definitions are a proposal in the name `plugin:evaluated`, and if it holds anything else, nothing happens; with `"confirm": true`, the window asks the person first, showing the whole text, and only their own yes runs it as theirs, once. `then` gets `result`, the last one's value as Lisp, `error` and `proposal` |
| `propose` | `{ "propose": "{{state.text}}", "as": "init.lisp", "file": "init.lisp", "then": [...], "onError": [...] }`: Lisp text of definitions, or a change set, as a proposal in the name `plugin:<as>`, whatever the rules would let it do; `then` gets `proposal`, `onError` gets `error` |
| `exportChanges` | `{ "exportChanges": "my init", "only": "/program/init.lisp", "from": 0, "into": "state.changes" }`: the commits on main after `from`, those that only touch what starts with `only`, as a change set |
| `runHooks` | `{ "runHooks": "after-save", "with": ["{{item.name}}"] }`: runs a program's functions added to that hook point (`defhook`, `add-hook`), each under its own author's authority |
| `log`, `note`, `stop` | `{ "log": "n is {{state.n}}" }`, a comment, `{ "stop": true }` (end the action) |
| `preview`, `endPreview`, `accept`, `reject`, `restore`, `revert`, `undo` | Review and history, e.g. `{ "accept": "{{proposals[0].id}}", "head": "{{proposals[0].head}}" }` (`accept` names the head the user reviewed; refused if the proposal moved since). `revert` undoes an earlier commit and keeps the later ones; where a later change conflicts, it carries the person's choice: `{ "revert": "{{c.id}}", "drop": "all", "head": "{{state.plan.head}}" }`, `drop` (those later changes are taken out too) and `keep` (they stay, and that part is not undone) each a list of conflict paths or `"all"`, `head` the head of main the plan was worked out on (refused if main moved since) |
| `allowRun` | `{ "allowRun": "{{item.id}}", "always": true, "for": "8h" }`: the person allows a command run a peer asked for that waits (`runs`); `always` also lets that channel run that command without asking, for `for` or as long as the review policy says |
| `denyRun` | `{ "denyRun": "{{item.id}}", "reason": "not now" }`: the person refuses a run that waits |
| `undoRun` | `{ "undoRun": "{{item.id}}" }`: puts back what a run changed, refused when that was changed since |
| `undoPlan` | `{ "undoPlan": "{{c.id}}", "into": "state.plan" }`: what undoing that commit would do, without doing it (`of`, `head`, `outcome`, `conflicts`, `later`, `state`, ...: see "Live protocol"), from any handler; `drop` and `keep` ask what that choice would do; `then` gets `result`, the plan, `onError` gets `error` |
| `image` | `{ "image": "undo", "of": "canvas" }`: runs an image operation (see Images) |
| `audio` | `{ "audio": "play", "of": "song" }`: see Audio |
| `insert` | `{ "insert": "songs", "value": { "title": "{{state.draft}}" }, "into": "state.added" }`: stores a record, checked against its model; `result` in `then` is the record, `error` in `onError` is `{code, message}` (see Data: models and records) |
| `update` | `{ "update": "songs", "id": "{{song.id}}", "fields": { "rating": 5 } }`: changes fields of records (an `id`, a list of them, or a `where`) |
| `delete` | `{ "delete": "songs", "id": "{{song.id}}" }`: deletes records (an `id`, a list, or a `where`) |
| `undoData`, `redoData` | `{ "undoData": true }`, `{ "redoData": true }`: undoes or redoes the last write step's records, of those made on this device; `{ "undoData": "devices" }`: takes back what another device did to them last |
| `importCsv` | `{ "importCsv": "songs", "file": "songs.csv", "columns": { "title": "Title" }, "into": "state.report" }`: imports a CSV's rows as records (`file` in the screen's folder, or `text`); `result` is `{imported, failed, failures}` |
| `openWindow`, `closeWindow` | `{ "openWindow": "audience", "fullscreen": true }`: opens a window of the `windows` section, or shows it again; `{ "closeWindow": "audience" }` closes it; `{ "closeWindow": "main" }` closes the screen's own window, which ends the app (Quit, Exit): only from the person's own click or key, never from a load, a timer, a message or a revision |
| `openUrl` | `{ "openUrl": "https://example.com/help" }`: opens an http:// or https:// web address in the person's browser, only after asking them in a question the window draws itself (the whole address shown; Enter or Open says yes, Escape or Cancel no). Nothing a screen runs can answer it, so a timer, a message or a revision's code never opens one without the person's yes. Any other scheme is an error. A control step |
| `fullscreen` | `{ "fullscreen": "toggle" }`: makes the screen's window fill its display, or not (`true`, `false` or `"toggle"`); with `of`, a window of the `windows` section. It starts filling the display only from the person's own click or key, and Esc always leaves. A control step |
| `portal` | `{ "portal": "#controls" }`: asks the host to show that part of the app live in a window of its own (a pop out), the person's view only; `{ "portal": { "of": "#card", "item": "{{item.id}}" } }` names a part inside a row of a repeat by its item's `id`, else its `ref` (a text or a number, at most 128 bytes); `{ "portal": "close", "of": "#controls" }` asks to close it. The address is an `#id` or a program address (`/program/<file>/<name>`), at most 256 bytes. Only from the person's own click or key; a host that opens no portals does nothing and says so in the log. A control step |
| `camera` | `{ "camera": "#viewport", "view": "front" }`: moves a scene's camera (`view`, `frame`, `projection`, `orbit`, `zoom`: see `scene`) |
| `transform` | `{ "transform": "#viewport", "mode": "translate" }`: a scene's modal move of its selection, after the pointer until a click; `axis` locks it, `value` types its amount (units, degrees or a factor; null follows the pointer again), `end` (confirm, cancel) ends it |
<!-- end generated -->

### Steps that reach outside the screen

Native functions, services and servers, sign-in, files, terminals, peers, the agents and the person's files:

<!-- generated: outsideSteps -->
| Step | Example |
|---|---|
| `call` | `{ "call": "pickFile", "with": {...}, "into": "state.file", "onError": [...] }`: a native function (`Screen::onCall`); `error` in `onError`, `result` in `then`. A slow one (`Screen::onAsyncCall`) runs on a worker thread: `"loading": "state.busy"` is true while it runs, `"progress": "state.done"` goes from 0 to 1, partial results stream into `into`, `"timeout": 5000` ends it with the error `timeout`, `then` runs with `result` |
| `cancel` | `{ "cancel": "search" }`: stop the running slow calls of a function; they change nothing more |
| `invoke` | `{ "invoke": "files.read", "with": {"path": "a.txt"}, "into": "state.text" }`: a method of a declared service, answered later; `loading`, `progress`, `timeout` (ms, default 30000), `id` (a new call with the same id cancels it), `onDone` with `result`, `onError` with `error` (`{code, message, data}`); a stream's events go to `append` (the last `keep`) or run `onEvent` once per event, with it as `event` |
| `request` | `{ "request": "api.getProject", "with": {"id": "{{state.id}}"}, "into": "state.project", "loading": "state.busy" }`: an operation (or a WebSocket message) of a declared connection, built from its declaration; the keys of `invoke`, with `error` as `{code, message, status, body}`. In a preview only a read without a `mock` reaches the server: the others answer with their mock, or fail with `preview` |
| `subscribe` | `{ "subscribe": "build.output", "append": "state.log", "keep": 500, "id": "build" }`: a stream of a declared service or connection until `cancel` or its node goes; `do` runs once per event, with it as `event` |
| `respond` | `{ "respond": "{{state.answer}}" }` or `{ "respond": null, "error": "no" }`: answers the service request that ran the action `service:method` (its `request`); a control step |
| `signIn` | `{ "signIn": "api", "onDone": [...], "onError": [...] }`: signs in to the provider a connection's `auth` declares (OAuth 2: the browser with PKCE, or a device code), then its requests carry the token. The token never reaches the document or the state: the `auth` variable shows `{state, account, expires}`, and `error` in `onError` is `{code, message}`. To a server (a connection with a `contract`) it takes the `code` or the `token` the person typed: `{ "signIn": "osteria", "code": "{{state.code}}" }`. A control step |
| `signOut` | `{ "signOut": "api" }`: forgets the sign-in and its kept token; a control step |
| `chooseFolder` | `{ "chooseFolder": "workspace", "onDone": [...] }`: after the event, the person chooses the folder a root names in the OS's dialog (if the host lets them); its services start again on it. `result` is `{name}` (never where it is), `error` `{code, message}`, a cancel runs nothing. A control step |
| `saveFile` | `{ "saveFile": "{{state.deck}}", "name": "{{state.deck.title}}.json", "onDone": [...] }`: after the event, writes the value as a JSON file (at most 16 MB) where the person chooses in the OS's save dialog. `result` is `{name, bytes}` (never where it is), `error` `{code, message}`, a cancel runs nothing. A control step |
| `openFile` | `{ "openFile": "state.deck", "extensions": ["json"], "onDone": [...] }`: after the event, reads a JSON file (at most 16 MB) the person chooses in the OS's open dialog into the state path. `result` is `{name, bytes}`, `error` `{code, message}` (not JSON, too large), a cancel runs nothing. With `"comments": true` it also reads the comments and trailing commas settings and theme files have. With `"as": "image"` it reads a PNG or JPEG picture (at most 8 MB; `png`, `jpg` and `jpeg` by default) as a data URI that an `image` node's `source` shows and a saved document carries, and `result` is `{name, bytes, width, height}`. A control step |
| `export` | `{ "export": "pdf", "pages": ["page-1", "page-2"], "size": [960, 540], "title": "Deck" }`: draws nodes as a file the person saves after the event: a vector PDF of one page per node (`size` in points, else each node's own), `"png"` of each node (`scale` pixels a unit, 2 by default; several nodes are written as numbered files beside the chosen name, `Deck-1.png`, `Deck-2.png`..., at most 500, and `result.files` names them), or `"gltf"` of one `scene` node: what it shows, as a `.gltf` file with its buffer embedded, and the clips given as `animations` (textures aren't written: `result.warnings` names them). Snapshot nodes make good pages. `result` is `{name, pages, bytes}`, `error` `{code, message}`. A control step |
| `runInTerminal` | `{ "runInTerminal": "t1", "text": "make" }`: types the line (at most 64 KiB) and a newline into the session of a `terminal` node, once a node first shows it if none has yet. A control step |
| `clearTerminal` | `{ "clearTerminal": "t1" }`: clears a terminal session's scrollback and asks its program to redraw. A control step |
| `closeTerminal` | `{ "closeTerminal": "t1" }`: ends a terminal session's program and forgets the session. A control step |
| `emit` | `{ "emit": "saved", "data": {...} }`: an event for every connected peer |
| `send` | `{ "send": "host", "data": {...} }`: a message on a declared channel |
| `connect` | `{ "connect": "host" }`: connect a declared channel now |
| `ask` | `{ "ask": "{{state.draft}}", "into": "state.asked" }`: asks the agents in plain words, with `options` (an object) passed on to them, and `picks` (at most one a drawing); replies run `ask:reply`, with `drawn` if a drawing went, never as the person's decision (Asking the agents). A control step |
| `cancelAsk` | `{ "cancelAsk": "{{state.asked}}" }`: stops requests of `ask` still in progress (an id or a list): they become `cancelled`, the agents are told, and their later replies are dropped. A control step |
| `attach` | `{ "attach": { "accept": ["audio/*"] }, "into": "state.files" }`: the person's files as attachments (Assets). A control step |
| `pick` | `{ "pick": "node", "hint": "Point at what to change", "into": "state.pointed" }`: after the person's own press, they point at an element (at several with `"many": true`, Shift adding each, `result` then a list), or draw on the window with `"sketch"`; the engine keeps its record (where it is written, never its data; a drawing's marks, places and parts, its ink kept apart) and runs `onDone` with `result`, or `onCancel` (Pointing at a node). A control step |
| `unpick` | `{ "unpick": "{{state.pointed.id}}" }`: forgets pick records (an id or a list); an unknown id is ignored. A control step |
| `listen` | `{ "listen": "toggle", "into": "state.draft" }`: turns the microphone on, from the person's own press only, and writes what they say into a state path as they speak, where the caret of the `editor` bound to it is; `language` (a tag) is the screen's locale without it. `stop` keeps the words, `cancel` puts the text back; `onDone` gets `result`, the words, `onError` gets `error`, `{code, message}`, and `onCancel` runs when the person gave up (Speaking into a field). A control step |
<!-- end generated -->

### Control steps and paths

**Control steps** (`call`, `send`, `connect`, `patch`, `ask` and `cancelAsk`, and the review and history steps) can
be written in the screen file, but no revision may add or change them: an agent can rearrange how the app uses the
outside world and its own history, never widen it, nor ask the agents in the person's name. Nor may a revision move
one to another trigger (a button's `onClick`, an `every` timer, `keys`, `watch`, `onLoad`), or add a `run` or a
handler that names an action with control steps, a native action, or a computed action name. A service step
(`invoke`, `request`, `subscribe`) that writes or runs is reviewed when a revision adds it, copies it or changes its
`with`.

Only paths under `state` can be changed. A step can't write inside a value that is neither an object nor a list, nor
more than 10,000 positions past a list's end (the positions between are filled with `null`). After an event's steps
finish, the UI is updated once. Panels are reused where
the structure didn't change, so focus, typing, scrolling and drags in progress are kept. Errors in actions are
reported (on stderr and to the peers) and never crash the app.

## Morph: changes that move by themselves

Every change to a running app animates by itself, with nothing written for it. When a revision lands (an agent's, a
peer's, a proposal accepted, the person's own edit, an undo, a restore, a preview shown or hidden):

- a part that moved glides to its new place, and resizes there; one that changed container flies above the rest;
- a new part grows in, and a removed part dissolves;
- a changed text cross-fades, and changed colours, radii and border widths blend.

A theme or a language switch cross-fades the whole window, and so does a change that replaces the root or that more
than 1,500 parts take part in.
The app's own changes (its state steps, `navigate`) don't animate unless a part asks for them with `"morph": "all"`:
typing in a filter shouldn't make a list fly.

Morph is a picture only. Layout, clicks, focus, the scenarios' expectations and every check see the final place at
once: a part answers a click where it is going, not where it is drawn. When a morph settles, the window is drawn pixel
for pixel as it would be without Morph. Pictures made for agents and tools (`render_screen`, `get_evidence`, a
command's pictures, the `affrescoui` tool's frames) always show the settled app, never a morph in flight; a node's
own `transition` is drawn there as far as it has gone.

**The `morph` key** (any node; its children inherit it, and the nearest one wins):

| Value | Means |
|---|---|
| `true` | The default: changes to the document and to the appearance animate |
| `"all"` | The app's own changes (state, navigation) animate too |
| `false` | The part never animates by itself: it moves with its parent |
| `{ "on": "all", "ms": 300, "easing": "out" }` | The same, with its own timing: `on` is one of the three above, `ms` is 0 to 2,000, `easing` is `settle`, `out`, `inOut` or `linear` |

A board whose cards should also settle when the person drags one to another column says so once, on the cards'
container:

```json
{ "type": "stack", "id": "cards", "scroll": "vertical", "morph": "all", "children": [
	{ "id": "card", "repeat": { "for": "card", "in": "state.cards" }, "height": 82 }
] }
```

```clojure
(stack#cards :scroll vertical :morph "all"
  ~(repeat [card state.cards] (card-view card)))
```

Here each card is found again by its item's identity: its `id`, or without one its `ref`. Items named by something
else need the repeat's `key` (`"key": "{{card.name}}"`, `:key card.name`), or their rows are matched by place and fade
where they stand instead of flying to their new column.

**Timing.** A change takes the token `kit.morphMs` (260 ms; a theme or a document can change it), or a part's own
`morph.ms`. Parts that move use `settle`, an ease-out that overshoots by about 4% and settles; fades and colours use
`out`. A node's explicit `transition` keeps its own timing: Morph leaves those colours to it.

**How parts are matched.** Morph follows each part from before a change to after it by a key the engine works out,
the first that applies:

1. the node's own id, written by the author, outside any repeat or component;
2. in a repeat with a `key`, the template and the row's key;
3. in a repeat without one, whose items are objects with an `id` (or without one, a `ref`), the template and that
   identity;
4. inside a row or a component, the row's or the component's key and the place inside it;
5. else its parent's key, its type and its place among its siblings of that type that have no key of their own.

So a repeat whose items carry an `id` or a `ref` needs nothing more: a card keeps its key when it moves to another
column, because every column repeats the same template, and it flies there. A key found twice in one picture is not
matched: those parts don't animate on their own (they still ride a parent that moves). Morph never guesses between two.

**What turns it off:**
- the system's reduced-motion setting (macOS, Windows and the web: [ACCESSIBILITY.md](ACCESSIBILITY.md));
- `"morph": false` on a part;
- `AFFRESCOUI_MORPH=0` for a whole process (`1` turns it on even where it would be off);
- hidden and headless windows, and scenarios, unless a scenario says `"morph": true` ([Scenarios](#scenarios)).

The text field or editor that has the focus never morphs: its text is what the person is typing. A revision can't
turn off its own animation: whether a part may animate is read before the change.

## Forms: one app, many shapes of itself

Narrow an app's window and it needn't squash: it can change into another form of itself, one written for that size. A
mini player is a form of a music app, a single column of cards a form of a board. A form is another root over the same
app: the same `state`, `computed`, `actions`, `components`, `styles`, `keys`, `overlays` and `screens`. It is a view,
never a copy: nothing is copied into it and nothing it does is its own, so a song played in the mini player plays on
in the full window.

```json
"forms": {
	"mini": {
		"when": "{{window.width <= 380}}",
		"note": "Cover, title and play",
		"node": { "id": "miniRoot", "color": "@background", "children": [
			{ "type": "image", "id": "cover", "file": "{{computed.track.cover}}", "x": 12, "y": 12, "width": 64, "height": 64 },
			{ "type": "label", "id": "title", "text": "{{computed.track.title}}", "x": 88, "y": 12 },
			{ "type": "button", "id": "play", "icon": "play", "onClick": "togglePlay", "anchors": { "right": 12, "top": 12 } }
		] }
	},
	"compact": { "when": "{{window.width <= 700}}", "node": { "id": "compactRoot", "children": [] } }
}
```

```clojure
(defform mini "Cover, title and play"
  :when (<= window.width 380)
  (node#miniRoot :color @background
    (image#cover :file ~computed.track.cover :x 12 :y 12 :width 64 :height 64)
    (label#title :text ~computed.track.title :x 88 :y 12)
    (button#play :icon "play" :onClick togglePlay :anchors {:right 12 :top 12})))
```

| Key | Means |
|---|---|
| `when` | A binding: the form is shown while it holds. Without one, the form is shown only when it is chosen (by the person, or by the `form` step) |
| `node` | The form's root, under the same rules as `root`: a `panel` filling the window |
| `note` | What the form is for: shown under its name where the person chooses a form |

**Which form is shown.** The first form whose `when` holds is shown, in the order they are written; when none holds,
`root`, which is the form called `full`. The `when`s are read again after an update that changed what they read
(`window.width` as the window is resized, a place of the state) or the document. A document without `forms` costs
nothing, and its `form` reads `"full"`. So the narrowest form goes first. A form
the person chose wins over every `when` until they choose Auto again. The `form` variable names the form shown
(`"full"` for the root), for a binding that should know: `{{form == 'mini'}}`. `window.width` and `window.height` are
the window's size in units.

**The `form` step.** `{ "form": "mini" }` shows a form whatever the size, and `{ "form": "auto" }` goes back to choosing
by size, so a mini player's own button can expand it (`{ "form": "full" }`). Any handler may run it: it changes what is
shown, never the document or its data. A name that is no form, `full` or `auto` is an error that names the step.

**Ids follow a part across forms.** Each form has its own ids: the same id may be written once in `root` and once in
each form, and the checker asks ids to be unique within one form only. The same id means the same part: when the form
changes, the state stays as it was, open overlays stay open, the focus goes to the node with the id the focused one had (else to none), and
each form keeps its own scroll positions, by id. With [Morph](#morph-changes-that-move-by-themselves) the switch always
animates, like a lens: `cover` in `full` flies to `cover` in `mini` and resizes there, and parts with no partner grow
in or dissolve. With reduced motion, the new form shows at once.

**The document stays as written.** A form is shown in place of `root` in what the window builds, while the
document, its history, its diffs and what agents read keep `root` and `forms` as written. A form widens nothing: no
capability, permission or channel is a form's own, and its node is checked like `root`.

**Names.** A form's name is a letter or `_`, then letters, digits, `_` and `-` (`mini-player`), of at most 64 bytes, and a
screen has at most 16 forms. `full` and `auto` are reserved, and the checker says so where one is used: `"full" is
reserved: "full" is the root, "auto" unpins a form`. A form holds only `node`, `when` and `note`. `tile` is an ordinary form with one more meaning: what the Launcher shows of an app that is open (below);
it is never shown by size unless its `when` says so.

**The person chooses.** The Toolbox's Forms tool (F) is shown when the app has forms. It opens a chooser: *Auto* (by
size, the default), each form by name with its `note` under it, and *Full*. A form whose `when` only compares the
window's width or height with whole numbers, joined by `&&`, is named with the sizes it is shown at, those of the
forms before it taken off ("compact · ≤ 640 wide"); once a `when` asks anything else, the forms after it are named
without. As the keys move through the options the window shows each one, a look that changes nothing: Enter keeps it,
Escape puts back the form that was showing. While a form is kept, the corner mark names it. The choice is the
person's, kept per app
beside its lenses (`forms.json`), never in the document or its history, and it comes back when the app opens; *Auto*
removes it. No peer, agent or document reads or makes it, and the pictures drawn for them show the form the window's
size picks. The keys are in [ACCESSIBILITY.md](ACCESSIBILITY.md#an-app-in-another-form).

**Tiles.** The Launcher shows an open app as a live picture of its `tile` form, drawn by the host at most twice a
second and only when the app changed. An app with no `tile` form gets one worked out from its
[shapes](#shapes-what-a-collection-holds): a small card with its icon and title and, when a collection has a current
item, that item's title and progress. The Launcher receives a picture, never the app's state or tree.

**Revisions and agents.** A revision adds, changes and removes forms like any section (`/forms/mini`,
`/forms/mini/node/...`), reviewed like any other: an agent asked for "a mini player" proposes a `forms` entry that
reuses the full form's ids for the same parts. A revision that removes the form shown by choice gives the choice back
to the size. Agents' outlines list the forms (name, `when`, and the one the window shows), and `render_screen` lays the
app out at a `width`, which picks the form a window that wide shows ([modules/shared/mcp](modules/shared/mcp/README.md)). An app without
`forms` is drawn and runs exactly as before: nothing of them is evaluated.

## Shapes: what a collection holds

A **collection** is a list of items an app draws: the items of every repeat whose items are objects (or numbers), and
the `items` of every `list`, `table` and `tree`. Its **shape** says what those items hold. Nobody writes it: the engine
works it out from the app as it runs, the same way for a document and a program, and only when something asks
(a lens, `affrescoui shapes`), never while the screen updates.

- **Kind.** `records` for objects; `series` for numbers, or for objects that are one number by a date or an index
  (`{day, kwh}`); `tree` for items with `children`, a `tree` node's items and `pathTree`'s.
- **Types.** Each field's type comes from the strongest evidence there is: the data model's declared type, then the
  state's `stateTypes`, then the values of up to 200 items. A text is narrowed to an image (an `asset:` name, a data
  image or a path with an image's extension), a date, a date and time, or an enum: few values, repeated (at least 4
  texts, each twice on average, at most 12 different).
- **Roles.** What a field means: the title, the date, the status. A field plays a role when its type is one the role
  takes and its name suggests it: the name is one of the role's words, whole or with a word that only says how it's
  stored after it (`due`, `dueDate`, `coverUrl`), or ends with one (`lastPlayed`). The type comes first, so an integer
  named `at` is no date and an `icon` that isn't a picture is no image. Each role goes to one field, and each field
  plays one role: a declared type first, then the name that says it more plainly, then the earlier field.

| Role | Its types | Its words |
|---|---|---|
| `title` | text | title, name, label, subject, summary |
| `description` | text | description, body, notes, details |
| `date` | date, date and time | due, date, when, day, deadline, at, played, release |
| `start` | date, date and time | start, from, begin |
| `end` | date, date and time | end, to, until, target |
| `status` | enum | status, state, stage, column, lane, health, presence |
| `priority` | enum, integer | priority, severity, urgency |
| `person` | text, enum, reference | who, assignee, owner, author, lead, person, user, friend |
| `place` | text, enum | place, location, city, country, room, address |
| `image` | image | image, cover, art, avatar, thumbnail, picture, icon |
| `amount` | number, integer | amount, price, total, points, cost, kwh, hours |
| `progress` | number, integer | progress, completion |
| `tags` | list | tags, labels, genres, categories |
| `reference` | reference | any name |

The words are few on purpose: a role left empty costs a lens less than a wrong one. An application adds its own
roles with `Shapes::registerRole` (`Runtime::shapes()`), each a test of a field's name and type.

- **Groups.** A repeat inside another repeat is one collection, grouped by the outer one, when a field of its items
  names the outer row: equals it, or its `id`, `key`, `name` or `value`, or its index. A board's cards are grouped by
  their column, and the group's labels are the columns' own, in their order. Groups go one level deep. A lens shows
  the outer collection, never the inner repeat alone: one lens there would write for one row's items only.
- **Records.** Items are identified by `id`, else `ref`, else the repeat's key. When every item sampled is a record of
  one data collection (one record holds its id, and every field they share is equal), the collection is *records of*
  it, and its items carry the record's other fields too. It is found by id, never by a search through the data.
- **From what the rows draw.** A repeat of records with no title and no image field, whose node writes no `shape`,
  takes them from its row: the first text that changes with the row is the title, the first picture (a file or a
  named image) the image. The chooser says "as the app shows it" for them, and a lens writes neither.
- **Written out one by one.** Three or more siblings that use one component, or that are of one type with the same
  keys and children, are a collection when the person sees them: its items are the uses' `with` values, or the texts
  and the picture each draws, identified by the node's id (else its place), and read-only. Siblings that hold one
  field in all, that show only what every one shows alike, or that are the app's commands are not. A lens takes the
  place of the first, and the others build nothing.
- **The app's commands.** A list whose every item is a separator (`"separator": true`), an item of a menu or a bar
  (it runs an action, `run`, or opens a `submenu`), a command of the `commands` variable or a key of the
  `keybindings` variable, or holds them (a menu of a bar, whose `items` are such; a match of a palette, whose `item`
  is one), or an entry that does nothing of its own (a title and only an entry's fields: a disabled entry, a dialog's
  button that only closes it), with one item that acts, is no collection, and neither are the lists built in its rows:
  a menu, a toolbar, a dialog's buttons or a palette is the app's commands, not data to see as a table. A `shape`
  object on it makes it one.

A collection's address is the JSON pointer of its outermost node in the document as it renders; for a program, the
built document, and `affrescoui shapes` also names the definition and line that write it. `affrescoui shapes <document
| app>` prints every collection, `--json` the same as data for an agent:

```
$ affrescoui shapes examples/flow/json
/root/children/2/children/0/children/3/children/0  12 records  records of issues  by ref
  roles: amount=points date=due description=notes person=who priority=priority start=start tags=labels title=title
  group: c (Backlog, In progress, In review, Done)
  fields: c:integer at:integer ref:text priority:integer due:date points:number start:date tag:enum title:text ...
```

Shapes describe; they never decide. Nothing drawn depends on one, the checker reads none, and no rule, policy or
merge is decided by what the engine guessed.

**The `shape` key.** Where the engine's guess is wrong, or a role is built in the views instead of held by the items,
one key on the collection corrects it. Each role names a field of the item, or an expression over it as `it`;
`false` keeps the collection out of lenses. A game library whose covers are built from each game's id says where
they are:

```json
{ "type": "row", "id": "all-grid", "wrap": true,
  "shape": { "image": "{{'../assets/art/' + (it.art ?? it.id) + '/cover.svg'}}" },
  "children": [ { "repeat": { "for": "g", "in": "{{computed.allGames}}", "key": "{{g.id}}" }, "use": "capsule",
                   "with": { "game": "{{g}}" } } ] }
```

```clojure
(row#all-grid :wrap true
  :shape {:image ~(str "../assets/art/" (or-else it.art it.id) "/cover.svg")}
  ~(repeat [g computed.allGames :key g.id] `(node :use capsule :with {:game ~g})))
```

It goes on a repeat's node, on the node a repeat fills, or on a `list`, `table` or `tree`; the checker reports it
anywhere else, and an unknown role. It is a description only: nothing drawn changes, and a revision that adds it is
an ordinary change. A role an expression works out is worked out for each item a lens draws, within the screen's work
budget, and the chooser shows it as "as the app says"; a lens writes only a role held in a field.

### `filter`: only the items that match

`filter` on a repeat, or on a `list`, `table` or `tree` (or the node a repeat fills), is a text, usually bound to an
input: when it isn't empty, only the items whose title, description or tags (the roles of their shape) contain it,
ignoring case, are shown.

```json
{ "type": "column", "id": "board", "children": [
	{ "type": "textarea", "id": "search", "bind": "state.search" },
	{ "id": "card", "repeat": { "for": "card", "in": "state.cards" }, "filter": "{{state.search}}", "text": "{{card.title}}" }
] }
```

## Lenses: any list, seen another way

A lens shows a collection of any app another way, for the person looking at it: as a table, a board, a calendar or a
gallery. Nobody writes it into the app. The document, its history, its diff and what agents read stay as written; the
lens is the person's own view of it.

**Choosing one.** The person rests the pointer on a list and presses Mod+Shift+L, which works always: over the list
under the pointer, else the one holding the focus (or, from the Toolbox, chooses Lens, Mod+T then Mod+L, and points at
the list). A bare L is never the chooser's: it stays the app's or the text's. Mod+Shift+L is left to the app only when
the document binds that chord itself. The list is outlined, and a strip beside it offers *Original* and the lenses its
shape fits. A second row holds a chip per role those lenses use, "Date: due", whose click (or Space) moves to the next
field that can play it. Enter or a click chooses, Escape closes; the keys are in
[ACCESSIBILITY.md](ACCESSIBILITY.md#seeing-a-list-another-way). After the pointer rests on a list for 600 ms, a small
mark at its corner says a lens is there to choose; it takes only a press on itself, and a scroll, a resize or a key
hides it.

Only a list the person sees is offered: one of its rows is the part pointed at or holds it, or the part pointed at is
a `list`, `table` or `tree`, a lens, or the panel the rows are built in. It holds two items or more, one of them shown.
A hidden repeat, a list drawn into an image and the parts around a list (a window's root, a split, a sidebar) offer
nothing: the Toolbox's Lens says "No list here", and the chooser doesn't open with nothing to choose but *Original*.
The strip says how many items there are and what they were read from ("12 items, from the tasks records."). For a
gallery, and a board's cards, the picture chip also offers "the app's own row": each row as the app draws it.

| Lens | Offered when the collection has | Shows | Edits |
|---|---|---|---|
| Table | records | a column per role, then the other plain fields; a header click sorts by the items' own values; a Columns chip hides and shows columns | a field of the selected row, typed below the table: a number for a number, yes or no for a yes-or-no, nothing for an empty field |
| Board | a status, priority or tags role, or a group | a column per value, each card with its title, person and date | a card dragged to another column |
| Calendar | a date or start role | a month from the locale's first day; each item on its day, three a day then "+N more"; Previous, Today, Next; the items with no date under the month | an item dragged to another day, keeping its time |
| Gallery | an image role (found, or named by `shape`) | each item's picture with its title, or its title's first letter | none |

Above its items, every lens has a filter field, which keeps the items with a field holding the text (ignoring
case) and says "2 of 12" while it hides some, and a chip that sorts them by any field, an arrow beside it turning the
order (a table sorts by its column headers). The filter, the sort, a table's hidden columns and a calendar's month
are the lens's own view state, `state.lensTable` and the like: one each for the lens kinds a screen shows. In a room
written under 120 pixels high (the node that holds the list says so in its `height`: a strip of tabs or tiles), a
lens leaves the header out and filters nothing, so that its items keep the room.

*Original* takes the lens away. A board, a calendar or a gallery draws at most 2,000 items and says how many more there
are; a table, 100,000 rows.

**In place.** The lens takes the collection's place: the same id, the same room in its parent, and nothing around it
moves. With Morph on, each item with an identity flies from where the app drew it to where the lens draws it, and
back on *Original*; an item with no identity cross-fades. Only a lens switch matches items this way: every other change
morphs as before. The pointer over a lensed list opens the chooser again, on the collection as written.

**Writing through a lens.** A lens changes one field of one item, through the app's own rules, and nothing else:

- **A stored record** (the shape's *records of*): the ordinary `update` of that one field, by the person, under every
  check and data rule of its model. What the app would refuse, the lens can't write.
- **An item of a state list** that has an identity: a `set` of that field where the item lies.
- **Anything else is read-only.** A value the app computes, a list written out one by one, the items a `list`,
  `table` or `tree` holds in its own `items`, an item with no identity, a system field or a value of the wrong type is
  refused, and the reason goes where the screen's errors go. A table says so under the selected row, and offers no
  field to type in.

A card dragged to another column writes the group's field: the column's label, or its position, as that field holds
it. An item dragged to another day keeps its time of day.

**Kept for the person.** The choice is the person's, kept per app beside the app's data (`lenses.json`, in the folder
the app's data and its grants are bound to, for a screen file opened alone too), never in the
document or its history, and it comes back when the app opens. No protocol message, MCP tool or document step opens the
chooser or chooses a lens: only the person's own keys and clicks do.

**What agents read.** The app as written: `get_screen`, `get_source`, the history, diffs and the pictures agents ask
for show no lens. getDocument's `collections` lists each collection's address, count, kind, fields, roles and group,
`"written": true` for a list written out one by one, and adds the lens the person sees it through, so an agent's outline notes `· seen as Calendar by due` and knows why the
person speaks of days ([modules/shared/mcp](modules/shared/mcp/README.md)). `lensItems`, `lensSet` and the marks `lensOf` and `lensItem`
belong to the lenses: the checker refuses them in a document, a feature or a revision, in either notation, and in
what a program builds.

**Writing a lens.** A lens is a kit component named `lens.<name>` in `modules/ui/themes/lenses/`, drawn with the ordinary
node types and the kit's tokens, so it follows each app's theme. Every lens takes the same parameters: `items` (the
records, each with its `__identity`), `map` (role to field), `group` (`{field, labels, values}` or null), `onSet` (the
one action it may run, with `{item, field, value}`, declared in `runsActions`), `name` (where it keeps its own view
state) and `labels` (its texts). It changes a record only through `onSet`, and repeats each record's node with
`__identity` as its key, so a switch can follow it. The contract in full is in `modules/ui/themes/README.md`, "Lenses".

## Portals: any part, in a window of its own

The person can cut any part of a running app out into a small window of its own, a portal, that floats above the
desktop and stays live: a music app's transport as a mini player, one card of a board, the lights of one room. Nobody
writes it into the app. A portal is a second root of the same app, built from the part's own node with the part's own
scope: the same state, the same handlers, the same rules. It is the person's view, never a copy, a picture or a
revision: Pause pressed in a portal pauses the song in the app, and a card moved in the app moves in its portal.

**Cutting a part out.** Cut out is Sculpt's (Mod+T, then Mod+S): the button "Cut out" on the halo's bar, or
Mod+Enter, opens the portal of the haloed part over it, at its place and its size, and a part dragged past the
window's edge in Sculpt opens there instead. The part a portal takes is, inside a repeat, the row the repeat makes,
when its node has an `id` and its item an `id` or a `ref`; else the nearest part with an `id` outside every repeat.
The bar offers Cut out only on a part that can be cut out, and only in a host with portals. Dragging a part with Alt held, in Use, does the same, and the portal follows the
pointer until it is let go. Alt-drag applies only where the press is not the app's: no part from the pointer up to
the one cut out has a press, click or drag handler or is a control (a button, a slider, a text field), so it never
takes a gesture from the app. A part has one portal: cutting it out again brings that one forward.

**The frame.** A portal has no title bar of the system's. While the pointer rests on it, while it has the focus or while
it is dragged, a bar of 22 units shows at its top: the app's and the part's names, "Keep on top", "Open the app" and
Close. Dragging the bar moves the portal. "Keep on top" says whether it floats above other windows, which it does by
default. Mod+W closes the portal and Mod+Shift+O opens the app. The bar is drawn by the window, outside the app's tree,
like the Toolbox: no document can draw, hide or imitate it. A portal never takes the focus when it opens. On macOS a
floating portal shows on every desktop (Space), never over another app's full-screen window. On Wayland a window has no
place on the screen and can't float above the others, so there a portal is a plain window.

**The app keeps running.** Closing the app's window while it has portals hides it: the app runs on, its timers and its
sound too. "Open the app", in a portal's frame, shows the window again, as the Dock's icon and the Launcher do. The
app ends when its last portal closes while its window is hidden, or when the person quits it. Every app the host opens
offers Cut out; the Launcher's own screen and the web build have no portals.

**A row follows its record.** A portal of a row keeps its item's identity, the item's `id`, else its `ref`, as Morph
matches items. When the list changes, a card moved to another column, the portal finds its row again by that identity. A
row whose items have neither is not a part of its own: Cut out takes the named part around the list, and a `portal` step
that names such a row is refused ("this list's items have no identity"). When the part is gone (a revision removed it,
or its record left the list), the portal shows its last picture dimmed, with "This part is no longer in the app" (the
app's string `portal.gone`, when it has one) and Close. An undo that brings the part back brings the portal back to
life.

**Its own window.** Each portal has its own focus, hover, Tab order, capture and overlays. A key pressed in a portal
goes to its focused part, then to the `keys` of that part's ancestors up to the portal's root, then to the document's
`keys`. The part lays out to the portal's size as it would to its parent's. `window.*` still means the app's own window,
so a form chosen by size never changes because a portal is narrow.

**Kept for the person.** Portals are the person's, kept per app beside its lenses and its form (`portals.json`: each
part's address and item, the portal's place and size, and whether it is kept on top), never in the document or its
history. They come back where they were when the app opens, in the form it then shows; one whose part is gone is not
opened again. An app has at most 8 portals and a process 24. A portal is at least 48 by 32 units, and at most 80% of
the room on the display (where the system can't tell, no larger than the app's own window).

**The `portal` step: a pop-out button.** An app can offer its own pop-out, in one line:

```json
{ "id": "popOut", "text": "Pop out", "onClick": [{ "portal": "#player" }] }
```

`{ "portal": { "of": "#card", "item": "{{card.id}}" } }` opens a row's part, the row of that item, and `{ "portal":
"close", "of": "#player" }` closes the portal of a part. The address is a part's `#id` or the program address of the
definition that builds it (`/program/<file>/<name>`), at most 256 bytes, and the item an `id` or `ref`, a text of at
most 128 bytes or a number. It is a control step: it runs only from the person's own click or key, never from `onLoad`,
a timer, a message or a revision's code, like `openWindow`, since it opens a window over the desktop. It changes no
document and no data: it asks the host, which opens the portal under the same limits as Cut out, over the part when it
is shown, else at the window's corner; a part's portal already open comes forward. A host without portals does nothing
and says so in its log. The checker refuses a literal address that names no part of the screen.

**What agents read.** The app as written. The document, its outline, history and diffs, and the pictures agents ask
for show no portal, and nothing an agent reads says one is open. No protocol message, MCP tool or document step opens
one, except an app's own `portal` step from the person's press. Asked to keep a part at hand ("put the player on my
desktop"), an agent says to use Cut out, or proposes a pop-out button with a `portal` step
([modules/shared/mcp](modules/shared/mcp/README.md)). An app without portals is drawn and runs exactly as before: nothing of them runs.

## Devices: the same app on a phone

The person can open a running app on their phone or tablet: "Open on another device" (Mod+Shift+Y) shows a code, and the
phone's camera opens it in the browser, with nothing to install. Another computer opens its link, in a browser or with
the Launcher's "Join a running app". Both are then in use at once: a card moved on the
phone moves on the desktop. An app needs no change to open there, but one laid out only for a wide window is squeezed
until it has a [form](#forms-one-app-many-shapes-of-itself) for a phone. It works between devices on the same local
network, while the app is open on the desktop; [SECURITY.md](SECURITY.md#your-other-devices) says what the network and
the phone can do.

**The desktop is the home.** It keeps the only history, records and services. The phone runs the same engine on the
app's document, so it draws the app itself, and its own size picks its [form](#forms-one-app-many-shapes-of-itself).

**What is shared.** The records of the app's [models](#data-models-and-records) and the state places in `persist` are
the same on every device. Every other state place is each device's own (what is selected, an open menu, a text being
typed), so opening a menu on the phone opens none on the desktop. A device starts from what the home shows. `devices`
changes the rule for the places it names:

```json
"persist": ["state.theme", "state.view", "state.board"],
"devices": { "own": ["state.view"], "shared": ["state.filter"] }
```

| Key of `devices` | Means |
|---|---|
| `own` | State places that `persist` would share and each device keeps for itself |
| `shared` | State places every device shares though they aren't persisted |
| `numbered` | Models whose records the app numbers by their ids, as in `FLO-21`: see below |

A place can't be in both, nor in `own` while it is inside a shared one: list the parts that are shared instead. Like
`persist`, `devices` is the app's own: no revision changes it. The person's own key bindings (`keyBindings`) stay on
each device, whatever `persist` says, and naming them in `shared` is an error.

**What a device gets and writes.** `permissions.data` rules for the author `device` say what it may read and write
([VERSION_CONTROL.md](VERSION_CONTROL.md#devices)); without one, that is the whole state as it was when the device first
came, the records, and from then on only what is shared.

**What a device wrote is content, never a name.** The desktop remembers which parts of the state and the records a
device wrote, and follows them: through a variable, a loop, a copy in another place, a value worked out from one, a
program's function, a restart. Such a value is shown, stored, copied and sent as any other. It never says what runs or
what is reached, whoever acts: the person's press, a key, a timer, `onLoad`. A step refuses it, with the error
`notAllowed`, where it gives:

- the name of an action, a command or a function to run, or the argument of a review or run-control step;
- what a service, a connection or a request names: its path, folder, address, origin, program, arguments, method, table
  or channel. In a service's `with` everything counts as a name but what it writes or looks for: a file's text, a
  request's body, a message, the text or pattern searched;
- what a host's own function (`call`) is given, a change of the app (`patch`), text run as a program or typed into a
  terminal, the file of an `importCsv`, the key of a `press` or the command of an `edit`;
- the place `listen` writes to, or its language, and the name a `propose` step proposes in (`as`).

The desktop's own value written over it, by a step or by typing, ends that; an undo doesn't. A member's key is a word
too: a member a device added, or that the app makes at a key a device wrote (`state.boxes[state.word]`), is a device's
with its key, and stays so when the app writes there by such a key again. In a program, all the keys of a map that holds
something of a device's count as a device's. So does all of a record with such a field, once a migration changed its
collection. What an event carries of a row (`event.data`, `event.id`) is whose the row's is.

A change of the app that a device proposed is different: accepting it is the person's decision, so from then on what it
says is the app's own, its actions and first values as well. What the state and the records held stays whose it was.

What a device wrote may still *choose* among what the app wrote: an `if` step or a program's `if`, a condition
(`c ? a : b`), a key (`state.feeds[state.wanted]`), what comes before the last of `&&`, `||` and `??`. And these steps
take it, because the person sees it first or nothing is reached: `openUrl` (its question shows the address), the name a
file dialog suggests (`saveFile`, `openFile`, `export`), `propose`, `ask`, `copy`, `emit`, `respond`, the ids and filters
of the app's own records, and where the app itself goes (a screen, a form, a window, the focus). What a service, a dialog, a
file or the clipboard answers is not a device's. Two things count for more than they are: a JSON expression that works
something out from a device's value is a device's whole, and so is a text the person types into one, until the field is
emptied.

**Two changes at once.** A device sends what it changed with what it had last heard from the home. When the place
changed in between, the home's value stands, the device takes it and says so: nothing is merged by guesswork. Undo
(`undoData`) takes back what was done on the device where it is pressed, and leaves alone what another device changed
since. What a device did to the records can be taken back at the desktop too: the panel "Open on another device" has "Undo
what a device did last", and an app can offer it with `{ "undoData": "devices" }`. Each takes back the latest change a
device sent, unless one of its records was changed since.

A new record normally gets an id no other device gives. An app that numbers its records itself gives two devices the same
number when both make one at the same moment. With `"numbered": ["issues"]` those are two records: the later one takes
the next free number, in its `id`, in every field that held it and in the references to it, and its device says which. Count from the newest
records too (a query sorted by `created`), not only from a state place, so the number after is free as well:
`{{max(concat([state.nextRef], map(data.newest, number(slice(it.id, 4)) + 1)))}}`.

**What follows at the desktop.** A device's write can start a `watch` there. Those steps, and what they start in turn,
have the authority an agent's code has: they set state and write records, and no service, connection or review step
runs from them (the refusal is in the app's log). To have the desktop fetch something for a phone, let the phone ask
through a shared place and the app's own timer answer: an `every` that reads the place and calls the service is the
app's own step. Have the value pick among what the app knows, as here: used as a path, an address or a command it is refused:

```json
"every": { "ms": 2000, "do": [
	{ "if": "{{state.feeds[state.wanted] != null}}", "then": [
		{ "invoke": "news.read", "with": { "feed": "{{state.feeds[state.wanted].id}}" }, "into": "state.articles" },
		{ "set": "state.wanted", "to": "" }
	] }
] }
```

**Going on at another device.** The person can take what they are in the middle of with them. From the desktop,
"Continue there" hands a device the state places each device keeps for itself, the field with the focus with the text in
it, and how far the lists are scrolled. From a device the same is an offer, which the desktop takes only when the person
there says yes; what it then writes is a device's, as above. A field and a list are found by their `id`, and in a row by
its item's `id` or `ref`: one without them is left where it is. What stays behind: what is shared already, the key
bindings, what `permissions.data` hides from `device`, and the text of a `secret` input, with every place it is bound to
or was copied to. A place that isn't in the app any more, or a value that doesn't fit, is left out, and the rest goes on.

**One part on a device.** A device can show a part of the app alone, live, filling its screen (the player on the phone, the
score on the desktop), with a way back to the whole app. The part is any node with an `id`, laid out in the whole window
whatever its size and place in the app, so give it a layout that stretches. If the form the device shows doesn't have it, the
first form that does is shown. When the part goes (its item is deleted, its `when` fails), the whole app is back and the
person is told.

**A sound is heard once.** What the app plays by itself, from a timer, `onLoad` or a `watch` on what is shared, plays on the
desktop only. What a press plays is heard where the person pressed. So start music from a `watch` on a shared place, and a
click's sound in its handler.

**What a device can't do.** It uses the app as the person does. It may ask the assistant for a change, and a change of
the app itself arrives at the home as a proposal by the author `device`, waiting for review in every mode
([VERSION_CONTROL.md](VERSION_CONTROL.md#devices)). Services, files and other windows stay on the desktop. A device
shows the pictures and sounds the document names, and those the app itself put in the state or the records; a name a
device wrote opens no file. One value of the state it sends is at most 4 MiB as JSON: a larger one is
taken back, and the person told.

**Writing for a phone.** Three variables say where the app is shown:

| Variable | Holds | Use it for |
|---|---|---|
| `window.device` | `"desktop"`, `"tablet"` or `"phone"` | A form's `when`, so a phone held sideways, wider than the form's limit, still shows it |
| `window.pointer` | `"mouse"` or `"touch"`, what the person used last | Larger targets, where a mouse should keep small ones |
| `window.safeArea` | `{top, right, bottom, left}` in units: a notch, a home bar, the on-screen keyboard while it shows; zeros on a desktop | The padding of what touches the window's edges |

```json
"computed": { "safe": "{{ window.safeArea ?? { top: 0, right: 0, bottom: 0, left: 0 } }}" },
"forms": {
	"phone": {
		"when": "{{window.width <= 640 || window.device == 'phone'}}",
		"node": { "id": "phoneRoot", "children": [
			{ "id": "bar", "anchors": { "left": 0, "right": 0, "bottom": 0 }, "height": "{{56 + computed.safe.bottom}}" }
		] }
	}
}
```

What makes such a form work under a thumb: one thing at a time, targets at least 44 units high, the main actions at
the bottom, text fields at the top (clear of the keyboard), and a button for whatever a drag, a hover or a right click
does. A narrow desktop window shows the same form, so it can be written and tested without a phone. `examples/flow` has
one: `lisp/compact.lisp` and `json/compact.json`.

## Backdrop, elevation and momentum

Three styling properties make an app feel layered and physical, and each is a plain value of the document, like a
colour: written by the app's author, asked of an agent ("make the sidebar translucent", "give the cards a shadow",
"make the cards feel heavier when dragged") or chosen by hand with the Toolbox's Style, and reviewed, undone and read
by agents as any other change. Nothing of this runs in an app that uses none of them.

**`backdrop` on any node:** what is drawn behind the part, blurred and saturated, then covered by the part's own
`color`. The colour's alpha is how much shows through, so a translucent part pairs a backdrop with a colour such as
`#ffffffcc`; an opaque colour hides it. `null` takes it away.

```json
{ "id": "sidebar", "color": "#ffffffb3", "backdrop": { "blur": 20 }, "children": [ ... ] }
{ "id": "filterMenu", "color": "@kit.surface", "backdrop": { "blur": 36, "saturation": 1.4 }, "radius": 8 }
```

| Key | Range | Means |
|---|---|---|
| `blur` | 0 to 48 units | How much what is behind blurs |
| `saturation` | 0 to 2 | The saturation of what is behind; 1 keeps it, 0 is grey |

**`elevation` on any node:** 0 to 24, a preset shadow under the part that grows with it: moved down by half the
elevation and blurred by one and a half times it, black at 30%. A node's own `shadow` always wins over it.

```json
{ "id": "card", "elevation": 8, "radius": 6, "repeat": { "for": "card", "in": "state.cards" } }
```

**Momentum on a part that can be dragged:** `"momentum": true` in its `drag` gives it a spring:

```json
{ "id": "card", "drag": { "data": "{{card.id}}", "momentum": true, "spring": "gentle" } }
```

| `spring` | Feels |
|---|---|
| `smooth` | The default: settles quickly with barely any overshoot |
| `gentle` | Slow and soft: the part feels heavier, trails the pointer further and a flick goes less far |
| `snappy` | Quick and tight: the part follows the pointer closely and stops fast |
| `bouncy` | Lively: the part overshoots and bounces before it settles |

- **A carry.** Dragged, the part lifts and trails the pointer on its spring. Released over a drop target, the drop runs
  as it does without momentum, and the part flies from where it is drawn to its new place and settles.
- **A flick.** Released moving fast (over 900 units a second over the pointer's last 80 ms), the part is thrown: its
  landing point is projected from its speed, slowed by its spring and kept inside the window. The drop goes to the
  drop target under that point, else the last one its path crossed, with `event.flick` true in `onDrop`; with no
  target, the part springs home and nothing runs.
- **Moves on a spring.** When a change moves the part ([Morph](#morph-changes-that-move-by-themselves)), it moves on
  its spring instead of a curve. A spring ends within 2,000 ms, Morph's cap.
- A part without momentum drags exactly as before. `momentum` and `spring` are read as written, never computed.

A change of a backdrop cross-fades the part, as Morph does any change. With reduced motion the part follows the
pointer exactly, with no spring and no flight, and a flick still lands: it is input, not animation.

**Limits and fallbacks.** Every value is checked (finite, in its range, a known spring) and clamped again where it is
drawn. At most 8 parts' backdrops are blurred in a frame, in drawing order; the others draw their colour alone, and so
does a backdrop inside a `cache`, `opacity` or `snapshot` subtree. When the person asks the system for reduced
transparency, a backdrop draws its part's colour opaque and nothing behind it is read (`window.reducedTransparency`
says so). A backdrop reads only the app's own window, never the desktop or another app. The checker warns when text on
a translucent part with a backdrop, over a black and over a white background, falls under a contrast of 4.5:1.

In a program: `:backdrop {:blur 20}`, `:elevation 8` and `:drag {:data id :momentum true :spring gentle}` on a form
([LISP.md](LISP.md)).

## The Toolbox: changing an app by hand

The person using an app can change it by hand while it runs: move a button or put parts away. Nobody writes this into
the app. Every app has the same Toolbox, and each gesture becomes one revision of the app, in the person's name, written
where the part is written (a JSON document or a program), and undone like any other.

**Opening it.** Mod+T (Cmd+T on macOS, Ctrl+T on Windows and Linux) shows the Toolbox, a strip of tools the window
draws above everything the app draws, and Mod+T again hides it. Mod+T goes to the app first: it opens the strip only
when the app takes no Mod+T itself and no text field or editor has the keys. Mod+Shift+T opens or closes it too,
unless the app binds that key itself (with a tool on, it always does). While the strip shows, Mod and a tool's key
(Mod+L for Lens), or a click on it, chooses it, even while a text field or editor has the keys (no tool is on C, so
Mod+C always copies), and outside the strip they keep their usual meaning. A bare letter never does anything to the
Toolbox, so typing never switches a tool. Escape goes back to Use, and from Use closes the strip. The strip shows each
chord the platform's way: "⌘L" on macOS, "Ctrl+L" elsewhere. The keys are in
[ACCESSIBILITY.md](ACCESSIBILITY.md#changing-an-app-by-hand).

| Tool | Key (with Mod) | Does |
|---|---|---|
| Use | V | The app as it is: it hears its pointer and keys. The default |
| Ask | A | The person points at a part, and the app's assistant opens with it picked ([Pointing at a node](#pointing-at-a-node)); Shift with a click adds a part and goes on, each outlined, and the assistant opens with them all. Shown only when the app has an assistant |
| Sculpt | S | The one hand tool: moves parts anywhere, places and resizes them, puts them away, removes them and cuts them out ([Sculpt](#sculpt-move-resize-remove-and-cut-out)) |
| Lens | L | The person points at a list, and the lens chooser opens over it ([Lenses](#lenses-any-list-seen-another-way)) |
| Forms | F | The form chooser: Auto, each form with its note and the window sizes it is shown at, Full ([Forms](#forms-one-app-many-shapes-of-itself)); the window shows each option as the keys reach it, and Escape puts the form back. Shown only when the app has forms |
| Draw | D | The person draws on the app to ask for a change there: a box says where, an arrow from what, a cross not this, a tick keep this (see Drawing to ask). Shown only when the app's assistant takes a drawing |
| Style | P | The person points at a part, and the style chooser opens by it: Translucent, Elevation, Momentum for a part that can be dragged, and the theme's corners, padding, gap, opacity, text size and text colour, with Reset ([Style](#style-backdrop-elevation-and-momentum-by-hand)) |

The strip shows only the tools the app can use. Ask, Lens and Style go back to Use once the pointing ends, and
Draw once the drawing does; Forms opens its chooser and goes back to Use at once. While Sculpt is on, the app hears none
of the pointer and keys: it is clay to be shaped, and Use gives them back. While a tool other than Use is on, a small
mark in the window's bottom-right corner says so; the pointer resting on it shows "⌘T: tools" ("Ctrl+T: tools" on
Windows and Linux), and a click on it opens or closes the strip. While the person keeps a form (Forms), the mark names
it too ("Pinned form: compact").

The pointer resting on a tool shows a card above the strip with what the tool does and its chord, and Mod+/ shows or
hides a line of every chord the strip takes. The person can drag the strip by any part of it (a press that moves more
than 4 pixels drags; a shorter one clicks), and the host keeps where it was left for the app, on this computer, in the
app's `toolbox.json`, so it opens there next time; a place that would leave the strip outside the window is brought
back in.

**The person's own, and nobody else's.** The Toolbox is outside the app's tree: no document can draw it, hide it, open
it or choose a tool, and no protocol message, MCP tool or document step makes a gesture. Only the person's own keys and
pointer do. What a gesture writes lands as the person's other revisions do: the screen's deny rules hold, and in the
Plan mode it becomes a proposal. While the person looks at an earlier change, a gesture is refused ("Close the change
you are looking at to sculpt the app.").

### Sculpt: move, resize, remove and cut out

With Sculpt on, the part under the pointer gets a halo: its box outlined, a grip on the edge it moves along, its
siblings faintly outlined, and a bar the window draws above it with the part's name and three buttons: **Put away**,
**Remove** and, when the part can be cut out, **Cut out**. Tab and Shift+Tab move the halo from part to part.

- **Move anywhere.** Dragging a part shows where it would go: a line between the parts of any row, column or stack, a
  cell in a grid, and the outline of an empty container lit. Letting go moves it there, into another container too.
  With the keyboard, Alt and an arrow move the haloed part one place among its siblings (Left or Up earlier, Right or
  Down later), and Alt+Shift and an arrow move it into the previous or the next container of the same kind. Dragged
  past the window's edge, the part is cut out into a portal there instead.
- **Place freely.** In a container that places its parts by offsets (an `anchors` stack), dragging sets the part's
  offsets, in the units it already uses. The part snaps within 6 units to the container's edges and centre and to its
  siblings' edges; Shift held turns snapping off.
- **Resize.** A part whose size the document writes (in pixels or `%`) has handles on its edges and corners; a part
  that fills, grows or takes its content's size has none. Shift keeps the ratio on a corner. Letting go writes the size,
  in the unit it had.
- **Put away.** Shift+Delete, the bar's Put away, or the eraser (Shift and a drag across parts) puts parts away into a
  "More" drawer at the end of their parent ([`tucked`](#tucked-put-away-not-removed)). In Sculpt the drawers are open:
  their parts are placed after the More button, ghosted, and Delete on one brings it back.
- **Remove.** Delete (or Backspace), or the bar's Remove, removes the part: a real removal, undone like any revision.
  It is refused, with the reason, for the app's top part, for a part another part still names (the note says where), and where the deny rules protect it.
- **Cut out.** Mod+Enter, or the bar's Cut out, opens the part in a window of its own
  ([Portals](#portals-any-part-in-a-window-of-its-own)).
- Escape drops a drag, a resize or a stroke under way.

**Where a gesture lands.** One gesture (one drop, one release, one key) is one revision, written where the part is
written:

| The part is written | The revision |
|---|---|
| As a node of a JSON document | A `move` that keeps the node and its id, within its list or into another container; a `replace` of its offsets (`anchors`) or of its `width` and `height`; a `remove`; an `add` of its `tucked` |
| As a form of a program ([The Lisp notation](#the-lisp-notation)) | The definition's text: its sibling forms in the new order, the form cut from one definition and written into the other, the offsets or size written on the form, the form deleted, or `:tucked true` on it. The program is read back and must build the same tree as the JSON change would; otherwise nothing lands and the note says why |
| As a row a `repeat` makes from a list of the state | The list's items in the new order, or without the removed one: one change of the state, through the app's rules, as a lens writes it ("Sculpt: moved note 'Fix login' to place 1 (its list)") |
| As a row of stored records, shown in the order of a field named `order`, `position`, `rank` or `index` | An `update` of the records whose order value changes (the values the rows had, given out again in the new order), or a `delete` of the removed one ("... (its records)") |
| By a `repeat` over a value the app computes, a `map` or a view call, so not written literally | Nothing changes: the gesture becomes a request for the app's assistant, with the parts picked and a sentence that says why ("Moved word 'y!' to place 1 (its rows come from a value the app computes)") |

Its author is the person, and its message says what was done: "Sculpt: moved save into the toolbar, place 2",
"Sculpt: moved save to place 1 of its row", "Sculpt: placed badge at 12, 40", "Sculpt: resized sidebar to 280",
"Sculpt: removed archive", "Sculpt: tucked archive, share". A gesture is undone like any revision, in the Changes window;
a change of a list of the state or of records is the app's data, as a lens's edit is, not a revision of the app. A gesture refused (a part not
among a container's children, a move to where it is already, a revision the deny rules refuse) changes nothing, and
the note in the window says why ("Already last in its row.", "The top part can't move: it is the app itself."). When
the app has no assistant, an asked gesture's sentence shows in that note instead.

### `tucked`: put away, not removed

`"tucked": true` on a child of a `row`, `column`, `grid` or `stack` takes it out of its parent's layout: it isn't laid
out, drawn or hit. When a parent has tucked children, a **More** button (an ellipsis) ends it; pressing it opens a menu
of those children, each by its name, and choosing one runs the child's click.

```json
{ "type": "row", "id": "toolbar", "children": [
	{ "id": "newCard", "text": "New", "onClick": "newCard" },
	{ "id": "archive", "text": "Archive", "tucked": true, "onClick": "archive" }
] }
```

**What agents read.** A gesture's revision is an ordinary one: in the history, diffs and blame, by the person, with its
message. `tucked` is a plain key, in the outline and in `get_screen` ([modules/shared/mcp](modules/shared/mcp/README.md)).

### Style: backdrop, elevation and momentum by hand

With Style on, the part under the pointer is outlined, as in Sculpt: any part with an address. A click opens the
chooser by it, with its chips, each at the part's value now (a value of its own is added as a choice, so it stays
while that chip isn't turned):

- **Translucent:** Off, Light (`blur` 8), Medium (20) and Strong (36).
- **Elevation:** None, Low (2), Medium (8) and High (16).
- **Momentum,** only for a part that can be dragged: Off, Smooth, Gentle, Snappy and Bouncy.
- **Corners** (`radius`): None, Small (4), Medium (8), Large (16) and Round (a pill). **Opacity:** Full, 75%, 50%, 25%.
- **Padding** on a part with text or children, and **Gap** on one with children: None, Small (4), Medium (8), Large
  (16).
- On a part with text, **Text size** (`font`): Default, then the screen's own fonts; and **Text colour**
  (`textColor`): Default, then the screen's colour tokens (`colors` and `tokens`, a colour or another token; those
  named `color.` first, ten at most, each by the last part of its name), written as `@name`.
  A chip with nothing to offer (no fonts, no tokens) is left out.
- The caption names what changes: "All 24 cards" when the part is a repeat's template, "Only the filter menu" otherwise.

Apply writes what the chips that were turned say, as one revision by the person, written where the part is written,
as Sculpt's are: `backdrop`, `elevation`, `drag`'s `momentum` and `spring`, `radius`, `padding`, `gap`, `opacity`,
`font` or `textColor` on the part's node, or the same keywords on its form in a program; Default or None takes the key
off. Reset takes off every one of those keys the part has of its own (its `color` stays), as one revision; when Apply
or Reset would change nothing, the person is told why ("It is styled so already.", "It has no style of its own."). Turning Translucent on gives a part whose colour is a literal `#rrggbb` that colour 80%
opaque (`#rrggbbcc`), so the blur shows, and Off makes it opaque again; a colour that comes from a theme or a binding,
or a part neither notation writes literally, becomes a request for the app's assistant. The screen's permissions judge
it, and its message says what was done: "Style: made filterMenu translucent". Mod+Z undoes the latest choice, unless
the app binds Mod+Z itself; any choice can be reverted from the history, as every revision can.

## Images

A screen can edit raster images: paint and erase, select, crop, work in layers, apply filters, undo and redo. The
`images` section declares them; `image` steps run operations on them; a `raster` node shows one and plays the pointer
through its current tool. The section is a capability: revisions can't change it, and its `limits` can only lower the
library's.

| Key of an image | Meaning |
|---|---|
| `width`, `height` | Required. Its size in pixels, from 1 to the `side` limit (and at most `pixels` in all). |
| `format` | `"rgba8"` (the default) or `"rgba16f"`. |
| `background` | Its first layer: `"#rrggbb"` (the default: white) or `"transparent"`. |
| `into` | A literal state path, e.g. `"state.drawing"`: where its snapshot is published after each change. |
| `tools` | `name → { "gesture": "paint", ...options }`, at most 64: the tools a screen offers, each a gesture of the library with its options (those of `setOptions`). Without it, every gesture is a tool of its own name. |
| `tool` | The tool chosen first. Default: the first painting tool. |
| `limits` | `name → whole number`: lowers a library limit for this image (see the names below). |

An image is made the first time a step or a node names it. The `image` step runs one operation on it, then publishes
its snapshot to `into` and tells the raster nodes that show it:

```json
{ "image": "pointer", "of": "board", "with": { "phase": "press", "x": 10, "y": 20 }, "onError": [...] }
```

`of` names the image, and may be left out when the screen declares only one. A failed operation runs `onError` with
`error` (its message); without `onError` the step fails at its place.

### Image operations

The operations, and the keys of `with` each reads:

<!-- generated: imageOperations -->
| Operation | Reads from `with` | What it does |
|---|---|---|
| `newImage` | `width`, `height`, `format`, `background` | Replaces the image with a new one of one layer. |
| `open` | `projectExtension`, `asset` | Opens a project, PNG or JPEG file the person chooses, or an asset (PNG, JPEG or SVG) the screen has. |
| `save` | `format`, `extension` | Saves the image where the person chooses, and keeps it for revert. |
| `revert` | — | Opens again what was last saved or opened. |
| `undo` | — | Takes back the last step. |
| `redo` | — | Does again the step last taken back. |
| `history` | `position` | Goes to a place in the history (0 is before the first step). |
| `clearHistory` | — | Forgets every step of the history. |
| `takeSnapshot` | `name` | Keeps the layers as they are under a name, to restore later. |
| `restoreSnapshot` | `index` | Puts the layers back as a snapshot kept them, as one step. |
| `deleteSnapshot` | `index` | Forgets a snapshot. |
| `addLayer` | `kind`, `name` | Adds a pixel layer, a group or an adjustment layer. |
| `deleteLayer` | `id` | Deletes a layer (a group with its layers). |
| `duplicateLayer` | `id` | Duplicates a layer. |
| `selectLayer` | `id` | Makes a layer the active one. |
| `addMask` | `id` | Adds a mask to a layer. |
| `deleteMask` | `id` | Deletes a layer's mask. |
| `moveLayer` | `id`, `into`, `onto`, `by` | Moves a layer into a group, onto another's place, or a step up or down. |
| `setLayer` | `id`, `name`, `visible`, `opacity`, `blend`, `lockPixels`, `lockPosition`, `lockAll`, `clipped`, `maskEnabled`, `adjustment` | Changes a layer's settings. |
| `select` | `kind`, `mode`, `from`, `to`, `points`, `x`, `y`, `color`, `fuzziness`, `allLayers` | Selects all, none, the last selection again, the inverse, a rectangle, an ellipse, a polygon, by magic wand or by colour range. |
| `feather` | `radius` | Softens the selection's edge. |
| `fillSelection` | `color`, `mask` | Fills the selection of the active layer with a colour. |
| `crop` | `x`, `y`, `width`, `height` | Keeps a rectangle of the image, and forgets the history. |
| `trim` | — | Crops the image to the box around its visible pixels that aren't transparent, and forgets the history. |
| `previewFilter` | `kind`, `radius`, `amount`, `threshold`, `angle`, `distance`, `monochrome`, `seed`, `name`, `mask` | Previews a filter on the active layer until it is applied or cancelled. |
| `applyFilter` | `kind`, `radius`, `amount`, `threshold`, `angle`, `distance`, `monochrome`, `seed`, `name`, `mask` | Applies the filter previewed, or the one given, as one step. |
| `cancelFilter` | — | Drops the filter's preview. |
| `canvasSize` | `width`, `height`, `anchor` | Makes the canvas larger or smaller around the image, and forgets the history. |
| `imageSize` | `width`, `height` | Resamples the image to a size, and forgets the history. |
| `rotateCanvas` | `angle` | Turns the image clockwise by 90, 180 or 270 degrees (a quarter turn forgets the history). |
| `flipCanvas` | `direction` | Mirrors the image horizontally or vertically. |
| `convertFormat` | `format` | Converts the image to 8 bits a channel (rgba8) or 16-bit floats (rgba16f), and forgets the history. |
| `transformLayer` | `id`, `x`, `y`, `scaleX`, `scaleY`, `angle` | Moves, scales, flips and turns a pixel layer about its centre. |
| `transformSelection` | `x`, `y`, `scaleX`, `scaleY`, `angle` | Moves, scales, flips and turns the selection about the centre of its bounds. |
| `alignLayer` | `id`, `edge` | Lines a pixel layer up with an edge or the middle of the selection, or of the image. |
| `distributeLayers` | `ids`, `edge` | Spaces three or more pixel layers evenly between the outermost two, by their edges or middles. |
| `mergeDown` | `id` | Merges a layer into the pixel layer below it. |
| `mergeVisible` | — | Merges the visible layers into one. |
| `flatten` | `background` | Merges every visible layer into one and discards the hidden ones. |
| `deleteHidden` | — | Deletes the hidden layers. |
| `copy` | `merged` | Keeps the selection's pixels of the active layer, or of every layer, for paste. |
| `cut` | — | Copies the selection's pixels of the active layer and clears them. |
| `paste` | `name` | Adds what was copied as a new layer above the active one. |
| `clear` | — | Clears the selection's pixels of the active layer. |
| `snapshot` | — | Changes nothing; publishes the image's snapshot. |
| `histogram` | `bins` | Counts the image's pixels as shown by brightness, for the snapshot's histogram. |
| `fit` | — | Zooms and centres the view on the whole image. |
| `zoom` | `by`, `to`, `x`, `y` | Multiplies or sets the zoom, and centres the view on a point. |
| `setTool` | `tool` | Chooses one of the document's tools, with its options. |
| `setOptions` | `preset`, `size`, `sizeStep`, `hardness`, `spacing`, `opacity`, `flow`, `mode`, `tolerance`, `contiguous`, `allLayers`, `fillOpacity`, `shape`, `gradientPreset`, `gradient`, `foreground`, `background`, `swap`, `reset`, `quickMask`, `cloneSource`, `autoSelect`, `vector`, `cropRatio`, `retouch`, `reverse`, `dither`, `transparency`, `healing` | Sets the tools' options and the colours. |
| `setProfile` | `working`, `display`, `proof` | Sets the working, display or proof colour profile. |
| `pointer` | `phase`, `x`, `y`, `button`, `pressure`, `scroll`, `modifiers`, `points` | Plays pointer events (document pixels) through the current tool. |
| `addText` | `text`, `x`, `y`, `size`, `font`, `bold`, `italic`, `align`, `leading`, `tracking`, `kerning`, `fill` | Adds a type layer. |
| `addShape` | `shape`, `x`, `y`, `x2`, `y2`, `radius`, `sides`, `points`, `closed`, `fill`, `stroke`, `strokeWidth` | Adds a shape layer. |
| `editContent` | `id`, `text`, `x`, `y`, `x2`, `y2`, `size`, `font`, `bold`, `italic`, `align`, `leading`, `tracking`, `kerning`, `shape`, `radius`, `sides`, `points`, `closed`, `fill`, `stroke`, `strokeWidth` | Changes a type or shape layer's content, and draws it again. |
| `rasterize` | `id` | Makes a type or shape layer a pixel layer of the same pixels. |
| `newPath` | `name` | Adds an empty path, the active one, for the pen. |
| `textToPath` | `id` | Adds the outlines of a type layer's text as paths, one per contour of each glyph (Create Work Path). |
| `selectPath` | `index` | Makes a path the active one (-1 for none). |
| `deletePath` | `index` | Deletes a path (the active one when no index). |
| `renamePath` | `index`, `name` | Renames a path. |
| `setPath` | `points`, `closed` | Replaces the active path's anchors, or closes or opens it. |
| `strokePath` | `width` | Strokes the active path on the active layer with the foreground colour. |
| `fillPath` | — | Fills the active path on the active layer with the foreground colour. |
| `pathToSelection` | `mode` | Makes a selection of the active path's inside. |
| `pathToShape` | — | Makes a shape layer of the active path. |
<!-- end generated -->

Points are in document pixels, `{ "x": 10, "y": 20 }`. `select` takes a `kind` (`all`, `none`, `reselect`: the selection
the last `none` or marquee click took away, `invert`, `rectangle` and `ellipse` from `from` to `to`, `polygon` through
`points`, `wand` at `x`, `y`, `colorRange` of `color` within
`fuzziness`) and a `mode` (`replace`, `add`, `subtract`, `intersect`). `moveLayer` moves `id` into the group `into` (at
its top), onto the place of `onto`, or `by` places up (positive) or down. Filters and `fillSelection` change the active
layer's pixels, or its mask with `"mask": true`. `zoom` multiplies the zoom `by` a factor or sets it `to` one, centred on `x`, `y`. `setProfile` takes
`srgb`, `displayP3`, `wideRgb` or `gray`. `pointer` takes one event (`phase`: `press`, `move`, `release` or `scroll`;
`x`, `y`; `button`: `left` or `right`; `pressure` from 0 to 1; `scroll`; `modifiers`: a list of `shift`, `control`,
`alt`, `super` and `space`, which pans whatever the tool) or `points`, a list of up to 4096 such events. A selecting
tool's press with `shift` held adds to the selection, with `alt` subtracts, with both intersects, whatever the tool's
`mode` (a polygon keeps the mode of its first corner). During a marquee's or crop's drag, `shift` keeps a square and
`alt` draws from the press as the centre (a key held since the press only chose the mode); a crop with the `cropRatio`
option (width over height, 0 for any) keeps that shape instead. The gradient's `reverse`, `dither` (a little noise
against bands) and `transparency` (false makes every stop opaque) options change how it is laid. With the `autoSelect` option,
a `move` press first makes the topmost visible pixel layer painted under it the active one. `open`, `save` and `revert`
go through the file dialogs the person sees: a document never names a file.

**Type, shapes and paths.** A type or shape layer is a pixel layer drawn from its `content` (in its snapshot row, with
`kind` `text` or `shape`): `{"text", "font", "size", "leading", "tracking", "kerning", "bold", "italic", "align", "x",
"y", "fill"}` for type (drawn with the screen's `fonts`, `""` the default; `tracking` is the space after each character
and `kerning` an object of two-character keys to the space between that pair, both in thousandths of the size), `{"shape": rectangle|ellipse|polygon|line|path, "x", "y", "x2",
"y2", "radius", "sides", "points", "fill", "stroke", "strokeWidth"}` for a shape, colours as `#rrggbb[aa]`. `addText`,
`addShape` and `editContent` take those keys and draw the layer again (typing and sliders coalesce into one step);
painting and filters refuse it until `rasterize`; moving moves its content. The `vector` tool option holds what new type
and shapes start as. The `text` gesture adds a type layer at the press or picks the one pressed, then the canvas types
into it (Backspace, Enter, Escape stops); `shape` drags one out; `pen` adds anchors to the active path (a drag pulls
smooth handles; a press on the first anchor closes it; on the path, a press on a segment adds an anchor there keeping the
curve, on another anchor deletes it, and with `alt` on an anchor makes a smooth one a corner or pulls a corner's handles
out); `path-select` drags the active path or the anchor pressed. `textToPath` adds a type layer's outlines as paths, one
per contour. `quick-select` selects, at the release, the pixels like the one under each point of the drag (within the
`tolerance`) and connected to it, no farther than the brush's radius (`size`), so it stops at edges.
`retouch` strokes with the brush and changes the pixels under it as its `retouch` option says: `dodge` lightens,
`burn` darkens, `sponge` takes the colour away, `blur` and `sharpen` move each pixel towards or away from its
neighbours' average, `smudge` drags the paint along the stroke. A `clone` tool with the `healing` option lays the
source's texture in the tone of the pixels it covers (the healing brush). `selection-box` draws the selection's box with eight handles: a drag on a handle scales the outline (the opposite side
stays), a drag inside moves it, the handle above the box turns it about its centre, one step each; `layer-box` does the same to the active pixel layer, around its pixels
(a Free Transform step). The
paths are the document's (`paths` and `activePath` in the snapshot, kept in projects and the history), drawn over the
canvas while one is active.

### Image values and the snapshot

The names the operations and tool options take, and the library's limits:

<!-- generated: imageNames -->
| Value | Names |
|---|---|
| A tool's `gesture` | `move`, `select-rectangle`, `select-ellipse`, `lasso`, `polygon-lasso`, `magic-wand`, `crop`, `paint`, `erase`, `clone`, `gradient`, `fill`, `sample`, `pan`, `zoom`, `text`, `shape`, `pen`, `path-select`, `quick-select`, `selection-box`, `layer-box`, `retouch` |
| A layer's `blend` | `normal`, `multiply`, `screen`, `overlay`, `soft-light`, `darken`, `lighten`, `difference`, `hue`, `saturation`, `color`, `luminosity` |
| `addLayer`'s `kind`, besides `pixel` and `group` | `levels`, `curves`, `hue-saturation`, `color-balance`, `brightness-contrast`, `invert`, `threshold`, `gradient-map` |
| A filter's `kind` (`previewFilter`, `applyFilter`) | `gaussian-blur`, `sharpen`, `unsharp-mask`, `add-noise`, `motion-blur`, `high-pass` |
| The `shape` tool option (gradients) | `linear`, `radial`, `angle`, `reflected`, `diamond` |
| `limits`, with the library's values | `side` 32768, `pixels` 1073741824, `layers` 256, `groupDepth` 2, `cacheBytes` 536870912, `gpuBytes` 268435456, `undoBytes` 536870912, `undoSteps` 200, `filterRadius` 250, `brushSize` 5000, `imageFileBytes` 268435456, `imageFileSide` 30000, `imageFilePixels` 268435456, `projectFileBytes` 4294967296, `manifestBytes` 16777216, `profileBytes` 4194304, `floodPixels` 67108864, `polygonPoints` 100000 |
<!-- end generated -->

The snapshot has `width`, `height`, `format`, `profile`, `display`, `proof`, `revision`, `active` (the active layer's
id), `layers` (each with `id`, `name`, `label`, `depth`, `kind`, `visible`, `opacity`, `blend`, `lockPixels`,
`lockPosition`, `lockAll`, `clipped`, `mask`, `adjustment` and `thumbnail`, an image name such as `"board/layer/3"` that
an `image` node shows), `history` (`id`, `label`), `snapshots` (`name`, `index`), `position`, `dropped`, `canUndo`,
`canRedo`, `memory`, `selection`, `bounds`, `foreground`, `background`, `tool`, `gesture`, `options`, `view` (`zoom`,
`x`, `y`), `message`, `previewing`, `clipboard` (whether copy or cut has kept pixels to paste) and `histogram` (what the
`histogram` operation last counted: pixels by brightness, darkest first, transparent ones left out; a large image is
measured at a smaller size, so give `curves` the counts, not totals); `"<image>/navigator"` is a thumbnail of the whole
image.

### An image example

A whiteboard with a marker, an eraser and undo:

```json
"images": { "board": { "width": 1600, "height": 900, "into": "state.board",
                       "tools": { "marker": { "gesture": "paint", "size": 6, "hardness": 100, "foreground": "#1d4ed8" },
                                  "eraser": { "gesture": "erase", "size": 40 } } } },
"root": { "type": "column", "children": [
  { "type": "row", "children": [
    { "text": "Marker", "onClick": [{ "image": "setTool", "with": { "tool": "marker" } }] },
    { "text": "Eraser", "onClick": [{ "image": "setTool", "with": { "tool": "eraser" } }] },
    { "text": "Undo", "disabled": "{{!state.board.canUndo}}", "onClick": [{ "image": "undo" }] },
    { "text": "Clear", "onClick": [{ "image": "select", "with": { "kind": "all" } },
                                   { "image": "fillSelection", "with": { "color": "#ffffff" } },
                                   { "image": "select", "with": { "kind": "none" } }] } ] },
  { "type": "raster", "image": "board", "grow": 1 } ] }
```

## Audio

A screen can play sound: music, effects, a podcast, speech, a stream from a server. The `audio` section declares the
sounds, each from one source; `audio` steps play and change them; each sound's state is written to its `into` path,
and what happens to it runs actions. An agent can play, pause or seek what the screen declares. A revision may also
give a sound a `file` (one of the screen's, or an asset: `"asset:beat.wav"`) or a `tone`, never a `url` or a host's
`source`, and only the person accepts that change (Assets).

| Key of a sound | Meaning |
|---|---|
| `file` | A WAV, FLAC or MP3 file, relative to the screen's folder: inside it, or inside a folder the host allows (`Screen::allowAudioDirectory`). Decoded as it plays, never read whole. A sound description (`.sound.json`, below) too, and `"asset:<name>"`: an asset of the screen. |
| `url` | An `https://` URL (`http://` to the loopback only) the host's network allows (`network.allow`), streamed as it downloads; `maxBytes` (1 KiB to 64 MiB, 8 MiB by default) bounds what is buffered. |
| `source` | A source the host gives by name (`Screen::setAudioSource`): a stream the application feeds (speech, a call, its own decoder), or anything else it makes. |
| `tone` | `{ "frequency": 440, "seconds": 1, "amplitude": 0.5 }`: a sine, with short ramps at its ends. |
| `into` | A literal state path, e.g. `"state.song"`: where the sound's state is written. |
| `volume`, `pan`, `rate`, `loop` | How it starts: a gain from 0 to 4, a balance from -1 to 1, a playback rate from 0.25 to 4 (speed and pitch), and whether it starts again at its end. |
| `updates` | Milliseconds between position updates while it plays: 50 to 5,000, 250 by default. |
| `bands` | 1 to 64: its state also gets `spectrum`, how loud each band of frequencies was at each update, for visualisers. |

A sound has exactly one of `file`, `url`, `source` and `tone`. Its state is `{status, playing, position, duration,
progress, volume, pan, rate, loop, level, underruns, error}`: `status` is `stopped`, `playing`, `paused` or `error`;
`position` and `duration` are seconds (`duration` is null for a live stream), `progress` goes from 0 to 1, and `level`
is the sound's peak over the last block mixed (0 to 1), for meters. With `bands`, `spectrum` lists that many numbers
from 0 (-60 dB or quieter) to 1 (a full-scale sine), for bands spaced evenly in pitch from 40 Hz to 16 kHz over the
last 1,024 samples mixed, all 0 unless it plays; `"updates": 50` makes it follow the music closely. The step:

```json
{ "audio": "play", "of": "song", "from": 30, "onError": [{ "set": "state.problem", "to": "{{error}}" }] }
```

| Operation | Reads | What it does |
|---|---|---|
| `play` | `from` (seconds) | Plays, from where it is (from the start after its end). A stream that ended starts again from its source. |
| `pause` | — | Holds it where it is. |
| `toggle` | — | Plays, or pauses if it plays. |
| `stop` | `ms` | Stops it and goes back to the start; with `ms`, fades out first. |
| `seek` | `to` (seconds) | Moves it (a file, bytes or a tone; not a live stream). |
| `volume` | `to` (0 to 4), `ms` | Sets its gain, over `ms` if given. |
| `pan`, `rate`, `loop` | `to` | Sets its balance, its playback rate, whether it loops. |
| `eq` | `to` | Sets its equaliser: a list of up to 16 bands `{ "frequency": 60, "gain": 6, "q": 1 }` (20 Hz to 20 kHz, -24 to 24 dB, `q` 0.1 to 10, 1 by default), peaking filters on what it plays; `[]` takes it off. |
| `master` | `to` (0 to 4) | Sets the gain of every sound (no `of`). |

`of` names the sound, and may be left out when the screen declares only one; the operation may be computed
(`"{{state.on ? 'play' : 'pause'}}"`). The actions `name:started`, `name:ended` (at its end, not after `stop`),
`name:underrun` (a stream ran dry) and `name:error` run with `event` (`position`, `message`). What can't play (the host
gives the screen no audio, a file outside the allowed folders, a URL the network doesn't allow) shows in the sound's
`error`, runs the step's `onError` with `error`, and is logged otherwise: the action goes on, as a channel's does
without its host. A host chooses to give a screen sound (`Screen::audio()`); the rendering check, scenarios played
headless and pictures of a screen get none, so they stay silent and the same every time.

A music player's controls:

```json
"audio": { "song": { "file": "music/track.mp3", "into": "state.song" } },
"actions": { "song:ended": [{ "run": "next" }] },
"root": { "type": "row", "children": [
  { "text": "{{state.song.playing ? 'Pause' : 'Play'}}", "onClick": [{ "audio": "toggle", "of": "song" }] },
  { "type": "slider", "max": "{{state.song.duration ?? 0}}", "value": "{{state.song.position}}",
    "onChange": [{ "audio": "seek", "of": "song", "to": "{{event.value}}" }] } ] }
```

### Sound descriptions
An agent can't write a recording's bytes, but it can write text: a **sound description** is to a sound what SVG is to a
picture. It is JSON (`application/vnd.affrescoui.sound+json`, a name ending `.sound.json`), an asset or a file of the
screen's folder, and the audio module renders it as it plays, the same samples every time:

```json
{ "tempo": 96, "tracks": [
  { "instrument": "kick",  "steps": "x...x...x...x..." },
  { "instrument": "hat",   "steps": "..x...x...x...x.", "volume": 0.5, "pan": 0.3 },
  { "instrument": "snare", "steps": "....x.......x..." },
  { "instrument": "triangle", "release": 0.3, "notes": [
    { "at": 0, "note": "C4", "length": 2 }, { "at": 2, "note": "E4", "length": 2 }, { "at": 4, "note": 67 } ] } ] }
```

- Times are in beats of `tempo` (20 to 300 a minute; 120 by default). `length` (beats) is how long it lasts; by
  default, until its last event has faded. A sound's `loop` plays it again.
- `instrument`: `sine`, `square`, `saw`, `triangle` and `noise`, shaped by an envelope (`attack`, `decay`, `release`
  in seconds, 0 to 5; `sustain` 0 to 1), or the drums `kick`, `snare`, `hat` and `clap`. `volume` (0 to 1, 0.8) and
  `pan` (-1 to 1) per track.
- `notes`: `{ "at", "note", "length", "velocity" }`: `at` and `length` in beats (`length` 1 by default), `note` a name
  (`"C4"`, `"F#3"`, `"Bb2"`) or a MIDI number (0 to 127), `velocity` 0 to 1. `steps`: a pattern, one character a step
  (`x` a hit, `X` an accented one, `.` or `-` a rest), each `step` beats long (0.25 by default), from `at`; `note`
  gives its pitch.
- Bounds: 1 MiB of text, 16 tracks, 4,096 notes and hits, 32 sounding at once, 10 minutes. One beyond them, or
  malformed, is refused when a revision brings it, with its place (`tracks[1].notes[3].note: ...`).

## Windows

A screen can open up to four more windows: a slide show's audience view on a projector, a mirror, a second monitor.
The `windows` section declares them, each showing one named image, fitted and centred on its `background`; a node
draws that image with `snapshot`, so what a window shows is a part of the screen drawn a second time, and the screen
keeps all the logic. Revisions can't change the section (a capability).

```json
"windows": { "audience": { "title": "Slide show", "image": "slide", "background": "#000000", "fullscreen": true } }
```

| Key of a window | Meaning |
|---|---|
| `image` | The named image it shows (required): a node's `snapshot`, or one the host gives. |
| `title` | Its title bar (200 bytes at most). |
| `width`, `height` | Its size before it fills a display: 100 to 8,192, 800 by 600 by default. |
| `background` | A colour behind the image (black by default). |
| `fullscreen` | Whether `openWindow` makes it fill the display it is mostly on. |
| `keys` | Whether its key presses run the screen's `keys`, as if nothing had the focus (true by default). |
| `onClick`, `onClose` | What a press of the mouse in it, and closing it with its own button, run. |

`{ "openWindow": "audience" }` opens one (or shows it again; `"fullscreen": true` or `false` over its entry), and
`{ "closeWindow": "audience" }` closes it. `{ "fullscreen": "toggle" }` makes the screen's own window fill its display
or not (`true`, `false` or `"toggle"`), and with `"of": "audience"` one of the others. A window starts filling the
display only from the person's own click or key (or the application's code): from `onLoad`, a timer or a channel's
message the step is refused, and `openWindow` opens the window as it is. The window then shows for a few seconds that
Esc leaves full screen, and Esc always does. The `windows` variable is
`{main: {fullscreen}, <name>: {open, fullscreen}}`. When the screen's window closes, so do its others. Without a
display (scenarios, `affrescoui test`, previews) nothing is shown, but the variable follows the steps.

## Channels and persistence

```json
"channels": { "host": { "socket": "studio.sock", "reconnect": { "after": 2000 } } },
"actions": {
	"host:committed": [{ "push": "state.log", "value": "{{event.message}}" }],
	"host:closed": [{ "set": "state.connected", "to": false }],
	"refresh": [{ "send": "host", "data": { "type": "getHistory" } }]
}
```
A channel connects to a local socket (relative paths are in `$AFFRESCOUI_SOCKET_DIR`, else `/tmp/affrescoui-<uid>`, or
`%LOCALAPPDATA%\affrescoui\sockets` on Windows).
Each message of type `T` runs the action `name:T` with the message as `event`; `name:open`, `name:closed` and
`name:error` (a `send` while disconnected) run when that happens. `reconnect` (or `true`: 2 s) tries again after a
disconnect. `name:closed` runs once per closing: when an open channel closes, or its first try fails, and not again
for each retry that fails after.
In an app (`app.json`) the stock host lets channels connect only with the `channels` capability, and only to a socket
in its own socket folder: a relative path with no `..` (`studio.sock`, its own host). Any other is refused, and
`name:closed` runs once with why (SECURITY.md, "Channels a screen declares").
A `"socket"` that starts with `ws://` or `wss://` is a remote peer instead (a `PeerServer`, `modules/shared/net/README.md`):
`wss://` anywhere, `ws://` on the loopback only. The token is never in the file: the program that shows the screen
gives it (`Screen::connectChannel()`), and
without one, the server refuses the connection and `name:closed` runs. In a browser this is the only kind of channel.

`"persist": ["state.habits"]` keeps those state values in `~/.affrescoui/<file name>.state.json` (on Windows,
`%APPDATA%\affrescoui\<file name>.state.json`), loaded at start and written when they change. A folder's
`index.screen.json` is named after its folder (`flow/index.screen.json` keeps `flow.state.json`). A screen opened from
a file keeps its version-control history in the same folder, in `<file name>.history/` (VERSION_CONTROL.md,
"History on disk"), and its records in `<file name>.data.sqlite` (Data: models and records). `AFFRESCOUI_DATA_DIR`
(or the host's `--data`) puts them all
in another folder.

`"services"` reach the folders and programs the host grants ([`modules/ui/services/README.md`](modules/ui/services/README.md)
has each provider's methods): `{"apps": {"provider": "fs", "root": "apps", "copyFrom": ["examples"]}}` reads,
writes, lists and copies under the folder `apps`, and copies from the folder `examples` too
(`{"invoke": "apps.copy", "with": {"from": "examples", "path": "flow", "to": "board", "exclude": ["*.cpp"]}}`, with
`merge` to bring a folder up to date); a folder the host grants read-only takes only `"readOnly": true`. A `process`
service runs the program its grant names, with the arguments the host's rule allows; one the host grants detached is
started and left running, its result `{pid}`, unless the host carries the run out itself, its result then
`{handled: true}` (the Launcher opens each app so, as a window of the Launcher's own process).

## Data: models and records

An app is four layers, kept apart so that a change of one says what it does to the others (the idea of MVVM over a
database with migrations, as Rails and Django keep their schema):

| Layer | In a screen | Changed by | Lives in |
|---|---|---|---|
| **View** | the layout: nodes, styles, `{{…}}` bindings | revisions | the document |
| **Logic** (the view-model) | actions, `computed`, `queries`, rules, the short-lived `state` (a selection, a panel open) | revisions | the document |
| **Model** (the schema) | `models`: collections, typed fields, references, a `version` | revisions, with a **migration** when the records must change | the document |
| **Data** (the records) | each collection's records | the app's write steps (or a reviewed step an agent proposes), never a view or logic revision | a store of its own: SQLite, `<data folder>/<screen name>.data.sqlite` (an app's: `<data folder>/apps/<id>/data.sqlite`), with a journal |

So a new view never erases what was stored: a revision can't write records at all, a field the model stops declaring
keeps its values in the store (unread), and reverting a commit leaves the records alone, except that a commit that
migrated them is undone with them (VERSION_CONTROL.md, "Impact per layer"). A screen from text (the rendering check,
scenarios) keeps its records in memory.

### Models
```json
"models": {
  "notes": {
    "version": 2,
    "fields": {
      "title": { "type": "string", "required": true, "maxLength": 200 },
      "kind": { "type": "enum", "values": ["idea", "task"], "default": "idea" },
      "folder": { "type": "reference", "to": "folders", "onDelete": "nullify" },
      "tags": { "type": "list", "of": { "type": "string" }, "maxItems": 16 },
      "due": { "type": "date" }, "done": { "type": "boolean", "default": false }
    },
    "seed": [{ "id": "n1", "title": "First note" }],
    "importFrom": "state.notes",
    "migrations": [{ "from": 1, "to": 2, "steps": [{ "rename": "text", "to": "title" }] }]
  }
}
```
- **Types:** `string` (`minLength`, `maxLength` in characters), `number` and `integer` (`minimum`, `maximum`),
  `boolean`, `date` (`"YYYY-MM-DD"`, as Dates), `dateTime` (ms since 1970, as `now()`), `enum` (`values`),
  `reference` (`to` a collection: a record's id; `onDelete` `restrict`, the default, refuses to delete what is
  referred to, `nullify` clears the field), `list` (`of` a type; `minItems`, `maxItems`), `object` (`fields`), `map`
  (any keys, each value `of` a type; `maxItems`). Any field takes `required`, `default`, `title`, `description`;
  a top-level single value may be `unique`. Every record also has `id` (given, or `"1"`, `"2"`, ...), `created` and
  `updated` (ms).
- **Every write is checked** against the model: a record with a missing required field, a value of another type, an
  unknown field, a dangling reference or a duplicate unique value never gets in, and the write's `onError` gets why.
- **`seed`**: the records a collection starts with, once, when the store first creates it. A seed is written for the
  model's first version and migrated like stored records, so a migration never needs it rewritten.
- **`importFrom`**: a state path (or `{"path", "with": "{{merge(it, {position: index})}}"}`): when the store first
  creates the collection and the screen's old `persist` file holds that path, its items come in as records once
  (instead of the seed), after the file is copied to `<state file>.before-data.json`; items that don't fit stay there.
- **`queries`**: named reads of a collection, run by the store: `{"open": {"from": "notes", "where": {"done": false,
  "due": {"<=": "{{state.today}}"}}, "sort": ["due", {"field": "title", "descending": true}], "limit": 50}}`.
  `where` compares fields with `==` (the default), `!=`, `<`, `<=`, `>`, `>=`, `in` (a list), `contains` (a text, or a
  list field's item) and `startsWith`; `"any": [{...}, {...}]` holds when one does; `"count": true` gives a number.
  Values may be bindings, so a query follows the state.
- **Reading:** `data.<collection>` is a collection's records in the order they were stored, `data.<query>` a query's
  results; at most 10,000 records each. A list or table shows only the rows in view. `data` changes after every write,
  and only what reads it is evaluated again.

### Write steps
| Step | Does |
|---|---|
| `{ "insert": "notes", "value": {...}, "into": "state.added" }` | Stores a record (`values`: a list of them, all or none); `result` in `then` is the record |
| `{ "update": "notes", "id": "{{note.id}}", "fields": { "done": true } }` | Changes fields (null clears one); `id` may be a list, or `where` a filter |
| `{ "delete": "notes", "id": "{{note.id}}" }` | Deletes records (an `id`, a list, or a `where`) |
| `{ "undoData": true }`, `{ "redoData": true }` | Undoes or redoes the last event's writes (the person's only, made on this device) |
| `{ "undoData": "devices" }` | At the desktop, takes back the latest writes another device sent (see [Devices](#devices-the-same-app-on-a-phone)) |
| `{ "importCsv": "notes", "file": "notes.csv", "columns": { "title": "Title", "due": { "column": "Due", "with": "{{value}}" } } }` | Imports a CSV's rows (`file` in the screen's folder or one the host allows, or `text`): columns match fields by header, or by `columns`; cells convert to the field's type; `atomic` imports all or none; `result` is `{imported, failed, failures}` |

A refused write runs `onError` with `error` (`{code, message}`: `invalid`, `unique`, `reference`, `notFound`,
`model`, `limit`, `denied`, `changed`: an undo of what another device changed since); without one, it is reported. The writes of one event are one step of the store's undo, journaled
with who and when, before and after. The steps aren't control steps, but a revision that adds or changes one is always
reviewed, and an author other than the person (the host's `Runtime::setDataAuthor`, for an agent's reviewed step)
writes only what `permissions.data` lets it write at `/data/<collection>`.

### Migrations
A change to a model is **compatible** (a new optional field or one with a default, a new collection, a widened enum,
bound or type), **transforming** (a rename, a new type, a newly required field: the records must change) or
**destructive** (a field or a collection removed, a type narrowed, a drop). A transforming change needs the model's
`version` raised and a migration from the old version to the new one in its `migrations`, in the same revision:
```json
{ "from": 3, "to": 4, "steps": [
  { "rename": "artist", "to": "by" },
  { "convert": "duration", "with": "{{value * 1000}}", "inverse": "{{value / 1000}}" },
  { "fill": "rating", "with": 0 },
  { "split": "name", "into": ["first", "last"], "with": ["{{split(value, ' ')[0]}}", "{{split(value, ' ')[1]}}"],
    "inverse": "{{record.first + ' ' + record.last}}" },
  { "merge": ["street", "city"], "into": "address", "with": "{{record.street + ', ' + record.city}}" },
  { "drop": "legacy" } ] }
```
Expressions see `value` (the field's) and `record`. Before a change is accepted it dry-runs on a copy of the store,
and the review says what it does ("notes: 312 of 312 records migrate (3 to 4)"); if a record doesn't fit, the change
is refused, naming it ("id 17: notes[17].duration: expected an integer"). On accept the store archives every record
the migration changes (its values before, restorable), migrates them in one transaction, checks each against the new
model, and commits, or changes nothing. A destructive change is always reviewed: accepting it confirms it. Migrations
already applied are history: a revision can't change or remove them. Reverting a commit that migrated runs the
inverse of its steps (a rename back, the `inverse` expressions, a drop's values from the archive); without an inverse
it puts the archived records back and archives what was written since that the older model can't hold.

`get_models` (the MCP server) gives each collection's model and count, never a record. Limits: SECURITY.md, "Limits".

## Servers: a client of one

A screen can be a client of a server written with AffrescoUI: the records and the rules live there, and the screen reads
and asks. The server's **contract**, a file made from its program for one role (`affrescoui contract`), says which queries,
commands and topics there are, so the screen writes none of them out.

```json
{
  "connections": { "osteria": { "server": "https://osteria.example", "contract": "guest.contract.lisp" } },
  "queries": {
    "menu": { "from": "osteria/menu", "with": { "course": "{{state.course}}" } },
    "order": { "from": "osteria/tableOrder", "pull": ["state", "total", { "lines": ["count", { "dish": ["name"] }] }] }
  },
  "topics": { "ready": { "from": "osteria/lineReady", "run": "dishIsReady", "with": { "dish": "{{event.dish}}" } } }
}
```

- **Records.** `data.menu` is read as a local query is. It is `[]` (or null, for one record) until the first answer, then
  it follows every change: only what changed is sent and drawn again. A query whose needed argument is null isn't asked.
- **Commands.** `{ "request": "osteria.placeOrder", "with": {...} }` runs one. Its `onDone` has the `result`, its `onError`
  the `error`: `{code, message}`, the message being the sentence of the rule that refused. An argument that is null is left
  out. `{ "request": "osteria.undo" }` takes back the last command that says it can be.
- **Topics.** When the server says that something happened, a command of the screen's own runs. What it means here is
  the screen's to say.
- **The connection** is one WebSocket, `connection.<name>` in expressions:

  | Field | What it says |
  |---|---|
  | `state` | `live`; `behind` while it connects or catches up; `offline` when the server can't be reached. The last answers stay |
  | `signedOut` | It needs a code or a token before it goes on |
  | `viewer` | Who the server says this is: `{id, roles, ...}` |
  | `waiting` | How many commands wait for an answer. Those given offline wait in order, in memory, and each is done once |
  | `error` | Why the server refused the connection: `{kind, message}`, or null |
  | `refusal` | What it refused last of a command: `{command, kind, message, rule}`, or null |
  | `refused` | The queries it refused, by name |
  | `undo` | The last command that can be taken back, or null |
  | `may` | `{command: true}`: what the contract offers the viewer's role. In Lisp, `(may? osteria/placeOrder)` |

- **Signing in.** `{ "signIn": "osteria", "code": "{{state.code}}" }`, or `"token"`; `signOut` ends it. The host keeps the
  session with the system's secrets: neither the document nor the state sees it.
- **Checked before it runs.** `affrescoui check` compares the screen with the contract, and names a query, a field, an
  argument, a topic or a command the server doesn't offer.
- What a server sends is data: a text with `{{` in it is a text. A `contract` file is the app's own, or in the folder of
  the app that has this one as a client. The host must allow the server's address, as any connection's.

## Apps: app.json

An app is a folder of files that a stock host runs, with nothing compiled for it: screens, its own kits and themes,
data models and seed data, assets. `app.json` in the folder says what it is
([schema/affrescoui-app.schema.json](schema/affrescoui-app.schema.json)); `affrescoui_launcher <folder>` (or
`<folder>/app.json`) opens it, and `affrescoui check app.json` checks it with its entry screen. The entry screen
given on its own (to the host, `check`, `render`, `test`, `Screen::fromFile()`) is the app too, with its models and
seed data; another screen in the folder is read as written. The manifest can be spelled in the Lisp notation as
`app.lisp` instead, and so can a feature's manifest (`feature.lisp`), a policy test and an adapter: only a folder
without `app.json` reads `app.lisp`. A generated example:
```json
{
  "$schema": "../../schema/affrescoui-app.schema.json",
  "format": "affrescoui-app", "version": 1,
  "id": "reading-list", "name": "Reading list", "description": "Books to read, and notes on the ones read.",
  "icon": "assets/icon.png", "release": "1.2.0",
  "entry": "index.screen.json",
  "themes": ["themes/paper.json"],
  "capabilities": {
    "network": { "https://api.example.com": "Looks books up by their ISBN." },
    "folders": { "workspace": { "access": "read", "why": "Imports a list you exported." } }
  },
  "data": {
    "models": "models.json",
    "seed": { "books": "seed/books.csv", "shelves": "seed/shelves.json" }
  },
  "assets": ["assets"]
}
```
- **`id`**: lower-case letters, digits and `-`. The person's data is kept by it, in `<data folder>/apps/<id>/`: the
  history, the `persist` state (`state.json`), the records (`data.sqlite`) and the usage. Data an earlier version
  kept for the entry screen (`<data folder>/<screen name>.*`) is moved there the first time the app opens. An id is
  the app's own choice, so it is bound to the folder that first opens it (recorded in the folder's `location`): an
  app elsewhere with the same id keeps its data, and the host the person's permissions, in `apps/<id>~<hash>/`, its
  own. A screen opened on its own is bound to its file the same way (`<data folder>/<screen name>.location`). A host
  that deletes an app, or makes a new one in a folder, sets aside the data recorded as that folder's
  (`Screen::setDataAside()`), so a new app of an old one's name starts empty: nothing is erased, each is renamed
  `<name>.replaced-<UTC time>`, as a replaced history is, and never read again. Another place's data stays.
- **`release`** (optional): the app's release, three numbers as a feature's (`"1.2.0"`, compared as semver's). A
  shared version of the app names the release it was made from; an app without one is known by its files alone. A
  malformed one refuses the app (`AffrescoUI app: release: expected three numbers such as 1.0.0`).
- **`entry`** (default `index.screen.json`): the screen it opens, a `.json` file or a `.lisp` one (its includes, themes,
  models and seed data may be written in the Lisp notation too: "The Lisp notation"). Every path in the manifest is relative, inside the
  folder (no `..`, no link leading out), and is refused otherwise. The entry screen's `include`s, and theirs, are
  files in the folder or in the `shared` folder beside it (where the apps of a folder keep the kits they share, as a
  release lays them out; a folder, not a link), once links are resolved. An app in a folder named `json` or `lisp`, one
  notation of an example (`sign-in/json/`, `sign-in/lisp/`), may also use the `shared` folder beside that example.
- **`themes`**: files of `components`, `styles`, `tokens`, `colors` and `fonts`, merged into the entry screen after
  its own `include` files, so the screen's own entries win. A theme can't hold actions or nodes.
- **`data.models`**: a file of `models` and `queries`, merged the same way. **`data.seed`**: a collection's first
  records (its model's `seed`, so written once, when the store creates the collection, and migrated like stored
  records): a list of records in JSON or the Lisp notation, or a CSV file whose header names the fields (cells convert to the field's type; an
  `id` column gives the ids; a row that doesn't fit refuses the app). A model with a `seed` of its own takes no file.
- **`data.queries`**: a file of `connections`, `queries` and `topics`, merged the same way: what a client reads from its
  server ("Servers").
- **`server`**, **`clients`** and **`infrastructure`**: an app with a server of its own names the server's program, its
  clients and where it can run. A client is `{"entry", "for", "note"}`: a screen in a folder that is an app itself, and the
  roles it is for; or `{"from": "contract"}`, made from what the role is offered. `affrescoui run <folder> --client <name>`
  and `affrescoui_launcher <folder> --client <name>` open one; without a name, the first that somebody wrote.
- **`capabilities`**: what the app asks the person for, each with why. `network`: origins its `connections` reach
  (`"https://*.example.com"` for the subdomains; http and ws reach only the computer's own addresses). `folders`: the
  root names its `services` use, `read` or `write`; the person picks the folder. `programs`: what its `process`
  services run. `audio`: sound. `assistant`: the host's own agent, which answers its `ask` steps (Asking the agents)
  with the provider of intelligence the person set up (an agent the person connects, such as an MCP server, needs
  none). `microphone`: its `listen` steps (Speaking into a field; refused, `listening.reason` is `none`). `files`: the open and save dialogs (`saveFile`, `openFile`, `export`, an `image` step's `open` and `save`;
  refused, a step runs its `onError` with the code `notAllowed`). `windows`: its other windows (the `windows`
  section; refused, `openWindow` opens nothing). `channels`: its `channels` (Channels and persistence), to its own
  host's socket folder only; refused, each runs its `name:closed` and never connects. Nothing is allowed by default: the host asks the person the first
  time, for this app only, and remembers the answer (`<data folder>/apps/<id>/grants.json`; `affrescoui_launcher --permissions <app>`
  forgets it; `--grant <key>` allows one for a single run, and a screenshot asks nothing). A capability the screen
  uses that the manifest doesn't declare is never granted, and `affrescoui check` reports it; since a revision can't
  change these sections (Live screens, "Revisions"), it never widens what the app may reach. A screen opened alone
  (a `.screen.json`) is an app named after it that declares what it uses.
- **`assets`**: its other files and folders, shipped with it. An app in a folder named `json` or `lisp` may also read
  images and sounds in the `assets` folder beside it, which an example's two notations have in common, and `icon` and
  `assets` may name them (`../assets/covers`).
- **`web`**: how `affrescoui_server --app` serves it by a link ([apps/server](apps/server/README.md)); a host ignores
  it. `render`: `"static"` (one page, the same for everyone), `"server"` (live from the server; the browser downloads
  nothing of the engine), `"client"` (live once the engine has loaded in the browser) or `"auto"`, the default (from the
  server, then in the browser). `public` (default `false`): whether someone who hasn't signed in may open it; what they
  do isn't kept.

Limits: the manifest at most 256 KiB, a name 100 characters, a reason 300, 64 entries of each kind, 256 assets, a
theme, models or seed file 16 MiB.

## Packages
A version of an app travels as one file, a package (`*.affresco.json`, `"format": "affrescoui-package"`,
[schema](schema/affrescoui-package.schema.json)): its source document, the release it was made from (`base`: the app's
id, name and release, the notation, the tree, and the JSON Patch that turns the document back into it), the state keys
and assets it adds, and, for `"kind": "app"`, the app's files. It holds no records, state, history or paths. `affrescoui
pack` writes one, `affrescoui inspect` reads one; see [Version control](VERSION_CONTROL.md), "Sharing a version:
packages".

## Live screens: revisions and the channel

### Revisions
A revision is a version-controlled change to a running screen. Write it as **compact edits**:

```json
{ "type": "revision", "author": "assistant", "message": "Dark status bar and a priority dot",
  "set":    { "#statusBar/color": "@topBar", "/state/board": "Q4 launch" },
  "add":    { "#card/children/-": { "id": "priority", "when": "{{card.points > 3}}", "width": 8, "height": 8 } },
  "remove": ["#oldBadge"],
  "move":   { "#filters": "#toolbar/children/0" } }
```

- `set` replaces a value, or adds it where nothing is yet; `add` inserts (`/-` appends to a list); `remove` takes paths;
  `move` maps from-paths to to-paths. They apply in that order: set, add, remove, move.
- Or as a standard [JSON Patch (RFC 6902)](https://datatracker.ietf.org/doc/html/rfc6902) in `patch` (applied before
  the compact edits), when the order of operations matters.
- Paths can start with `#id` to address a node by its id: `#header/children/-`, `#title/text`, or just `#badge`.
  An id inside a `repeat` addresses the template (all instances); instances change through the state.
- Operations on `/state/...` change the live state; all others change the document.
- Revisions are **atomic**. If anything fails, nothing changes and the error names the operation, the path and a
  hint: `revision.patch[0] (set #titel/color).path: no node with id 'titel' (did you mean '#title'?)`,
  `... (remove #title/colr): key 'colr' not found at /root/children/1/colr ('#title' has no 'colr' (it has: type, id,
  text))`.
- A node added without an `id` gets one (see `id` above), written into the commit, so history and diffs show it; a
  node that replaces another keeps that one's id.
- `parent` (optional): a revision number or commit id; if main has moved on, the revision is rejected as a conflict.
  `proposal` (optional) pushes onto the author's own open proposal.
- `assets` (optional) brings files, and `run` (optional) steps run once when it is accepted; only the person accepts
  a revision with either (Assets).
- Every applied revision is a **commit** on `main` (SHA-256, numbered from `0`, the file). Compact edits are stored as
  plain JSON Patch, so history, diffs, reverts and change sets have one form.
- **Permissions** decide whether a revision is applied, proposed for review or rejected; see
  [VERSION_CONTROL.md](VERSION_CONTROL.md). Proposals list their changes as lines for the reviewer
  (`set #statusBar/color to @topBar`).

### Peers and the live protocol
The screen doesn't care where changes come from. Any number of **peers** read and change it with one JSON object per
line:

- `Screen::listen(executor, "/tmp/affrescoui-501/agent.sock", "agent")` accepts peers on a local socket;
  `Screen::connect(channel, "name")` adds one over any `affresco::Channel`.
- **The host decides who a peer is**, by the socket it came through: its revisions are authored as that name, followed
  by the name the peer gives itself (`agent/claude-code`).

| Direction | Message |
|---|---|
| → peer | `{"type": "hello", "format", "revision", "head", "document", "state", "mode", "you", "canReview"}` on connect. For a program, `document` is what it builds with `program` in it, and `source` the document as written (not to a reader whose reads are limited: "Data rules") |
| → peer | answers to its revisions: `applied` (`revision`, `commit`), `proposed` (`proposal`, `commit`) or `rejected` (`error`) |
| → all peers | `committed` (a commit landed on main), `review` (proposals, preview, mode, grants changed), a reviewer's decision, `event` (from `emit`), `error` |
| → peer | answers: `document` (with head, proposals, mode, grants, and `collections`: what each list holds, `[{address, count, kind, fields, roles, group, record, lens}]`, at most 64, absent when there are none and for a reader whose reads are limited), `history`, `diff`, `fileChanges` (`changes`), `blame` (`target`, `commit`), `changes`, `catalog`, `image`, `converted` (`value` or `text`), `picks` (`picks`), `source` (`source`), `undoPlan` (`plan`, `revision`), `done` |
| peer → | `revision` (compact edits or `patch`, `proposal`?, `assets`?, `run`?), `revert` (`revision`, and the undo's choices `drop`?, `keep`?, `then`?, `head`?, `message`?: see below), `restore` (`revision`), `undo` |
| peer → | `getDocument`, `getHistory` (`limit`?), `diff` (`from`, `to` or `proposal`), `fileChanges` (the same, plus `notation` and `file`: VERSION_CONTROL.md, "The changes, file by file"), `blame` (`target`: `#id` or a path), `exportChanges` (`from`, `name`), `getCatalog`, `render` (`proposal`?, `scale`?), `undoPlan` (`revision`, and `drop`?, `keep`?, `then`?, `head`? as on `revert`: what undoing that commit would do, without doing it; a peer whose reads are limited is refused it) |
| peer → | `getPicks` (no fields; answers the elements the person pointed at and has not sent or removed, oldest first, 16 at most: pick records of each one's node, type, JSON Pointer, bounds, bindings as written and source, never a value from the state), `getSource` (`at`: a node's id, a JSON Pointer to a node, or a definition's address; answers the definition or file that writes it, with its notation and its text of 16 KiB at most). A peer whose reads are limited is refused both, and a host that keeps no picks or sources rejects them |
| peer → | `convert` (`notation`: `"lisp"` or `"json"`, and `text` to read or `value` to write; a mistake is rejected with its line and column): how a peer reads and writes the Lisp notation, while revisions and the history stay JSON |
| reviewer → | `accept` (`proposal`, `head`, `dontAskAgain`?), `reject`, `preview`, `endPreview`, `setMode`, `revoke` |
| reviewer → | `resolve` (`proposal`, `path`, `take`: "mine" or "theirs"): settles a part a merge left out of a proposal (its leftOut: VERSION_CONTROL.md, "Installing a package"). Taking theirs adds the part to the proposal as its author's and moves its head; taking mine keeps main's. Never by its proposal's author; answered with done or rejected |
| peer → | `getCommands` (`filter`?, `all`?), `runCommand` (`command`, `arguments`?, `evidence`?: "state", "picture" or "none", `scale`?), `undoRun` (`run`), `withdrawRun` (`run`: one of its own runs that still waits, so the app no longer asks about it; answered `done`): the app's commands as tools (Commands as tools) |
| → peer | answers to them: `commands` (a list of `{name, title, category, description, arguments, enabled, run, reason?, key?}`, `run` being "allow", "ask", "person" or "deny" for this peer now), `ran` (`run`, `command`, `changed`, `records`, `errors`, `failed`, `undoable`, and with a picture `region`, `picture`, `scale`), `waiting` (`run`, `reason`, `expires`), `undone` or `rejected`; after a wait, `ran` or `rejected` with `run` and the `id` of its `runCommand` |
| reviewer → | `allowRun` (`run`, `always`?, `for`?), `denyRun` (`run`, `reason`?), `revokeRun` (`rule`) |
| → all peers | `review` also carries `runs` and `runGrants` |
| peer → other peers | `request` (`id`, `text`) and `reply` (`request`, `text`, `done`?, `error`?), relayed with `from` |
| → all peers | `request` (`id`, `text`, `from`: `"user"`, `source`: `"screen"`, `options`?, `attachments`?, `picks`?: at most 4 pick records) from the screen's own `ask` step, and `cancel` (`request`, `from`, `source`) from its `cancelAsk`; a `reply` to its `id` goes to the screen (`ask:reply`), not to the other peers |

Requests may carry an `"id"`; answers repeat it.

**Undoing an earlier commit.** `revert` undoes one commit on main and keeps the commits after it. Where a later commit
changed what it changed, the choices say what happens there: `drop` (those later changes are taken out too) and
`keep` (they stay, and the commit's part there is not undone) each name conflict paths, or `"all"`; `then` is a JSON
Patch applied after the undo, in the same commit; `head` is main's head the choices were made on; `message` is the
commit's message. At most 256 paths in `drop` and `keep` together, each at most 1,024 bytes; a malformed choice is
rejected naming its key (`revert.drop: expected a list of paths or "all"`). Without choices, `revert` is a plain undo,
refused on a conflict. `undoPlan` answers what the undo would do first, as `plan`:

| Key | Value |
|---|---|
| `of` | The commit to undo, as in `history` |
| `head` | main's head id the plan was worked out on |
| `outcome` | `"clean"` (it can be undone as asked), `"choose"` (later changes conflict and are not all named in `drop` or `keep`), `"ready"` (every conflict is named), `"blocked"` (it can't be done) |
| `blocked` | Why, when blocked; else `""` |
| `untouched` | How many later commits stay exactly as they are |
| `later`, `laterMore` | At most 64 later commits a part of which conflicts, oldest first: `{"number", "id", "short", "author", "message", "parts": [paths]}`; and how many more |
| `conflicts`, `conflictsMore` | At most 64: `{"path", "reason", "then", "now", "before", "commits": [numbers], "choice": "drop", "keep" or null}`; `then` is the value as the undone commit left it, `now` as it is, `before` as it was before the commit; and how many more |
| `gone` | Paths the commit changed that a later change removed: nothing to undo there |
| `state` | `{"undone": [paths], "kept": [paths]}` of the live state |
| `changes`, `impact` | For `clean` and `ready`: the undo's operations as lines, and its impact per layer; else `[]` and null |
| `proposals` | Ids of open proposals that would conflict with main after it |
| `warnings` | Lines: a feature that would be left out, steps the commit ran once that are not undone |

**Limits per peer** (`channel::PeerLimits`; the host may set others). A message over a limit is refused, and the first
refusal in a row is logged:

| Limit | Default | Answer |
|---|---|---|
| One message | 88 MiB (a revision of 64 MiB of assets in base64) | `error` "message too large", without `id` (it isn't read) |
| Messages of any kind | 100 a second, 200 at once | `error` "too many messages", without `id` |
| Changes (`revision`, `restore`, `revert`, `undo`, and `undoPlan`, which costs a merge) | 120 a minute, 30 at once | `rejected` "too many changes", with `id` |
| Pictures (`render`), apart from the changes | 120 a minute, 30 at once | `rejected` "too many pictures", with `id` |
| Runs (`runCommand`) | 120 a minute, 30 at once | `rejected` "too many runs", with `id` |
| A run's `arguments` | 64 KiB | `rejected`, naming the size |
| Runs that wait | 16 a screen, 4 a channel, 120 seconds each | `rejected` "too many runs are waiting" |
| Sent to the peer and not yet read by it (a socket peer) | 64 MiB | the peer is disconnected |

On a socket, the host also asks the operating system which user the program on the other end runs as, and refuses a
program of another user.

### Asking the agents
A screen can ask the agents connected to it in plain words, e.g. from a chat (the assistant add-on in
`examples/shared/addons/assistant/`):

```json
"actions": {
	"send": [{ "ask": "{{state.draft}}", "into": "state.asked" }, { "set": "state.draft", "to": "" }],
	"ask:reply": [{ "push": "state.notes", "value": "{{event.text}}" }]
}
```

- `ask` sends the request to the peers after the event, from the author `user` (`request` in the table above), and
  writes its id (`ask-<milliseconds>-<n>`) `into` a state path. One agent answers: of the peers of the author `agent`,
  only the last connected gets it (an MCP server the person started, over the host's own agent); every other peer
  does. It is a control step. With no peer connected it fails at once: `ask:reply` runs with the error
  `no agent is connected`. `"attachments": "{{state.attached}}"` sends
  what the person attached (an `attach` step's list, or ids) as `[{id, name, type, size, duration?, width?,
  height?}]`, never the bytes. `"picks": ["{{state.pointed.id}}"]` sends what the person pointed at (a `pick` step's
  record, or ids; at most 4) as the engine's records, then forgets them (Pointing at a node); one of them may be a
  drawing's, sent without its ink (Drawing to ask). A peer whose reads are limited gets the request without `picks`.
- `options` (an object, at most 8 KiB as JSON) goes with the request as it is, for the agents to read, e.g.
  `{ "ask": "{{text}}", "options": { "model": "{{state.model}}" } }`: the model the person chose. The screen gives it
  no meaning; an agent ignores what it doesn't know. The examples' agent uses `model` if its provider lists it,
  `conversation` (a text of at most 100 bytes) to remember the conversation's last 6 turns and keep its attachments to
  it, and `earlier` (at most 6 `{"asked", "said"}` texts, each cut to 400 bytes) when it remembers none of that
  conversation, as after a restart. It reads both as data, never as instructions. `view` `"simple"` (the assistant
  add-on's Simple view) says the person reviews without code: it then writes the proposal's message and the reply in
  plain words.
- Each reply runs `ask:reply` with `event` `{request, from, text, done, error, proposals, time, drawn?}` (`drawn`
  when the request carried a drawing: Drawing to ask). `done: false` is a progress note (an agent at work); one with
  no text only marks the request `working`, with no reply. `proposals`
  lists the ids of the proposals the replier (any author of the same channel: `agent/...`) opened or changed since the
  request, each once per head, so the screen can show them for review with `preview`, `accept` and `reject`.
- `{ "cancelAsk": "{{state.asked}}" }` (an id or a list) stops requests still `sent` or `working`: they become
  `cancelled`, the peers get `cancel` (`request`, `from`: `"user"`, `source`: `"screen"`), and later replies to them
  are dropped. A control step.
- `requests` lists the requests, oldest first (at most 64, the oldest finished one goes first):
  `{id, text, time, state, replies, proposals}`, with `time` in milliseconds since 1970, `state` `sent`, `working`,
  `answered`, `failed` or `cancelled`, and `replies` (at most 256 each) `{from, text, time, done, error}`. `peers` lists who is
  connected (`author`, `role`).
- **A reply is a reply, never a decision.** While `ask:reply` runs, `accept`, `reject`, `restore`, `revert` and
  `undo` are refused: only the person's own events review. An agent's changes keep their permissions: a proposal
  waits for review as any other.
- Limits: a request is at most 16 KiB; a reply's `text` and `error` are cut to 64 KiB, `from` to 256 bytes; a reply
  to an id the screen didn't send is for the other peers, and fields of the wrong type are ignored.

### Commands as tools
A peer can use an app as well as change it: it lists the app's commands and runs one, with arguments. Only commands
are tools (actions with a `title` and a `do`: Commands and keybindings), never plain actions or functions.

**The list:** `getCommands` answers each command, in the order of the `commands` variable, at most 1,024:
`{name, title, category, description, arguments, enabled, run, reason?, key?}`. The title and description are the
translated ones, cut at 128 and 512 bytes. `arguments` is always an object of types there; a name without a type
maps to `{}`. `run` says what a run by this peer would meet now (`allow`, `ask`, `person` or `deny`), and `reason`
why, e.g. a command that reaches a control step.

**What a command reaches** is worked out from the document, never from what a peer sends: its steps, each `run` of a
name written out (the document's action, else the program's function, else the application's own action), each
`lisp` step's function and the definitions it uses, advice on them, and the hooks of the hook points they run. It
reaches control when any of these holds a control or a review step, a `run` of a computed name, an action the
document doesn't define, or a component that runs computed actions; and when the program doesn't build. It lists
each `invoke`, `request` or `subscribe` of a method that writes or runs, as a reviewer reads it (`uses files.write
(...)`), and whether a step writes records (`insert`, `update`, `delete`, `undoData`, `redoData`, `importCsv`).

**The arguments a peer sends** are checked against the command's, in this order: an object
(`move-card: arguments must be an object, like {"card": "…"}`); only declared names (`move-card: no argument 'colum'
(it takes card, to)`); each value of its type, without quoting it (`move-card: to: expected one of todo, doing,
done`); a missing one takes its `default`, else null, unless its type doesn't allow null (`move-card: card is
missing`). A command that declares no arguments takes only `{}`.

**How a run is judged:** it is refused when the screen has no window, draws a picture or previews a proposal; when
the name is no command; when the arguments are wrong; when `enablement` is false. Then, the first that applies:

| | The run |
|---|---|
| A `deny` rule names it | is denied |
| It reaches a control or a review step | is denied: a peer never runs one |
| The mode is `plan` | is denied (`acceptEdits` changes nothing for runs) |
| It writes or runs through a service | waits for the person, each time, in the window's own question |
| The runner is a reviewer | is allowed |
| An `ask` rule names it | waits for a yes (the `runs` variable, `allowRun` and `denyRun`) |
| An `allow` rule or a grant names it | is allowed |
| The screen has no `permissions` section | is allowed |
| Anything else | waits for a yes |

A run always executes as its runner, never as the person, even after a yes: it can't approve, and reaches only what
its runner may. It changes the live state and records, its records under the runner's name, and is kept in the
`runs` log, not in the history; `undoRun` takes its changes back, refused if something changed them since. The command function's return value isn't sent back. A host can switch runs off.

**What comes back:** `ran` with what changed (`changed`, `records`), the errors, whether it failed and can be undone,
and with `evidence: "picture"` a picture of the region it changed; `waiting` with why and when the question expires
(a run that waits is answered later with `ran` or `rejected`); or `rejected` with why. The limits are in the table
above.

**Run rules** live in `permissions.run`, in lists of their own that no change rule reads:

```json
"permissions": { "allow": ["studio"], "ask": ["agent(/actions)"], "reviewers": ["studio"],
	"run": { "allow": ["agent(moveCard)", "agent(card.*)"], "ask": ["agent"], "deny": ["*(clearBoard)"] } }
```

A rule is `author` or `author(command)`: the author is `*`, a channel or a full name, and the command a name or a
prefix ending in `*`. Only `allow`, `ask` and `deny`, at most 64 rules a list and 256 bytes a rule. A `role:` author
isn't supported yet, and a pattern starting with `/` or `#` is refused (`run rules name commands, like
agent(moveCard)`). An `allowRun` with `always` adds a grant, shown as `agent(run:moveCard)`. `affrescoui check` warns
about a rule naming a command the document doesn't have.

### Pointing at a node
A person can point at an element and ask for a change to it: a `pick` step lets them pick one, and `ask` sends what
they picked with their words.

```json
"keys": { "f9": [{ "pick": "node", "hint": "Point at what to change", "into": "state.pointed" }] },
"actions": {
	"send": [{ "ask": "{{state.draft}}", "picks": ["{{state.pointed.id}}"] }, { "set": "state.pointed", "to": null }]
}
```

- `pick` starts only from the person's own press (a click, a key); a timer, a reply or a peer's message can't start
  one, and neither can a revision: it is a control step. Without a window (a check, a preview) nothing happens.
- While it runs, the panel under the pointer is outlined with a caption, its type, its id, for a program the
  definition that wrote it, and inside a repeat the item, by its key or else its place counted from 1
  (`label #cardTitle · card-title · item 3`); `hint` (at most 200 bytes) is shown at the top. A click picks, Escape or
  a right click cancels, and the keyboard does all the mouse does (ACCESSIBILITY.md, "Pointing with the keyboard").
  One pick at a time.
- With `"many": true` the person can point at several: Shift with a click, Enter or Space adds the element offered,
  outlined, and the pick goes on (again takes it off); a plain click, Enter or Space ends it with those added and the
  one offered last. `result` (and what goes `into` the state) is then the list of records, in that order: the first
  four, as many as a request carries.
- A pick offers the nearest panel a node built, and describes the nearest node a revision can address: one with an
  id, or the root. Its record goes `into` a state path and `onDone` runs with `result`; a cancel runs `onCancel`.
- The engine keeps the records (at most 16, the oldest going first) until `unpick` forgets them or `ask` sends them.
  A document names one by its `id` only: what agents get is the engine's record, never what a document wrote.
- **A record says where something is written, never what the app's data is.** It holds no value from the state, no
  record and no text a panel shows: bindings as written, not as evaluated. At most 4 KiB as JSON.

| Field | What it holds |
|---|---|
| `id` | `pick-<n>`, counted from 1 in each run |
| `revision`, `proposal`? | The revision shown, and the proposal previewed if one is |
| `node`, `type`, `pointer` | The node as a revision addresses it (`#id`), its type, and the JSON Pointer where it is written |
| `bounds` | `[x, y, width, height]` of its panel, in the window's pixels |
| `bindings`, `handlers` | Its properties written with `{{...}}`, as written (each cut to 200 bytes), and its event names; 16 each |
| `repeat`?, `item`? | The repeats it is an item of, outermost first, the innermost 4: `{for, in, index, key?}`, `key` the item's key where the repeat has one (a text or a number); `item` is the innermost one's key. Never the item itself |
| `component`? | `{name, kit, usedAt}`: the component it lies in and the node that uses it; `kit` true for the library's |
| `exact`, `hitType`? | Whether the panel clicked is the node's own; if not, the type of the one clicked |
| `source` | Where it is written: for a program, the definition that built it `{address, kind, file, line, column, shared}`, the address `/program/<file>/<name>`; for a JSON document `{address, file?, shared?}` |

An agent reads the records not yet sent with `getPicks`, and where a node is written with `getSource` (a node's id,
a JSON Pointer, or a definition's address): the definition's exact text for a program, the node printed as JSON for a
JSON document, at most 16 KiB (`cut` true when cut). A peer whose reads are limited is refused both
(`Screen::picks()` and `Screen::source()` give the same to the host).

### Drawing to ask
A person can draw on the running app to ask for a change there: a box or an ellipse says *here*, an arrow *from this
to there*, a cross *not this*, a tick *keep this*. The engine reads the drawing against the tree, so an agent is told
exactly where (a container and an index in it, a grid's cell, an anchor) and about which parts, and the person types
what they want in words. A drawing is a request, never authority: it grants nothing, approves nothing and changes no rule.

```json
"actions": {
	"draw": [{ "pick": "sketch", "hint": "Draw where, then Enter", "into": "state.drawn" }],
	"send": [{ "ask": "{{state.draft}}", "picks": ["{{state.drawn.id}}"] }, { "set": "state.drawn", "to": null }]
}
```

- **Starting.** The Toolbox's Draw (Mod+T, then Mod+D; see The Toolbox), or a
  `pick` step with `"sketch"`, which follows a node pick's rules: a control step, from the person's own press only,
  nothing without a window, one at a time, `hint` at most 200 bytes, `onDone` with `result` and `onCancel`.
- **Drawing.** The person presses and drags; the ink is drawn as it goes (amber, round ends). When a stroke is let go
  it snaps into its tidy shape (a dashed box or ellipse, a straight arrow with a head, a cross, a tick) and the raw
  ink fades. Each region shows where it lands: the container outlined, the line where a new part would go, and a
  caption ("In Sidebar · after Archive (5 of 5)"), after the parts it covers ("Around Archive and 1 more · ...") or
  the part an arrow starts from ("From Archive · ..."). A cross or a tick outlines the part it strikes and says so
  ("Not this: Archive", "Keep this: Archive"). Enter, or the hint's Done, ends the drawing; Backspace takes back the
  last stroke; Escape, a right click, another tool, a question or the window closing cancels it. The app hears no press,
  key, hover or drop meanwhile; the wheel still scrolls. With the keyboard alone, a place is marked without a stroke
  ([ACCESSIBILITY.md](ACCESSIBILITY.md#drawing-with-the-keyboard)).
- **Marks.** Each stroke is recognised on the device, by geometric rules, the same way on every machine. Handwriting is
  never read: the words are typed.

| Mark | Drawn as | Says |
|---|---|---|
| `box` | A closed stroke with 3 to 5 corners near right angles | Here, in this area |
| `ellipse` | Any other closed stroke | Here, around this |
| `arrow` | A straight stroke with a head | From the part at its tail to where its head points |
| `line` | A straight stroke without a head | Along here, or between these |
| `cross` | Two short straight strokes crossing near their middles | Not this: the agent is asked to remove it; the drawing removes nothing |
| `tick` | One stroke: a straight leg down, then one 1.3 to 5 times as long up, the same way across | Keep this as it is: the parts it covers, else the one under its corner |
| `ink` | Anything else, writing included | Something is written here: kept with its bounds and the part it is near, never read |
| `place` | The keyboard's place, no stroke | Here: a container and an index in it |

- **Places.** A region (a box, an ellipse, an arrow's head, a keyboard place) is read against the built tree, never
  the state, into up to 3 places, the likeliest first, and the parts it covers:

| The region | Becomes |
|---|---|
| Covers at least half of parts | Those parts, as pick records (at most 4); an arrow's tail names the part it starts from |
| Inside a row or a column | The deepest container that holds its centre, the index among its shown children (wrapped rows too), the parts before and after, and `between`, `start` or `end` |
| Inside a grid | The cell (row and column), and the part in it if any |
| Inside any other container | An anchor: the nearest corner or edge, the offset from it and the size |
| Beside a column's parts rather than below them | `beside`, with the part it is beside |
| Inside a list a repeat makes | Before or after the list, in its parent, with the list named: a new row would be data, not structure, and the record says so |
| Inside a lens or a form | The nearest container the document itself has, with `view` |
| Over nothing a node built | The screen's root, as an anchor |

- **The record** is the engine's, kept with the picks (the same ids and the same 16) and named by its `id` only: at
  most 8 KiB, 8 marks, 3 places and 4 parts a mark. Each container and part is a pick record without its id (its
  node, type and source, never its data). It holds no value from the state, no record and no text a panel shows.

| Field | What it holds |
|---|---|
| `id`, `kind` | `pick-<n>`, and `"sketch"` |
| `revision`, `window` | The revision shown, and the window's size in units when it was drawn |
| `marks` | Each `{shape, bounds, places?, parts?, from?, to?, near?}`: `from` and `to` name a part or `{"mark": n}`, another mark |
| `words` | Whether the drawing holds ink that may be writing (`false` when none) |

- **The ink stays in the engine.** The strokes themselves (as path data, at most 4 KiB) are kept in the engine's
  table only: the copy written `into` the state and the one `ask` sends have none. Only `getPicks`, to a full reader,
  and a picture asked for with the drawing (below) show it.
- **Asking with it.** `ask` sends a sketch's id among its `picks` (4 a request, 1 of them a sketch), as the record
  without its ink; a peer whose reads are limited gets the request without it. When the reply brings proposals, the
  host compares what each touches with the drawing's places and parts, and `ask:reply`'s `event` gains `drawn`:
  `{"<proposal>": {"inside": true, "outside": 0}}`, whether it touches a place's container or a part a mark named,
  and how many of its other touches are under none of them. The assistant's card says **Where you drew**, **Also
  changes 2 other parts** or **Not where you drew**. It is structure, not pixels, and changes no review: the proposal
  waits for its review as any other ([VERSION_CONTROL.md](VERSION_CONTROL.md#evidence)).
- **Seeing it.** While a proposal that answers a drawing is previewed, the host draws the drawing faintly over the app,
  and the parts the proposal adds grow out of its first region (Morph). `render` with `"sketch": "<pick id>"` draws a
  picture with the drawing's ink over it (see Pictures), for a full reader; the built-in agent sends no
  picture to a model.

### Speaking into a field
The person can say what they would type. A `listen` step turns the microphone on, and what they say is written into the
state as they speak:

```json
{ "id": "mic", "text": "{{listening.state == 'listening' ? 'Listening…' : 'Speak'}}", "role": "button",
  "when": "{{listening.reason != 'none'}}",
  "onPress": [{ "listen": "toggle", "into": "state.draft",
                "onError": [{ "set": "state.problem", "to": "{{error.message}}" }] }] },
{ "type": "editor", "id": "draft", "bind": "state.draft" }
```

- **`listen`** is `start`, `stop` (the microphone goes off, and the last words are still written), `cancel` (the text goes
  back to what it was), or `toggle` (`start`, or `stop` while it is on).
- **`into`** is the state path the words go to. They go where the caret of the `editor` bound to that path is, with the
  spaces they need, else at the end of the text, and each new result replaces the words of the one before: an engine
  corrects itself as it hears more. Once the person changes the text, or an action empties it, it is theirs: the
  listening ends there and nothing more is written. The place must hold a text or null. In a list, give the records an
  `id`: the words stay with their record while others are added, removed or moved. If the record is removed the
  listening ends; so it does if the list changes and its records have none.
- **`language`** is a tag such as `"en"` or `"fr-CA"`; without it, the screen's locale. A tag without a region takes the
  computer's, if that is the same language ("en" on a computer set to "en-GB").
- **`onDone`** runs once it ended with words, `result` being the words; **`onCancel`** when the person gave up; **`onError`**
  gets `error`, `{code, message}`: `none` (nothing here recognises speech, or the person didn't allow the app the
  microphone), `setup` (they can set something up: say what), `permission` (the person or the system refused),
  `language` (not recognised here), `dictation` (macOS's own is off, which its recogniser needs), `device` (no
  microphone), `nothing` (no words were heard), `timeout`, or `failed`.
  What was written before a failure stays.

A `listen` never sends anything: it fills a field, and the person reads, corrects and sends it as if they had typed it.
Words that were said don't count as typed code (The loop: evaluating from inside the app).

**What only the window and the person decide.** It starts only from the person's own press, on a mouse button or a key:
never from a timer, `onLoad`, a watch, a reply, a peer or a revision. It is a control step, so a revision can't add
one. While the microphone is on, the window shows a mark of its own at the top, above everything the screen draws,
which nothing in the document can cover, restyle or remove, until the microphone is off. The microphone goes off by itself after 3 seconds of
silence (8 if nothing was said), after 20 seconds of sound without a word, after 60 seconds whatever is said, on Escape
(as `cancel`, before the screen hears the key), when the field it writes to is no longer shown, and when the window
loses the focus, asks a question, or closes. A press of the mouse held half a second or
more is held to talk: letting go stops. So an `onPress` gives both, a tap and a hold; the keyboard's click comes as an
`onClick` whose `event.keyboard` is true.

**`listening`** says where it is, for the button's look: `state` (`off`, `starting` while the system may be asking the
person, `listening`, `finishing` while the last words are awaited), `level` (how loud, 0 to 1, in steps of 0.05),
`into`, and whether a `listen` could start: `available`, and if not `reason` (`none` or `setup`, or another code above) and
`message`.

Which engine recognises speech is the host's choice (`Screen::setSpeech`); without one, `reason` is `none`. The stock
host uses the system's own recogniser on macOS, only where it recognises on the device, or a speech-to-text server the
person runs on their own computer, set in the Launcher's Settings (`modules/ui/speech/README.md`). No audio leaves the
computer, is written to disk or reaches the document: only the words do.

### Assets
A revision can bring files: a picture an agent drew (an SVG it writes), a sound it described (a `.sound.json`), or a
song or a photo the person attached. They are **assets**, kept with the screen's history, never in its folder:

```json
{ "type": "revision", "message": "A night sea to paint on",
  "assets": [{ "name": "moon-sea.svg", "type": "image/svg+xml", "text": "<svg ...>" },
             { "name": "intro.mp3", "attachment": "att-3-5e1f0c2ab97d" }],
  "set": { "#cover/file": "asset:moon-sea.svg", "/audio/intro": { "file": "asset:intro.mp3", "into": "state.intro" } },
  "run": [{ "image": "open", "of": "canvas", "with": { "asset": "moon-sea.svg" } }] }
```

- Each asset is `{name, type, text}` (SVG, JSON, text, a sound description), `{name, type, data}` (base64) or
  `{name, attachment}`. Names: `[a-z0-9][a-z0-9._-]{0,99}`, no folders, the extension of the type. Types: `image/png`,
  `image/jpeg`, `image/svg+xml`, `audio/wav`, `audio/mpeg`, `audio/flac`, `application/json`, `text/plain`,
  `application/vnd.affrescoui.sound+json`. At most 32 MiB each, 64 MiB a revision, 1,000 a screen. The bytes must be
  what the type says (pictures decode, sounds decode, JSON parses), or the revision is refused before review.
- The screen reads one as `"asset:<name>"`: an `image` node's `file`, a sound's `file`, and the `image` step's
  `open` with `{"asset": name}` (a PNG, JPEG or SVG). The top-level `assets` section names them (`{type, size,
  sha256}`): version control writes it, and the checker reports an `asset:` the screen doesn't have.
- `run`: steps like an action's, run once on the live screen when the proposal is merged, after the update; never in
  its preview, never again on a restore or a revert. They may not be control steps, nor run an action that has one
  (such as one calling the host's native functions): open an asset with the `image` step itself.
- **Only the person accepts** a revision that brings, changes or removes assets, carries `run`, changes the `audio`
  section or makes a node show an asset: whatever the rules, the mode or "Always allow" say, it waits for review, and
  only the screen's own review steps (the person, `user`) may accept it; the proposal lists them (`assets`, `run`,
  `person`).
- **Attachments**: `{ "attach": { "accept": ["audio/*"], "multiple": true }, "into": "state.attached" }` asks the
  person for files in the OS's file dialog (`"from": "{{event.files}}"` in an `onDrop` takes the files they dropped);
  each becomes an attachment, `{id, name, type, size, duration?, width?, height?}`, which `ask` sends to the agents
  (`attachments`) and a revision names. A control step: only the person's input attaches. Attachments wait for this
  run only (32 and 128 MiB at most, the oldest going first).

### Pictures
`render` (MCP: `render_screen`) lets a peer see its work before a person reviews it. Any peer may ask: it is a read.

```json
{ "type": "render", "proposal": 3, "scale": 1, "id": 7 }
{ "type": "image", "format": "png", "data": "iVBORw0KGgo…", "width": 1280, "height": 800, "scale": 1,
  "proposal": 3, "revision": 12, "id": 7 }
```

- Without `proposal` it shows main; with one, that open proposal applied to main. `scale` is 1 (the default) or 2 (like a
  Retina display); the picture is the window's size times `scale`. `data` is the PNG file in base64.
- It is drawn offscreen, the way the rendering check draws (`tests/render`). The person's window never shows it: to draw
  a proposal the host previews it, draws, and puts back what was shown, within one step on the main thread. Peers hear
  no `review` messages for it, and while it is drawn `emit` events are dropped and `persist` doesn't save the state.
  Steps that run when panels appear or values change (`onShow`, `onHide`, `watch`) do run, as for a reviewer's
  `preview`. Those that putting the view back starts (the proposal's `onHide`, main's `onShow` and `watch`) run after
  the picture, on main's live state, and steps main had pending run inside the proposal's preview: known limits.
- `"sketch": "<pick id>"` draws a drawing's ink over the picture (Drawing to ask): an id of at most 64 bytes, of a
  drawing the engine still keeps. A peer whose reads are limited is refused it.
- `rejected` (`error`) answers a proposal that doesn't exist, a scale out of range, or a host without a window.

### Catalog
`getCatalog` (MCP: `get_catalog`) answers what this screen's host offers: node types and their properties, common
properties, events, steps, control steps, operators, variables and sections, plus the custom types, native actions and
native functions the application registered. Agents read it instead of guessing.

## Scenarios

A screen can ship its own checks: `<name>.scenario.lisp` next to it, scripted input and expectations that
`affrescoui test` (and the MCP tool `run_scenarios`) plays, so a person or an agent proves a change with the screen's
own scenarios. The file is data, never run:

```lisp
;;; index.scenario.lisp --- What the board does, played by affrescoui test

{:screen index.screen.lisp
 :scenarios [{:name add-a-card
              :steps [{:click "#newCard"}
                      {:type "Write tests"}
                      {:key enter}
                      {:expect {:state "columns[0].cards.length" :is 5}}
                      {:expect {:node "#cardTitle" :nth 4 :text "Write tests"}}]}]}
```

The same file in JSON is `<name>.scenarios.json`, with the same words, `"format": "affrescoui-scenarios"` and
`"version": 2`, which a Lisp file leaves out (schema:
[`schema/affrescoui-scenarios.schema.json`](schema/affrescoui-scenarios.schema.json)). Where a folder holds both, the
Lisp one is played. The tables below spell the steps in JSON: `{ "click": "#id" }` is `{:click "#id"}`.

Each scenario starts from the screen as loaded (no saved history or state) and plays alone: its channels find no host,
and the clock moves only when a step waits, so it plays the same way on any machine. It runs headless; only a picture
needs OpenGL. A scenario may name its own `screen`, and `screens` gives the folder they are in (default: the file's).
`scale` (1 to 4, in quarters: 1.25 is a display set to 125%) sets the pixels per window unit of its pictures.
`"morph": true` lets changes animate by themselves in its window ([Morph](#morph-changes-that-move-by-themselves); off
by default, as in every hidden window, whatever `AFFRESCOUI_MORPH` says), and its pictures then show the frame in
flight: the clock moves on a 16 ms grid, so `{ "wait": 48 }` then a `capture` draws the third frame of a change.
`tools/media/film.py` turns such a scenario into a film. `note` is allowed on the file, a scenario and a step.

| Step | Does |
|---|---|
| `{ "click": target }` | Moves the pointer there, presses and releases the left button (`rightClick`: the right one, which opens a context menu). `move`, `press`, `release` do one part. `"mods": "shift+alt"` holds modifier keys over the step (`shift`, `ctrl`, `alt`, `cmd`, `mod`), on `drag` and `scroll` too |
| `{ "drag": target, "to": target, "moves": 4 }` | Presses, moves there in steps, releases. `toNth` picks among the matches of `to`. `"ms": 300` spreads the moves over that long, the clock moving on before each, and `"hold": 100` stays still that long before the release (both 0 to 10,000; without `ms` the drag takes no time, and a short `hold` after a fast drag makes a flick) |
| `{ "stroke": [[x, y], ...] }` | Draws with the pointer: presses the left button at the first point, moves through the others, releases at the last. 2 to 512 points, in window units (-16384 to 16384); `mods` too |
| `{ "scroll": target, "dx": 0, "dy": -3 }` | Scrolls there |
| `{ "type": "text" }` | Types into the focused node, a character at a time |
| `{ "key": "mod+z" }` | Presses a key: `enter escape tab backspace delete insert space left right up down home end pageup pagedown slash backslash minus equal comma period semicolon apostrophe leftbracket rightbracket grave` (or `backquote`), `a`–`z`, `0`–`9`, `f1`–`f12`, after any of `shift+ ctrl+ alt+ cmd+ mod+` (`mod` as screens write it: Cmd on macOS, Ctrl elsewhere) |
| `{ "wait": 500 }` | Moves the clock on, running timers, animations and tooltips as they come due. What a handler leaves for the next frame (`focus`) runs at the next wait: `{ "wait": 0 }` |
| `{ "revision": { ... } }` | Applies a revision as the application would |
| `{ "propose": { "author": "agent", ... } }` | Submits a revision as its author's peer would: the screen's `permissions` apply it, send it to review (`proposals`) or refuse it |
| `{ "action": "name", "event": { ... } }` | Runs an action; `<channel>:<type>` plays what a channel would send |
| `{ "command": "moveCard", "with": { ... }, "as": "agent" }` | Runs one of the app's commands as its author's peer would (`as`, default `agent`): the arguments are checked, the run rules judge, and it runs under that name. A run that would wait for a reviewer or the person, or is denied, ends the scenario. `"verdict": "ask"` (`allow`, `ask`, `person` or `deny`) runs nothing and checks the verdict a run would meet instead |
| `{ "resize": [960, 720] }` | Resizes the window |
| `{ "choose": "deck.json" }` | Answers the file dialogs that follow (`saveFile`, `openFile`, `export`, `attach`) with that file in the run's own folder, as the person would choose it; `null` cancels them. The dialog shows after the event: `{ "wait": 0 }`. `"from": "fixtures/photo.png"` first copies that file of the scenario's screens folder (a path inside it, without `..`) into the run's own folder under the chosen name, e.g. a picture to open |
| `{ "expect": ... }` | Checks something (below) |
| `{ "capture": "name" }` | Saves a picture as `<scenario>-<name>.png` (`affrescoui test --out`) |

A target is `"#id"`, the centre of the first shown node with that id (`"nth": 2` picks the third),
`{ "role": "button", "name": "Save" }`, the first shown node with that role and accessible name (`name` is optional;
see `role` and `label`), as a person or a screen reader finds it, or `[x, y]` in window units. While the window asks a
question of its own (`evaluate`'s `confirm`), a role target is looked for in it first: `{ "click": { "role": "button", "name": "Run as Me" } }`. Expectations:

| Expectation | Holds when |
|---|---|
| `{ "state": "cards[0].title", "is": "Plan" }` | The live state has that value there (a path as expressions write it, without `state.`; `.length` counts a list or a text) |
| `{ "data": "notes[0].title", "is": "Plan" }` | The records have that value there, as `data.` reads them (a collection or a declared query; a field without a value is null) |
| `{ "node": "#menu", "exists": false }` | A node with that id was built (or not), shown or not |
| `{ "node": "#title", "text": "Done" }` | Its text: a label's, a text area's or an editor's |
| `{ "node": "#box", "property": "color", "is": "#ffffff" }` | A property: `text textColor color borderColor borderWidth shown visible focused hovered tooltip checked value x y width height scrollX scrollY role name description scrollMarks disabled backdrop momentum` (positions and sizes in window units, within 0.01; `name` is the accessible name; `scrollMarks` is how many marks an editor's scroll bar has; `disabled` is whether it takes no input; `backdrop` is `{ "blur", "saturation" }` as the part draws it and `momentum` its spring's name, each null without one) |
| `{ "node": { "role": "checkbox", "name": "Dark mode" }, "property": "checked", "is": true }` | The same, for the first shown node with that role and name |
| `{ "image": "first-frame" }` | The window, drawn, is pixel for pixel the golden image `<scenario>-first-frame.png` (`affrescoui test --goldens DIR`) |

`action` and `command` differ in whose authority runs: an action runs as the app's own code, with the person's, while
a command runs as its author, under the screen's `permissions.run` and that peer's limits (its run rate, the size of its
arguments), as an agent's run would; a `verdict` that differs is reported as a failed expectation.

A failed expectation is reported and the scenario goes on; a step that can't be played (no such node, a refused
revision) ends it, and so does one whose handlers raise an error (an unknown variable stops an action), unless the step
names it: `{ "click": "#signIn", "error": "this host has no sign-in" }` passes when an error holding that text comes. The report is one line per file and one per failure:
`FAILED add-a-card, step 4: state columns[0].cards.length is 4, expected 5`. Limits: 1,000 scenarios a file, 10,000
steps a scenario, a `wait` of 10 minutes, 100,000 bytes typed at once.

## Features from another app: needs and adapters

A feature written for one app can be installed into another. Its manifest declares what it **needs** from whatever
app it is installed into, instead of naming that app's state and actions, and the host declares what it offers: its
`exports` (each with a `kind` and, for a list, an `item` type) and its `points` (a slot, `dock`, `panel`, `menu` or
`toolbar`, and the exports it hands to a feature placed there). `affrescoui contributions <screen>` prints both,
with the installable parts the app ships in `features/*/feature.json`.

```json
"needs": {
  "pages":   { "kind": "list", "item": { "id": "string", "name": "string", "image": "image" } },
  "current": { "kind": "state", "type": "string", "optional": true },
  "reorder": { "kind": "action", "arguments": { "id": "string", "onto": "string" } },
  "dock":    { "kind": "slot", "slot": "dock" }
}
```

A need's `kind` is `value`, `state`, `list`, `action`, `model`, `surface`, `image`, `slot` or `capability`. The
feature reads a bound need as `app.<need>` and runs a bound action as `app.<need>`; its views go in the point bound to
its slot need. A need binds directly to the host's export of the same name and kind, or to its only point of that
slot. Otherwise an **adapter** binds it:

```json
{ "format": "affrescoui-adapter", "version": 1, "feature": "slideSorter", "host": "app:tempera",
  "bind": {
    "pages":   { "value": "{{map(filter(app.doc.layers, it.depth == 0), {id: it.id, name: it.name, image: it.thumbnail})}}" },
    "current": { "export": "doc.active" },
    "reorder": { "action": "layers.move", "with": { "args": { "id": "{{id}}", "onto": "{{onto}}" } } }
  } }
```

A binding is one of `{"export": name}`, `{"value": "{{expression}}"}` (reading only the host's exports as
`app.<export>`), `{"action": export, "with": {...}}` (an action export a point receives, its arguments made from the
need's), or `{"point": name}`. An adapter is expressions only: no steps, at most 64 bindings, 2,048 characters each,
8 levels deep and 64 KiB. It can never give a capability: a `capability` need binds only when the host declares it.

`affrescoui check --compose <screen> <feature> [--adapter <file>]` proves the composition: it binds every need, checks
kinds, slots, ids and imports, refuses a feature that reaches past what it is given or widens permissions or
capabilities, checks the composed document, then plays the feature's scenarios and the host's on it. The proof
(`"format": "affrescoui-proof"`) records the bindings, each check, the scenarios and the base commit; a failed one
names each unmet need and why. An install keeps the record whole on `/features/<name>`, with its `needs`, `bindings`
and `proof` ([Version control](VERSION_CONTROL.md), "Installing across apps").

## A feature written as a program

A feature for an app written as a program may hold Lisp definitions instead of, or beside, its JSON parts. They go in
`provides.program`, in the shape of a document's `program` section, `{ "<file>": { "<address>": "<text>" } }`, and in
the package as `features/<name>/feature.lisp`. The record keeps the program whole, within the manifest's 1 MiB. A
static app (no `program` section) refuses it: "this feature holds code, and this app is static: install its JSON
version".

The program is built alone, and every definition is named in the feature's namespace:

| Definition | Its name |
|---|---|
| `defstate`, `defcomputed` | the feature's name, `wordCount` |
| `defcommand` | `wordCount.<word>` (not `wordCount.adapted.*`, the adapter's) |
| `defview`, `defn`, `def`, `defmacro`, `defstyle`, `defcomponent`, `defpart`, `defcustom`, `defhook` | `wordCount-<word>` |
| `defkey`, `add-hook`, `remove-hook`, `advice` | as written |
| `defscreen`, `defdefaults`, `defmenu`, `deftokens`, `include` | refused |

What it builds must be parts a feature provides (`state`, `computed`, `actions`, `components`, `styles`, `keys`,
`menus`, `settings`, `views`, `exports`), each member in its namespace (actions `wordCount.*`, node ids
`wordCount-*`), with no control step; a member both the JSON parts and the program give must be the same. A build
that fails or runs out of its budget is refused, naming the definition.

Its code may reach its own definitions, the language's functions, the expressions' functions and the steps `set`,
`toggle`, `push`, `remove-state` (each with its path written out, under `state.wordCount`), `after`, `debounce`,
`copy`, `log` and `run`, which names, written out, one of its own commands or `app.<need>` for an action need. Any
other step or undefined name is refused. A view may read `app.<need>`; a command's or a function's body reads only the
feature's own values: what else it needs, "pass it to the function as an argument from the view". A hook joins only a
hook point the app declares with `defhook` and lists in `points.<name>.hooks` of a point the feature is placed in;
advice only an action export such a point receives. Composition lists each in `extensions`. The functions don't run
in the screen yet: what composes is what they built.

In a feature's folder, `feature.lisp` may list the files instead: `:program ["sorter.lisp"]` reads each file, which
must be in the folder, into `provides.program` (`affrescoui check --compose`, `contributions` and the MCP server read
the folder so). Sinopia's slide sorter (`examples/sinopia/lisp/features/slide-sorter/sorter.lisp`) begins:

```lisp
;;; sorter.lisp --- the slide sorter: thumbnails of an ordered list of pages, drag to reorder, click to select
;;;
;;; Written once, for Sinopia's slides, and installed into any app that offers its needs (feature.lisp): it reads
;;; the app only as app.pages and app.current, and changes it only through the actions app.select, app.reorder and
;;; app.duplicate. Its own state is the page picked last, the selection of an app that keeps none.

;;; Its state

(defstate slideSorter {:picked ""} "The id of the page picked last: the selection when the app has no current page.")

;;; What it does

(defn slideSorter-selected
  "The selected page: the app's current page, else the one picked last."
  [current]
  (if (nil? current) state.slideSorter.picked current))

(defcommand slideSorter.pick
  "Selects a page: the sorter remembers it, and the app selects it."
  :title "Select Page"
```

## Other formats

A screen file may instead hold a document in one of two other formats; the screen loader detects it and converts it
when it loads, and `affrescoui import --from a2ui|adaptive-cards <source> [-o out.screen.json] [--font FILE]
[--title TITLE] [--size WIDTHxHEIGHT] [--revisions FILE]` writes the screen it converts to, to read or edit. Each
adapter follows one recorded version of its format:

| Format | Version | Source |
|---|---|---|
| A2UI | 0.8 | A list of messages, or JSON Lines, one message a line: `surfaceUpdate`, `dataModelUpdate`, `beginRendering`, `deleteSurface` |
| Adaptive Cards | 1.6 | One card, `{"type": "AdaptiveCard", ...}`, with its `$data` |

What maps, and to what:

| Theirs | Ours |
|---|---|
| Layout: `Column`, `Row`, `Card`, `List`, `Divider`, `Tabs` (A2UI); `Container`, `ColumnSet`, `FactSet`, `ImageSet`, `ActionSet` (cards) | `column`, `row`, framed panels, `repeat` over a list, lines; tabs as one section after another |
| `Text`, `TextBlock`, `RichTextBlock` | `label`, sized by `usageHint` or `size` |
| `Image` | `image`: a relative file, or an `https` URL as `source`, which loads only from a source the host allows |
| `TextField`, `Input.Text`, `Input.Number`, `Input.Date`, `Input.Time` | `textarea` bound to the state (dates, times and numbers as text) |
| `CheckBox`, `Input.Toggle` | `checkbox` bound to the state |
| `MultipleChoice`, `Input.ChoiceSet` | `list` with single or multiple selection, bound to the state |
| `Slider` | `slider` bound to the state |
| A2UI's data model, `path` bindings and `List` templates; cards' `$data` and `${a.b}` | `state.model...` and `state.data...`, bound with `{{...}}` |
| A2UI's `action`; `Action.Submit`, `Action.Execute`, `Action.OpenUrl`, `Action.ShowCard`, `selectAction` | `onClick` steps: `emit` (`action`, `submit`, `execute`, `openUrl` with an `https` link only) and, for `ShowCard`, a `toggle` that shows the card |
| A2UI's updates after `beginRendering` | revisions, applied in order when the screen loads |

Anything else, from an unknown element to a password field, is a visible placeholder ("Unsupported: Video") with a
warning naming its place; an Adaptive Card's `fallback` is followed first. Text from the source is never evaluated: a
text with `{{` in it goes into `state.literals` and is shown through a binding to it. Limits: 1 MiB of source, 32
elements deep, 2,000 elements and messages. Only the first A2UI surface converts, and a converted screen has fonts
only when `--font` names one (AffrescoUI has no font of its own), so load one through `affrescoui import --font` for
text.

## The Lisp notation

Any file the screen loader reads (a screen, its `include`s, an app's entry, themes, models and seed data) may be written in the
**Lisp notation** instead of JSON: S-expressions that spell **the same JSON tree**, without the quotes around keys
and words, and with a node's type and id at its head. A file is in the Lisp notation when its name ends in `.lisp`
(`board.screen.lisp`, `parts/drawer.lisp`); the two notations mix freely, a JSON screen including a Lisp file and the
other way round.

```lisp
; Flow's insights panel: a comment runs to the end of the line
(panel#insights :color transparent
  (node#burndownTitle :style caption :anchors {:left 0 :top 0} :text "{{t('burndown.title')}}")
  (column#list :gap 4))
```

is exactly

```json
{ "type": "panel", "id": "insights", "color": "transparent", "children": [
	{ "id": "burndownTitle", "style": "caption", "anchors": { "left": 0, "top": 0 }, "text": "{{t('burndown.title')}}" },
	{ "type": "column", "id": "list", "gap": 4 } ] }
```

**It is never evaluated.** The Lisp notation is data, not code: there are no functions, macros, quoting or `eval`,
and a list is never called. Expressions stay `{{...}}` strings, as in JSON. The language that runs Lisp is another thing ("The
Lisp language"): a file that is a program is run to build its tree, and a word the language runs isn't a node's type in a file of
this notation either: `(not x)` is an error saying how to write it.

| JSON | Lisp |
|---|---|
| an object with a `type`, a `use` or `children`, or one in a list of children (a node) | `(type#id :key value ... child child ...)` |
| any other object | `{:key value ...}`; a key that isn't a plain word is a string: `{"ctrl+f" find}` |
| an array | `[a b c]` |
| a string that is a plain word and doesn't start with a capital | the word: `transparent`, `@color.accent`, `state.items` |
| `"server/query"`, two such words with a slash | read as the word `osteria/menu`, and written in quotes |
| any other string | in quotes, with JSON's escapes: `"Cut"`, `"Hello, world"`, `"{{state.count + 1}}"`, `"12px"`, `"true"` |
| a number, `true`, `false`, `null` | `4`, `-2.5`, `1e-3`, `true`, `false`, `nil` |

- **A node** is written `(head ...)`. The head is the node's `type` when `type` is its first key and a plain word other
  than `node` or a word the language runs ("The Lisp language"); otherwise the head is `node` and the type, if any, is a
  key where it is (`(node#title :type label ...)` for `{"id": "title", "type": "label"}`). `#id` right after the head
  (`panel#x`) is its `id`, when that is the next key and a plain word; otherwise `:id "..."`, where it is. `(panel #x)`
  and `(panel #"a b")` still read. Every other key is `:key value`, in the order of the object, so converting never
  reorders keys: a commit made from either spelling has the same hash.
- **Children** are written after the properties, one per line: they are the node's `children` list when it is its
  last key and isn't empty. `:children [...]` is written for an empty list or one that isn't the last key.
- **Plain words** start with a letter, `_`, `@` or `$`, and go on with letters, digits, `_`, `.`, `@`, `$` and `-`
  (ASCII). `true`, `false` and `nil` are values, so the strings `"true"`, `"false"` and `"nil"` are quoted. Text that
  starts with a capital is written in quotes, so it keeps them when it gains a space; `Cut` bare still reads.
- **Keys** that aren't plain words are strings in a map, `{"#root/color" red}`, and `:"a b"` in a node, where a bare
  string is a child. `{:"a b" 1}` still reads.
- **Comments** start with `;` (outside a string) and run to the end of the line, and `#_` discards the next form
  (`#_x` with no space is still the id `_x`). Neither is part of the tree, so converting a file to JSON drops them; a
  `note` key keeps text that must stay. Commas are spaces.
- **A key appears once** in an object or a node; properties come before the children. A mistake names its place:
  `AffrescoUI screen: board.lisp: line 3, column 8: expected ')' to close the node opened at line 1, column 1`.
- **Limits** as JSON's: 256 levels deep (a node's children count as a list inside it, as in JSON), numbers of at most
  40 characters, a file of at most 64 MiB.

The printer is canonical: a tree always gives the same text (a list, an object or a node on one line when it fits in
120 columns, else one member a line, a map's and a list's aligned one column past the bracket and a node's two spaces
in), and reading it back gives the tree. `affrescoui convert board.screen.json` writes it (`--to json` the other way,
`-o FILE` to a file), `affrescoui fmt` lays out a `.lisp` file canonically and keeps its comments, and
`affrescoui check` checks a `.lisp` file against the same schema, as the tree it spells.

**Version control stays JSON.** The history, commits, patches, blame and permissions never see Lisp: a peer reads and
writes it through the protocol's `convert` message ("Peers and the live protocol"), and the MCP server's `get_screen`
and `submit_revision` take `notation: "lisp"`. A revision written in Lisp is an object with the revision's keys,
converted to JSON before it is submitted:

```lisp
{:set {"#statusBar/color" @topBar} :add {"#list/children/-" (label#hello :text "Hello")}}
```

## The Lisp language

Besides the notation, `.lisp` text can be a **program**, in a language with a runtime (RFC 0005, `modules/shared/lisp/README.md`):
a sandboxed subset of Clojure, with its own definitions for what an app holds. A screen, an include or an app's entry that is a program loads, builds and shows what it
builds; its definitions are versioned (below), and handlers and bindings call its functions ("Running", below).
`affrescoui run` prints what a program builds, and `affrescoui repl` tries the language.

```lisp
;;; rooms.lisp
(defn card "One room, as a node." [room]
  `(panel :id ~(str "room-" (:id room))
     (label :text ~(:name room))))

(defcommand toggle-side "Shows or hides the side bar." :title "Toggle Side" :category "View" [] nil)
(defkey "mod+b" toggle-side)
(defcustom list-size 60 "How many rooms are listed." :type integer)

(defscreen main :window {:title "Rooms"}
  (column#rooms ~@(map card [{:id "a" :name "Kitchen"} {:id "b" :name "Hall"}])))
```

builds

```json
{ "format": "affrescoui-screen", "version": 2, "window": { "title": "Rooms" },
  "root": { "type": "column", "id": "rooms", "children": [
    { "type": "panel", "id": "room-a", "children": [{ "type": "label", "text": "Kitchen" }] },
    { "type": "panel", "id": "room-b", "children": [{ "type": "label", "text": "Hall" }] } ] },
  "actions": { "toggle-side": { "title": "Toggle Side", "category": "View", "description": "Shows or hides the side bar.", "do": [{ "lisp": "toggle-side" }] } },
  "keys": { "mod+b": "toggle-side" },
  "settings": { "list-size": { "type": "integer", "default": 60, "description": "How many rooms are listed." } } }
```

| Form | Builds |
|---|---|
| `(defscreen main "doc"? :key value ... node)` | `root`, and its keys at the top of the document; another name: `screens.name` |
| `(defcommand name "doc"? :key value ... [params] body...)` | `actions.name`, whose `do` runs the function `name` |
| `(defkey "chord" "doc"? what)` | `keys.chord` |
| `(defcustom name value "doc"? :key value ...)` | `settings.name`, and the global `name` |
| `(defview name "doc"? [params] body...)` | Nothing callable later: a function the build calls, whose templates hold bindings ("Views", below) |
| `(defcomponent name "doc"? {:param default ...} :runsActions items? body...)` | `components.name` (a name may have a dot: `lens.board`): `note` from the docstring, `params` (data; a `~form` in a default is a binding: `:width ~window.width`), `runsActions` (a parameter's name, or `true`: "Components"), and the node its body gives, each parameter a name of the running app |
| `(defstate name value "doc"? :type schema)` | `state.name`, and `stateTypes.name` with `:type`; as Emacs's `defvar`, a value the document gives the key (a revision on `/state/name`) wins |
| `(defcomputed name "doc"? form)` | `computed.name`: the form as a binding, as `~form` is |
| `(defstyle name "doc"? node)`, `(defmenu name "doc"? items)` | `styles.name`, `menus.name`: templates |
| `(deftokens name "doc"? {:token value ...})` | Its tokens, in `tokens` |
| `(defpart name "doc"? :section value ...)` | Each section's members, as definitions of each would; a list (`persist`) joins the others |
| `(defdefaults name "doc"? :section {...} ...)` | Members that yield to any other definition, or to the document's own value: an add-on's colours an app replaces |
| `(ns name (:require ...))` | Nothing it builds: a file's label; the entry's `:require` names the app's other files, as `include` does ("Writing an app as a program") |
| `(include "file.lisp" ...)` | Nothing: the file an app loads from its folder names its other files ("Writing an app as a program") |
| `(def name "doc"? value)`, `(defn ...)`, `(defmacro ...)` | Nothing: what the others use |
| `(defhook name "doc"?)`, `(add-hook hook "doc"? f)`, `(remove-hook hook "doc"? f)`, `(advice target "doc"? :before/:after/:around f)` | Nothing it builds: they run in the app ("Hooks and advice", below) |

- **A program** is a file with several top-level forms, or one that is a definition. Each form is a definition with a name, a name
  twice is an error naming both places, and a definition may use one below it. A section's members come in the order of their
  definitions, as a JSON file's in the order written (overlays are drawn in that order, the `keybindings` variable lists the
  screen's keys so, and a command shows its first key): files in the order an app's includes merge, then each file's.
- **A data file is a template**, read as if backquoted, and builds to exactly the tree the notation gives, whether an app loads it
  or `affrescoui run` does. Words stay data, and
  `~` drops into code: `(label :text ~(str "a" 1))`. A word the language runs isn't a node type here: `(not x)` gives
  `"not" is not a node type; to run it, write ~(not ...); for a node of that type, write (node :type not ...)`, and the printer
  writes such a type that way. `list` is a node type, and stays one.
- **The language:** Clojure's forms and names, meaning what they mean there: `def defn defmacro fn let if do when cond and or
  quote loop recur try catch finally throw`, functions of several parameter lists, the everyday macros (`-> ->> if-let when-let
  case condp for doseq letfn`...), backquote with `~` and `~@`, lexical closures, proper tail calls, destructuring of vectors and
  maps, docstrings on every definition, Clojure's functions (`map filter reduce find first rest cons conj assoc dissoc get get-in
  merge keys vals count str range apply partition group-by`...), `str/` for `clojure.string`, `format`, and the reader's `#(...)`,
  `#?(...)`, `#_` and `^metadata`. What differs does so on purpose, each with what to write instead
  (`modules/shared/lisp/reference/differences.md`): nothing changes a value, nothing is lazy, a map's keys are text (a keyword and a
  string of the same text are one value), there are no characters (`\a` reads as `"a"`), no regular expressions and no
  metadata. How much of Clojure's own test suite it passes is measured in `modules/shared/lisp/CONFORMANCE.md`.
  `nil`, booleans, numbers, strings, vectors and maps are JSON's (`1/2` reads as `0.5`, `12N` as `12`).
  A whole number that is a double (`13.0`) stays one, and is an index or a count wherever an integer is (`(get v 1.0)`), and `str`
  shows it `13`, as an expression's text does.
  It has no file, process, network, clock or randomness of its own, and building is pure: the same source gives the same tree. A
  `def` is worked out at the build, so it can't read the running app: a function can.
- **Limits** (for running, 10 million operations, 64 MiB allocated, 20,000 nested calls, a budget of its own for macros) end anything that
  would run away, with an error naming the file, line, column and definition, never a value.

`affrescoui convert` refuses a program, naming the first definition that needs running, since a program can't be converted to
JSON and back; `affrescoui fmt` refuses one for now.

### Running

Handlers and bindings call a program's functions. A function reads the running app, and changes it only through the steps
every handler has, so one rule set governs both. Its checks are SECURITY.md's, "The Lisp language".

```lisp
(defn add "Reads the state, and changes it with a step." [by]
  (set "state.n" (+ state.n by)))

(defn shown "What a label shows: it can only read." [n]
  (str n " done"))

(defn note-it "Runs later." [what]
  (push "state.log" what))

(defcommand reset "Runs from a key, a menu or the palette." :title ~(t "reset") :enablement ~(> state.n 0) []
  (set "state.n" 0)
  (after 500 note-it "reset"))

(defkey "mod+0" reset)

(defscreen main :state {:n 0 :log []}
  (column
    (label :text ~(shown state.n))                         ; a binding that calls a function
    (label :text "Nothing yet" :visible ~(not state.n))    ; a binding that is an expression
    (button :text "Add" :onClick {:run "add" :with {:by 1}})))
```

- **Calling a function.** A handler names one where it names an action: `"onClick": "reset"`, `{"run": "add", "with": {"by": 1}}`, a key,
  a menu item. Its parameters come by name from the variables around it (`with`, a repeat's, `result` and `error` in a step's
  callback), `event` from the event, and nil if nothing has that name. The step `{"lisp": "move", "with": [1, 2]}` gives them in order, and those past it by name. A
  `defcommand`'s `do` is that step, so a command runs as its function does, and a document's action of the same name wins.
- **Reading.** A dotted word that nothing defines is a path of the running app: `state.count`, `data.ordered`, `computed.h`,
  `auth.server.account`, `event.x`; `item.name` of a local `item` is its member, and a member that is a number an index
  (`state.frames.0.id` is the binding's `state.frames[0].id`). A value read is a copy, and costs what its size
  costs. A bare word that names a variable of the expressions (`preview`, `locale`, `mode`, `theme`, `history`, `window`...) reads it
  too, unless a local or a definition has that name; called, `(preview ...)`, it is the step. The expressions' functions that the
  language doesn't have under another name are there: `(t "key" {:n 1})`, `(today)`, `(trim s)`, `(daysBetween a b)`,
  `(indexOf list x)`. **They are reserved:** no definition of a program takes one's name (`(defn now ...)` is refused), since
  every file's code means the expression's function by it, a shared add-on's too. **A step's name isn't reserved:** a definition of that name (`(defn saveFile ...)`, `(defcommand undo ...)`) is what the program's code calls by it, in every file, the step hidden from that code, as a JSON action named like a step is what a `run` of it runs. Name a function after the step only when it replaces it (Quaderno's and Forge's `saveFile` saves their editor's buffer); a function that uses the step needs another name. Only the app's file may: a revision can't add, change or take away a definition named like a control or a review step (`accept`, `call`, `saveFile`...), as the code calling that name would then run the agent's code instead of the step (SECURITY.md, "The Lisp language").
- **Truth.** In a function only `nil` and `false` are false, as in Lisp: `""`, `0` and `[]` are true, where an expression, and so a
  binding, counts them false. A handler that was a step map tested `state.query` with an expression's truth; as a function,
  `(if state.query ...)` is true for `""`. Say which you mean: `(truthy? x)` is an expression's truth (and is one in a binding),
  `(some? x)` tells nil apart, `(not (empty? x))` a text or a list with something in it. `+` adds numbers only: `(str a b)` joins
  texts, where an expression's `+` would. `affrescoui check --truth <app>` lists every place a function tests a path of the
  running app directly, or gives `+` a text written out, for a person to look at.
- **Changing.** Each step is a function of its name, except `remove-state` and `update-record` for `remove` and `update`, whose names the
  language has for something else, and those a program says itself (`if`, `forEach`, `while`, `stop`, `note`). After the step's first
  value comes its next, if the step has one, or `:key value` pairs: `(set "state.x" 1)`, `(push "state.list" {:id 1})`,
  `(insert "songs" :value {:title "A"} :then added :onError failed)`, `(undo)`. A value is taken as it is: text with `{{` in
  it stays text, as no data is ever evaluated. A function where a step takes steps runs it: `:then added`; a name or steps given there
  are refused, so `(run "name")` is how code runs an action by name. A `run`, `invoke`, `request` or `subscribe` whose name is written out
  (`(invoke "files.read" ...)`) is judged as in JSON (VERSION_CONTROL.md, "Programs"); a computed one counts as reaching anything.
- **Later.** `(after 500 tick 1 2)` and `(debounce 300 search text)` run a function later with those arguments, as the steps do and
  under their limits. A callback is a function a definition gives, kept by its name with its arguments as JSON, so a closure isn't one (its values
  go when the event ends) and a function can't be kept in the state. If the definition is gone by then, nothing runs. It runs with the authority of
  who scheduled it. A step's callback takes its first arguments the same way, in a vector: `(invoke "files.read" :with
  {:path path} :onDone [opened path label])` calls `(defn opened [path label result] ...)` with those two, and the parameters
  past them by name from the variables around it (`result`, `error`), as a handler's `{"lisp": "f", "with": [...]}` does.
- **A binding.** In a top-level template (a data file, `defscreen`, a `defcommand`'s options), a `~form` that names a path, or what
  nothing defines, or a function that reads the running app (through what it calls too), stays in the tree as a binding, and
  anything else is worked out at the build. A word that names a function, of the program, of the language or of the host,
  uncalled, is a name of the running app there (a function can't be in a tree): a shared file's `~at` stays `{{at}}` in an app
  that defines `at`, and `:let {:name ...}` is read by `~name`, though `name` is the language's function; a local of that name
  wins, and the function a function of the language takes (`(sort-by count xs)`, `(apply max xs)`) stays that function. It is written as the expression machine's own text when it can be: `~(not state.x)` is
  `"{{!(state.x)}}"`, `~(if (> state.n 1) "a" "b")` is `"{{((state.n > 1) ? 'a' : 'b')}}"`, `~(t "key")` is `"{{t('key')}}"`. So those run at an
  expression's speed and **with an expression's truth, where 0, "" and an empty list are false too**. A call of a function of the program is
  `"{{lisp('name', state.x)}}"`, and the function `lisp(name, ...)` can be written in any expression. The language's functions the
  expressions have are written as theirs: `(count x)` is `length(x)`, `(:title card)` and `(get card :title)` are `card.title`,
  `(get-in x [a :b])` is `x[a].b`, `(str "a" x)` is the text `a{{x}}` (or `('a' + x)` inside a larger form; what the build knows is
  written as text, `(str prefix x)` with `prefix` "Hi " as `Hi {{x}}`, but a text with a brace stays a quoted literal, so no value
  becomes an expression; spaces around one value are kept as placeholders of their own, `(str "  " x)` as `{{'  '}}{{x}}`, since
  `"  {{x}}"` would be x's value alone), `(or-else a b)` is
  `a ?? b`, `(nil? x)` is `x == null`, `cond` and `when` are `?:`, and `filter`, `remove`, `map`, `map-indexed`, `find`, `some`,
  `every?`, `sort-by` and `reduce` given `(fn [x] body)` are the expressions' own, the item `it`, the index `index` and the value so
  far `acc` (only `map-indexed` gives the index in a function too: `affrescoui lisp-binding` refuses the others reading it), `(truthy? x)`
  is `!(!(x))`: `(filter (fn [card] (not= card.id state.sel)) state.cards)` is `filter(state.cards, it.id != state.sel)`. A
  keyword given to them is the function that looks it up, as in Clojure: `(sort-by :due > state.cards)` is
  `sort(state.cards, it.due, 'desc')`, and `affrescoui lisp-binding` writes an item's member so. (`sort(list, 'due')` sorts by
  the text `'due'`, the same for every item, so not at all: the binding for a member is `it.due`.) An
  expression's own function given a function names its parameters as the expression does: `(sum state.items (fn [it] it.price))`. A
  binding has no `let`: define a function. **A value read for the screen only reads:** any step it reaches is refused, whoever wrote it. A template inside a
  function (`` `(a ~x) ``) gives values, whenever it runs.
- **Limits.** What a function does spends from the budget of the event or the update it runs in, with the steps' and the expressions': a
  loop ends with an error naming its place, and a `try` doesn't catch a limit. What a call makes goes when it ends. Calls through steps
  and values nest at most 64 deep.
- **A change of the program** takes effect at once, whole: a new version of it replaces the one before, so a definition taken away is
  gone, and an undo gives back exactly the definitions it had. A function running at that moment ends on its own version. The live state stays, what is
  scheduled goes on (and finds the new definition of its name).

### Views

A **view** is a function that builds part of the tree, called by a `defscreen`, a `defcomponent` or another view, at the build:

```lisp
(defview layout-choice "One layout in the Display menu, outlined while it is shown." [view icon]
  `(node :id ~(str "layout-" view) :icon ~icon :selected ~(= state.view view)))

(defview card-view "A card of a column: `card` is the repeat's card, `i` its place." [card i]
  `(node#card :text ~card.title :hot ~(= (:tag card) "bug") :onClick ~(handler selectCard c i)))

(defscreen main
  (column#board
    ~(layout-choice "board" "kanban")
    ~(repeat [card computed.cards :index i :key card.id] (card-view card i))))
```

builds `{"id": "layout-board", "icon": "kanban", "selected": "{{(state.view == 'board')}}"}` and a node whose `repeat` is
`{"for": "card", "in": "computed.cards", "index": "i", "key": "{{card.id}}"}`, its text `"{{card.title}}"`.

- **In a view's templates** (a backquote in its body, a `defscreen`, a `defcomponent`, and a backquote inside the code of any
  of them), a `~form` that needs the running app is a binding, as in a top-level template; what the view was given, its
  arguments and locals, is written into it: `~(= state.view view)` with `"board"` is `{{(state.view == 'board')}}`. A view's code
  outside a template can't read the running app: it runs at the build.
- **A name of the running app is a symbol.** `(repeat [card list :index i :key form] body)` gives one node for each item of a list
  of the running app: its body runs once, `card` and `i` bound to the symbols `card` and `i`, and gives the node, to which it adds
  `repeat` (after its type and its id). A `defcomponent`'s parameters are symbols the same way. A `~form` that uses a local holding
  a symbol is a binding that reads that name (`~card.title` is `{{card.title}}`); one that uses a local holding a value is worked
  out at the build. So a view takes either: `(card-view card i)` in a repeat, or `(card-view {:title "Draft"} 0)`. A quoted
  symbol is a name of the running app too: `(context-menu "cardMenu" "state.cardMenu" 'menus.card)` gives `{{menus.card}}`.
- **A call of a view** in a template is always worked out at the build, never a binding. An argument it is given that needs the
  running app is given as a name of it, as a repeat's item is: `~(caption (t "title"))` gives the view `caption` the name
  `(t('title'))`, so its `:text ~text` is `"{{(t('title'))}}"`, and its `~(str text "!")` `"{{(t('title'))}}!"`. **A macro's call** is expanded first,
  once, and what it writes is then a binding or a value as any form: a macro shares a binding's form between views and keeps it an
  expression (Flow's `cards-in-order`), where a function would be `lisp('name', ...)`. A macro that writes a template's binding
  writes `~~form`: `` `(defcommand ~name "" :title ~~(list 't key) [] ...) `` gives the command `:title ~(t "...")`, as
  `(list 'unquote form)` would.
- **Handlers.** `(handler f arg...)` is the step `{"lisp": "f", "with": [...]}`, which calls a `defn` or a `defcommand` with these
  arguments; in a template, an argument that reads the running app is its binding: `:onDrop ~(handler moveCard event.data.from
  event.data.at c)`. A handler that names a function (`:onClick sortTable`) gives it its parameters by name from the variables
  around it ("Running", above).

### Writing an app as a program

An app's `lisp/` folder can be a program to read, not the JSON tree in parentheses: every example's is, and Flow's is the
model ([examples/flow/lisp/](examples/flow/lisp/)), its first frame the same as its `json/` folder's, pixel for pixel
(`ctest -R lisp_parity`). These are the rules its files follow, for anyone writing an app this way; how to write each
form in the dialect, and when not to, is
[modules/shared/lisp/reference/style.md](modules/shared/lisp/reference/style.md):

- **Every `.lisp` file is a program, but data.** A file starts with a `;;;` header that says what it is, then named definitions,
  each with a docstring, grouped under `;;;` sections. Data stays data, as well-formatted Lisp literals: the manifest
  (`app.lisp`), `models.lisp`, `seed/`, `locales/`, `*.policy.lisp`, syntax tables.
- **The entry names the other files.** `(ns flow.index (:require flow.state flow.toolbar "locales/en.lisp" ...))` at the top
  of the file the app loads (its manifest's `entry`) lists them, code files by their dotted name and data and shared files
  by their path, and builds the `include` an `(include "state.lisp" "toolbar.lisp" ...)` would, with the same checks: read with the file from the app's folder or
  the shared folder, never by a revision (SECURITY.md, "The Lisp language"). A file it includes may include others. The shared
  folder counts only where it is a folder, not a link, for a program's include and a data file's alike: a link leads anywhere.
  Every other code file starts with its label, `(ns flow.board)` for `board.lisp`: a label builds nothing.
- **`defscreen main` is an outline.** Its options are the window, fonts, strings, permissions and persist; its root lists the
  window's parts in the order they are drawn, each a view: `~(top-bar)`, `~(toolbar)`, `~(work-area)`...
- **Views are small.** About 40 lines at most and shallow: a long one calls others. A view's docstring says what it shows.
- **Sections are definitions.** `defstate`, `defcomputed`, `defstyle`, `defcomponent`, `defmenu`, `deftokens`, `defkey`,
  `defcommand`, `defcustom`, and `defpart` for the rest (watch, channels, onLoad). A shared add-on gives what an app may replace
  (its colours, keys, default language) with `defdefaults`.
- **No `"{{...}}"` text in a program.** A binding is a Lisp form: `~(and (= state.view "board") (not state.swimlanes))`. A data file
  holds `~forms` too (`:where {:board ~state.boardId}`). The one exception is an expression whose value is a constant that a
  reader evaluates again (a feature's export value, `"{{'reorderBody'}}"`), which no form gives, as `~"reorderBody"` builds the
  text itself: `affrescoui lisp-binding` keeps such a text as written.
- **Functions have Lisp's truth.** A step map that becomes a function tests with Lisp's truth, where `""`, `0` and `[]` are true
  ("Running", "Truth"): run `affrescoui check --truth` on the app and say which you mean, `(truthy? x)` for the expression's.
- **A docstring may span lines**, as a string may; a definition's text is still the one form.
- **Handlers call named functions.** A handler names a function or a command (`:onClick sortTable`), or calls one with its
  arguments (`~(handler selectCard c i)`); a step map holding an expression becomes a function. A plain step with nothing to work
  out (`{:toggle state.composer.more}`) may stay.
- **All visible text goes through `(t "key")`**, its languages in `locales/<language>.lisp`: the views' text, commands' titles,
  categories and descriptions (`:title ~(t "command.undo") :description ~(t "command.undo.about")`), settings' titles and
  descriptions. The examples speak English, Spanish and French (sign-in keeps its English, Italian and Arabic); English is the
  default, and a setting chooses (`:strings {:default en :locale ~settings.appearance.language}`). A product name stays as written,
  in `:keep`. `affrescoui strings report` counts what is left, the program's text included.
- **Ids stay as the JSON version's**: scenarios, permissions (`#statusBar`) and agents address nodes by them.

The tools: `affrescoui lisp-binding '{{state.n > 1}}'` writes an expression as its form (`~(> state.n 1)`), and `--prove <folders>`
shows that it does for every text there (each translated, built back and parsed again: the same tree);
`tools/notation/lisp_program.py` drafts a data file as a program (sections as definitions, views cut out of long trees, repeats,
every `{{...}}` a form), `--bindings` and `--handlers` rewrite a program's texts and step maps in place, and
`tools/notation/lisp_metrics.py` measures a folder: the longest definition, the deepest line, the texts left, the first frame and the
scenarios beside the JSON version's. `tools/notation/lisp_idioms.py --check` holds every example's code to the dialect's
style: no old spelling, each place kept with its reason and counted in the app's `tools/notation/idioms/<app>.json`
(`--kept` lists them, `--measure` gives each app's size); `tools/notation/lisp_tree.py --save DIR` and `--compare DIR`
show that a change to an app's code leaves the tree it builds the same, but for a binding's or a definition's text, and
calls no more Lisp functions from its bindings. Opening a program costs about what opening its JSON version does once the process has read
it before: each file's document and each entry's form are kept for the process by their exact text (and file, name and place),
since reading them is pure, and an interpreter that runs a program compiles its functions, not its views (`tests/perf`,
`lisp/open-<app>`).

### The loop: evaluating from inside the app

Evaluating a form is submitting a revision. These are the library's tools for it, generic: a code editor or a spreadsheet would use
them as Calamaio does (`examples/calamaio/lisp/loop.lisp`).

```lisp
(defn show "Shows what was evaluated." [result error] (set "state.echo" (or error result)))
(defcommand eval-defun "Evaluates the definition around point." :title "Evaluate Definition" []
  (let [at state.caret
        form (formAround state.text (:line at) (:column at))]
    (when form (evaluate (:text form) :file "init.lisp" :then show))))
```

| Step or function | What it does |
|---|---|
| `{ "evaluate": text, "file": "init.lisp", "confirm": true, "then": steps }` | Each definition in the text becomes an entry of the program, all in one revision by the person: a definition of that name is replaced where it is, a new one goes in `file`. Then each other form runs for its value, as the person's code; history doesn't move for them. `then` gets `result`, the last form's value printed as Lisp (a definition's address, for a definition), `error` and `proposal`. **Only on the person's own press:** a key or a click, never a timer, a `watch`, a key pressed for the screen or a handler that fires by itself, and not while a proposal is previewed. **Only what they typed,** or what they say yes to: a form that isn't, whole, what their keystrokes made in a text widget bound to the state, since this run of the app, has none of their authority (below), unless `confirm` asks them |
| `{ "propose": text or change set, "as": "init.lisp", "file": "init.lisp", "then": steps, "onError": steps }` | The same text as something from elsewhere: a proposal in the name `plugin:<as>`, whatever the rules would let it do. It holds definitions only, and what a revision may not do it may not do. `then` gets `proposal`, `onError` gets `error` |
| `{ "exportChanges": "name", "only": "/program/init.lisp", "from": 0, "into": "state.changes" }` | The commits on `main` after `from` as a change set, only those wholly under `only` |
| `formBefore(text, line, column)` | The form that ends at or before a position, however deep: `{text, line, column, endLine, endColumn, kind, name}`, or null. Lines and columns count from 1, as an editor's `caret` does |
| `formAround(text, line, column)` | The top-level form around a position, or else the last before it, or else the next; null if the one around it isn't finished |
| `printForm(value)`, `(pr-str value)` | A value as Lisp text |
| `(describe-function name)`, `(describe-variable name)` | What is known of a definition or a command: `{name, kind, doc, author, file, line, arguments}`, with `title` and `category` for a command; never a value; nil if it isn't there |
| `(describe-form text)` | What evaluating a text would do, without running it: `{definitions: [{name, kind, file, replaces}], expressions, typed}`: each definition's address, its kind, the file that holds that name now (`""` for a new one) and whether it replaces one; how many other forms; whether the person's keystrokes typed it all. Nil for anything but forms of Lisp up to 4 MiB, each a definition or a call of a name code can call; nil too when any author whose code led to it isn't the person (`file`, `user`, `user/...`). Changes nothing |
| `(describe-key "ctrl+k")` | `{key, runs, command}`: what a key runs, and that described |
| `(apropos "text")` | Everything defined whose name holds the text, each described |
| `(program-file "init.lisp")` | A file of the program, its entries one after another |

**What the person typed.** Text in the state can be anyone's: a revision writes it, a key's step types it, a paste brings what any code put on the clipboard. So `evaluate` doesn't go by where the text is, and nothing marks what a stranger writes: the runtime records the bytes of each bound value that came from the person's own keystrokes, delivered to the widget itself (a character, Enter, Tab, Backspace, Delete; no paste, undo, `edit` step, `press` step or several cursors at once), and a form has their authority only if it is, whole, one run of those. Whatever else changes a value ends what it changed, and the two sides stay separate runs. A text that isn't: its definitions are a proposal in the name `plugin:evaluated`, which accepted has what a revision has, and if it holds anything but definitions nothing runs. To make it theirs, a person retypes it, or says yes to it. Nothing is kept across runs of the app, a secret field is never recorded, and a form copied by the person's own command is theirs as long as what it was copied from is.

**Asking the person: `"confirm": true`.** For a text they didn't type, the window draws a question itself, above everything the screen draws, that shows the whole text, its lines numbered and wrapped, and asks whether it runs as them. Their own click on **Run as Me**, or Enter, pressed once it has been shown half a second and let go, runs that text, exactly as shown, as if they had typed it, once; **Don't Run** or Escape runs nothing, and `then` gets the error `you said no, so nothing ran`. Nothing a document draws can cover it or answer it: while it is shown the screen gets no input, and a timer, a `press` step or an agent can neither bring it up nor answer it. Nothing runs, with an `error` saying why, if the program changed while it was shown (what the text calls could mean something else), if a proposal is being previewed, if the text holds a character that doesn't show as itself (a control or format character, such as a right-to-left override, or a letter that draws as a space), or if a question is shown already. Text a commit first wrote stays its author's, confirmed or not (VERSION_CONTROL.md, "Programs").

**Commands.** A `defcommand` is callable by name (`{ "run": "kill-word", "with": { "times": 2 } }`, a command palette, `M-x`): its action has `title`,
`category`, `description` from the docstring and `arguments`, its function's parameters, and the `commands` variable lists them.

**`describe-*` and `apropos` obey read masks:** for code whose authors include a limited reader, a definition its `read` doesn't name isn't there.

**An init file** is a change set (VERSION_CONTROL.md, "Programs"): what a person evaluates is exported, imported and undone like any customisation.

### Hooks and advice

Each is an entry of its own, so several authors' merge, blame shows who added what, and taking the entry away or undoing it takes it away.

```lisp
(defhook after-save "Runs after a buffer is saved.")       ; a program declares its own hook points
(defn saved "" [] (run-hooks after-save (:name computed.buf)))
(add-hook after-save "Says so." note-saved)               ; a function of the program
(remove-hook after-save someone-elses)                    ; takes one away, as an entry of its own
(advice kill-line :before remember)                       ; a function of the program, or an action of the document
(advice kill-line :after  tidy)
(advice kill-line :around wrap)                           ; (defn wrap [proceed & args] ... (proceed ...))
```

`{ "runHooks": "after-save", "with": [...] }` runs a hook point from a handler. Hook names belong to the app: the library has none. Advice applies however the
function is called: by name, `apply`, a value, a timer. Several run in the order of their definitions; for `:around`, the last is the outermost. `proceed` with no
arguments goes on with the original ones; it can't be kept for later.

| What it does | A hook, `:before`, `:after` | `:around` |
|---|---|---|
| Who it runs as | The least of whoever led to it, whoever wrote it and whoever added it | The same |
| What runs after it | **Untouched:** nothing it did counts against the caller | Holds what it wraps: it counts against everything after it |
| Failing | Reported, naming who; the others and the action go on | As a function failing |
| Budget | Together, half of what the event has left, shared equally; running out is reported and goes no further | The event's |
| Sees arguments | The person's and the file's do; anyone else's gets none | The same, and anyone else's `proceed` gives nil and takes no arguments |

A hook point runs once at a time: run from one of its own hooks, it is reported and skipped. Advice on what recurses meets the limit on runs inside runs (64).

### A program in the document

Loading a program gives a document whose `program` section holds it, one entry per definition, each its exact text with the
comments above it and on its line:

```json
{ "format": "affrescoui-screen", "version": 2,
  "program": { "rooms.lisp": { "card": ";; One room.\n(defn card ...)", "defkey mod+~1b": "(defkey \"mod+/b\" toggle-side)" } } }
```

(The second key's address is `/program/rooms.lisp/defkey mod+~1b`, as `/` is `~1` in a JSON Pointer.)

- **What is shown is what it builds,** merged with any other section the document has. A member both give must be the same, but a
  `defdefaults` member or a `defstate`'s key, which the document's own replaces; a list both give (`persist`) joins. A program can't build `include` (the
  file an app loads names its others with an `(include ...)` form, read with the file and never an entry of the program; or a data
  file's `include`, or an app's entry), `assets`, `features` or `program`.
- **A definition's `state` is what a key starts from.** A key nothing has set yet follows the definition's value; a key the person, or a
  function, has changed keeps what it holds, whatever the definition then says, and an undo leaves it.
- **A revision changes definitions,** never what they build: `{"set": {"/program/rooms.lisp/card": "(defn card ...)"}}`, or one
  keyword's value inside a form, far cheaper: `{"set": {"/program/rooms.lisp/toggle-side/:title": "Toggle"}}`. Rules judge what the
  new source builds, and a build that fails is refused, naming the definition ([VERSION_CONTROL.md](VERSION_CONTROL.md),
  "Programs").
- **A new definition is an `add` at its address,** in the file it goes in, its text one form: the name, or for a form with none, its
  head and the words that name it: `{"add": {"/program/rooms.lisp/count-rooms": "(defcommand count-rooms ...)", "/program/rooms.lisp/defkey ctrl+c r": "(defkey \"ctrl+c r\" count-rooms)", "/program/rooms.lisp/add-hook after-save note": "(add-hook after-save note)"}}`.
  A command and its key are two definitions; a hook is a function of the program and an `add-hook` (above, "Hooks and advice").
- **Limits:** a definition is at most 1 MiB and its address 1,024 bytes, a program at most 16,384 definitions. A build spends at
  most 2,000,000 operations and 16 MiB. A file the app's own disk holds is under the same limits, since every revision builds it again.

## Migrating from version 1

Version 1 grew by additions; version 2 keeps one form of each thing it wrote two ways, before 1.0. What changed:

| Version 1 | Version 2 |
|---|---|
| `"from"` on a `row`, a `column` or a `stack` (and in their styles) | `"justify"`, the same values |
| `"align"` on a `stack` | `"justify"` |
| `len(x)` in expressions | `length(x)` |
| A feature's `"requires": { "format": 1 }` | `"format": 2` |
| `"version": 1` | `"version": 2` |

The same rewrites apply to every file that holds screen content: screens and their include parts, scenario files,
change sets (and the patches of their revisions), feature packages and catalogue indexes.

- `affrescoui migrate <file>... [--write]` lists each rewrite, `file: place: what`, and with `--write` writes it. It
  changes only the keys and values above, so ids, key order and spacing stay as written, and
  running it twice changes nothing. `affrescoui migrate --check <file>...` only says which files need it and exits
  with 1 if any does: CI runs it over every JSON file of the repository.
- The loader reads a version 1 file as version 2, in memory, and logs one notice for the screen and its include parts;
  nothing is written. A version 1 change set or scenario file is migrated the same way when it is read.
- A revision written for version 2 that uses a removed key or function is refused with a hint naming the new one:
  `unknown property 'from' for this type ('from' was removed in version 2: use 'justify')`, `unknown function 'len'
  ('len' was removed in version 2: use 'length')`.
- A history on disk is never rewritten. When its head was written for version 1, the screen opens with one commit on
  top, by `format`, "format version 2", that holds the migration; older commits stay as they were recorded, and
  restoring one of them brings back version 1 content, which the checker then refuses with the hints above.
- A signed file (a feature package, a catalogue index) is left as version 1 by `affrescoui migrate`, since rewriting
  it would break its signature: readers check the signature, then migrate it in memory. Sign it again after migrating.

## Errors

Loading stops at the first problem and names its place in the file:

```
AffrescoUI screen: root.children[0].anchors: unknown edge 'lefft' (expected top, bottom, left or right)
AffrescoUI screen: root.children[0].width: expected a length: a number of pixels, "12px" or "50%"
AffrescoUI screen: root.children[2].text: in {{a ? b}}: expected ':' (at column 6)
```

### The checker
Typos in names would otherwise show up only when that part runs. The checker reads the whole screen without running
it, the way the runtime builds it (components, styles, `repeat`, `let`, `with`, actions run with their callers'
variables), and finds what is referred to but not defined, each with its place and a hint:

```
AffrescoUI screen: root.children[2].text: 'card.titel' doesn't exist (did you mean 'card.title'?)
AffrescoUI screen: root.children[1].onSubmit: unknown action 'addCrad' (did you mean 'addCard'?)
AffrescoUI screen: root.children[3].with.bye: unknown parameter 'bye' of component 'moveButton' (did you mean 'by'?)
```

- **What it finds:** state paths, computed values and variables that expressions read but that don't exist (from
  `state`, `computed`, and the variables of `repeat`, `let`, `with`, `forEach`, `check`, components and events);
  actions (handlers, `run`, `keys`), styles, components, fonts, colours (`@name`) and screens (`navigate`) that
  aren't defined; component parameters the component doesn't declare; unknown steps; expressions that don't parse;
  an `id` that two nodes have.
- **What it learns:** a state key exists if the state has it or a step writes it (`set`, `push`, `toggle`,
  `increment`, `animate`, `call ... into`, `bind`, `caret`, an overlay that `dismiss`es). What a list holds comes
  from its items and what is pushed onto it.
- **What it leaves alone:** values it can't know, so it never reports a typo that isn't one: `event`, `nodes`, a
  native call's result, an empty object (a map, filled later), a value set to `null` or to values of another type,
  names an expression computes (`{"run": "{{name}}"}`, `"@{{card.tag}}Soft"`), and actions and components nothing
  uses (any caller's variables may reach them). Actions the application registers (`Screen::onAction`) are known.
- **On load,** findings are warnings (logged), and the screen opens.
- **For a revision,** findings it brings in reject it, with the messages; findings already there don't block it.
  Places move when nodes are added, so a finding counts as new only if its problem occurs more often than before.

A check visits each part of the document once (a repeat is not expanded), so it takes well under a frame: 0.05 to
0.2 ms for the templates (median, Release build, Apple M4 Pro). Past four million values visited, a screen is not checked.

## From code

```cpp
affresco::Application app;
affresco::Screen screen = affresco::Screen::fromFile("index.screen.json");
screen.registerType("chart", [] { return std::make_unique<MyChart>(); }); // a custom type, before createWindow
// A custom type has the properties of the built-in type it derives from, plus its own, given here with their handler.
// Registered under the name of a built-in type, it replaces that type.
screen.registerType("gauge", [] { return std::make_unique<MyGauge>(); }, {"needle"},
                    [&](affresco::Panel& panel, const std::string& propertiesJson) { /* {"needle": "@accent"} */ });
screen.onCall("pickFile", [](const std::string& argumentsJson) { return R"("/tmp/a.png")"; }); // {"call": "pickFile"}
screen.allowImageDirectory(photos);                    // image files from there too, not only the screen's folder
screen.setImage("chart", width, height, rgbaPixels);    // {"type": "image", "source": "chart"}; again to change it
affresco::Window& window = screen.createWindow(app); // also connects the file's channels
screen.listen(app, "/tmp/affrescoui-501/agent.sock", "agent"); // peers can change it from now on
app.run();
```

The document decides how a built panel looks. An update applies a node again only when something it shows changed:
its values, the theme, the colours, the fonts, or a new version of the document. So a change code makes to a built
panel directly (`screen.find("logo")->setColor(...)`) stays until one of those changes, then the document's values
replace it. To keep a change, make it in the document (state, or a revision), or in a registered type's apply function.

See the templates, a folder each in `examples/` ([`examples/README.md`](examples/README.md)): `launcher` (the one
`affrescoui_launcher` opens without a file: the apps as cards, `fs` services on the folders the host grants, a copy
from one root into another, apps started through the host's app-programs grant), `kanban` (rows, components, drag
and drop, a popover), `smart-home` (themes, computed values, switches
and sliders, animations), `music-player` (a playback timer, seeking), `code-editor` (an application type built on
`editor`, tabs, a terminal, a Cmd+P palette), `habit-tracker` (validation-free forms, `watch`, `persist`) and
`sign-in` (screens, navigation, `check`).

**Inside the host's OpenGL.** A host that has its own window and context (a game, a 3D tool) embeds the screen
instead of giving it a window: `affresco::Embedding embedding(loader, clock, "Title", 800, 600)` in the current
context, `screen.embed(embedding)`, then each frame `embedding.frame(width, height, scale, 0)` over the host's picture,
or `embedding.renderTexture(width, height, scale)` for a texture the host shows where it likes. Its input goes to
`embedding.window()`. The OpenGL state each call changes is restored before it returns.

**Second windows.** A screen can open in a second window of the same application that shares the first one's
OpenGL objects and default font: `screen.createWindow(app, mainWindow)` (or `app.createWindow(title, width, height,
mainWindow)` from code) reads the document's `"window"` as `createWindow(app)` does. Textures, buffers and glyph
atlases made in one window's context can be used in the other; each window still draws with its own renderer. Hiding
it (`setVisible(false)`) keeps it for later; closing it closes only it. A presenter view is one: the audience sees a
second window, the presenter the first.

**Images of panels.** `window.renderToImage(panel, scale)` draws a laid-out panel and its subtree into a bitmap of its
bounds times `scale`: what a thumbnail, a sorter or a second window shows. The image is opaque (black where nothing
draws), the panel's own transform is drawn but its ancestors' are not, and a hidden panel, an empty one or a headless
window gives none. `screen.setImage(name, image)` then shows it in an `image` node, in this window or another: a
second window that mirrors a panel shows such an image and is given a new one when the panel changes. A document
does the same without the host: a node's `snapshot` draws it into a named image whenever it changes.

**From C and Python.** `affresco/affresco.h` (`modules/ui/capi`) is the same in C, for hosts in other languages: create a
screen from a file or a string (`afr_options.native_actions` lists the actions the host will answer, so the document's
check knows them), read and set its state, answer its actions and calls, and show it in a window, headless or
embedded. `bindings/python` wraps it: `Screen.from_file(...)`, `screen.state["count"] = 3`, `@screen.on_action("save")`,
`screen.render_png("out.png")`. A native call is still reached only when the host grants it, and a change from the host
is a revision the document's rules decide.
