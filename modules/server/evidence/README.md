# server/evidence: how strong the case for a program is

`evidence` judges a server program, or a change to one, before anybody accepts it (RFC 0009 section 10.5). It gives a
review a list of pieces. Each says in one of five words how strong it is, in one sentence what was done, and in one line
how to run a failure again. It serves nothing, writes nowhere and calls nobody: everything runs in memory, with a clock
that stands still. Target: `affrescoui::evidence` (uses `server_core` and `data`; `server_work` and `notation` inside).

## Public headers (`include/affresco/evidence/`)

| Header | Offers |
|---|---|
| `Evidence.hpp` | `gather(Question)`, which gives a `Piece` for each kind of evidence; `again(question, line)`, one failure run once more; `Verdict`, `Part`, `Budget` |
| `App.hpp` | `readApp` (a server and the cases beside it, from an app's folder), `print` (the pieces as `affrescoui evidence` prints them) |
| `Recorder.hpp` | `Recorder`, which stands between a server and its environment and records its calls; `Runs`, the SQLite file they are kept in, for a stated time, number and size; `Recorded` |
| `Reads.hpp` | `Reads`: the definitions a call depends on, by address; `touched(before, after)`: those a change writes anew |

## What each piece says

| Piece | What is done | The strongest it can say |
|---|---|---|
| `cases` | Every written case is played on the program | sampled |
| `watching` | Each rule is taken out in turn and the cases played without it. `missed` names the rules whose loss no case notices | sampled |
| `states` | From the records of the cases, every role runs every command with generated arguments, breadth first, and the rules that must hold are asked of every record at each state. The path it gives is the shortest, and holds only the records it needs. `details.lives` draws each record's life | proven, or bounded |
| `replay` | Each recorded call is asked again on the records it read then, with the same time, viewer and new ids. More fields than before is the same answer; anything else is another | sampled |
| `twice` | The work of each case is done with every message handed over twice, then stopped after each step: the records and what was done elsewhere must end the same | sampled |
| `scenarios` | Whatever `Question::scenarios` does, for a host that has the app's clients. Without it the piece is unknown | the host's |

**When `states` says proven.** The server judges a rule on every record it writes. A rule that looks at nothing but that
record, or at the write itself (`was`, `deleted?`), can't be broken by any call, so it is proven without walking. A rule
that reads other records can stop holding of a record nobody writes: a price changes, and the total of an order is wrong.
Those are what the walk is for, and they are bounded at best: the piece says how many commands long, and up to how many
records. A rule that looks at the viewer isn't judged on a state, and is named in `missed`.

## Invariants

- **A piece claims what was done, no more.** What there was no time for is counted ("3 cases left out"), and so is what was
  carried over. A piece that throws is unknown, with why.
- **Evidence costs what a change touches.** Every part keeps the addresses of the definitions it read, before and after the
  change. A part of `Question::earlier` whose addresses the change doesn't touch is carried over. Dependencies are read from
  the definitions' text and err on the side of too many: a name that is computed counts as every definition.
- **The same question gives the same pieces.** Arguments and ids come from the seed, and a walk is bounded by a number of
  calls as well as by time. A slower machine may stop earlier, and then says so.
- **A failure's line is enough**, and holds nothing that was recorded: `replay` names the call by its number in `Runs`.
- **What is private is never recorded.** A model's `:private` fields are taken out of the records, the answer and the
  writes before a call is kept. A call whose definitions name such a field isn't kept at all, and is counted
  (`Recorder::withheld`). Asked again, a required private field holds a generated value.
- **A recorded call that the program before doesn't answer as it did says nothing of a change**: it is counted as one that
  can't be judged. So is one whose new program reads what wasn't recorded.

## What isn't covered

- The walk runs commands. It doesn't undo them, pass time, deliver work, or call routes.
- Arguments are chosen: each field's edges, the ids there are, and the words of an enum. A rule that breaks only at another
  value isn't found, and the piece is never called a proof for that reason.
- A watch isn't recorded, nor the body of a route, nor work: a `Recorder` sees `Server::call`, through the environment it wraps.
  `affrescoui serve` records; another host gives its server `recorder.around(environment)`.

## Where to add things

- A new kind of evidence: a function in `src/Pieces.hpp`, and a row in `src/Evidence.cpp`'s table.
- What a type is tried with: `src/Values.cpp`.
- A new def-form that names other definitions: `src/Reads.cpp`.
