# The agent benchmark

How well an AI agent changes a running AffrescoUI screen through the MCP server (`mcp/affrescoui_mcp.py`): each task
is a request a person might make, given to a client, and checked by scenarios played on the screen the client leaves.
The results go into the "Agents" section of `BENCHMARKS.md`.

## Tasks

`tasks/*.json`, one per task, at four levels:

- `edit`: one change to a template (a label, a color, a value in the state);
- `feature`: a small feature in a template (a new label with an expression, an action, a key);
- `forge`: a feature in Forge, across its feature files (a button in the title bar wired to an action, a link on the
  welcome page, a status bar item);
- `use`: something to do in an app, which its commands do (move a card, mark a habit done, play a song), and nothing
  to change in the screen.

The tasks whose ids start with `lisp-` and `json-` compare the two ways of writing an app (RFC 0005, stage 6): the same
request, on the same app, made of a program's definitions (a keyword edit, a function's body, a `defcommand` and its
`defkey`, an `add-hook`) or of JSON (an action's title or steps, an action and a key). `--only lisp-,json-` runs them;
`BENCHMARKS.md`, "Lisp against JSON", has what a model did with them.

### The `use-` tasks

The tasks whose ids start with `use-` ask an agent to use an app rather than change it: Flow, Streak and Tempo give
it typed commands (SCREEN_FORMAT.md, "Commands as tools"), which it lists and runs with the MCP server's
`list_commands` and `run_command`. Three on each app's Lisp version and one on Flow's JSON: moving a card, giving it
to someone and setting its priority, adding a card; marking a habit done on a day, with an amount, adding a habit;
playing, queueing and liking a song. Each says `"commits": 0` (the screen stays as it was) and how many runs it takes
(`"runs"`), and its `reference` is the runs, `{"run": [{"name": …, "arguments": {…}}]}`, which the oracle makes. A run
that asks (adding a card or a habit) waits for the reviewer, who allows it.

Two `change-` tasks pair with them: requests that sound alike but change the screen (a column renamed in the state, a
song liked when the app starts), with `"runs": 0`, so that an agent that runs a command where the screen should change
fails, as one that changes the screen where a command should run does. `--only use-,change-` runs them.

### The `point-` tasks

The tasks whose ids start with `point-` compare two ways of asking for the same change: describing where it goes, and
pointing at it (SCREEN_FORMAT.md, "Pointing at a node"). Each is a change to one element of the Kanban template that a
person would point at: a card's title, a column's name, the toolbar's Filter button and the owner in a card's side
panel (three edits and a feature), in its Lisp and in its JSON notation. Its `request` says where in plain words, as
someone who can't see ids writes it; its `pointRequest` asks the same with "this", and `point` is what is pointed at.
One `reference` does it both ways, so the oracle passes them either way.

### The `clj-` tasks

The six tasks whose ids start with `clj-` measure the Lisp language itself: whether everyday forms that someone who
knows Clojure reaches for first make an agent's attempts fail less. Each is a small feature on a Lisp app (Flow, Streak,
Calamaio) whose most direct answer uses a form or a function the language may lack: a count per group, a text joined
from a filtered and mapped list, a choice among several values of one state key, a value used only when present, a
list made from another with a condition, and a text trimmed, put in capitals and tested for a prefix. The request
names the ids the scenarios look for and where the code goes, and never names a form or a function: the model chooses.
Each `reference` is written with the forms the language has always had (`fn`, `cond`, `let`, `filter`, `map`), so the
tasks are solvable before the language changes, only less directly.

To compare, run them five times each with the same model, once on the commit before the language change and once
after (`after` in the file names), and compare: how many passed, and the medians of tokens out, tool calls and
revisions refused. A refused revision is the clearest sign of a wasted attempt, and `run.py` does not record it yet:
its `revisions` counts the revisions that landed only.

```sh
for run in 1 2 3 4 5; do
  python3 benchmarks/agents/run.py --client claude-code --model <model> --only clj- --out benchmarks/agents/results/clj-before-$run.json
done
```

Each task has:

| Field | What it is |
|---|---|
| `id` | its name, which is also its file's |
| `level` | `edit`, `feature`, `forge` or `use` |
| `screen` | the starting screen, from the repository root |
| `request` | what the client is asked, in plain words; it names the ids the scenarios look for (but in a `point-` task, which says where in plain words) |
| `point` | optional: the element a person points at instead (`"#cardTitle"`), for `--point` |
| `pointRequest` | with `point`: the same change asked by pointing ("Show card titles like this one in the theme's accent colour.") |
| `scenarios` | the scenarios (`SCREEN_FORMAT.md`, "Scenarios") that pass once the request is done |
| `unchanged` | the nodes that the change must leave exactly as they were |
| `present` | optional: the addresses the change must make (a program's definition, `/program/<file>/<name>`, or a JSON action), when the request says which way it is written |
| `commits` | optional: how many revisions the request takes (0 for a `use` task) |
| `runs` | optional: how many runs of the app's commands the request takes, as the host logs them ran (0 for a change) |
| `setup` | optional, for a `use` task: scenario steps played before the runs, as the app's own scenarios start (Streak's `pin-seed-day`, so its demo days don't follow the calendar) |
| `reference` | the revisions that do it (`submit_revision` arguments), which the oracle submits; for a `use` task, `{"run": [...]}`, the commands it runs (`run_command`'s `name` and `arguments`) |

The reference's output tokens also give the "feature request" budget of `tests/perf/budgets.json`: its largest
reference at the `feature` and `forge` levels.

## Method

For each task, `run.py`:

1. starts a host (`affrescoui run <screen> --mode acceptEdits`) on a socket folder of its own, under the system's
   temporary folder, readable by this user only, with a reviewer connected to its `studio.sock` that accepts each
   proposal (the screens send changes to actions to review) and allows each run that waits for a reviewer's yes (a
   command the run rules ask for, never one only the person may allow);
2. plays the scenarios on the starting screen: for the oracle they must fail, so that they test the request;
3. gives the request to the client, connected through `mcp/affrescoui_mcp.py --socket <that folder>`; with `--point`, a
   task that has a `point` gets its `pointRequest` instead, then the pick's line as a channel event gives it (the MCP
   server's `pick_lines`: the node, its type, the repeats it is in and where it is written, from the host's
   `getSource`), as when the person points and asks;
4. reads the screen back from the host and plays the scenarios on it (`affrescoui test --document`), with the live
   state; for a `use` task, on the starting screen with the runs the host logged as ran (in its `runs`, not undone)
   replayed first, in order, so that what they wrote to the records counts too (the document played holds the state,
   not the records);
5. compares each `unchanged` node with the starting screen's.

A task succeeds when its scenarios pass, every `unchanged` node is unchanged, every `present` address is there, and the
revisions and runs are as many as its `commits` and `runs` say. Recorded per task: success, the
failures, tokens in (input, cached included) and out, tool calls, revisions, runs (and how many the reviewer allowed),
seconds and `pointed` (whether it was
asked by pointing); per run: the client, its version, the model, the commit, the machine (processor and system), the
date, `pointed` and the medians.

## Clients

- `oracle`: submits each task's `reference`, one MCP call per revision (or per run, for a `use` task). It needs no
  model and no secret, and must pass every task: CI runs it (the `Linux` job of `.github/workflows/ci.yml`, on its
  own build), so a task, its scenarios and the code can't drift apart.
- `claude-code`: Claude Code headless (`claude -p`, stream-json output), with only the `affrescoui` MCP server
  (`--strict-mcp-config`) and its other tools denied, so every change goes through the server. Its counts come from its
  stream's events.

API keys: the client reads its own (e.g. `ANTHROPIC_API_KEY`) from the environment. `run.py` never reads, writes or
passes on a key: the results hold the counts only, the client's error output is discarded, and nothing of the
environment is recorded. No key belongs in this repository.

## Running

Build first (`cmake -S . -B build -G Ninja && cmake --build build`), then, under a display:

```sh
python3 benchmarks/agents/run.py --client oracle                          # every task; exits 1 unless all pass
python3 benchmarks/agents/run.py --client claude-code --model <model>     # a model, through Claude Code
python3 benchmarks/agents/run.py --only forge-                            # the tasks whose ids start so
python3 benchmarks/agents/run.py --only point- --point                    # the point- tasks, asked by pointing
python3 benchmarks/agents/run.py --only use-,change-                      # using an app, against changing it
python3 benchmarks/agents/run.py --markdown benchmarks/agents/results/*.json   # the Agents table of BENCHMARKS.md
```

Results go to `results/<client>-<date>.json` (`<client>-<date>-pointed.json` with `--point`) unless `--out` says
otherwise. `--timeout` bounds a client's seconds per
task (900 by default).

### Reading the pair

Run the `point-` tasks both ways, three times each, with the same model:

```sh
python3 benchmarks/agents/run.py --client claude-code --model <model> --only point- --out results/<model>-described-1.json
python3 benchmarks/agents/run.py --client claude-code --model <model> --only point- --point --out results/<model>-pointed-1.json
```

`--markdown` on those files adds a table with one row per task run both ways, each cell described → pointed: the
successes over the runs, then the medians of tokens in, tokens out, tool calls and seconds, and a last row of medians
over the tasks. Claude Code's tokens in include its own system prompt and tools, the same both ways, so the
difference shows more in tool calls, tokens out and seconds than in the total; `tests/perf/tokens.py` measures what
the reads themselves cost (its pick rows).
