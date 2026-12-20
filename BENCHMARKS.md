# Benchmarks

What AffrescoUI promises in speed, memory and tokens, how each promise is measured, and what was measured. A target
missed is written as missed: the targets don't move, the code does.

## Method

- **Where.** The budgets were measured on an Apple M4 Pro, macOS 27.0.1, on 2026-12-01, at commit `06942afd` (the
  five image, file, WebSocket and store budgets at `bd4a1266`, the same code), with the machine shared with other work
  (a load average of 3–10). Wall-clock values on a loaded machine read high: several times are above the last record
  (2026-11-18) although the same day's run beside master (below) has them faster than master. The per-workload numbers
  (lists, locks) come from that run: master's Release build and this one's, interleaved workload by workload, at loads
  of 6–14. The agent benchmark was measured at commit `8b367ca` on 2026-10-22, and the picks ("What a pick saves") and
  the latest oracle runs on 2026-11-15, at commit `6f3b7584`, on the same machine. Other machines give other numbers.
- **Build.** Release (`-O3`), the benchmark alone:
  `cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release -DAFFRESCOUI_BUILD_BENCHMARKS=ON -DAFFRESCOUI_BUILD_TESTS=OFF -DAFFRESCOUI_BUILD_EXAMPLES=OFF`.
- **Workloads.** `affrescoui_bench` (`tests/perf`, described in `tests/perf/README.md`): each workload runs once to
  warm up, then `runs` times, and reports the median per operation, in wall-clock time (frames: the main thread's CPU
  time). Typing and scrolling time each operation and report the 99th percentile. The memory budgets run each in a
  process of its own and read the whole process's memory after the last run (its footprint on macOS, its resident set
  on Linux). Idle CPU is every thread's CPU time over one second of a template's event loop, with nothing
  happening, for every template, in a process of its own.
- **Worst case.** A budget that covers several workloads (every template's revisions, two sizes of state change) is
  the slowest of them, named in the table.
- **Tokens.** Counted with tiktoken's `o200k_base` on what the MCP server sends or receives (`tests/perf/tokens.py`):
  outlines, re-reads after one commit, the format guide's topics, the canonical edits of `tests/perf/edits`, the
  reference revisions of the agent benchmark's feature tasks, each desktop kit component's use (`tests/perf/kit.json`),
  and what an agent reads first when a person points at a node (`tests/perf/picks.json`, read with `affrescoui source`).
- **Image, file, WebSocket and store budgets.** Each is one workload of `affrescoui_bench`, its median per operation:
  `tempera/mips-4k` makes every mip of a 4,000 by 4,000 image of noise again, `tempera/composite-4k-modes` composites
  four layers of that size whole, three in blend modes other than normal, `search/read-8mb` reads an 8 MiB text file
  through an `fs` service, `net/frames-400k` reads a burst of 400,000 small masked WebSocket frames from one buffer, and
  `data/write/10000` writes one record's field to a store of 10,000 records and brings what a screen reads of it up to
  date (the whole collection and four queries). Their thresholds are `pending` until a Linux callgrind run sets them.
- **Morph's budgets.** `morph/capture/400`, `morph/tick/400` and `morph/frame/400` run on the 400-card board with
  Morph on (`tests/perf/README.md`). They were measured on the same machine on 2026-12-16, at a load average of 2, each
  the median of 3 processes, and each target is 1.5 times its value, rounded down: the capture 16.3 µs, a frame not
  drawn 1.75 µs (164 parts, 150 of them moving), a frame drawn 0.318 ms. Their thresholds are `pending` until a Linux
  callgrind run sets them.
- **Shapes' and lenses' budgets.** `shapes/infer/400`, `lens/switch/400` and `lens/update/400` run on the 400-card
  board (`tests/perf/README.md`); the update's value is how much longer it takes through the calendar lens than
  `lens/update/400/off`, the same update with none. They were measured on the same machine on 2026-12-18, at a load
  average of 3.6, each the median of 5 processes: inference 1.64 ms, a switch 12.99 ms, the update 16.9% shorter than
  with no lens. Each target is the plan's aim, which is tighter than 1.5 times its value. Their thresholds are
  `pending` until a Linux callgrind run sets them.
- **Portals' budgets.** `portals/open/tempo` and `portals/open/flow` open a portal on Tempo's transport and on a
  Kanban card (its tree built, laid out and drawn once); `portals/update/tempo` is an update the cut-out part reads,
  against `portals/update/tempo/copy`, the same work with the part copied into the app's own tree, in the processor's
  instructions; `portals/refind/8` is eight portals finding their parts after their list is sorted, against
  `portals/refind/8/none`, the same sort with no portal. They were measured on the same machine on 2026-12-20, at a
  load average of 3.4, each the median of 5 processes: an open 1.25 ms and 1.33 ms, an update 0.6% more instructions,
  a refind 0.161 ms more. Each target is 1.5 times its value, rounded down, which is tighter than the plan's aim.
  Their thresholds are `pending` until a Linux callgrind run sets them, or not enforced where the value is a ratio of
  two workloads in one run.
- **Measuring and recording.**

  ```sh
  python3 tests/perf/run.py --build build-release --budgets              # measures, prints a table
  python3 tests/perf/run.py --build build-release --budgets --record     # and writes the values into budgets.json
  python3 tests/perf/run.py --build build-release --budgets --markdown   # the tables below
  ```

  The targets, the values recorded (with machine, commit and date) and the CI thresholds are in
  `tests/perf/budgets.json`.
- **In CI.** The job "Benchmarks (callgrind)" counts instructions under callgrind on Linux, where wall clock is too
  noisy to compare, and fails when a budget is above its threshold: tokens for the token budgets, instructions per
  operation for the others. A threshold is `pending` until a Linux callgrind run sets it; wall-clock and percentile
  budgets (idle, frame, typing, scrolling) are not enforced there, with the reason in `budgets.json`. A missed token
  budget's threshold is the value it was recorded at, so it can only get better. `budgets.py --propose-thresholds
  --from <folder>` turns a Linux callgrind run into thresholds for the pending budgets that are met.
- **Idle in CI.** Idle is not enforced as a time: an idle second is a wall-clock measure, and a loaded runner would
  decide it. It is enforced as counts by `tests/unit/window/idle.cpp`: in an idle second of every template, no update,
  no frame, and no wake of the event loop but the template's own timers (3 at most) and the quit.
- **Gains held.** `tests/perf/locks.json` holds the ratios that keep the cost of a change flat as the screen grows
  (`update/400` against `update/14`, and so on); the benchmarks job checks them beside its 3% gate.

## Budgets

### Speed and memory

| Budget | Target | Measured | | Worst case | CI fails above |
|---|---:|---:|---|---|---|
| Idle CPU: 0% | 0.0% | 0.4% | **missed** | budgets/idle-music-player | not enforced |
| A full frame: 1 ms at most | 1 ms | 0.462 ms | met | frame/14 | not enforced |
| One state change: 1 ms at most at any size, a 50,000-panel screen included | 1 ms | 15.7 ms | **missed** | update/record/400 | pending |
| A peer's command run: 0.31 ms at most on a board of 400 cards, its update and layout included | 0.31 ms | 0.185 ms | met | command/400 | pending |
| A peer's command list: 1.4 ms at most on Forge, every command judged (getCommands with all) | 1.4 ms | 0.883 ms | met | commands/list | pending |
| A revision applied and reconciled: 2 ms at most | 2 ms | 30.3 ms | **missed** | revision/habit-tracker/change-colour | pending |
| An undo of an earlier change no later one touched: 2 ms at most, at any depth | 2 ms | 26.6 ms | **missed** | history/undo/independent/10000 | pending |
| The plan of an undo with 8 conflicts, 10,000 commits back: 12 ms at most | 12 ms | 8.85 ms | met | history/undoPlan/conflicts/10000 | pending |
| Typing in a 100,000-line file: 4.3 ms at most from key to frame, at p99 | 4.3 ms | 2.78 ms | met | editor/type-100k | not enforced |
| Scrolling a 1,000,000-line file: 1.1 ms a frame at most, at p99 (120 Hz allows 8.33) | 1.1 ms | 0.542 ms | met | editor/scroll-1m | not enforced |
| Opening a 50 MB file: 81 ms at most | 81 ms | 53.5 ms | met | budgets/open-50mb | pending |
| Opening a 50 MB file: memory at most 1.5 times the file | 78.6 MB | 62.4 MB | met | budgets/open-50mb | pending |
| Forge cold start to interactive: 300 ms at most | 300 ms | 402 ms | **missed** | budgets/forge-cold-start | pending |
| Forge with 10 tabs and a terminal: 150 MB at most | 150.0 MB | 218.4 MB | **missed** | budgets/forge-10-tabs | pending |
| Quick open over 100,000 files: 3.2 ms at most per keystroke | 3.2 ms | 2.1 ms | met | fuzzy/100000 | pending |
| Expanding a 100,000-node tree: 0.74 ms at most | 0.74 ms | 0.434 ms | met | views/tree-expand-100k | pending |
| An image's mips made anew: 28 ms at most, a 4,000 by 4,000 image of noise | 28 ms | 17.8 ms | met | tempera/mips-4k | pending |
| Four 4,000 by 4,000 layers, three in blend modes, composited whole: 470 ms at most | 470 ms | 304 ms | met | tempera/composite-4k-modes | pending |
| An 8 MiB text file read through an fs service: 2.7 ms at most | 2.7 ms | 1.56 ms | met | search/read-8mb | pending |
| A burst of 400,000 small WebSocket frames read: 6.3 ms at most | 6.3 ms | 4.03 ms | met | net/frames-400k | pending |
| One record written to a store of 10,000, what a screen reads of it brought up to date: 0.14 ms at most | 0.14 ms | 0.085 ms | met | data/write/10000 | pending |
| Morph's capture before a change: 0.024 ms at most on a board of 400 cards | 0.024 ms | 0.016 ms | met | morph/capture/400 | pending |
| A frame of a morph, not drawn: 0.0026 ms at most on a board of 400 cards, every card in view moving | 0.0026 ms | 0.002 ms | met | morph/tick/400 | pending |
| A frame of a morph, drawn: 0.47 ms at most on a board of 400 cards, every card in view moving | 0.47 ms | 0.318 ms | met | morph/frame/400 | pending |
| Every collection's shape inferred: 2 ms at most on a board of 400 cards | 2 ms | 1.64 ms | met | shapes/infer/400 | pending |
| A collection switched to a lens, its morph's capture and plan included: 16 ms at most on a board of 400 cards | 16 ms | 13 ms | met | lens/switch/400 | pending |
| An update seen through a lens: at most 20% longer than the same update with none, on a board of 400 cards | 20.0% | -16.9% | met | lens/update/400 | pending |
| A portal opened on the music player's transport, its tree built, laid out and drawn once: 1.8 ms at most | 1.8 ms | 1.25 ms | met | portals/open/tempo | pending |
| A portal opened on a Kanban card, found by its ref, its tree built, laid out and drawn once: 1.9 ms at most | 1.9 ms | 1.33 ms | met | portals/open/flow | pending |
| An update a cut-out part reads, run and laid out: at most 0.8% more instructions than the same update with that part's reader work done in the app's own tree (the part copied there) | 0.8% | 0.6% | met | portals/update/tempo | not enforced |
| Eight portals finding their parts again after their list is sorted: at most 0.24 ms more than the same sort with no portal, on the Kanban board | 0.24 ms | 0.161 ms | met | portals/refind/8 | not enforced |

### Tokens (o200k_base)

| Budget | Target | Measured | | Worst case | CI fails above |
|---|---:|---:|---|---|---|
| A template's outline: 600 tokens at most | 600 | 10,174 | **missed** | smart-home | 1,272 tokens |
| Forge's outline: 4,000 tokens at most | 4,000 | 6,985 | **missed** | forge | 4,000 tokens |
| A typical edit: 34 output tokens at most (the median canonical edit) | 34 | 28 | met | median of 35 canonical edits | 34 tokens |
| A re-read after one commit: 33 tokens at most | 33 | 27 | met | forge | 33 tokens |
| The format guide: 1,500 tokens at most per topic | 1,500 | 1,807 | **missed** | Values, expressions and state | 1,669 tokens |
| A whole feature request: 630 output tokens at most (the oracle's feature tasks) | 630 | 522 | met | clj-flow-label-counts | 630 tokens |
| What an agent reads first for a request that points: 1,500 tokens at most | 1,500 | 2,615 | **missed** | sinopia-json thumbnails | not enforced |
| A desktop kit component's use: 120 output tokens at most (tests/perf/kit.json) | 120 | 111 | met | dock | 120 tokens |
| An app's command list: 2,900 tokens at most (list_commands) | 2,900 | 2,406 | met | forge | 2,900 tokens |
| A command's line: 15 tokens at most (the median, list_commands) | 15 | 12 | met | median of 204 commands | 15 tokens |
| A run's answer of three changes: 74 tokens at most (run_command) | 74 | 61 | met | three changes | 74 tokens |
| The tools to use an app: 790 tokens at most (list_commands, run_command, undo_run) | 790 | 653 | met | list_commands, run_command, undo_run | 790 tokens |

### The misses

Each cause below comes from a macOS `sample` profile of the workload in a loop (8 s, about 5,500 main-thread samples,
inclusive shares), made for this table on the same build. "Master" is master's build in the same day's run, workload by
workload beside this one.

- **Idle CPU** is 0.4% of a core at its worst (the music player), not 0%. That template's own timer moves the simulated
  song once a second, so its state changes and it draws once a second. CI holds idle as counts, not time (Method).
- **A state change** takes 15.7 ms at its worst (`update/record/400`, one card's record written), against 1 ms: 14.7 ms
  over (master 25.0 ms). The store's write itself is under 2% of it: the time is in what reads the collection, run again
  (86%): the repeat over a query's result is reconciled whole (`ChildList::reconcileAll`, 38%), as a query's new result
  is a new list, not a keyed edit, and the computed values (29%) and scope variables (21%) built on it are evaluated
  again. `update/record/14` and `/100` take 1.5 and 5.2 ms, so this grows with the board. The other workloads of the
  budget meet it: `update/14`, `/100` and `/400` take 3 µs each, `update/read/400` 43 µs, `update/panels-50000` 12 µs
  (master 1.3 ms), `update/app-50000` 91 µs, `update/lisp-row/25000` 13 µs (master 1.2 ms) and
  `update/list-append-25000` 0.50 ms (master 4.7 ms).
- **A revision** takes 30.3 ms at its worst (`revision/habit-tracker/change-colour`), against 2 ms: 28.3 ms over (master
  33.1 ms in the same run). The workload applies the revision and undoes it. The screen's root is reconciled whole
  (`ChildList::reconcileAll` from `Reconciler::updateRoot`, 38%), its readers run again (`Tracker::runAll`, 26%), and
  the change is judged against the whole document (`Rules::judgeChange`, 17%). A revision that adds a column, a room or
  a terminal line, or moves a card, now takes 3–6 ms (`revision/kanban/move-card` 5.8 ms, master 27.5 ms), and one that
  only sets state 8.6 ms (`revision/state-only/400`, master 33.9 ms).
- **An undo of an earlier change** takes 26.6 ms at 10,000 commits, against 2 ms: 24.6 ms over (master 28.2 ms), about
  the same at 100 commits (24.9 ms), so it doesn't grow with the history. It is a commit, judged in full: the document
  checker is 73% of it (`format::check` under `Rules::judgeInFull`).
- **Forge cold start** takes 402 ms, against 300 ms (master 438 ms in the same run, so not a change of this run; the
  last record's 234 ms was at an earlier master, with a smaller Forge: 6,114 outline tokens then, 6,985 now). The
  checker that warns of a document's findings when a screen is built is 86% of it (`Screen::Impl::warnOfFindings`,
  `format::check`).
- **Forge with 10 tabs and a terminal** holds 218.4 MB, against 150 MB (231.7 MB at the last record). Not profiled here.
- **A template's outline** is 10,174 tokens at its largest (the smart home), against 600, and **Forge's outline** 6,985,
  against 4,000. Master counts the same: the examples grew after the last record (9,164 and 6,114 then). Both are above
  their CI thresholds.
- **The format guide's** largest topic ("Values, expressions and state") is 1,807 tokens, against 1,500, also above its
  CI threshold (1,669); master counts the same.
- **What an agent reads first for a request that points** is 2,615 tokens at its largest (`#thumbnails` in Sinopia's
  JSON notation), against 1,500. A JSON pick holds the node's whole subtree, and `#thumbnails` is a large container.

Met since the last record: **a peer's command run** (1.39 ms then, 0.185 ms now, with 6,214 allocations a run where
master makes 37,876) and **the memory of opening a 50 MB file** (257.2 MB then, 62.4 MB now). Both targets are tighter
now (Budgets).

### Beside the state-change budget

Three list edits on 25,000 rows are reported here, not in the budget: they change where every later row is, so they
are judged against a full pass of the list, not against 1 ms. The same day's run, wall clock, master beside:

| Workload | Time | Without layout | Master | Master without layout |
|---|---:|---:|---:|---:|
| `update/list-insert-front-25000` | 15.1 ms | 12.8 ms | 18.5 ms | 14.6 ms |
| `update/list-remove-front-25000` | 4.5 ms | 2.4 ms | 7.2 ms | 3.2 ms |
| `update/list-reverse-25000` | 113 ms | 117 ms | 130 ms | 118 ms |

A reverse moves every row: at the last record's profile, the list was reconciled whole and its rows built again. It
makes 1.5 million allocations, as master does.

### The locks this measurement allows

`tests/perf/locks.json` holds, against `update/14` (3.5 µs): `update/400` at 1.5 times (measured 0.95),
`update/panels-50000-without-layout` at 6 (4.0), `update/app-50000-without-layout` at 50 (26.8), and, new with this
measurement, `update/panels-50000` at 8 (3.4; master 408), `update/lisp-row/25000` at 8 (3.9; master 367) and
`update/list-append-25000` at 300 (145; master 1,442). Also new: `revision/state-only/400` at 5,200 times
`update/400` (2,602; master 10,436), `net/frames-400k` at 80 times `net/frames-10k` (39), `scene3d/world-50k` at 26
times `scene3d/world-5k` (13) and `data/write/10000` at 6 times `data/write/400` (3.0). The ratios below are wanted
and missed, so they are not in the file: a lock CI fails today would fail every pull request.

| Ratio | Wanted at most | Measured | Master | Why |
|---|---:|---:|---:|---|
| `update/read/400` / `update/read/14` | 1.5 | 3.8 | 4.4 | at the last record's profile, a fingerprint of every panel's keys after each update (`keysFingerprint` in `UpdateFrame::checkPanels`) |
| `update/record/400` / `update/record/14` | 2 | 11.3 | 11.1 | the record write's readers, and the whole reconcile of their lists (above) |
| `revision/state-only/400` / `update/400` | 2 | 2,602 | 10,436 | the commit around the update |

`revision/one-label/400` / `revision/one-label/14`, wanted at 1.5, measured 1.39 (master 1.35): met in this run, but
too close to its limit to lock.

### What a pick saves

When a person points at a node and asks, the agent reads the pick first: the pick's line (the node, its type, the
repeats it is in) and where the node is written (`getSource`). Without a pick it reads what it would to find the node:
the outline and the format guide's top level. Two nodes per example, in its Lisp and its JSON notation (Calamaio has
only Lisp, so it is left out), counted with `o200k_base` by `python3 tests/perf/tokens.py --table`. The first read
without a pick is the JSON notation's for both rows, as an outline is the same either way.

Over the 52 picks the ratio (with a pick over without) has a median of 0.054, at the smallest 0.015 (`#chat-input` in
Arcadia's JSON) and at the largest 0.312 (`#thumbnails` in Sinopia's JSON). It is a measure, not a target.

| Example | Pointed at | With a pick | First read without | Ratio |
|---|---|---:|---:|---:|
| arcadia-lisp | #app-body | 858 | 14,727 | 0.058 |
| arcadia-lisp | #chat-input | 446 | 14,727 | 0.030 |
| arcadia-json | #app-body | 462 | 14,727 | 0.031 |
| arcadia-json | #chat-input | 226 | 14,727 | 0.015 |
| code-editor-lisp | #openFile | 420 | 1,858 | 0.226 |
| code-editor-lisp | #command | 309 | 1,858 | 0.166 |
| code-editor-json | #openFile | 300 | 1,858 | 0.162 |
| code-editor-json | #command | 175 | 1,858 | 0.094 |
| flow-lisp | #cardTitle | 216 | 6,054 | 0.036 |
| flow-lisp | #checkText | 330 | 6,054 | 0.054 |
| flow-json | #cardTitle | 211 | 6,054 | 0.035 |
| flow-json | #checkText | 168 | 6,054 | 0.028 |
| forge-lisp | #editor-split | 316 | 6,096 | 0.052 |
| forge-lisp | #explorer | 271 | 6,096 | 0.044 |
| forge-json | #editor-split | 209 | 6,096 | 0.034 |
| forge-json | #explorer | 340 | 6,096 | 0.056 |
| haven-lisp | #label-light-name | 531 | 9,146 | 0.058 |
| haven-lisp | #alarmCode | 272 | 9,146 | 0.030 |
| haven-json | #label-light-name | 147 | 9,146 | 0.016 |
| haven-json | #alarmCode | 193 | 9,146 | 0.021 |
| launcher-lisp | #keyCombo | 398 | 1,893 | 0.210 |
| launcher-lisp | #cardName | 491 | 1,893 | 0.259 |
| launcher-json | #keyCombo | 177 | 1,893 | 0.093 |
| launcher-json | #cardName | 129 | 1,893 | 0.068 |
| modello-lisp | #right-areas | 299 | 5,540 | 0.054 |
| modello-lisp | #material-name | 525 | 5,540 | 0.095 |
| modello-json | #right-areas | 196 | 5,540 | 0.035 |
| modello-json | #material-name | 197 | 5,540 | 0.036 |
| orrery-lisp | #info-name | 392 | 2,076 | 0.189 |
| orrery-lisp | #sky-place | 220 | 2,076 | 0.106 |
| orrery-json | #info-name | 123 | 2,076 | 0.059 |
| orrery-json | #sky-place | 183 | 2,076 | 0.088 |
| sign-in-lisp | #shortcut-title | 325 | 4,572 | 0.071 |
| sign-in-lisp | #rule-length | 242 | 4,572 | 0.053 |
| sign-in-json | #shortcut-title | 194 | 4,572 | 0.042 |
| sign-in-json | #rule-length | 168 | 4,572 | 0.037 |
| sinopia-lisp | #thumbnails | 383 | 8,353 | 0.046 |
| sinopia-lisp | #outline | 243 | 8,353 | 0.029 |
| sinopia-json | #thumbnails | 2,603 | 8,353 | 0.312 |
| sinopia-json | #outline | 768 | 8,353 | 0.092 |
| streak-lisp | #label-cell | 327 | 3,725 | 0.088 |
| streak-lisp | #label-summary | 300 | 3,725 | 0.081 |
| streak-json | #label-cell | 288 | 3,725 | 0.077 |
| streak-json | #label-summary | 132 | 3,725 | 0.035 |
| tempera-lisp | #main | 695 | 6,217 | 0.112 |
| tempera-lisp | #adjustments | 306 | 6,217 | 0.049 |
| tempera-json | #main | 170 | 6,217 | 0.027 |
| tempera-json | #adjustments | 336 | 6,217 | 0.054 |
| tempo-lisp | #label-track-title | 514 | 3,385 | 0.152 |
| tempo-lisp | #collectionName | 505 | 3,385 | 0.149 |
| tempo-json | #label-track-title | 147 | 3,385 | 0.043 |
| tempo-json | #collectionName | 124 | 3,385 | 0.037 |

## Agents

The agent benchmark (`benchmarks/agents/README.md`): 62 tasks a person might ask of a running screen, at four levels
(21 edits, 26 features in a template, 5 features in Forge across its files, 10 uses of an app through its commands),
each given to a client that changes the screen, or runs the app's commands, through the MCP server, then checked by the
task's scenarios, its unchanged nodes and, where the request says how it is written, the definitions or actions it must
leave; a `use` task also by its runs, replayed on the starting screen, and by the screen staying as it was. The oracle submits each task's reference revisions: it checks
the tasks themselves, and CI runs it on every change. A model has been run once, on the tasks that compare Lisp with
JSON (below), not on the others.

| Date | Client | Model | Versions | Machine | Success | Median tokens in / out | Median tool calls |
|---|---|---|---|---|---:|---:|---:|
| 2026-10-22 | oracle | none | oracle 1, AffrescoUI 8b367ca | Apple M4 Pro, macOS 27.0.1 | 24/24 (edit 11/11, feature 8/8, forge 5/5) | n/a / n/a | 1.0 |
| 2026-11-02 | oracle | none | oracle 1, AffrescoUI 064a5355 (with changes) | Apple M4 Pro, macOS 27.0.1 | 34/34 (edit 12/12, feature 17/17, forge 5/5) | n/a / n/a | 1.0 |
| 2026-11-15 | oracle | none | oracle 1, AffrescoUI 6f3b7584 (with changes) | Apple M4 Pro, macOS 27.0.1 | 50/50 (edit 19/19, feature 26/26, forge 5/5) | n/a / n/a | 1.0 |
| 2026-11-15 | oracle (pointed) | none | oracle 1, AffrescoUI 6f3b7584 (with changes) | Apple M4 Pro, macOS 27.0.1 | 8/8 (edit 6/6, feature 2/2), the point- tasks only | n/a / n/a | 1.0 |
| 2026-11-16 | oracle | none | oracle 1, AffrescoUI 45991cb6 (with changes) | Apple M4 Pro, macOS 27.0.1 | 62/62 (edit 21/21, feature 26/26, forge 5/5, use 10/10) | n/a / n/a | 1.0 |
| 2026-11-02 | claude-code | claude-sonnet-5-5 | 2.1.312 (Claude Code), AffrescoUI 064a5355 (with changes) | Apple M4 Pro, macOS 27.0.1 | 11/11 (edit 2/2, feature 9/9), the 11 tasks below only | 179,548 / 1,022 | 7 |

### Using an app against changing it

The ten `use-` tasks ask for something done in Flow, Streak or Tempo (move a card, give it to someone and make it urgent,
add a card; mark a habit done on a day, with an amount, add a habit; play, queue and like a song), which the apps'
commands do: the client lists them (`list_commands`) and runs them (`run_command`), under each app's run rules, and the
screen stays as it was (`"commits": 0`). Two `change-` tasks sound alike but change the screen (`"runs": 0`). The oracle
passes all twelve (2026-11-16, above): 11 runs, two of them asked and allowed by the benchmark's reviewer. No model
has been run on them yet.

### Pointing against describing

The eight `point-` tasks ask for one change to the Kanban template, in its Lisp and its JSON notation, two ways: by
describing where it goes ("Show the titles of the cards on the board in the theme's accent colour.") and by pointing at
it ("Show card titles like this one in the theme's accent colour.", with the pick of `#cardTitle`). The changes are a
card's title colour, a column's name in capitals, the Filter button's tooltip (three edits) and a click on the owner in
a card's side panel that filters the board (a feature). `run.py --point` asks them by pointing; `--markdown` on runs of
both ways gives one row per task, described → pointed.

The oracle passes all eight both ways (2026-11-15, above): the tasks, their scenarios and the pointed requests agree.
No model has been run on them yet.

### Lisp against JSON (RFC 0005, stage 6)

The same requests, made of a program's definitions and of JSON. Calamaio is both: its kill ring and its loop are a
program (`killring.lisp`, `loop.lisp`), its other commands JSON actions, so each pair is one app, one scenario and one
kind of change, and each request says which way it is written (the task's `present` checks it). Streak is a program;
its pair is `habit-notes-key`, the same command added as a JSON action. One run of each task, Claude Code with Sonnet
(`claude-sonnet-5-5`), so a few thousand tokens either way are noise.

| Change | JSON task | Lisp task | Passed, JSON / Lisp | Tokens in, JSON / Lisp | Tokens out, JSON / Lisp | Tool calls, JSON / Lisp |
|---|---|---|---:|---:|---:|---:|
| A command's title | `json-calamaio-title` | `lisp-calamaio-title` (the keyword edit) | 1/1 / 1/1 | 167,312 / 159,651 | 697 / 632 | 5 / 5 |
| A body: a message changed | `json-calamaio-body` | `lisp-calamaio-body` | 1/1 / 1/1 | 126,505 / 126,524 | 616 / 695 | 4 / 3 |
| A new command on a key | `json-calamaio-command-key` | `lisp-calamaio-command-key` | 1/1 / 1/1 | 185,091 / 179,548 | 1,202 / 1,179 | 8 / 8 |
| After a save: a step, or a hook | `json-calamaio-hook` | `lisp-calamaio-hook` | 1/1 / 1/1 | 253,816 / 222,385 | 1,229 / 1,279 | 9 / 9 |
| A new command on a key (Streak) | `habit-notes-key` | `lisp-streak-command-key` | 1/1 / 1/1 | 237,178 / 188,481 | 1,622 / 1,022 | 12 / 7 |
| A body: a toast added (Streak) | | `lisp-streak-body` | / 1/1 | / 170,041 | / 1,000 | / 6 |

Every task passed, both ways. Tokens and calls are within what one run per task can tell apart, but for Streak's new
command, where the JSON task took 12 calls to the Lisp task's 7: one run, so not yet a difference. This says agents
write Lisp as accurately as JSON on these changes; it doesn't say they do better, so Lisp isn't recommended to agents
over JSON on these numbers. More runs per task, and other models, would.

Since then Calamaio is a program only, so its JSON tasks are gone. The JSON side of each pair is now on an app written
both ways, not measured with a model yet: `json-streak-body`, `json-streak-command-key` and `json-streak-hook` (paired
with `lisp-streak-body`, `lisp-streak-command-key` and `lisp-streak-hook`, an `advice`), and `json-flow-title` with
`lisp-flow-title`, as Flow's palette shows a command's title and Streak's doesn't.
