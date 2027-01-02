# Unit tests

Fast tests for what needs no window: `core`, `vcs`, `format` (rules, expressions and the checker), `channel`, and
loading a `Screen`. They use [doctest](https://github.com/doctest/doctest) 2.4.12, fetched by CMake. The rendering check
(`tests/render`) covers what is drawn; these tests cover the logic underneath.

```sh
cmake -S . -B build -G Ninja && cmake --build build   # AFFRESCOUI_BUILD_TESTS is on in a top-level build
./build/affrescoui_unit_tests                         # or: ctest --test-dir build -R unit
./build/affrescoui_unit_tests --test-case="vcs*"      # some of them (doctest's --help lists the options)
./build/affrescoui_unit_tests --no-skip               # also the skipped ones (known bugs)
./build/affrescoui_window_tests                       # the few that need a window (or: ctest --test-dir build -R window)
```

A window's logic needs no display: the tests of what happens on a window (layout, input, focus, timers, review
steps, a screen's properties) use a **headless window** and a clock they move by hand, from
`modules/ui/render/src/Headless.hpp` (`detail::createHeadlessWindow`, `detail::ManualClock`), so they run in every CI
job and never sleep. Only drawing needs an OpenGL context: the tests of pictures are a separate program,
`affrescoui_window_tests`, made of the files in `window/`, which runs where the rendering check runs: on a desktop, or under Xvfb on Linux, as in CI.

## Where they are

The main files, not all of them: each file's `@file` comment, its first lines, says what it tests.

| File | Tests |
|---|---|
| `core.cpp` | `parseUntrusted`: the nesting limit, comments; the log's escapes; the portable C library calls (`Portable.hpp`) |
| `nesting.cpp` | The depth limit on what revisions and steps build (`maxDocumentNesting`): revisions refused, `set`, `push` and deep places stopped |
| `vcs.cpp` | `vcs::Repository`: revert, deny rules, outdated approvals, self-review, change sets, merges that no longer apply |
| `vcs_properties.cpp` | Properties of `vcs::Repository` over random revisions from seeded generators: revert, restore, change sets, permissions by effect |
| `vcs_undo.cpp` | Undoing an earlier commit that keeps the later changes: the options and the plan across the protocol, what is undone and what is a conflict, the choices, the undo mark, an undo only a reviewer applies |
| `vcs_undo_properties.cpp` | Properties of that undo over random histories from seeded generators: a plan changes nothing, what no later commit touched is undone, drop and keep, the mark, an undo of the undo restores |
| `undo_steps.cpp` | The steps of that undo on a headless window: `revert` with the person's choice, `undoPlan` from a handler, `Rules::brokenLines()` |
| `undo_flows.cpp` | That undo end to end, a second look at the engine: programs and definitions in use, keywords byte for byte, a model with records, features, an agent's undo reviewed (drop, rebuild, stale head), the limited reader, the rate, a forged mark |
| `history.cpp` | `vcs::Repository`'s history on disk: save and load, a changed screen file, damaged files, the lock |
| `expressions.cpp` | `format` expressions: a table of values and their results or errors, `truthy` |
| `channel.cpp` | `channel::Session` over an in-memory channel: hello, unknown messages, who may review, the log, `render`; `SocketChannel` over a socket pair: lines, the length limit (POSIX); `ProcessChannel` with small shell commands: output lines, stdin, closing ends the child's programs, no inherited pipes |
| `protocol.cpp` | The live protocol as a table: every message `SCREEN_FORMAT.md` lists, and its answer or error |
| `peers.cpp` | Limits on peers: the token bucket, a `Session`'s size and rate limits, the user check on accepted sockets, a `SocketChannel`'s bounded send queue |
| `audio_engine.cpp` | The audio module on engines the test pulls (`Output::Manual`) and on the null device: WAV made in the test decoded, resampled and seeked, tones, voices' gains, fades, balance and rate, PCM and encoded streams in chunks, underruns, events on the executor, the limits, NaN samples and a parser hang the fuzzer found |
| `listen_step.cpp` | The `listen` step and the `listening` variable with a recogniser the test drives: words at the caret, corrections, cancel, a press held, silence, a fan, a minute, the focus lost, its field or its row gone, rows moved around it, the mark until the microphone is off and in a small window, only the person's press starts it, errors, hostile words |
| `speech_server.cpp` | The `speech` module: a server's address, the WAV and the form sent, answers read with care, a session against a stub server on the loopback with a microphone the test speaks into, transcripts and the helper's frames |
| `intelligence_speech.cpp` | The settings' natives for a speech-to-text server: only the loopback, kept, tried and removed |
| `assistant_voice.cpp` | The assistant's microphone in both notations, with a recogniser the test drives: the words in its field, sent only by the person, Escape, closing and sending, a spoken draft that reads as code, and what each reason says |
| `audio_format.cpp` | The format's `audio` section and step on a Manual engine: a sound's state and actions, files only from allowed folders, URLs only through the host's network, the host's own sources, and revisions that can't change the section |
| `audio_capture.cpp` | `audio::Capture` on a device without hardware: blocks of silence until it is let go; no test opens a real microphone |
| `checker.cpp` | `format` checker: tables of screens and their findings, the revision policy, the templates (none) |
| `painter.cpp` | What a `Panel` asks its `Painter` to draw (shadow, rounded fill, border), and a `Painter`'s fallbacks |
| `png.cpp` | The PNG encoder behind `render` (`modules/ui/screen/src/Png.hpp`): each image decoded again and compared |
| `rules.cpp` | `format::Rules::checkChange`: control steps, and the actions, handlers and `run`s that reach them |
| `lisp_typed.cpp` | What `evaluate` gives the person's authority to: only what they typed, and the attacks, one per way text gets into a buffer |
| `lisp_gate.cpp` | Attacks from the independent review of the language: its natives, work no budget saw, what advice can keep or read, a JSON app staying static |
| `lisp_runtime.cpp` | A document's live program: handlers and bindings calling functions, reloads, limits, and the attacks on the checks by author, one per route (with the revision's scan off, so the check at run time holds by itself) |
| `rules_sections.cpp` | `format::Rules` on the capability sections (`permissions`, `channels`, `persist`, `include`): `validate` and `checkChange`, as tables |
| `sockets.cpp` | `channel::SocketServer` and `SocketChannel` over a real local socket in a temporary folder: lines both ways, a peer going away, the file's owner-only access, a busy or stale socket file |
| `screen_device_sync.cpp` | An app open on several devices, a `DeviceHome` and `DeviceMirror`s joined in memory (`DevicePair.hpp`): the snapshot, state and records both ways, conflicts, `devices`, timers, versions, a program, requests to the assistant, reconnecting |
| `screen_device_hostile.cpp` | A device that means harm: unknown and malformed messages, places it doesn't share, values and records that don't fit, changes of the app, floods, files; what the data rules, the person's key bindings and a write's authority keep from it |
| `screen_device_agree.cpp` | A home and its devices end with the same, whatever happens: answers lost with the link, records that refer to each other, undo on each device, edits before an answer, many files, a version that adds a model, and random use by three people with fixed seeds |
| `device_changes.cpp` | What that is built on: places that differ, the log of changes, long messages in parts, the `devices` section, `Store::replicate`, `Repository::follow` |
| `screen.cpp` | `Screen`'s paths: the default socket directory, where `persist` state is read from; the nesting limit on screen files |
| `text.cpp` | UTF-8 decoding, `Font` glyphs rasterised on demand into atlas pages, fallback fonts, the atlas limit, `fonts` with `fallback` (reads the examples' font files) |
| `shaping.cpp` | Shaped text: ligatures and their carets, kerning, marks, Arabic joining and right-to-left runs, fallback by coverage at the font's em, colour emoji and sequences, the shaping caches, wrapping by shaped widths; font files that aren't fonts |
| `fonts.cpp` | `FontCache`: the same font for the same file, size and fallbacks, shared files counted once, many fonts and sizes within its bound, fonts in use kept, system fonts that can't be used left out |
| `headless.cpp` | A headless `Window`: anchors, percentages, minimum sizes, rows and columns; clicks, mouse capture, hover, scrolling, focus; the tooltip delay, timers and deferred tasks on a manual clock |
| `timers.cpp` | `Window` timers, and a screen's timers, deferred tasks and animations, and what is left when it is destroyed (headless) |
| `review.cpp` | `accept` steps name the reviewed head; control steps while a proposal is previewed (headless) |
| `shapes.cpp` | `radius`, `borderWidth`, `borderColor` and `shadow` on a screen: applied, reset, errors, the border colour's transition (headless) |
| `runtime.cpp` | The runtime on a headless window: the shipped templates build, and the Kanban template answers a click; a screen destroyed before its window takes back everything that calls into it |
| `runtime_limits.cpp` | What a revision can't make the runtime do: computed values read each other at most 32 deep, a component or a screen inside itself is refused, a step writing through a value that isn't an object or a list reports an error instead of throwing, a list grows at most 10,000 past its end, `increment` doesn't overflow |
| `registries.cpp` | The format's registries: node types (order, factories, inherited property sets, replacing a type), steps (groups, control steps, a step registered twice), sections (validation, capabilities); the catalog built from them; an application's type |
| `scheduler.cpp` | The runtime's scheduler on a manual clock: `every`, `after`, `debounce`, `animate`, colour transitions, double clicks |
| `render_touch.cpp`, `touch_screens.cpp` | Fingers: what positions and times mean (tap, long press, pan, drag, pinch, cancel), what a window does with it, its on-screen keyboard and covered edges; then in a document, played by scenarios |
| `window/touch.cpp` | `affrescoui_window_tests`: a tap leaves no hover drawn; content that goes up for an on-screen keyboard is drawn as from scratch |
| `window/images.cpp` | `affrescoui_window_tests`: pictures of main and of a proposal, with the person's view left as it was |
| `window/changes_window.cpp` | `affrescoui_window_tests`: the Changes window: its proposal, accept and undo, rejection, the Source page; an undo that keeps a later change, its plan, a plan main moved past, the person's undo of a definition, the app's assistant asked to undo another way |
| `window/glyphs.cpp` | `affrescoui_window_tests`: colour emoji add no draw call to the text around them; the GPU textures of a font that is gone are freed (it draws with OpenGL) |
| `window/listening_mark.cpp` | `affrescoui_window_tests`: the microphone's mark above a screen that covers the window, in a very small one, and in no picture an agent gets |
| `Helpers.hpp` | What tests share: a screen with permissions, `MemoryChannel` |
| `main.cpp` | doctest's `main`, for both programs |
| `CMakeLists.txt` | The two programs: every `*.cpp` here, and every `window/*.cpp` with `main.cpp` |

## Adding tests

- Add a `TEST_CASE` to the file of the module it tests, named `"<module>: <what it shows>"`. A new module or area
  gets its own `.cpp` in this folder, or in `window/` if it needs a window. There is no list to edit: `CMakeLists.txt`
  finds the files with a glob (`CONFIGURE_DEPENDS`), so the next build compiles a new one. Parallel changes that add
  test files don't touch a shared file.
- A new expression is one more row in the table in `expressions.cpp`: the value, and its result or the error text.
- Tests pin behaviour through the public headers. Private ones are fine when a module's logic lives there: the
  sub-folders of `modules/shared/document/src` and `modules/ui/view/src` are on the include path (`Expression.hpp`). Don't make
  a header public for a test.
- Tests don't need a display or a network, so they run anywhere, CI included. Use a headless window for anything
  that happens on a window; only the files in `window/` need OpenGL. A test that needs files makes them in a temporary folder of its own and removes it
  (`history.cpp`, `sockets.cpp`, `peers.cpp`, `screen.cpp`); `protocol.cpp` reads `SCREEN_FORMAT.md`, `text.cpp`,
  `shaping.cpp` and `fonts.cpp` the fonts in `examples/shared/fonts` and `tests/render/fonts`, and `checker.cpp` the
  templates (`examples/templates.lisp`), which must have no findings (all from the checkout). The `ProcessChannel`
  tests start small programs through the system shell (`/bin/sh`, or `cmd.exe` on Windows).
- Property tests (`vcs_properties.cpp`) draw from `std::mt19937` with a fixed seed and read it with `%`, never
  through a `std::uniform_*_distribution`, whose numbers differ between standard libraries: a seed then gives the
  same cases on every platform. `CAPTURE` the seed and the step, so a failure says how to repeat it.
- CI holds a coverage floor for `core`, `vcs`, `channel`, `format/Rules.cpp` and `format/RulesControl.cpp`
  (`tools/quality/coverage-baseline.json`): a change that lowers their line coverage below it fails `Quality report`.
- Don't change library code to make a test pass. If a test finds a bug, keep it, mark it `* doctest::skip(true)`
  with a comment that describes the bug, and report it.
