# server/work: work that waits

`work` delivers what a server's commands left to be done (RFC 0009 section 3.7): messages of a queue to a worker,
workflows step by step, topics to whoever listens, and the jobs of a clock. It also makes the calls to other systems
that a `defconnection` describes (section 3.6). What waits is kept in the server's own store, in the transaction that
left it, so nothing is lost between a record and its message. Work writes no record itself: it runs commands, as the
role its `:as` names. Target: `affrescoui::server_work` (uses `server_core`, `data`, `telemetry`; `net` and `notation`
inside).

## Public headers (`include/affresco/server/`)

| Header | Offers |
|---|---|
| `Works.hpp` | `Works`: `turn` (does what is due), `next` (when there is more), `inFlight` (the workflows another program would find running), `sendAgain`; `WorksOptions`, `Faults`, `waitAfter` |
| `Connections.hpp` | `Connections`: `build` and `call` make `(request "payments.charge" ...)` an HTTP call; `OutgoingCall`, `Reply`, `CallFailed`, `readReply`; `Exchange`, the function that sends one |
| `Exchanges.hpp` | `networkExchange` (the network, over TLS), `Answers` (answers written down in a file, for cases) |
| `CloudEvent.hpp` | `CloudEvent`, `eventOf` (a topic's message as a CloudEvent 1.0), `readEvent` (one from another server) |
| `WorkCases.hpp` | `playWork` (cases of work, with the faults on), `twiceAndStopped` (evidence that every worker and workflow bears being done twice and stopped) |

## What is promised

| Work | Promise |
|---|---|
| A worker's message | At least once. In order among those of the same `:orderBy`; the others pass it. After `:tries` (5 unless said) it is set aside, whole, with why, until a person sends it again |
| The wait between tries | 5 s, then four times as long each time, an hour at most |
| A workflow's step | Its result is kept before the next begins, and answered from there afterwards. A step that was done and not kept, because the process died, is done again with the same key |
| A workflow that fails | Its finished steps are taken back in reverse, each by its `:undo`. One with `:undo :none` stays, and its sentence is in the message set aside |
| A job | Once for each due time, however many processes share the store. A server that was stopped runs a missed job once, late, for the latest due time; a job seen for the first time waits for its next one |
| A topic | To the server's own watches at once, and to the bus, if there is one, at least once: whoever receives it drops a `source` and `id` it has had |

## Invariants

- **A message is one process's at a time**, under a lease that each step renews. Every change of a message says who
  holds it, so a process that lost its lease changes nothing.
- **The step's key is what makes twice the same as once.** `(step-key)` is the same on every try, of a workflow's
  step and of a worker's message. Taking a step back has a key of its own.
- **Everything a workflow does is inside a step.** What a program does between two steps would be done again on every
  start, so it is refused: records, commands, requests, and the time of day too.
- **A call goes where its connection says.** A value fills one segment of a path, one part of a query, a header or a
  place in the body, and nothing else. `.` and `..` are refused in a path. The engine's headers can't be written
  (`isReservedHeader`). A private address is refused, both as it is written and as it is connected to, unless the
  infrastructure allows its host.
- **A secret is known by its name.** Its value is put in a header as the call is built. No error, record, log or
  measurement holds it, nor anything of what was sent or answered.
- **What another system says is bounded**: 1 MiB, 64 levels deep, two minutes. It is read as data and never run.
- **An answer of 408, 425, 429 or 500 and above, or none, is tried again.** Any other failure isn't.

## Using it

`Works::turn` runs on the thread that owns its `Server`, and waits for the calls it makes. A server that also answers
people gives its work a thread with a `Server` and a store connection of its own, and tells the first what was written
with `Server::wrote`. Two processes, or ten, may do the same on one store. `WorksOptions::only` says which workers,
workflows and jobs are this process's, and `process` whose what it holds is: what a process held is free as soon as
it is known to be gone (`data/Processes.hpp`), and not at the end of a lease.

## Where to add things

- What sends a call: another `Exchange`.
- Where topics go: `WorksOptions::bus`.
- What the store keeps of messages, steps and due times: `modules/shared/data`, `Delivery.hpp`.
- When a job is due: `modules/server/server`, `Schedule.hpp`.

Tests: `tests/server/{delivery,work_running,work_connections}.cpp` (`affrescoui_server_tests`), and the example's
`work.cases.lisp`; `tests/fuzz/server_work.cpp`.
