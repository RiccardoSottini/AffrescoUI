# Contributing to AffrescoUI

How to build, check and test a change. The project's overview is `README.md`; the rules every change follows are in
`CLAUDE.md`.

## Build and check

```sh
cmake -S . -B build -G Ninja -DCMAKE_COMPILE_WARNING_AS_ERROR=ON
cmake --build build
ctest --test-dir build -j 3 --timeout 900
python3 tests/render/check.py          # every template and scenario, pixel for pixel
python3 tests/smoke/open_apps.py       # every app opens, every way
```

**A part of it.** `cmake --preset ui` and `cmake --preset server` configure one side with the shared modules (into
`build-ui` and `build-server`), and `-DAFFRESCOUI_MODULES="render;audio"` names modules. The modules are in three groups,
`modules/shared`, `modules/ui` and `modules/server`. Neither side may use the other, and `shared` may use neither: the
`directions` test (`tools/quality/directions.py`) fails on an include or a link that does.

## Servers in Lisp

The server modules need no window, and neither do their tests:

```sh
cmake --build build --target affrescoui_server_tests affrescoui_cli affrescoui_serve
./build/affrescoui_server_tests                                    # the modules, on Osteria and small programs
ctest --test-dir build -R "serve_osteria|conform_osteria|evidence_osteria|server_tutorial"   # the real programs
```

- **A rule, a query or a command of an example** comes with cases beside it (`*.cases.lisp`).
  `./build/affrescoui evidence examples/osteria` plays them, and names each rule whose loss no case would notice.
- **What a role is offered** is written in `contract/`. After a change of a server's program, run
  `./build/affrescoui contract examples/osteria --write`, and commit what it changes.
- **What the bindings say on the wire** is recorded in `tests/exchanges`, which anyone's server can be held to
  (`affrescoui conform <address>`). A change of a message changes its file there.
- **What a stranger sends** is fuzzed (`tests/fuzz/README.md`): a new message, file or form gets a target or joins one.
- **The tutorial and SERVER.md** are followed by the test `server_tutorial`: the page's commands are run, its answers
  compared, and the code that SERVER.md quotes must be the example's.

## Tests run without windows on screen

`AFFRESCOUI_HIDDEN=1` (any value but empty or `0`) opens every window of an AffrescoUI program hidden: it never comes
on screen, never takes the focus, and on macOS the program shows in neither the Dock nor the app switcher. Windows
still draw offscreen, so `AFFRESCOUI_SCREENSHOT`, `AFFRESCOUI_SCREENSHOT_AFTER` and the scenario runners capture the
same pixels as from a shown window.

Every harness sets it by default: `ctest` (each test's environment, from CMake), `tests/render/check.py`,
`tests/smoke/open_apps.py`, `tests/smoke/first_frames.py`, the end-to-end tests, `tools/affrescoui/check.py`,
`tools/media/capture.py` and `tests/perf/run.py`. To watch a run, set `AFFRESCOUI_HIDDEN=0`:

```sh
AFFRESCOUI_HIDDEN=0 python3 tests/render/check.py --only <scenario>
```

A program run by hand (`./build/affrescoui_launcher`) shows its windows unless the variable is set.

`AFFRESCOUI_VERIFY_UPDATES=1` checks every partial update against a full one: after each update that ran only the
readers of what changed, a full pass over the same panels must give the same values, or the screen reports the first
node and property that differ. It makes every update cost a full one, so it is for tests. When you change
`modules/ui/view/src/updates/` or `modules/shared/document/src/updates/` (or what records reads or marks places), run the unit tests and the scenarios with it:

```sh
AFFRESCOUI_VERIFY_UPDATES=1 ctest --test-dir build -j 4 --timeout 900
AFFRESCOUI_VERIFY_UPDATES=1 python3 tests/render/check.py
```

## Documentation comments

Every C and C++ file, type, function, constant and member has a Doxygen comment. The comments are short, plain and
all in one convention. `python3 tools/quality/doc_gaps.py <paths>` lists what is missing or off.

- **Form.** Only `///` before a declaration, and `///<` after a member or enumerator on the same line. No `/** */`, no
  `//!`. C files (`.h`, `.c`, such as the C API) keep C's own `/** */`. Commands are spelled with `@` (`@param`), never
  `\`.
- **The first sentence is the brief** (Doxygen's autobrief, `JAVADOC_AUTOBRIEF`): no `@brief`. It ends with a full
  stop. Further sentences and lines add only what a caller needs: limits, ownership, threads, what happens on failure.
  Doxygen ends that sentence at the first `.`, `?` or `!` followed by a space, a backtick, a quote or `<`, even inside
  code or quotes. So the first sentence holds no `e.g.` (write "for example"), no code like `app.<name>` or `a ? b`,
  and no quoted `'.'`. Put those in the second sentence.
- **Files.** Each one starts with `/// @file` and then a sentence saying what it holds (after `#pragma once` in a
  header).
- **Functions that act** start with a verb in the third person: `/// Moves a conversion.`, `/// Draws the caret.` A
  function that returns something besides acting adds `@return`.
- **Functions that answer** start with the answer, and have no `@return`: `/// The examples' directory.`,
  `/// Whether the overlay is on.`, `/// How many rows it shows.`
- **`@param`** for every named parameter, in order: the name, then a short noun phrase ending with a full stop
  (`@param on true to show it.`). A parameter left unnamed has none. `@tparam` for template parameters.
- **`@return`** says what comes back and its cases: `@return true if so.`, `@return An error, or std::nullopt.`
- **`@throws`** names the type and the case: `@throws std::invalid_argument When the name is empty.`
- **One line** when it fits in 120 columns: `/// A boolean. @param value It. @return The value.`
- **Types, aliases and constants** are described by a noun phrase: `/// The longest request it accepts.` Enumerators
  and data members take `///<`. A line declaring several names (`int width_ = 0, height_ = 0;`) shares one comment.
- **Special members** stay short: `/// Equal when every member is equal.`, `/// Frees the cached bitmaps.`,
  `///< Not copied: it owns its file.`
- **Once, at the declaration.** A function declared in a header is documented there, and its definition in the
  `.cpp` file is not. Functions local to a `.cpp` file are documented where they are defined. To share a comment, use
  `@copydoc` with the qualified name (`@copydoc affresco::VersionControl::propose`).
- **Words.** British English, the present tense, and plain words. Write `Draws the caret.`, never `This function draws
  the caret.`. Name another symbol as `Panel::setOverlay()`, a parameter in running text as `@p name`, and code in
  backticks. No placeholders like `/// Constructor.`, and nothing that repeats the signature.
- **Tests.** A `TEST_CASE` name is its documentation. Helpers in test files follow the rules above.

## Live tests

Give the host, the MCP server and the channels inside screens the same short socket folder of your own, so that
parallel sessions never meet: `--socket out/s` and `AFFRESCOUI_SOCKET_DIR=out/s`.

## Adding to the catalogue

The catalogue (`catalogue/`, its `README.md`) lists the versions of apps and the features that the Launcher installs.
To add an entry, open a pull request that adds its file and its lines in `catalogue/index.json`:

- **A version of an app.** Make it on an app of `examples/`, pack it with `affrescoui pack` and give it a licence
  (`--license`). List one or more scenarios under `proof`: they show what the version changes. Put it at
  `catalogue/<id>/<release>.affresco.json`, and list it under `packages` with its `base` app.
- **A feature.** Put its manifest at `catalogue/<name>/<release>.json` with its licence and its scenarios, and list it
  under `features`.

Then run `./build/affrescoui catalogue refresh catalogue` to write the digests and sizes, and
`./build/affrescoui catalogue check catalogue`. The check prints one line per problem and exits 1 on any. For each
entry, it checks that:

- the file passes the checks of `affrescoui inspect` (a package) or of a feature's manifest;
- the base app is in `examples/`, and its tree is the one the package was made on when the entry names the app's
  current release;
- the proof's scenarios pass, played headless on the package installed over its base;
- it adds no capability (`channels`, `services`, `connections`, `persist`) and no `uses`;
- it passes the scan for local paths, keys and tokens;
- it has a licence;
- its digest and size are the ones `index.json` lists.

A reviewer reads what the person would read before installing: the summary of `affrescoui inspect <file>`, the
definitions it adds, changes and removes, each hook and each piece of advice with the point it joins, and each
capability it asks for. A change that does more than it says is refused. Listing an entry is not a promise that it is
safe. The release key's signature on the index says that the maintainer published it and that it is unchanged since.
An entry still installs as a proposal that the person reviews and accepts.
