# `affrescoui`: the command-line tool for screens

One tool for screen files ([SCREEN_FORMAT.md](../../SCREEN_FORMAT.md)), for people, agents and CI. It is built with
the library (`cmake --build build` makes `build/affrescoui`; `-DAFFRESCOUI_BUILD_TOOLS=OFF` leaves it out) and installed
with it (`cmake --install`).

```sh
affrescoui check screen.json            # the schema, the format's rules and the checker
affrescoui fmt screen.json              # write it the way AffrescoUI files are written
affrescoui convert screen.json -o screen.lisp   # the same document in the Lisp notation (and back: --to json)
affrescoui strings report screen.json   # the text still written in place, and what each language misses
affrescoui render screen.json -o out.png --scale 2
affrescoui render screen.json -o out-125.png --scale 1.25   # a display set to 125%
affrescoui test screen.scenarios.json   # play the screen's scenarios: what passed, what failed
affrescoui run screen.json              # show it, and let people's clients and agents change it
affrescoui run --print program.lisp     # the tree a Lisp program builds
affrescoui repl                         # try the Lisp language
affrescoui lisp-binding "{{state.n > 1}}" # an expression as the Lisp form a program writes: ~(> state.n 1)
affrescoui help                         # every command; affrescoui <command> --help for one
```

## Commands

| Command | What it does |
|---|---|
| `lisp-binding <text>... \| --prove <file or folder>... [--verbose] \| --batch` | Writes a value's text with `{{...}}` as the Lisp form a program writes for it (SCREEN_FORMAT.md, "Writing an app as a program"): `'{{state.view == \'board\'}}'` is `~(= state.view "board")`, `'Hi {{name}}'` is `~(str "Hi " name)`. `--prove` takes every such text in the JSON files given (a folder's, locales left out), translates it, builds the form back as a program does and parses both: the trees must be the same (or, for what the build works out, the values); it prints how many are proven and why the rest aren't, and exits with 1 if one isn't. `--batch` reads a JSON list of texts and writes a list of `{form, locals}` or `{error}`, for tools. A path starting with a name the language has (`name`, `list`) is translated, and listed in `locals`: in a program it must be a local, a repeat's item or a component's parameter. |
| `repl` | Reads Lisp forms from the input, each as it is complete, and prints their values (`modules/lisp`). Definitions take effect and may replace earlier ones. Nothing in it reaches outside the program. |
| `run <file> [--print] [--socket DIR] [--data DIR] [--mode default\|acceptEdits\|plan] [--plugin changes.json]... [--nrepl [PORT]]` | Shows a screen and lets peers change it, as `affrescoui_launcher` does: `studio.sock` and `agent.sock` in the socket folder, the history and `persist` state in the data folder, `--plugin` change sets applied once. `--mode` holds for this run only. An app's folder, its `app.json` or `app.lisp`, or the entry screen its manifest names (a program's entry included, whose `include` form only an app's loader reads) opens as the app, as `affrescoui_launcher` opens it. With `--print`, or for a Lisp program of its own, it opens no window: it prints the tree the file builds as JSON (for an app, its whole document: its program built, its files merged), and on the error output each name a function uses that nothing defines; a build that fails exits with 1, naming the place. `--nrepl` lets an nREPL client (CIDER, Calva, Conjure) evaluate in an app written as a program once the person pairs it in the window: it listens on 127.0.0.1, prints the port and writes it to `.nrepl-port` beside the entry file (LISP.md, "Connecting an editor"). |
| `check <file> [--json]` | Checks a screen without opening a window: the JSON, the schema (`schema/affrescoui-screen.schema.json`, built into the tool), the format's rules as the library loads it, the checker (an `id` two nodes have, and what the screen refers to but doesn't define), and the screen built in a headless window as a host shows it (source `format`: what only building rejects, such as a property a node's type doesn't have or a layout property on the root, and the errors building logs, such as an expression that fails). One line per problem, or with `--json` one object: `{"file", "ok", "problems": [{"source", "place", "message"}]}`, `source` being `json` (or `lisp` for a file in the Lisp notation, checked as the tree it spells), `schema`, `format` or `checker`. An app's folder or its `app.json` (SCREEN_FORMAT.md, "Apps: app.json") is checked whole: the manifest, its entry screen with its themes, models and seeds merged in as the host loads it (nothing is written), and source `capabilities` for each one the screen uses that the manifest doesn't declare. |
| `render <file> -o out.png [--scale 1\|1.25\|1.5\|1.75\|2] [--size WIDTHxHEIGHT]` | Draws the screen's first frame offscreen, as the rendering check does (a hidden window, the file as it is, no saved history or state, channels finding nobody), and writes a PNG. `--scale` is the display's scale, in quarters (1.25 is a display set to 125%): the picture is the window's size times it, rounded. `--size` resizes the window first; a frame over 16,384 pixels a side (size times scale) is refused. Even a channel at an absolute path finds nobody. Needs OpenGL: a display, or Xvfb. |
| `test <scenarios.json>... [--json] [--only NAME] [--goldens DIR] [--update] [--out DIR] [--document FILE] [--locale TAG]` | Plays a screen's scenarios (SCREEN_FORMAT.md, "Scenarios"; `modules/automation`), headless unless one expects a picture, and reports compactly: `index.scenarios.json: 7 passed, 0 failed`, then `FAILED <scenario>, step <n>: <what>` per failure; with `--json` one line per file, `{"file", "passed", "failed", "failures": [{"scenario", "step", "problem"}], "scenarios": [{"name", "passed", "stepMilliseconds"}]}`, each step's time on this computer (a `wait` moves only the scenario's clock), to find the slow ones. `--goldens` is where the golden images of `expect image` are, `--update` records them all from this run, `--out` receives captures and frames that differ with their diffs. `--document` plays on that document instead of the scenarios' screen file (the running screen's, a proposal applied), its fonts and includes still found next to the screen file. `--locale es` plays them as on a computer set to that language, for the screens whose `strings` name no `locale`. Exits with 1 if a scenario failed or the file is malformed. The library's log is quiet unless `--verbose`. |
| `policy test <policy-file>... [--json]` | Judges each case's revision or command run, by its author, against the screen the file names (VERSION_CONTROL.md, "Policy tests"), applying and running nothing, and compares the decision (`allow`, `ask` or `deny`, and `person` for a run) and a part of the reason: `<file>: FAIL <case>: expected <decision>, got <decision> (<reason>)` per failure, then `index.policy.json: 8 passed, 0 failed`; with `--json` one line per file. Exits with 1 if a case failed or a file is malformed. |
| `fmt <file> [--check]` | Writes the file the way AffrescoUI files are written: tabs; an object written over several lines stays so, one member per line; anything else on one line, `{ "key": value }` and `[a, b]`, when it fits in 120 columns (a tab counts 4); empty lines between members kept; keys in their order; numbers and strings exactly as written. Formatting twice changes nothing. A `.lisp` file is written canonically, its comments kept (SCREEN_FORMAT.md, "The Lisp notation"); a Lisp program, or a file with a `~`, is refused rather than laid out as data, for now. `--check` changes nothing and exits with 1 if the file isn't formatted. |
| `convert <file> [--to json\|lisp] [-o FILE]` | Writes the file in the other notation (SCREEN_FORMAT.md, "The Lisp notation"): a `.lisp` file as JSON, written as `fmt` writes it, anything else in the Lisp notation, canonically; `--to` names the notation, `-o` a file (else the output). The tree is the same, key order included; comments in a Lisp file are dropped. Exits with 1 if the file isn't a value in its notation, naming the line and column, and for a Lisp program, naming the first definition that needs running: `run --print` writes what it builds. |
| `ids <file> [--check]` | Gives a readable id to every node that has none (`label-blocked`, `panel-top-bar`; SCREEN_FORMAT.md, "Every type"), writing only the new `"id"` members into the file, and lists them. `--check` changes nothing and exits with 1 if a node has none. |
| `strings report <file> [--json]` \| `check <file> [--json]` \| `extract <file> [--write]` \| `split <file> [--write]` | A screen's visible text (SCREEN_FORMAT.md, "Strings and locales"), through the screen file, or an app folder's entry screen, and what it includes from its own folder. `split` moves every language of those files to `locales/<language>.json`, and removes a file left with nothing else; if two files disagree on a key it writes nothing. `report` lists every text written in place, and each language's keys, missing keys and keys nothing reads. `check` does the same and exits with 1 if there is anything to fix; `affrescoui check` runs it on a screen with `"strings": {"required": true}`. `extract` moves literal text to `locales/<default>.json`, replacing each with its key, and lists it; `split` moves the languages of the screen's own `strings` to one `locales/<language>.json` each, first in its `include`. Both write only with `--write`, change only those values, keep the file's layout, and start from JSON: Lisp files are generated from it. Text around an expression (`"Saved {{name}}"`) is reported and left, because a good message needs someone's judgement about word order. |
| `export <file> [--from REVISION] [--name NAME] [-o changes.json] [--data DIR]` | Writes the revisions after `--from` (default 0, the file as loaded) of the screen's history on disk as a change set ("plugin"), to stdout or `-o`. |
| `schema [-o schema.json] [--doc SCREEN_FORMAT.md] [--types builtin\|examples] [--check]` | Generates the format's JSON Schema from the registries (the types, sections and steps the library has) and the reference in `modules/format/src/reference/Reference*.cpp`, to `-o` or to stdout, and with `--doc` the tables of `SCREEN_FORMAT.md` between its `<!-- generated: name -->` and `<!-- end generated -->` markers. `--types examples` adds the example apps' own types (`code`), the way an application's schema has its registered types. `--check` writes nothing and exits with 1 if a file is out of date: ctest `cli-reference` runs it on the repository's files. |
| `pack <app> [--whole] [-o file] [--name N] [--release R] [--description D] [--author A] [--license L] [--data DIR]` | Writes a version of an app, as its history in the data folder has it, to one package (`<id>.affresco.json`, VERSION_CONTROL.md, "Sharing a version: packages"): its document and the base it grew from, with `--whole` the app's files too. Never its records, state or history; refused, writing nothing, if it holds one of your paths or what looks like a key or a token. Prints what it holds and what it left out. |
| `inspect <file> [--app <app>] [--json] [--data DIR]` | Reads a package as untrusted input and prints everything installing it would do, worked out from its content: its kind, name, author (as written), base, size, files, assets, state keys, the definitions it adds, changes and removes, the hooks and advice it adds, what its code writes and the services it uses, the models it changes, a whole app's capabilities, permissions and seed data, and its signature (`none`, `trusted:<name>` from your `publishers.json`, or `unknown:<key>`). `--app` says whether the base is exactly the app you have, what doesn't merge with your copy and why it can't be installed. Exits 1 if the file is refused, with the reason. |
| `install <app> <file> [--data DIR] \| --new <folder> <file> [--data DIR]` | Installs a version into your copy of its app as a proposal only you can accept, in the host's changes window: prints the summary, refuses a package with problems (each naming its place) and never accepts it. What doesn't merge is listed there for you to keep yours or use theirs. `--new` writes a whole app's files into a folder that doesn't exist yet and proposes the version on it. Refused while a host has the app open (VERSION_CONTROL.md, "Installing a package"). |
| `trust <key> [--name NAME] [--remove] [--data DIR] \| --list [--data DIR]` | Keeps the publishers whose signatures you trust, `ed25519:<key>` with a name, in the data folder's `publishers.json`; `--remove` takes one out and `--list` lists them. A trusted signature says who made a file, never what it may do. |
| `sign <file> --key KEYFILE [-o out.json] \| --new-key KEYFILE` | Signs a feature's manifest, a catalogue's index (RFC 0004) or a package with an Ed25519 key, in place or to `-o`; an index first gets each release's `digest` and `size` from its file, so sign the manifests first. `--new-key` makes a key file only its owner can read (never over an existing file) and prints its public key, `ed25519:...`, which a host trusts with `Features::trustPublisher` and a person with `affrescoui trust`. |
| `import <file> <changes.json> [--data DIR]` | Applies a change set to the screen's history on disk, all or nothing, once: a change set the history already has is skipped. Refused while another program (a running host) writes that history. |
| `migrate <file>... [--check] [--write]` | Rewrites version 1 files (screens, scenarios, change sets, feature packages, catalogue indexes) as version 2, changing only the keys and values that changed, and lists each rewrite; without `--write` nothing is written. `--check` only names the files that need it. Signed files are left as they are (SCREEN_FORMAT.md, "Migrating from version 1"). |
| `source <file> <#id \| pointer \| address> [--json]` | Prints where a node is written (SCREEN_FORMAT.md, "Pointing at a node"), as an agent reads it with `getSource`: a heading, `<address>  <file>  (<kind>)`, then the text. For a JSON screen that is the node itself, in its file; for a Lisp program, the definition that writes it, at the line of its file where the node's form starts (`/program/columns.lisp/card-title  columns.lisp:205  (defview)`). With `--json`, `getSource`'s reply. The file loads as `check` loads it, an app whole, nothing written; text over 16 KiB is cut and said so. Exits with 1 if nothing is at that place. |
| `shapes <file \| app> [--json] [--time]` | Prints what each collection of a screen holds, as lenses read it (`format::Shape`): one block per collection, in document order, with its address (a JSON pointer into the document as the runtime renders it; for a program, also the definition and line that write it), how many items it holds now, its kind (`records`, `series` or `tree`), the field that identifies its items, the data collection its items are records of, each role and the field playing it, the group (the field naming an outer repeat's row, and that repeat's labels) and every field with its type; "written out" for siblings written one by one, and the roles read from what its rows draw. With `--json`, one array of objects `{"address", "count", "kind", "identity", "record", "roles", "fields": [{"name", "type", "values"?, "role"?}], "group"?, "source"?, "fromView"?, "written"?}`. `--time` prints to stderr how long finding them takes, the median of 5. The file loads as `source` loads it, an app whole with its seeds, built in a window never shown; nothing is written. A node's `"shape": false` leaves its collection out. |

The history on disk is the one the host keeps: `<data folder>/<file name>.history`, the data folder being `--data`,
else `$AFFRESCOUI_DATA_DIR`, else `~/.affrescoui` (`%APPDATA%\affrescoui` on Windows). See
[VERSION_CONTROL.md](../../VERSION_CONTROL.md), "History on disk" and "Change sets".

When the tool is built with the examples (the default), it knows their application types, as `affrescoui_launcher` does
(the Forge template's `code`); other unknown types show as plain panels.

## Linters and editors

`check --json` is what editors read: every problem with its `source`, its `place` in the document and its message;
a problem in a Lisp file's text says its line and column in the message. The VS Code extension
([editors/vscode](../../editors/vscode/README.md)) shows them on save, for `*.screen.json` and `*.screen.lisp`, and
opens an app's Lisp files as Clojure. A Clojure linter reads those files with the clj-kondo configuration in
[editors/clj-kondo](../../editors/clj-kondo/README.md): it finds mistakes in a function's body that `check` doesn't
(a wrong number of arguments, an unused binding), and `check` what a linter can't (a path that doesn't exist, the
app's other files).

## Exit codes

| Code | Meaning |
|---|---|
| 0 | Done. For `check`, `fmt --check` and `ids --check`: nothing to report. |
| 1 | The file has problems: `check` found some, `fmt --check`, `ids --check`, `schema --check` or `migrate --check` would change it, `import`, `pack`, `inspect` or `install` refused it, or the file isn't JSON for `fmt` and `ids`. |
| 2 | The command line is wrong: an unknown command or option, a missing file or value. |
| 3 | It couldn't be done: a file can't be read or written, no window could be opened, the history is damaged or in use. |

## Source

| File | What it holds |
|---|---|
| `main.cpp` | The command line: picks the command and prints `help` |
| `Cli.*` | What the commands share: exit codes, arguments, reading and writing files |
| `commands/` | One file per command, or per pair of commands that share their work: `check`, `fmt` and `ids`, `convert`, `export` and `import`, `import --from`, `migrate`, `policy test`, `pack`, `inspect`, `install` and `trust`, `schema`, `shapes`, `sign`, `source`, `test`, `run` and `render` |
| `ComposeCommand.cpp` | `contributions` and `check --compose` |
| `JsonText.*` | JSON as AffrescoUI files are written (`fmt`) |
| `Schema.*` | The JSON Schema check (`check`, `schema`) |
| `Embed.cmake` | Embeds a file (the schema) in the tool as a function |

## Tests

`check.py` here (ctest `cli`) runs every command on every template: `check` passes, `fmt --check` passes after
`fmt` and the JSON reads the same, every node has an id, `render` draws the same pixels as the rendering check's
runner for each template's first frame, every template's scenarios pass with `test` (and a failing expectation or a
malformed scenarios file exits with 1), a change set goes into a history on disk once and comes back out, `source`
finds a node in either notation, and a wrong command line exits with 2 and a missing file with 3. It needs a window, like the rendering check:

```sh
python3 tools/affrescoui/check.py     # or: ctest --test-dir build -R cli
```
