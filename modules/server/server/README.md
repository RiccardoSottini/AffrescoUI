# server: a server's program and its runtime

`server` reads a server written in Lisp (RFC 0009), checks it, and answers its callers: who may read and run what,
what must always hold, what is written, and who is told. A program is a document of its own (`affrescoui-server`):
its definitions are kept by area, file and name, so a change is reviewed one definition at a time. It opens no
socket, draws nothing and reads no clock: whatever carries a call (a live connection, HTTP) hands it a `Viewer` and a
`Request`, and an `Environment` hands it its stores, the time and new ids, so a run is a function of what it was
given. Target: `affrescoui::server_core` (uses `core`, `notation`, `lisp`, `data` and `telemetry`).

## Public headers (`include/affresco/server/`)

| Header | Offers |
|---|---|
| `Program.hpp` | `entryOf` (an app's server), `readServer` (an entry file and what it requires, as a document), `Program` (the document checked and built: models, queries, commands, roles, rules, middleware, limits; which rules let whom do what, `letting` and `offers`; who `keepers` are, and the `ownQueries` every server answers them; what it warned of), `ProgramError` with its `Finding`s |
| `Definition.hpp` | What a definition says once read: `Model`, `Query`, `Command`, `Role`, `Rule`, `Middleware`, `Argument`, `Condition` (a rule's condition as a tree of comparisons), `Bounds` (the server's limits) |
| `Answer.hpp` | `Viewer`, `Request`, `Result`, `Refusal` and its kinds: what goes in and comes out, whatever carries it |
| `Server.hpp` | `Server`: `call`, `watch`, `unwatch`, `leave`, `undo`, `use` (another program in its place), `rolesOf`, `tell`, `wrote`; for the bodies that aren't commands, `perform` with a `Work`; `checkShape` |
| `Environment.hpp` | `Environment` (stores, clock, ids, stopwatch), `realEnvironment`, `fixedEnvironment`; `Observer` with a `Span` for each call and each stage of it, what happened inside, and a line for each `(log ...)` |
| `Grants.hpp` | `Grants`: who keeps the grants, asked on every call; `Standing`, a chain of them, and its `Link`s; `readCondition` and `readGrantForm` |
| `Beside.hpp` | `Beside`: programs that stand beside a server's own (`kitchen/addPrep`); `Around`: what such a program may name of it |
| `Moments.hpp` | Times as the wire writes them, read and written |
| `Home.hpp` | `Home`: a server on a thread of its own. Jobs wait in a queue with a bound; what they say leaves on a second thread, so a slow client holds nobody |
| `Watched.hpp` | `Watched`: the `Observer` that turns calls into telemetry: a trace, measurements by definition, log lines (section 14) |
| `Records.hpp` | `Records`: what a server asks of a store. `openRecords` makes one of a `data::Store` |
| `Forms.hpp`, `Reading.hpp` | A definition's source split into its parts with their places, and a file into its definitions: for another kind of document that is read as a server's is |
| `Cases.hpp` | `readCases` and `play`: the cases of a server's rules (`access.cases.lisp`), each on a store in memory; `give`, a case's records |
| `Schedule.hpp` | `scheduleOf` a job, `dueBefore` and `dueAfter`: when it is due, summer time included; `durationOf` |
| `Zones.hpp` | The time zones, read from the machine's files |

## A call's way through

1. **Who**: a viewer with no id is refused, `signIn`.
2. **Shape**: the arguments against their types; too large, too deep or too often is `limit`.
3. **Before**: the middleware, in the order the server lists it.
4. **May**: the rules with `:may`. What no rule lets through is `missing`, as if it weren't there.
5. **Run**: a command's body, in one transaction.
6. **Hold**: the rules with `:always` and `:never`, on every record written, before it is kept.
7. **Write**: the records, a note of the run (viewer, agent, command, commit, key) and the messages it left, together.
8. **Tell**: the watches whose answers the write may have changed, with a JSON Patch if it did.

## Invariants

- **Nothing is allowed until a rule says so.** A record, a field, a query or a command the viewer may not see answers
  exactly as one that isn't there. What gave the answer is told to the `Observer`, never to the caller.
- **A rule's condition is said once.** Its small form is a tree of comparisons: the runtime judges records by it, and
  turns it into the store's `where` as well, so a list isn't read whole to be thrown away. Every record found is
  judged again.
- **A command is kept whole or not at all**, even if its program goes on after a refusal. The same key of the same
  viewer gets the first answer again, by the same grant: another grant of theirs, and their agent, have keys of their own.
- **An agent is given no `:private` field, and nothing that runs for it is.** They are absent from what `record` and a
  query give the program's code while it runs for an agent, a route's `:as` role included, in one place
  (`Server::Impl::given`, by `withheld`), so no name or shape the code gives a record brings one out. What finds,
  orders or counts by one is missing to it, and so is a relation that one leads through; its contract names neither.
  A rule and a role are worked out on the whole record: put there what must hold, since a check written in a command
  sees the field absent. What code writes elsewhere while it runs for a person, or as a worker or a workflow (another
  field, a topic's event, a log line), is read there as any other value is: that is the program's to mind.
- **Two viewers share a watch only if the program can't tell them apart**: by their roles and by every name of theirs
  that the program reads (`viewerNames`).
- **A workflow does everything inside a step** (`src/Host.cpp`): no step in a step, no name twice, each step with a key
  of its own. What delivers messages and runs workflows is `modules/server/work`.
- **A grant only narrows, and is asked each time.** A viewer with one has the roles that are theirs now, that the grant gives and
  that every grant before it gives; a call passes every link of the chain or isn't made. It is looked at in one place
  (`Server::Impl::begun`), which every call, watch, undo and piece of work goes through. A chain that no longer stands ends
  its watches. Without `Environment::grants`, whoever comes with a grant may do nothing. Each run's note says its chain.
- **Every run is bounded**: operations, memory, rows, and real time, looked at inside the interpreter, before each
  question to the store and at each record it gives. A route has a run's time too; a job, a worker and a workflow have
  the operations only. A pull follows each name once at a level.
- **One thread serves everybody, in turns** (`Home`): each caller's jobs (a viewer's, or an address's before it signs
  in) wait in a line of their own, so whoever asks without end waits behind themselves and delays the others by a job
  at most. What a caller's jobs took is counted whatever they were: two seconds of the thread at once, then a quarter of
  it; more is refused before it reaches the server. After a write, whoever watches is told for 50 ms, and the rest
  between the next jobs (`Server::tellMore`). One viewer watches 128 different things at most (four times `:watches`),
  over all their connections, and two pulls that say the same in another order are one.
- **No failure's reason reaches a caller**: a `failed` answer has a trace to quote, and the reason goes to the
  `Observer`.

## Where to add things

- A def-form or a key of one: the table in `src/Words.cpp`, whose words `registerServerForms` also puts in the
  language's table of def-forms, for what reads or edits a server's files; what it means, `src/Typing.cpp`; what `check` says of it,
  `src/Check.cpp`.
- A query every server answers whoever keeps it (`runs`, `traces`): `src/Own.cpp` declares it; `records` is read here,
  and the rest by whoever serves the program (`Environment::own`, `apps/server/serve/OwnQueries.cpp`). A program's own
  query of the same name takes its place, and no other role's contract mentions them.
- A word for programs (`today`, `log`): `src/HostWords.hpp` names it, `src/Host.cpp` does it.
- A new store: implement `Records`.

Tests: `tests/server/` (`affrescoui_server_tests`), on an example server; `tests/fuzz/server.cpp`.
