# Benchmarks

Measures what a change costs in speed, memory and tokens, the same way on a laptop and in CI.

- `affrescoui_bench` runs the workloads below through the library's public API. It prints one JSON object per
  workload.
- `tokens.py` counts the tokens of what agents read and write.
- In CI, the `Benchmarks (callgrind)` job of `.github/workflows/ci.yml` runs both on a pull request's base and head, and puts the tables in the job
  summary. It fails when a workload's instruction count grows by more than 3%.
- `scaling.py` measures how each area's cost grows with its n, and fails when it grows faster than the baseline's
  ("Scaling", below).

## Running them

```sh
cmake -S . -B build -G Ninja -DAFFRESCOUI_BUILD_BENCHMARKS=ON   # off by default
cmake --build build --target affrescoui_bench
python3 tests/perf/run.py                        # every workload, wall clock: about 5 s
python3 tests/perf/run.py --only update,frame    # the workloads whose names start with these
python3 tests/perf/run.py --skip load --runs 3   # leave some out; fewer runs
python3 tests/perf/run.py --callgrind --skip frame   # instruction counts (Linux, valgrind installed before the build)
python3 tests/perf/run.py --callgrind --only update --annotate update/400 --out out/perf.jsonl   # and where they go

pip install --require-hashes -r tests/perf/requirements.txt   # tiktoken, for the token counts only
python3 tests/perf/tokens.py --table
```

`--annotate a,b` keeps those workloads' callgrind output beside `--out` (or in the current folder), with
`callgrind_annotate --inclusive=yes` of each in `<name>.annotate.txt`: the instructions per function, callees included.
[PROFILE.md](PROFILE.md) is a profile of the missed budgets made this way and with a sampler. On macOS, sample one workload in a loop
(`./build-release/affrescoui_bench --only update/record/400 --runs 2000 &`, then `sample <pid> 10 -file out.txt`);
BENCHMARKS.md's causes of the misses come from that. The `command/` workloads stop after 30 runs (a peer's run burst).

`run.py` only passes its options to `./build/affrescoui_bench`, which you can also run yourself. The workloads that need
a window open hidden ones, so a display is needed, like the rendering check (`xvfb-run` on a Linux server).

Compare two checkouts as CI does: write each one's results to its own directory, then compare them.

```sh
python3 tests/perf/run.py --out out/before/bench.jsonl        # on the base
python3 tests/perf/run.py --out out/after/bench.jsonl         # on your change
python3 tests/perf/compare.py --base out/before --head out/after
```

On a laptop the wall clock changes by a few percent from run to run, and on a busy machine by 5 to 17%. Repeat a
run before you trust a small change, and compare the counts, which don't move with the load: `retiredInstructions`
and `allocations`.

```sh
python3 tests/perf/run.py --repeat 5 --out out/after/                   # 5 processes: the median per workload
python3 tests/perf/run.py --base ../base/build-release --build build-release --repeat 5 --out out/ab
python3 tests/perf/compare.py --base out/ab/base --head out/ab/head
```

- **`--repeat N`** runs the program N times. Each workload's `value`, `allocations`, `retainedBytes` and
  `retiredInstructions` become the median over the processes; `processes` says how many and `processSpread` how much
  their values differed ((max − min) / median). An `--out` ending in `/` is a folder, and gets `bench.jsonl`.
- **`--base DIR`** runs a base build (a folder holding `affrescoui_bench`) and the head alternately, B H B H …, N times
  each, so both see the same moments of the machine. `--out` is a folder: `base/bench.jsonl` and `head/bench.jsonl`.
- Both write `machine.json` beside the results: the processor and system, the cores, the commit, the load average
  before and after, and the times in UTC (never a user name, host name or path). Above a load of a quarter of the
  cores, `run.py` warns on stderr. Neither takes `--callgrind`, whose counts are exact.

`compare.py` marks a change in time **beyond noise** when it is over 3% and over twice the larger `spread` or
`processSpread` of the two sides. It reports the hardware's retired instructions and the allocations of the timed
workloads too. None of this is gated: CI's gate stays the instructions counted under callgrind.

## Output

Each line is one workload:

```json
{"name":"update/400","value":24421.667,"unit":"us","runs":15,"operations":1,"allocations":747768.0,"retainedBytes":32.0}
```

| Field | Meaning |
|---|---|
| `name` | The workload. The part before the first `/` is its group |
| `value` | The median over `runs` measured runs, per operation, in `unit` |
| `unit` | `ns`, `us` or `ms` of wall clock. Frames use the main thread's CPU time. Under callgrind it is `instructions` |
| `runs` | How many measured runs. One warm-up run comes before them |
| `operations` | How many operations one run does. `value`, `allocations` and `retainedBytes` are per operation |
| `allocations` | Calls to `operator new` per operation (median) |
| `retainedBytes` | Bytes allocated during the run and still allocated after it, per operation. This is the memory a run keeps |
| `minimum` | The fastest of the measured runs, per operation, in `unit`. Not written under callgrind |
| `spread` | How much the runs' times vary: (75th − 25th percentile) / median, by nearest rank. Not written under callgrind |
| `retiredInstructions` | Instructions the processor retired per operation (median), read from its hardware counter around each measured run. Written only where the system lets the program read it (macOS; Linux when `perf_event_paranoid` allows) and never under callgrind |

`allocations.cpp` replaces the global `operator new` to count `allocations` and `retainedBytes`. Allocations through
`malloc`, such as the OpenGL driver's, aren't counted.

`retiredInstructions` (`InstructionCounter.hpp`) barely moves between runs on a busy machine, where the wall clock
varies by 5% or more, so it is the number to compare before and after a change on a shared computer. On macOS it counts
the whole process, so a workload whose services run on other threads counts their work too; on Linux it counts the
main thread. Either way it compares a build with another on the same machine. It is not callgrind's count (another
model of the processor, another scope): never compare the two.

## The workloads

| Workload | What one operation is |
|---|---|
| `expressions` | One evaluation of an expression from `tests/unit/expressions.cpp`. Every expression that succeeds is used, except the two that test the 10,000-item limits. Each run evaluates the table 100 times. Evaluation reuses the compiled expression, as a screen does |
| `expressions/tracked` | The same evaluation as `expressions`, recording the places of the state it reads, as an update does: one read set, cleared before each evaluation |
| `expressions/list-400` | One card of a list of 400 cards of 12 fields, through three values evaluated as a computed value is (reads recorded, the result turned into JSON): a `filter` by column and text, a `map` that adds a field, and a `count`. Each run evaluates the three values once |
| `fuzzy/100000` | A quick pick's filter: `fuzzySort` over 100,000 path-like texts, keeping the best 50. Roadmap item 8.3 asks for 10 ms or less |
| `commits` | One small commit (a label's text) on the Kanban template's history, 1,000 per run. `retainedBytes` is the memory each commit keeps |
| `text` | Measuring and wrapping 10,000 lines, in Roboto at 15 px, to 240 px |
| `history/commit/<n>` | One small commit (a label's text) on a Kanban history of 100 or 10,000 commits, 100 per run: the same cost at both sizes, and `retainedBytes` is what each commit keeps. Each run adds to the history |
| `history/blame` | Blame of a node no commit changed, on the 10,000-commit history: it reads every commit back to revision 0 |
| `history/diff` | A diff of two commits on the 10,000-commit history, the farthest from their snapshot: the worst rebuild |
| `history/undo/independent/<n>` | Undoing revision 1, which set an action no later commit touched, on a history of 100 or 10,000 commits: worked out and committed (the commit checks the document, as every commit does). Between runs it is undone again, unmeasured: the same cost at both sizes |
| `history/undoPlan/conflicts/10000` | The plan of an undo of revision 1 on the 10,000-commit history, which set 8 actions that later commits spread over the history set again: 8 conflicts, each traced to the commit that built on it |
| `history/load/10000` | Opening a folder holding a history of 10,000 commits (written once, unmeasured, as one change set) |
| `load/<template>` | Parsing, validating and building a template into a window. The window is opened before the run. Each run keeps its screen, so `retainedBytes` is the memory of a loaded screen |
| `build/<template>` | Building a template into a window (`Screen::build`, with its checker warnings). The window is opened and the screen read, its fonts loaded, before the run. `retainedBytes` is the memory of the panels built and what the runtime keeps for them: divide it by `panels`, the panels built, for the memory per panel |
| `update/<cards>` | One state change on the Kanban template, filled to 14, 100 or 400 cards, followed by its reconciliation and layout. The change renames the board (`set state.board`). The board is filled by copying the template's own 12 cards into its four columns in turn, so even `update/14` has two copies |
| `revision/<template>/<edit>` | One canonical edit from `edits/<template>.json`, applied as a revision: the commit, the reconciliation and the layout. Each edit has its own screen. Between runs the edit is taken back, unmeasured. The history still grows (see below) |
| `update/read/<cards>`, `update/record/<cards>` | On the same board, one label that only a probe overlay reads changes (`state.benchRead`), or one card's record is written (an `update` of `issues`). `panels` is the screen's panel count |
| `update/animation/400` | On the 400-card board, a 16 px panel's `rotate` moves on by 6 degrees: one frame of a turn |
| `update/panels-50000`, `update/panels-50000-without-layout` | One changed value on a screen of 50,000 panels in keyed rows, with its layout or without it |
| `update/app-50000`, `update/app-50000-without-layout` | One row's value changed on 50,000 panels shaped like an app: 100 sections of 10 component groups of 25 keyed rows, 400 state places read by labels, a computed value per section |
| `update/list-<edit>-25000`, `…-without-layout` | On the 25,000-row keyed list of `update/panels-50000`: an item appended, inserted at the front, removed from the front, or the list reversed. Between runs the edit is taken back, unmeasured. Some of these take seconds, so they run 5 times |
| `update/computed-unrelated/400` | A state key that nothing reads changes, beside a computed list of 400 items that a watch names |
| `update/parameter/400` | One of 400 uses of a component gets a new parameter value |
| `update/lisp-row/25000` | One item of a 25,000-row list written as a program changes: each row's label is a function of its item |
| `revision/state-only/400` | A revision that sets one state key on the 400-card board: everything a revision does, with no change to the document |
| `revision/one-label/<cards>` | A revision that renames the logo (`#logo/text`) on the board with 14, 100 or 400 cards. It uses the JSON twin (`examples/flow/json`): in the program the logo is built, so a pick can't change it |
| `layout/400` | Laying out the largest screen, the Kanban template with 400 cards, after a resize |
| `layout/5000` | The same with 770 cards: 5,066 panels, more than the 5,000 that roadmap item 4.5 sets 4 ms of layout for |
| `layout/5000/change` | On that screen, one card's title changes, then the layout: only what the change moves is laid out again |
| `frame/<cards>` | Laying out and drawing a full frame of the Kanban template with 14 or 400 cards (`Window::invalidate()`: every panel laid out, recorded and drawn again). This is the main thread's CPU time; the GPU's work isn't counted |
| `frame/blink/400` | On the 400-card board, the text field's caret appears or disappears (its focus changes, as a blink would), then a frame: only that field is recorded and drawn again. The main thread's CPU time, presenting the frame included |
| `frame/blink/400/drawn` | The same, without presenting the frame (`detail::renderWithoutPresenting`): what the frame costs the library, the windowing system's own part left out. Roadmap item 7.8 asks for 0.1 ms or less |
| `frame/list-append-25000` | On the 25,000-row keyed list of `update/panels-50000`, an item appended as `update/list-append-25000` appends it, then the frame laid out and drawn: the main thread's CPU time. Between runs the item is taken back and drawn, unmeasured. It runs 5 times and has no budget. Each `frame/` result also gives `drawCalls`, the draw calls of its last frame |
| `morph/capture/400` | On the 400-card board with Morph on, recording what the window shows before a change, as a revision does before it commits. Between runs the capture is laid out with nothing changed, unmeasured, which ends it |
| `morph/tick/400`, `morph/frame/400` | On that board, a morph in which every card in view moves (a revision opens the side panel), held, a step on: its presentations computed and not drawn, or the frame drawn without presenting it |
| `morph/revision/400`, `morph/revision/400/off` | The canonical edit that swaps the board's first two columns, applied and laid out with Morph on (its capture and plan included) and off. A lock in `locks.json` keeps the first within 1.05 times the second |
| `shapes/infer/400` | On that board, every collection of the screen and its shape inferred, as the lens chooser asks when it opens (CPU time) |
| `lens/switch/400` | On that board with Morph on, its cards switched to the calendar lens and laid out, the morph's capture and plan included. Between runs, unmeasured, the lens is cleared and the morph ended |
| `lens/update/400`, `lens/update/400/off` | One card's title changed on that board (a record written, its update run and laid out), seen through the calendar lens and as written. The first reports `overNoLens`, how much longer it takes than the second, in percent |
| `forms/choose/tempo`, `forms/choose/tempo/none` | On the music player template, narrowable to 320, the window widened or narrowed by one unit on the full form and what the resize queued run, without laying out: the forms chosen again. The second has no `forms`; the first reports `overNoForms`, how many milliseconds more it takes |
| `forms/switch/tempo` | On that template, the window narrowed from 1280 to 360: the `mini` form's tree built and laid out, Morph off (the switch before Morph). Without a `mini` form of its own, the template is given its whole root again as one, the most a switch can build. Between runs, unmeasured, the window is widened back to the full form |
| `forms/update/tempo`, `forms/update/tempo/none` | On that template, the elapsed time set (a state key the progress bar reads, its update run and laid out) on the full form, with forms and with none. The first reports `overNoForms` and `overNoFormsInstructions`, how much longer it takes than the second, in percent of time and of retired instructions |
| `views/tree-expand-100k` | A folder of 100,000 items opened or closed in a tree (each run does both): its rows rebuilt, none drawn |
| `views/list-scroll-100k` | A list of 100,000 rows scrolled to a new place, then a frame: only the rows in view are drawn |
| `views/table-sort-100k` | A table of 100,000 rows sorted by a column of numbers, descending or ascending (each run does both) |
| `views/table-scroll-100k` | That table scrolled to a new place, then a frame |
| `editor/type-1k`, `editor/type-100k` | A key typed (a letter, then a backspace, in turn) in the middle of a file of 1,000 or 100,000 lines, then a frame drawn without presenting it, in a hidden window: 200 operations per run, each timed. With `AFFRESCOUI_PERF_BUDGETS` set, a run whose 99th percentile is over 8 ms fails (roadmap item 8.4b) |
| `editor/scroll-10k`, `editor/scroll-1m` | A file of 10,000 or 1,000,000 lines scrolled to a new place, then a frame drawn without presenting it. With `AFFRESCOUI_PERF_BUDGETS` set, a run whose 99th percentile is over a 120 Hz frame (8.3 ms) fails |
| `lisp/event`, `lisp/event-as-steps` | One event that adds 1 to a number in the state, through a program's function and through a step, 1,000 times: what the language adds to a handler (`lisp.cpp`) |
| `lisp/binding`, `lisp/binding-as-expression` | A frame after that event, with 100 labels bound to a program's function and to the same expression, per label: what the language adds to a binding |
| `lisp/binding-let`, `lisp/binding-let-as-function` | A frame after an event that turns a mode on or off, with 100 labels bound to `(if-let [m state.mode] (str/upper-case m) "none")`, which a binding writes as an expression, and to the same as a program's function, per label: what writing a `let` as an expression saves |
| `lisp/reload-200` | A change of one definition of a program of 200: the build, the review and the new interpreter |
| `lisp/open-<app>`, `lisp/open-<app>-json` | Every example written as a program (Arcadia, Calamaio, the code editor, Flow, Forge, Haven, the Launcher, Modello, Orrery, Sign in, Sinopia, Streak, Tempera, Tempo: 27 workloads) opened from its `lisp/` folder (a program) and its `json/` folder (Calamaio has none), read, built, judged, its program loaded and its screen built into a window, as each scenario opens its app again: what an app written as a program costs beside its JSON version (`tools/notation/lisp_metrics.py` times the first frame, in a fresh process) |
| `lisp/source-largest`, `lisp/source-largest-json` | Where each node with an id that the largest example written as a program shows is written (`Screen::source()`), from its `lisp/` and its `json/` folder, per node: what a pick reads to describe what the person pointed at, once the program's node origins are kept (the first pick after a change builds them, about one build) |
| `forge/open` | Forge (`examples/forge`), the demo IDE, parsed with its features, its folder (`tests/render/forge/folder`) granted as its workspace and indexed, and laid out (`forge.cpp`) |
| `forge/type`, `forge/switch-tab` | In Forge with two files open, a character typed into the first one, or the other tab shown; the update and the layout |
| `forge/search`, `forge/palette` | Forge's quick open filtered by a file name; its command palette opened, then filtered |
| `canvas/pan-100k` | A canvas of 100,000 items panned to a new place, then a frame recorded (all but OpenGL): only the items in view are drawn. A frame at 120 Hz has 8.3 ms |
| `canvas/pan-1k` | The same with 1,000 items: a lock keeps the 100,000-item pan within 3 times it |
| `graph/1000` | A 1,000-node graph (a grid, each node linked to the next) set, laid out and painted into a record |
| `graph/1000/drag` | One of its nodes dragged by its header: a frame (laid out and painted) per pointer move |
| `command/100`, `command/400`, `command/1600` | A board of that many cards in its state, shown as a keyed list: one card moved by an agent's `runCommand` (read, its arguments checked, judged by the run rules, run under the agent's name, logged, answered with what changed), its update and layout (`commands.cpp`). The run copies and compares the whole state, so it grows with the state |
| `command/<n>/action` | The same move as the app's own action, with its update and layout: what a run adds |
| `commands/list` | An agent's `getCommands` with `all` on Forge: every command, its arguments and whether the agent may run it. `bytes` is the answer's size |

Every workload is deterministic. The inputs are fixed, and screens load without a state file. Channels find no host.

The `revision` runs are not all alike, though. Taking an edit back is itself a commit: an `undo()`, then a revision
that resets the state. So each run adds two or three commits to the screen's history, and every update rebuilds the
`history` global from the whole log. A later run costs more than an earlier one. For example,
`revision/sign-in/rename-label` makes 5,536 allocations as the first measured run, and the median of 15 runs makes
8,056. A screen can't be discarded and loaded again without leaving its window behind, so there is no fresh history
for each run yet. Until then:

- the callgrind count (one run after the warm-up) and the wall-clock median (15 runs) are taken at different history
  lengths, so don't compare them with each other;
- `--runs` changes these workloads' values. Compare runs made with the same options.

The `command` runs come from one peer, which may have 30 at once, so its runs are kept to 25. Each one is added to
the screen's runs log, which every run's review message lists: a later run costs a little more than an earlier one.

CI compares base and head the same way, so the gate isn't affected.

## Tokens

`tokens.py` counts, for each template listed in `examples/templates.json`:

- `document`: the minified document, as the MCP server's first `get_screen` sends it;
- `outline`: `get_screen` with `outline=true`;
- `edit/<name>`: each canonical edit in `edits/<template>.json`, as an agent writes it for `submit_revision`.

It also counts `SCREEN_FORMAT.md` (`format-guide`), the guide that agents load. And `kit/<component>`: each desktop kit
component's general use in `kit.json`, as an agent writes it.

And with the `affrescoui` tool built (`build/affrescoui`, or `--cli`), each pick in `picks.json`: a node in each
example with a screen and a JSON document beside it, in both notations, one deep in the main view and one in a
component or an overlay. Each is counted three ways, under `<folder>-<notation>/pick/<id>`:

- the row itself: what an agent reads first for a request that points, the pick's line (the MCP server's `pick_lines`)
  and `get_source`'s reply, the source coming from `affrescoui source --json`;
- `/first-read`: what it reads first without one, the outline for a document over 32 KiB minified, else the document
  (for a Lisp program, the JSON document beside it, the same tree);
- `/ratio`: the first over the second.

`--table` prints them as a second table, with the median, smallest and largest ratio. Without the tool there are no
pick rows, and the error output says so.

The document and the outline come from the MCP server's own functions (`compact`, `outline`), so a change to what the
server sends shows up here. The counter is tiktoken's `o200k_base`. It stands in for Claude's tokenizer, which isn't
public, so compare ratios, not totals.

The canonical edits are typical agent requests: change a colour, rename a label, add a column or a filter, restyle, add
a button with its action, move a card, remove a node, and add an item or a node to each template. The `revision`
workloads apply every one of them, so an edit that no longer applies fails the benchmark instead of being counted.

## Budgets

The budgets are the targets of [BENCHMARKS.md](../../BENCHMARKS.md): speed, memory and tokens. `budgets.json` lists
them. For each one it gives the target, the workloads or token counts that measure it, the CI threshold, and the last
measured value with its machine, commit and date. `budgets.py` measures and checks them through `run.py`:

```sh
python3 tests/perf/run.py --build build-release --budgets              # each budget, met or missed
python3 tests/perf/run.py --build build-release --budgets --markdown   # BENCHMARKS.md's tables
python3 tests/perf/run.py --build build-release --budgets --record     # writes the values into budgets.json
python3 tests/perf/run.py --budgets --from "$out/head"                 # CI: fails above a threshold
```

A budget's `workloads` are names, or prefixes when they end in `/` or `-` (`update/read/` is every size of it,
`budgets/idle-` every template); a budget is met when its worst workload is. `budgets.py` itself checks that
`budgets.json` is well formed, and proposes thresholds from a Linux callgrind run:

```sh
python3 tests/perf/budgets.py --check                                  # every budget has its fields
python3 tests/perf/budgets.py --propose-thresholds --from "$out/head"  # a ciThreshold for each pending budget
python3 tests/perf/budgets.py --audit [--from out/a1]                  # what needs a look (report only)
```

`--propose-thresholds` reads the `callgrind.jsonl` of a folder `ci.sh` measured and prints, for each `"pending"`
budget that met its target when recorded, a threshold 3% above its worst workload's instruction count
(`THRESHOLD_ROOM`), as a line to paste into `budgets.json`. A budget that missed stays pending: a threshold above a
miss would hold the miss. So does a memory budget (`residentBytes`) or the idle one (`processMs`): instructions per
operation can't hold them. To set thresholds from CI's measurements, download a run's `benchmarks` artifact:

```sh
gh run download <run id> -n benchmarks -D out/ci
python3 tests/perf/budgets.py --propose-thresholds --from out/ci/head
```

`--audit` exits with 0 and prints the token budgets whose threshold breaks the rule below (a missed one's is its
recorded value, a met one's its target), the pending bench budgets that met their target (ready for
`--propose-thresholds`), and with `--from DIR` each budget workload and lock workload that no result in `DIR` matches:
a renamed workload leaves them measuring nothing.

`run.py --budgets --repeat N` runs each process group N times and keeps the median per workload; `--record` writes the
load average at the start (`load`) and the processes (`runs`) into each `measured`, beside the machine, commit and
date.

The `budgets` group measures what no other workload does:

- `budgets/idle`: one second of the Kanban template's event loop with nothing happening. `processMs` is the CPU time
  of every thread in that second.
- `budgets/idle-<template>`: the same for each template in `examples/templates.json`. `budgets.py` runs them in a
  process of their own: a window left open by an earlier workload runs in the same event loop. CI doesn't time idle;
  `tests/unit/window/idle.cpp` holds it as counts instead: in a second of every template with nothing happening, no
  update, no frame, and no wake of the event loop but its own timers' (3 at most) and the quit (`Application::turns()`).
- `budgets/open-50mb`: a 50 MiB file read into the library's text editor.
- `budgets/forge-cold-start`: Forge from its document to its first frame.
- `budgets/forge-10-tabs`: Forge with 10 files open in tabs and a terminal that starts no shell. Each run switches tab
  and draws.

The memory budgets read `residentBytes`: the process's footprint on macOS and its resident set on Linux. `run.py` runs
each of them in a process of its own. The typing and scrolling budgets read the `p99` of their samples.

CI fails a budget only above its `ciThreshold`:

- **A number** is in what CI measures: instructions per operation under callgrind, or tokens.
- **`"pending"`** waits for a Linux callgrind run to set it.
- **`null`** gives its reason in `ciReason`, for example a wall-clock or percentile budget.

A target never moves, and a miss stays a miss. The threshold of a missed token budget is the value it was recorded at,
so the number can only get better.

## Scaling

A 3% threshold catches a change that makes one size slower. It misses a change that makes the cost grow faster with
the size of what is worked on, which small templates hide until a large app meets it. `scaling.py` measures that:

```sh
pip install --require-hashes -r tests/perf/requirements.txt   # tiktoken
python3 tests/perf/scaling.py                                 # wall time, allocations, memory, tokens
python3 tests/perf/scaling.py --callgrind                     # and instructions (Linux, valgrind)
python3 tests/perf/scaling.py --size large                    # the long checks' sizes
python3 tests/perf/scaling.py --skip scaling/history          # without the workloads whose names start with these
```

- `affrescoui_bench --scaling small` runs each area at 5 sizes that double; `--scaling large` at 7. The workloads are
  named `scaling/<area>/<n>` (`scaling_screens.cpp` needs a window, `scaling_engine.cpp` doesn't). `scaling.py` adds
  the agent areas, measured with the MCP server's own functions.
- For each area and metric, the least-squares line through (log n, log cost) gives the exponent k of cost ~ n^k. The
  metrics are instructions (callgrind, all but the frames), time (wall clock; CPU time for the frames), allocations,
  retained memory and tokens. A metric with a value of 0 (e.g. nothing kept) has no exponent.
- `scaling-baseline.json` gives each area its n and its target class (`O(1)`, `O(log n)`, `O(n)`, `O(n log n)`,
  `O(n^2)`), and holds the exponents recorded on Linux with callgrind, per size set (`--record` rewrites them and keeps
  the targets).
- The gate judges the metrics that barely move between runs: instructions, allocations, retained memory and tokens.
  It fails when an exponent is more than 0.15 above the baseline's, or when an area has no target. The `perf-change`
  label (`--allow`) reports a rise without failing; a missing target still fails. Time is reported only.
- An area meets its target when its first metric of instructions, tokens and time has a k at most 0.15 above the
  class's (0, 1 or 2), or 0.3 above it for the classes with a log. Missing it is reported, not failed: the baseline records where the library is today.
- Pull requests run the small sizes (`ci.sh`); the large ones run on demand (`.github/workflows/long-checks.yml`). The
  job summary has a table: each area's n, n range, exponent, target and whether it is met, then every metric's exponent.

The areas:

| Area | n | Target |
|---|---|---|
| `update` | Kanban cards | O(1): one state change, its reconciliation and layout |
| `layout`, `frame` | Kanban cards | O(n): a full layout after a resize; a full frame |
| `frame/damage` | Kanban cards | O(1): a frame that redraws one changed region |
| `load`, `build` | Kanban cards | O(n): parse, validate and build; build only |
| `revision` | Kanban cards | O(1): the same small patch to a growing document |
| `checker` | Kanban cards | O(n): the checker's findings and validation |
| `history/commit` | commits | O(1): a commit, and the memory it keeps |
| `history/restore`, `revert`, `diff`, `undoPlan` | commits | O(1); an undo's plan with no conflict walks no later commit |
| `history/blame`, `history/load` | commits | O(n): blame searches the whole history; loading reads it |
| `expressions/list`, `sort` | list items | O(n): filter, map and sum; O(n log n): a sort |
| `text/measure`, `wrap`, `shape` | characters | O(n): Latin, Greek and Cyrillic words with icons |
| `editor/insert`, `delete`, `caret` | lines | O(1): one key in an editor of n lines |
| `peer` | strings in a message | O(n): a peer's revision parsed, checked and committed |
| `agent/outline`, `agent/find` | nodes | O(n): the outline's tokens; `find_nodes`' time |
| `agent/reread` | nodes | O(1): the tokens of a re-read after one commit |
| `tokens/document` | nodes | O(n): the minified document (O(1) tokens per node) |

And the adversarial shapes: `adversarial/fonts` (characters that alternate between a font and its fallback),
`adversarial/deep` (panels nested n deep), `adversarial/line` (one word of n characters, no place to break),
`adversarial/siblings` (a stack of n labels) and `adversarial/keys` (one change in a state of n keys).

A new area needs its target in `scaling-baseline.json`, then `--record` on Linux with `--callgrind` for both size
sets.

## Adding a workload

1. Choose a group. `screens.cpp` holds the groups that need a window: `load`, `update`, `revision`, `layout` and
   `frame`. `engine.cpp` holds the ones that don't: `expressions`, `commits` and `text`, and `history.cpp` holds
   `history`. A new family is a new function that returns its `Workload`s, listed in `screenGroups()` or
   `engineGroups()`. In a new file, it also needs its own line in `CMakeLists.txt`.
2. Do the setup in that function: load the screen, build the inputs. It isn't measured.
3. Fill in the `Workload`:
   - its `name`;
   - its `unit` (pick one that gives values above 1);
   - its `runs` (enough for a stable median in a few seconds);
   - its `operations` per step;
   - a `step`: the measured work, and nothing else;
   - optionally a `prepare`, which gets each run ready (for example, it takes the last run's change back) and isn't
     measured.
   Steps must leave the screen as they found it, or prepare must put it back, so every run measures the same thing.
   If that can only be partly done, as with `revision`'s history, write down what changes from run to run.
4. Use only the public API (`affresco/affresco.hpp`), so the program builds against the base commit too.
   `expressions` is the one exception: it uses `Expression.hpp`, as the unit tests do.
5. Run it locally, then with `--callgrind` on Linux. Check that two callgrind runs give the same count.

Canonical edits are entries in `edits/<template>.json`: a name, then `submit_revision`'s arguments.
A template built by a program has its edits of the program in `edits/program/<template>.json`: under the edit's name,
its message and the definitions it changes (`"definition": "<file>/<entry>"`, then `from` and `to`, `append`, or the
whole `text`). The `revision/` workload of such a template applies that edit to the program as written, and its other
edits to the document as written.

## Why instruction counts gate CI

Shared CI runners are noisy. Their wall clock changes by 10% or more from run to run, depending on the machine and its
neighbours, so a 3% threshold on time would fail at random. Callgrind counts the instructions the CPU executes. For the
same program and inputs, the count barely moves between runs, so a small growth is a real one.

- Only the measured run is counted. `run.py` starts the program with callgrind's instrumentation off, and the program
  turns it on around each measured run, through valgrind's `callgrind.h`. Startup and OpenGL's software driver run
  uninstrumented, and much faster.
- Instructions aren't time. Cache misses and the GPU's work don't show. That's why the frames are timed, and their
  CPU time is reported without gating them: callgrind makes the software driver too slow to count.
- `ci.sh` builds and measures the base and the head on the same runner, with the same flags. If the base has no
  benchmarks, the head's numbers are reported alone.

The job fails if a workload's instructions grow by more than 3%. When a slowdown is intended, the maintainer adds the
`perf-change` label to the pull request. The tables still show the growth, and the job passes.

## Gains locked in

A 3% gate compares the head with its base, so a gain lost over many small steps would pass. `locks.json` holds the
gains that must stay: each lock says a workload costs at most `atMost` times another workload of the same run, in the
same unit. `compare.py` checks them on the head's results and fails the job like a growth in instructions (the
`perf-change` label lets it pass too).

- A lock may say `"field": "allocations"`: it then compares allocations per operation, which are exact and hold on any
  machine and under callgrind, in any unit of time. The default, `"value"`, compares the value in the same unit.
- A lock whose workloads the head didn't measure is listed as "not measured". It fails when the base measured them:
  a renamed or removed workload must not switch its lock off unseen.

| Lock | At most | The gain |
|---|---:|---|
| `layout/5000/change` / `layout/5000` | 0.05 | incremental layout: one change lays out only what it moves |
| `frame/blink/400/drawn` / `frame/400` | 0.5 | damage regions: a blinking caret redraws only its region |
| `frame/blink/400` / `frame/400` | 0.8 | an unchanged frame reuses the cached draw list |
| `update/400` / `update/14` | 1.5 | a state change finds its readers by place: 400 cards cost what 14 do |
| `update/panels-50000-without-layout` / `update/14` | 6 | a 50,000-panel screen evaluates only what reads the change |
| `update/app-50000-without-layout` / `update/14` | 50 | an app of 50,000 panels too, far below the 3,571 times of a walk |

When set, the ratios were 0.007, 0.21 and 0.46, then 1.00, 2.5 and 24.7 (macOS, wall clock); the limits leave room for
noisy runners and for callgrind, whose ratios CI sees. `locks.json`'s note lists every lock's measured ratio, and
BENCHMARKS.md the ratios wanted as locks that the code doesn't reach yet. A new lock must hold on the head when it is
added, at about twice its measured ratio, and never so loose that linear growth would pass it. The compiled screens and the
expression cache are held by the scaling gate instead (`update`, `revision` and `expressions/*`, above). Where layout,
images, icons and partial redraws put each node is held by the scenario suites in `tests/render/screens/` (ctest
`scenarios`), so a faster path can't change what the tree holds.
