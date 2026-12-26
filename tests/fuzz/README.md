# Fuzzing

[libFuzzer](https://llvm.org/docs/LibFuzzer.html) targets for everything a peer can send. Each one feeds generated
inputs to one entry point, built with AddressSanitizer and UndefinedBehaviorSanitizer, and stops at the first input
that crashes, leaks memory, does something undefined, hangs or breaks one of the rules below. The unit tests check
the cases someone thought of; these keep looking for the ones nobody did.

| Target | Input | Checks, besides not crashing |
|---|---|---|
| `json` | Any text, to `parseUntrusted` (`core/Json.hpp`), and to `plainJson` | Throws only `json::parse_error` or `DocumentError`; what parses nests at most `maxNesting` levels; `plainJson` keeps the length, and plain JSON's value |
| `notation` | Any text, to the Lisp notation's reader (`modules/notation`), and, if it is JSON, its value to the writer | Throws only `NotationError`; what reads nests at most `maxNesting` levels; what is written reads back as the same value, key order included, and is written the same again (canonical) |
| `lisp` | Any text, to the Lisp language (`modules/lisp`): its reader, compiler, macro expansion and machine, built and run at the top level under low limits | Refused only with a `LispError` with a short message; what the notation's reader reads builds to the same tree, key order included, unless it uses a word the language runs; the same text builds to the same tree twice; a program's entries hold its text exactly; the keyword edit leaves every other byte and gives the same definition, or refuses; a built document builds to itself; read as the file an app loads, an `include` form names files and is never an entry of the program. The run's `-timeout` catches what the budget doesn't, and the sanitizers an overflow of the native stack. Written by an agent and run live under a gate, its functions never reach a control primitive, and what an event makes goes when it ends |
| `expression` | A JSON value (templates, `$` operators) or, if it isn't JSON, the inside of a `{{ }}`, evaluated within a work budget as every update and event is, of 200,000 operations (an update's 10,000,000 take 15 s in this build) | Evaluating gives a value or a `DocumentError`, the only error the runtime catches |
| `diff_functions` | A byte of options, then two texts cut at a zero byte, to the diff and JSON expression functions (`format/src/functions/ExpressionFunctionsDiff.cpp`): `diffLines`, `applyPatch`, `atPointer`, `formatJson` | Each gives a value or a `DocumentError`; every line number of a diff lies inside its text, and a patch that copies too much gives null |
| `revision` | A revision's JSON, submitted to a `vcs::Repository` holding the JSON template, then to one holding a program (`/program/...` edits, built and judged) | A revision that isn't applied changes nothing; reverting one that is (directly or after review) restores the document and the state; run in verify mode (`AFFRESCOUI_VERIFY_UPDATES=1`), no "store check" or "build check" error: a commit stored, and a revision judged, from what is kept of main's head agree with the full work |
| `undo` | A JSON object `{"revisions", "target", "drop", "keep", "then"}`: up to 8 revisions committed to a `vcs::Repository` holding the JSON template, then to one holding a program, and the undo of `target` with those choices (VERSION_CONTROL.md, "Undo that keeps what came later") | `undoPlan` changes nothing (document, state, head, proposals) and gives the same plan twice; a clean or ready plan lands with its head, any other is refused and the refusal changes nothing; one that lands adds one commit whose undo mark names the target, and leaves a valid document; undoing it again lands nothing new; written to a history folder and opened again, the head and its mark are the same; run in verify mode (`AFFRESCOUI_VERIFY_UPDATES=1`), no "undo check" error: the check that takes the undo just worked out agrees with the full work |
| `sculpt` | A JSON object `{"program"?, "gestures"}`: up to 8 of the person's Sculpt gestures (move among siblings or into another node, remove, tuck, untuck, place, resize) planned by Sculpt's planners (`format/src/sculpt/`) against a small screen with something of each kind a gesture meets, as JSON and as a program, or against a program the input writes, and each plan that edits committed as the person's gesture | A planner never throws and gives the same plan twice; a refusal or a request says why, and a request names its parts; a program's edit only replaces definitions' texts and still builds; an edit lands as one commit or is refused and changes nothing; a JSON move keeps every node; the person's revert gives the document back byte for byte |
| `policy` | A JSON object: the JSON template's `permissions` with budgets and data rules (VERSION_CONTROL.md, "Budgets" and "Data rules"), and a `revision` judged as an agent's | Judging changes nothing and gives the same decision twice; what an agent reads never holds a path a data rule says it may never touch |
| `judge` | A JSON object `{"document", "patch"}` (the JSON template by default; the patch is RFC 6902), judged by one kept `Rules` in verify mode (`AFFRESCOUI_VERIFY_UPDATES=1`): the revision, a state-only revision of what it made, then the way back | Every shortcut of the rules reaches the full judge's verdict and message; the kept `Rules`, its memos warm, judges each change as a fresh one does |
| `delta` | A JSON object `{"from", "to", "delta"}`, to the history's deltas (`vcs/src/Deltas.hpp`), which a history on disk keeps for each commit and its id doesn't cover | Applying a delta gives a document or throws `json::exception` or `DocumentError`; the delta from `from` to `to` rebuilds `to` exactly |
| `merge` | A JSON object `{"base", "main", "proposal"}`, to the three-way merge of documents (`vcs/Merge.hpp`), which rebases a peer's proposal and merges a version from outside the history | It gives a document or throws `DocumentError`; every merged key at the top two levels is a key of some side; a document merged with itself gives itself; where two sides are equal it is clean and gives the side that changed |
| `session` | Lines from two peers, through in-memory channels to `channel::Session`: the agent, or the reviewer (`studio`) when a line starts with `>`. The agent's limits are low (4 KiB a message, 24 messages, 6 changes, none refilled), so inputs reach them | Every answer is one JSON object with a `"type"` |
| `commands` | Lines from three peers to `channel::Session`'s command messages, over a service that keeps every run waiting: the agent, the reviewer (`studio`) after `>`, a reader whose reads are limited (`guest`) after `?`; `!` answers the runs that wait, `~` takes the service away or gives it back | Every answer is one JSON object with a `"type"`; the service hears decisions only from a reviewer (or a session withdrawing its own runs) and arguments only within the limit; the limited reader is never sent what a run changed, a picture, or a command its reads don't show |
| `scenarios` | A scenarios file (`modules/automation`), read and played headless on the JSON template, pictures off | Reading gives scenarios or a `DocumentError`; every scenario is reported, every failure says what went wrong, and the report can be written |
| `png` | A file's bytes, to the PNG reader golden images go through (`automation/src/PngReader.hpp`) | Refused with a reason, or a picture of width × height × 3 bytes within the pixel limit |
| `text` | UTF-8 text, shaped, measured and wrapped by a `Font` with fallbacks for Arabic, Devanagari, Chinese and colour emoji (HarfBuzz and FreeType); the first byte picks the width | One advance per code point and one caret more, all finite; the advances sum to the width `measure` gives; wrapped lines are the text in order, cut only at a space or a line break |
| `layout` | A JSON node, put in a screen as the root's only child, built into a headless window, laid out at two sizes, and its geometry recorded (`GeometryCache`, no OpenGL): flex and grid keys, tracks, cells, aspect ratios, gradients | Errors are `DocumentError`s; a shown panel's bounds aren't inverted and lie within its parent's |
| `updates` | A screen and a series of its actions with event values (`{"screen": ..., "steps": [[name, event, joins?], ...]}`), run in a headless window in verify mode (`AFFRESCOUI_VERIFY_UPDATES=1`): after every partial update a full pass over the same panels runs and is compared | Errors are `DocumentError`s; no "update check" error: a partial update gives the panels a full one gives |
| `morph` | A script (`{"steps", "screen"?}`, at most 64 steps) of revisions, actions, `morph` keys, waits, captures mid-morph and scrubbing (hold, progress, release), played on two headless windows, Morph on and Morph off, on clocks kept together, in verify mode (`AFFRESCOUI_VERIFY_UPDATES=1`) | Every morph settles in bounded time once nothing holds it; once settled, the two windows' panels are the same (Morph is a picture only); its statistics never decrease; no "update check" error |
| `lenses` | A script (`{"steps", "screen"?}`, at most 64 steps) of data changes, revisions, lens switches, edits and drags through a lens, time steps and `shape` overrides, over a small app (a model, a repeat grouped by an outer repeat, a placed state list, a computed list), played on two headless windows: one seen through lenses with Morph on, and a twin never lensed with Morph off | Every update gives what a full pass gives (verify mode); the two documents stay the same; an edit through a lens writes at most one field of one record or placed item, through the model's checks, and a refused one changes nothing; a revision naming `lensItems` or `lensSet` changes no data; the same document gives the same shapes; once every lens is cleared and the morph settled, the two windows' panels, data and state are the same |
| `portals` | A script (`{"steps", "screen"?}`, at most 64 steps) of portals opened (on parts, on rows by `id` or `ref`, on a component's use) and closed, revisions that move, wrap, delete and restore nodes, the person's Sculpt gestures (moves among siblings and into another container, tucks, removals, placements and resizes, some undone at once), list changes (sort, insert, remove, move between lists), undo, restore and time steps, played on two headless windows: one with portals, each in a headless window of its own, and a twin that never has one | Every update gives what a full pass gives (verify mode); the two documents, and the two main windows' panels, stay the same; both screens answer a gesture alike, one that doesn't land changes nothing, and one that lands is one revision by the person whose undo gives the document back; `portals()` lists the portals open, in order, at most 8; each live portal shows what a fresh portal of its part shows, a gone one is one a fresh open refuses, and a plain part's shows that part's types, ids and texts; once every portal is closed, a change costs the screen what it costs the twin |
| `forms` | A script (`{"steps", "screen"?}`, at most 64 steps) of widths and heights, forms added, changed and removed by revisions (`/forms/<name>`, reserved, long and odd names, nodes that aren't roots), pins (a form, `auto`, none), actions that pin, and time steps, over a small app with three forms sharing their parts' ids, played on two headless windows: one resized and pinned with Morph on, and a twin kept at its size with Morph off | A document is taken or refused with a `DocumentError`; every update gives what a full pass gives (verify mode); the two documents, states and records stay the same, and a revision gets the same answer whatever form is shown; the form shown is `full` or one of the document's; the choice is the same asked again, and a second screen of the same document, state and size chooses the same form; a pin of a form there is shows it, any other is refused and changes nothing; unpinned at the twin's size and settled, the two windows show the same panels |
| `style` | A script (`{"steps", "screen"?, "pixels"?}`, at most 64 steps) of `backdrop`, `elevation`, `color` and `drag` values by revision (NaN, infinities, huge and negative numbers, unknown keys and springs, tokens), backdrops of any number and springs of any kind set on parts, carries, flicks, drags, scrolls and waits, over nested blurred parts, one under a turn, in a cached, a translucent and a snapshot subtree, and cards with momentum; on a headless window, and with `"pixels": true` also on a hidden one that draws, when there is a display | Every backdrop is within its ranges (no `NaN` survives); at most 8 backdrop passes a frame, and none without pixels; a frame drawn by regions is the frame drawn from scratch (every fourth step and once settled); every carry, spring and morph settles in bounded time once let go, and then no frame is drawn while nothing changes |
| `richtext` | Runs of UTF-8 text cut at U+001F, each led by a style byte (bold, larger, italic, a link), laid out by `TextLayout` across fonts; the first byte picks the width and the alignment | Lines cover the text in order and stack up, every piece is on its line and placed, positions and hits stay in the text, carets are finite |
| `path` | SVG path data after a byte that picks the drawing (the fill rule, the join, the cap, a dash, the scale), parsed by `VectorPath`, flattened and meshed as a fill and a stroke | Refused data throws `std::invalid_argument` only; accepted data flattens within the point limit and meshes within the quad limit, in whole quads, with finite vertices and coverage in [0, 1] |
| `sketch` | Strokes of any points (a byte picks raw floats or scaled ones, NaN, infinities and repeats included; up to 40 strokes of up to 5,000 points), recognised as marks (`render/Sketch.hpp`), each mark tidied, and the strokes written as ink within a byte budget | At most 8 marks, each of strokes among the first 32 and each stroke in at most one; bounds and ends finite; a read mark tidies to a shape of finite points; the same strokes give the same marks; ink fits its bytes and always parses as path data |
| `text_model` | Edit commands (inserts of any bytes, erases, undo, redo, edits outside an undo step) run on `TextModel`, the piece tree under the text editor | After every command the text is valid UTF-8, its size and lines match the line index, and a position survives its offset; undoing every step and redoing them all gives the same text |
| `terminal` | A terminal program's output (any bytes: escape sequences, invalid UTF-8), written in pieces to `TerminalModel`, the terminal node's screen on libvterm, at a size the input chooses and resized half way | After every piece the cursor is on the screen, the scrollback within its limit, the title at most 256 bytes and only when allowed, the replies bounded, and every line at most its columns |
| `find_pattern` | A pattern (plain, whole word or a regular expression), a replacement and a subject of any bytes, as the editor's find and the search service get them from peers | A pattern compiles or gives an error, never both; patterns over the length limit are refused; every match lies inside the subject at or after where the search started, and a plain pattern's replacement always expands. The match limits end catastrophic backtracking |
| `search_glob` | A glob list, a `.gitignore` text and paths, as the search service gets "include", "exclude" and the ignore files of a searched folder (`services/src/search/SearchGlob.hpp`) | A list compiles or gives an error; the rules kept are capped; a path matches the same way twice, and whatever a matching folder holds matches too |
| `path_tree` | Paths, one per line, as a file explorer gives `pathTree` the names a folder holds (`format/src/functions/ExpressionFunctionsPaths.cpp`) | Each path has one node, whose id is its parent's and its label; every path given has its node; folders come first |
| `git_policy` | git arguments, as a screen asks the git grant to run them (`services/src/grants/GitPolicy.cpp`) | What is accepted names only the options the policy lists and paths inside the folder; the shaper runs it on the root's own repository |
| `cli` | A screen file, as the `affrescoui` tool reads it (`tools/affrescoui`): the text reader and printer behind `fmt` and `ids`, the places `ids` names, and the schema check behind `check` | `fmt` writes the same JSON value, and formatting its output again changes nothing; the schema check reports problems, never throws |
| `actions` | A JSON value, run as the steps of an action of the JSON template (its state and actions, no window) | Every event stops within its work budget (the run's `-timeout` catches one that doesn't), and writes no more into the state than the budget lets it |
| `ask_reply` | A JSON value: a reply, or a list of replies (at most 300), to the request a screen's `ask` step just sent (`Runtime::receiveReply`, `format/src/assistant/Asks.hpp`); one without `request` answers it | The request stays listed in `requests`; a reply's text and replier are cut to their size at a character boundary, so the state still writes as UTF-8 |
| `audio` | A sound's bytes after a mode byte: played from memory, or pushed in chunks into an encoded stream decoded on its own thread, with an encoding hinted (miniaudio's WAV, FLAC and MP3 decoders), on an engine the target pulls within small limits (512 KiB, two seconds) | Refused with a reason, or every sample finite, every band of its spectrum from 0 to 1 and nothing played longer than the limit; a stream within its capacity takes every chunk |
| `image` | A file's bytes, decoded by `Bitmap::decode` (stb_image for PNG and JPEG, the SVG subset rasterised with vector paths) within small limits: a revision can name any file in an allowed folder | What decodes is within the limits, four bytes a pixel, premultiplied (no channel above its alpha); anything else is a `std::runtime_error` |
| `data_uri` | An image node's inline `source`, decoded by `Bitmap::fromDataUri` (base64, then PNG or JPEG) within small limits: a document, a channel's message or a peer can send any text | What decodes is within the limits, four bytes a pixel; anything else is a `std::runtime_error` |
| `lookups` | A font's GSUB or GPOS table (the first byte: odd for GPOS), read by `font/LookupSpans` for the fast path of plain text: a revision can name any font file | Every span is at most `unbounded`, and the same when read again |
| `http_response` | A response head, to the network module's parsers (`net/src/http/Http.hpp`): status lines, header lines and blocks (the WebSocket handshake), Retry-After | A status is 100..999, header names are lower-case tokens, a block holds at most 256 headers and no value spans lines, a retry delay is within an hour |
| `sse` | A streamed body cut into chunks (the first byte picks their size), to the server-sent events and line stream parsers (`net/src/http/Streams.hpp`), with a 64-byte limit | Every event and line is within the limit, a line is one line and not blank, and a parser over its limit stops |
| `peer_handshake` | A remote peer's opening on the server side (`net/src/peers/PeerHandshake.hpp`): an upgrade request, or a first message; the first byte picks which | A refusal has a known status and a reason without the token, an accepted request has a key, and a token is never empty or over 8 KiB |
| `device_link` | What a stranger sends to a device server, or to a device (`net/src/devices/`), picked by the first byte: a request's head, the messages of the opening, an opening changed on the way, sealed records, a page's address, frames before the proof | A request that is taken only reads, and names one plain path; nobody without the secret gets through the opening, and no changed message does; both ends get the same keys; a record opens once and only unchanged; a page's address is on the local network, and a secret has one text |
| `websocket` | WebSocket frames, cut into pieces, to the frame reader (`net/src/websocket/WebSocketFrames.hpp`) as a client (unmasked) or a server (masked) reads them; the first byte picks the side | A message is UTF-8 within the 256-byte limit, control payloads are at most 125 bytes, an error carries a close code and nothing is read after it |
| `frames` | What a service process writes (`services/src/rpc/Framing.hpp`), cut into pieces: Content-Length frames or lines; the first byte picks the framing and the piece size | Every body is within the 64-byte limit, a line holds no line feed, and a refused stream stays refused with no body after |
| `dap` | A message body a debug adapter writes, to the `dap` service's reader (`services/src/dap/DapProtocol.hpp`), and the same bytes as a request's arguments | A message is read or refused with a reason; what a screen gets is UTF-8, its lists within their limits, and every source it names says whether it is inside the folder |
| `lsp` | A language server's result or notification params (the first byte picks which, and whether columns are UTF-16 units), normalised by the `lsp` service (`services/src/lsp/LspProtocol.hpp`); and the bytes as a line whose columns are mapped | Refused with `std::runtime_error`, or what a screen gets is UTF-8, its lists and texts within their limits, every path a file of the folder; a column maps back to where it started |
| `syntax` | Text in a language the first byte picks, then edits of five bytes each, to the syntax engine (`services/Syntax.hpp`, tree-sitter and its grammars) | It parses within its limits; runs stay on their lines, folds go downwards, bracket pairs read back as pairs; an edited document highlights as a fresh parse of the same text does |
| `data_models` | `{"models", "next", "query"}` (models with migrations and seeds, the next version of them, a query) or, if it isn't JSON, a CSV text, to the data module's store (`modules/data`) | Refused with `DocumentError` only; a plan changes nothing and agrees with what follow then does; a refused change leaves every record as it was; CSV rows stay within their limits |
| `data_refresh` | Bytes that choose writes of every kind to a store (inserts, updates, removes, batches, undo, redo, the models followed again, archived records restored, CSV imported) and queries of every shape (`modules/data`) | After each write, every query's results brought up to date by `Store::refresh()` equal a full read by `run()`, with a change that describes them |
| `migrate` | A version 1 document or patch, to `migrate` and `migratePatch` (`format/Migrate.hpp`), each twice | Refused with `json::parse_error`; otherwise migrated, a changed document declares version 2, and the second migration changes nothing |
| `feature_manifest` | A feature's manifest (RFC 0004), to `checkManifest` (`format/src/features/FeatureManifest.hpp`), and if it passes, its record composed into the JSON template | Refused with `json::parse_error` or `DocumentError`; a manifest that passes composes into a screen or problems |
| `app_manifest` | An app's manifest (`app.json`), to `parseApp` (`format/App.hpp`), and the same JSON as a screen to `usedCapabilities` and `undeclaredCapabilities` | Refused with `json::parse_error` or `DocumentError`; a manifest read has an id that is its own `appId`, every path inside the app's folder and a key for every capability; the undeclared capabilities are among the used ones |
| `package` | Any bytes, to `readPackage` and `packageSummary` (`format/PackageFiles.hpp`, `format/Package.hpp`) | Refused with `json::parse_error` or `DocumentError`; a package read writes back with `packageJson` and reads back the same, its delta gives the base its tree names, and its summary finds that base exact |
| `catalog_index` | A catalogue's index, signed at start-up by a trusted key made then, to `readCatalog` (`format/src/features/FeatureCatalog.hpp`) | An index or a `DocumentError`; releases newest first and once each, keys well formed, URLs inside the folder |
| `signature` | Any text, to the signature parsers (`format/src/features/FeatureSignatures.hpp`): base64url, public keys, digests, key files, canonical JSON, verifying | Fixed-length parsing gives that length or nothing and writes back as the same text; canonical JSON is its own canonical form; verifying gives the named key or a `DocumentError` |
| `composition` | `{ manifest, adapter, points, exports }`: a feature from another app proven on the JSON template with those contribution points (`format/src/composition/CompositionProof.hpp`), and the template's contributions listed | Every proof checks as a proof record within its size, gives its verdict, and a passed one comes with the composed document; listing refuses with `DocumentError` or prints |
| `qr_code` | A text after a byte that picks the level and the mask, to the `qrCode` encoder and its path data (`format/src/functions/QrCode.hpp`) | A code is refused only past version 40's capacity; otherwise it is 17 + 4 × version modules a side, has its three finders and format bits naming its level and mask, and its path's rectangles lie inside it and cover exactly its dark modules, each once |
| `url` | An allowlist entry, a line feed, then a URL, to `parseUrl` and the origin allowlist (`net/Url.hpp`): every URL a connection, a sign-in provider or a remote peer names | A URL that parses has a known scheme, a lower-case host, a port and a target starting with `/`, and its origin parses again to the same; encoded segments and query parts hold unreserved characters only |
| `oauth` | A sign-in provider's answer (`net/src/oauth/OAuth.hpp`): a token, a device authorization or an error answer, a redirect's query, base64url; the first byte picks the reader and whether an id token is checked | Tokens read have an access token and expire after now; an error never quotes the access token; device codes poll at a sane interval; base64url read back writes the same bytes |
| `history` | A history on disk (`Repository::openHistory`, `VERSION_CONTROL.md` "History on disk") with `refs.json` or an object file replaced by the input | It opens, or throws `DocumentError` naming the file |
| `token_file` | The document server's token file (`apps/server/TokenFile.hpp`), `<sha256 hex> <name>` lines, and the tokens peers present | What reads lists valid names only, at most `maxEntries`; `verify()` gives a listed name or nothing |
| `git_output` | What the git grant's commands print (services' `GitOutput.hpp`, the `gitStatus` and `gitBranches` functions): `status --porcelain=v2 -z`, `for-each-ref`, and the line diff of two texts (core's `diffLines`); the first byte picks which | Within the byte, entry and path limits; every file has a known kind, at most one branch is current, a diff's runs account for every line and keep only equal ones |
| `key_press` | A key chord, as a screen's `"keys"` and the `press` step write it (`format/src/events/Shortcuts.hpp`) | Normalising twice changes nothing; every press names a key whose shortcut reads back as the same key and modifiers, and types nothing or one printable ASCII character |
| `strings_message` | A `"strings"` section, a NUL, then parameters (JSON): translations as a revision gives them, and texts and numbers as an expression gives the locale's formats (`format/src/locale/Strings.hpp`, `Locale.hpp`) | A section that passes is checked again message by message and formats in every locale; every format gives a text or throws `DocumentError`; comparing two texts both ways gives opposite orders |
| `adapters` | Any text, to `convertForeign` (`format/include/affresco/format/Adapters.hpp`): an A2UI message stream or an Adaptive Card, as the screen loader converts it | Refused with `json::parse_error` or `DocumentError`, or not another format's; a conversion is a screen the format accepts, within the limits |
| `gltf` | A file's bytes, `.gltf` or `.glb`, to the glTF loader (`modules/scene3d/src/gltf/`), without a folder, so only embedded and `data:` buffers are read | Refused with an error, or a model within the limits it was given |
| `scene` | `{ gltf, scene, animations, time }`: a scene node's scene and clips (`format/src/creative/SceneType.cpp`), the glTF placed as an asset, read at the time | Within its node and material limits; every placed node is in the scene and selects its owner; read back from its JSON it is the same scene |
| `images` | `{ images, steps }`: the images a screen edits (`format/src/imaging`), each entry within small limits, and up to 48 `image` steps with any `with` | An entry is refused with a reason or makes an image; a step that can't be done leaves its reason, as the step does; every snapshot the screen's state receives can be written out, and the image stays within its side limit |
| `sound` | A sound description (`audio/Sound.hpp`), as an agent writes it in a document | Refused, or rendered for a second at the start and past its end with every sample finite and within -1 to 1 |
| `language_grammar` | A `"languages"` section's JSON (`format/src/languages/Language.hpp`), a zero byte, then text tokenized line by line in each language read | Refused with `DocumentError` or read within the limits; every language read tokenizes any text within the tokenizer's limits |
| `language_tokenizer` | Text in one of the languages in `examples/shared/languages` (the first byte picks it), tokenized line by line (`format/src/languages/LanguageTokenizer.hpp`) | Within the limits, each token inside its line and in its language's scopes; a line tokenized again from the same start gives the same tokens |
| `icc` | An ICC profile's bytes (`affresco/imaging/Color.hpp`), as any PNG, JPEG or project opened may embed | A usable profile that converts a few pixels and a table to sRGB (proofed when CMYK), or a `DocumentError`; never a read past its bytes |
| `tempera_project` | An image editor project file's bytes (`affresco/imaging/Project.hpp`) | A `DocumentError`, or a document whose every tile reads and which saves and loads again within the limits |
| `image_file` | A PNG or JPEG file's bytes, as the image editor and the `image` step open them (`affresco/imaging/Codec.hpp`), within small limits (512 KiB, 512 on a side, 65,536 pixels): a revision can bring any file as an asset | A decoded image within the limits, or a `DocumentError` |
| `picks` | A chat request's `"picks"` (any JSON), as the in-process agent reads them (`modules/intelligence/src/Picks.hpp`), against a small program and a small JSON screen: the records end in a model prompt | At most 4 records, each with a node text; the first message's block within 4 picks of 12 KiB; never anything from the document's state |
| `places` | A screen grown from the input (columns and rows, wrapping or not, in either writing direction; grids; free panels with anchors; labels; a repeat), built headless, then regions drawn on it, read as places, parts and an arrow's tail (`format/src/draw/Places.hpp`) | Every region has one to three places, each in a container of the built tree, with no id; an index within the container's children; a cell's row and column not negative; at most 4 parts, each of the built tree |
| `provider_answer` | What a model's provider answers, as the in-process agent reads it (`modules/intelligence/src/Answers.hpp`): the first line is the key that was sent, the rest the body, read as a turn of both kinds of API, as a model list, as a failed request's body and message, and as the text of a model given no tools | A turn throws `std::runtime_error` only; each call's input is an object and the token counts stay within [0, 2^40]; a failure's text never holds the key; the answer found in a text is an object or nothing |
| `bencode` | Any bytes, as an editor sends them to the editor server (`modules/net/src/nrepl/Bencode.hpp`), decoded under the server's default limits, and again by a reader given them in two pieces | Refused only as malformed, with a reason; the reader in pieces reads what `decode` reads whole, to the same byte; what decodes encodes to bytes that decode and encode to the same bytes. Nesting never reaches the native stack, and no string is allocated before all its bytes are there |

## Inventory of untrusted inputs

Every place where bytes the app didn't write itself come in, and the target that covers it, or why none does. A new
reader of outside bytes adds a row here and, unless a reason below fits, a target. `SECURITY.md` says who controls each
of these and what limits them.

| Where bytes come in | Who controls them | Target, or why none |
|---|---|---|
| A peer's lines on a channel (revisions, requests, reviews, queries) | Any peer: an agent, a person's client, a remote peer | `session`, `commands`, `json`, `revision`, `undo`, `expression`, `actions`, `delta`, `layout`, `policy`; `notation` for the Lisp text a `convert` message carries |
| Documents in the Lisp notation (`.lisp` screens, includes, an app's parts) | Whoever made the files, an agent through `convert` | `notation` |
| A peer's replies to the screen's own requests (`ask`) | Any peer | `ask_reply` |
| What the person pointed at (a chat request's `picks`), before it reaches a model prompt | The person's client, any peer that sends a chat request | `picks` |
| A remote peer's opening (upgrade request, first message) | Anyone who reaches the document server | `peer_handshake`, `http_response` |
| A connection to the device server (requests for the page's files, the link's opening and its records) | Anyone on the local network while the person shares an app | `device_link`, `websocket` for the frames, `http_response` for header lines, `session` for the messages once a device proved it has the secret |
| What a device server answers to a device's page | The machine that showed the code, or anyone on the network who answers in its place | `device_link` |
| An editor's bytes, read as bencode by the editor server (`--nrepl`) | Any program on the machine that reaches its port on 127.0.0.1, before the person pairs it | `bencode` |
| An editor's messages, the nREPL operations a connection asks for | Any program that reaches the port; once paired, the person's editor | `nrepl` |
| WebSocket frames, server-sent events, HTTP response heads | The server a connection opens, or a peer | `websocket`, `sse`, `http_response` |
| URLs a connection, a sign-in provider or a peer names | Screens, peers, providers | `url` |
| Sign-in answers (token, device code, error, redirect, id token) | The provider, or whoever answers in its place | `oauth` |
| Image files a revision names (PNG, JPEG, SVG) | Peers, within the allowed folders | `image`, `path` |
| Inline images (`data:` sources) | Documents, channels, peers | `data_uri` |
| A screen's models, migrations, seeds and queries; CSV files an importCsv step reads | Peers (revisions), the person (a file) | `data_models` |
| glTF models a scene node names | Peers, within the allowed folders | `gltf`, `scene` |
| A scene node's scene and animations (state) | Agents and peers, by revisions | `scene` |
| The images a screen edits (its `images` section) and the `image` steps that change them | Agents and peers, by revisions | `images` |
| Font files a revision names | Peers, within the allowed folders | `lookups` for the tables the app reads itself; the rest is FreeType and HarfBuzz, fuzzed upstream by OSS-Fuzz, and `text` and `richtext` shape through them |
| Text typed, pasted or sent to an editor | Users and peers | `text_model`, `text`, `richtext`, `syntax` (the grammars that colour it) |
| Find and search patterns, replacements, globs, `.gitignore` files | Peers, and whoever made the searched folder | `find_pattern`, `search_glob`, `path_tree` |
| What a service program writes (process, `jsonrpc` for language and debug servers) | The program the screen runs | `frames` for the framing, `json` for the messages, `dap` for what a debug adapter sends, `lsp` for a language server's results |
| What a terminal program writes (the VT stream) | The program running in the terminal | `terminal` (libvterm parses it; the stream reaches the screen only as cells within the terminal's size) |
| What git prints for a source control view | Whoever made the repository (file names, branches, contents) | `git_output` |
| The git commands a screen asks the git grant to run | The screen, a revision of it | `git_policy` |
| A history folder on disk | Anyone who can write to it, a crash, a full disk | `history`, `delta` |
| Feature manifests, catalogue indexes, signatures and key files | A catalogue's publisher, or whoever serves it | `feature_manifest`, `catalog_index`, `signature` |
| An app's manifest (`app.json`) and the capabilities its screen uses | Whoever made the app's folder | `app_manifest` |
| A package: a version of an app as one file | Whoever shared the file | `package` |
| Features from another app, their adapters and proofs | Another app's author, an agent or a peer | `composition` |
| The document server's token file | Whoever can write its folder | `token_file` |
| A colour theme or settings file opened with comments | Whoever published the file | `json` (plainJson), `expression` (hexColor, slug) |
| Key chords a document binds or presses | Whoever wrote the document: a person, an agent or a peer | `key_press` |
| Translations, and the texts and numbers given to the locale's formats | Whoever wrote the document or the locale file: a person, an agent or a peer | `strings_message` |
| A document in another format (an A2UI message stream, an Adaptive Card) | Whoever wrote it: an agent, a service, a file | `adapters` |
| Scenario files and golden images | The project's contributors | `scenarios`, `png` |
| Screen files read by the `affrescoui` tool and the MCP server | Whoever wrote the file | `cli`, `json` |
| Screen files and their includes loaded by the host | Trusted (the app ships them), but read with the same `parseUntrusted` | `json`, `layout` |
| The state file a host keeps | Trusted: the host wrote it; read with `parseUntrusted` and its nesting limit | `json` |
| The lenses a host keeps for a person (`lenses.json`, `Screen::restoreLenses`) | The host wrote it, but anything that writes the data folder could change it; read as untrusted: at most 64 entries and 64 KiB, a malformed file refused whole | `lenses` for what a lens choice can do once read (each entry goes through `setLens`, which refuses a lens that doesn't fit); the file's own limits are unit-tested |
| The portals a host keeps for a person (`portals.json`, `Portals::restore`) | The host wrote it, but anything that writes the data folder could change it; read as untrusted: at most 16 KiB and 8 entries, addresses of 256 bytes and identities of 128, a malformed file refused whole and a bad entry skipped | `portals` for what a portal of a part can do once open (each entry reopens through the same checks as a new one); the file's own limits are unit-tested, since its reader is the host's and no target links the host |
| A document's `forms` section and `form` steps | Whoever wrote the document: a person, an agent or a peer | `forms` (each form checked like `root`; at most 16 forms, names of 64 bytes, `full` and `auto` reserved; a form is a view, never a capability) |
| A document's `shape` key | Whoever wrote the document: a person, an agent or a peer | `lenses` (a description only, checked by the checker: its roles and where it stands) |
| Paths from file dialogs, drops, the fs and watch services | The operating system gives them; no parser reads them, and the services check each against the allowed folders | None needed: no parser; the folder check is unit-tested |
| Command-line arguments and environment variables | The user who starts the program | None needed: trusted, and read by plain comparisons |

## Running them

libFuzzer comes with clang (not GCC). The build option instruments the whole build, so use a build folder of its own.

**Linux** (clang 18, as CI uses; on Ubuntu, `clang-18` and `libclang-rt-18-dev`, plus the packages CI installs for GLFW):

```sh
CC=clang-18 CXX=clang++-18 cmake -S . -B build-fuzz -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DAFFRESCOUI_BUILD_FUZZERS=ON -DAFFRESCOUI_BUILD_EXAMPLES=OFF -DAFFRESCOUI_BUILD_TESTS=OFF
cmake --build build-fuzz
python3 tests/fuzz/corpus.py --out build-fuzz/fuzz-corpus     # the seeds and dictionaries
mkdir -p build-fuzz/corpus/session                            # where the corpus grows (the seeds stay as they are)
build-fuzz/tests/fuzz/affrescoui_fuzz_session -max_total_time=60 -dict=build-fuzz/fuzz-corpus/session.dict \
  build-fuzz/corpus/session build-fuzz/fuzz-corpus/session
```

Use `json`, `notation`, `lisp`, `expression`, `diff_functions`, `revision`, `undo`, `sculpt`, `migrate`, `commands`, `delta`, `merge`, `policy`, `text`, `richtext`, `layout`, `updates`, `morph`, `lenses`, `portals`, `forms`, `style`, `cli`, `actions`, `ask_reply`, `lookups`, `image`, `data_uri`, `path`, `text_model`, `terminal`, `find_pattern`, `search_glob`, `scenarios`, `path_tree`, `git_policy`, `git_output`, `png`, `http_response`, `sse`, `websocket`, `peer_handshake`, `device_link`, `bencode`, `nrepl`, `frames`, `dap`, `lsp`, `feature_manifest`, `app_manifest`, `package`, `catalog_index`, `signature`, `composition`, `qr_code`, `url`, `oauth`, `history`, `token_file`, `adapters`, `syntax`, `language_grammar`, `language_tokenizer`, `gltf`, `scene`, `icc`, `tempera_project`, `image_file`, `images`, `audio`, `sound`, `data_models`, `key_press`, `session`, `strings_message`, `picks`, `places` or `sketch` in place of
`session`. `-fork=4 -ignore_crashes=1`
keeps going after a crash, on 4 cores. A Debug build keeps nlohmann::json's assertions on; whatever the build type,
the code is compiled `-O1 -g`, as libFuzzer recommends.

**macOS.** Apple's clang has no libFuzzer. Homebrew's LLVM has one (`brew install llvm`; checked with LLVM 23).
Build with it, linked against its own libc++, as `brew info llvm` says:

```sh
LLVM=$(brew --prefix llvm)
CC=$LLVM/bin/clang CXX=$LLVM/bin/clang++ \
LDFLAGS="-L$LLVM/lib/c++ -L$LLVM/lib/unwind -lunwind -Wl,-rpath,$LLVM/lib/c++" \
  cmake -S . -B build-fuzz -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DAFFRESCOUI_BUILD_FUZZERS=ON -DAFFRESCOUI_BUILD_EXAMPLES=OFF -DAFFRESCOUI_BUILD_TESTS=OFF
```

Then build and run them as on Linux. Or run the Linux commands in a container (Docker or Podman), which is what CI
does:

```sh
docker run --rm -it -v "$PWD":/src -w /src ubuntu:24.04 bash
apt-get update && apt-get install -y clang-18 libclang-rt-18-dev cmake ninja-build git python3 \
  libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libxext-dev libwayland-dev libxkbcommon-dev \
  wayland-protocols pkg-config
```

## When one fails

libFuzzer writes the input to `crash-<sha1>` (or `leak-`, `timeout-`, `oom-`) in the current folder, or in the
`-artifact_prefix` folder. CI uploads it as the `fuzz-<target>` artifact. To replay it, run the target on the file:

```sh
build-fuzz/tests/fuzz/affrescoui_fuzz_session crash-1234abcd           # runs that input once and shows the error
build-fuzz/tests/fuzz/affrescoui_fuzz_session -minimize_crash=1 -runs=10000 crash-1234abcd   # a smaller one
```

A failing input is a bug in the library, not in the target. Fix it, and add the input (or a readable version of it)
as a regression test in `tests/unit/`, as the tests marked "Found by fuzzing" there do. Keep the input itself in
`regressions/<target>/`, under a name that says what it found: `corpus.py` adds those files to the target's seeds, so
every run tries them again. A broken rule prints
`affrescoui fuzz: broken rule: ...` before stopping.

## CI

The Fuzz job of `.github/workflows/ci.yml` builds every target (clang 18, Debug, address and undefined sanitizers) and
runs each for 60 seconds, on a pull request with the `full-ci` label or from "Run workflow" only
(`.github/workflows/fuzz.sh`, which finds the targets in the build: a new one needs no edit there).
`.github/workflows/long-checks.yml` runs each for 15 minutes on demand (Actions, "Long checks", "Run workflow", for as
long as you ask) and on a `v*` tag, never on a schedule, and keeps the corpus it grew in the Actions cache; every run
starts from the latest one, so the search goes on where it stopped. A failing input is uploaded as the `fuzz-found` artifact, in a folder named after its target.

A fuzz build also has one test per folder of `regressions/` whose target it built, `fuzz/regressions/<target>`, which
runs the target once on each of the folder's files:

```sh
ctest --test-dir build-fuzz/tests/fuzz -R fuzz/regressions --output-on-failure
```

## Files

| File | What it is |
|---|---|
| `json.cpp`, `expression.cpp`, `diff_functions.cpp`, `data_uri.cpp`, `revision.cpp`, `session.cpp`, `commands.cpp`, `delta.cpp`, `text.cpp`, `richtext.cpp`, `actions.cpp`, `path.cpp`, `text_model.cpp`, `terminal.cpp`, `find_pattern.cpp`, `search_glob.cpp`, `path_tree.cpp`, `git_policy.cpp`, `scenarios.cpp`, `png.cpp`, `http_response.cpp`, `sse.cpp`, `websocket.cpp`, `peer_handshake.cpp`, `device_link.cpp`, `frames.cpp`, `url.cpp`, `oauth.cpp`, `history.cpp`, `token_file.cpp`, `git_output.cpp`, `gltf.cpp`, `scene.cpp`, `morph.cpp` and the others named above | The targets |
| `Fuzz.hpp` | What they share: the input as text, the JSON template, `broken()` |
| `corpus.py` | Writes the seeds and dictionaries: from the templates (`examples/templates.json`), the examples and the protocol table in `SCREEN_FORMAT.md` and `VERSION_CONTROL.md`, and the operators in `Expression.cpp`. Generated rather than checked in, so they follow the docs |
| `CMakeLists.txt` | The targets, added when `AFFRESCOUI_BUILD_FUZZERS` is on |

To add a target, for a new kind of input: a `<name>.cpp` with `LLVMFuzzerTestOneInput`, one `affrescoui_fuzzer()`
line in `CMakeLists.txt`, and its seeds in `corpus.py`; CI finds it in the build. A target without seeds in `corpus.py`
starts from its `regressions/` folder alone.
