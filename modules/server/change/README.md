# change: a server program changed while it runs

An app, its server's program and its clients, is one document under version control (`modules/shared/vcs`, and
[VERSION_CONTROL.md](../../../VERSION_CONTROL.md)). This module says who may change it, what each change would do, who
decides, and what then runs (RFC 0009 section 10). It knows no socket and no thread. Target: `affrescoui::change`.

| Header | What it is |
|---|---|
| `App.hpp` | `appOf`: a server and its clients as one document; `authorOf`: who a connection's changes are by; `patchOf`: a revision's bounds and what it may hold; `AppRules`: what version control asks of an app |
| `Changes.hpp` | `Changes`: propose, review and decide; the history; the program that runs |
| `Impact.hpp` | `impactOf`: what a change does in each layer, in sentences |
| `Access.hpp` | Who may read or do what after a change and could not before: proven where the rules are in the small form, else sampled, with the seed that repeats it; `unknown`, with what wasn't judged, where records, roles or new code decide |
| `Keys.hpp` | The people's public keys, and what a signature covers |
| `Uses.hpp` | Which clients and which HTTP callers use what, to say whom a change breaks |

```cpp
change::Changes changes(change::appOf(source, clients), {.use = [&](auto program) { server.use(std::move(program)); }});
changes.openHistory(folder);
json answer = changes.take(viewer, message);        // a proposal, a review or a decision
change::Turn turn = changes.begin(viewer, message); // the same in steps: turn.gather() is slow, and safe on any thread
```

## The messages

| Sent | Answered |
|---|---|
| `propose` (`message`, `revision`: `{"set": {place: text or value}, "remove": [place]}`) | `proposed`, when somebody else decides; `checked`, when it is its author's to land; or `refused` |
| The same again, with `saw` and `signature` | `committed`: an author's own change lands once they have signed what they were shown |
| `propose` with `onto` | A part added to an open proposal, by the person whose it is, their assistant, or a person who decides; judged under the rules of who adds it, and shown as theirs |
| `propose` with `revert` | The change that takes a commit back, shown like any other |
| `review` (`proposal`) | `proposed`: it as it would land now |
| `decide` (`proposal`, `decision`, `saw`, `words`, `signature`) | `committed`, `approved` (others are still to), `rejected` or `sentBack` |

A place is `/server/program/<area>/<file>/<definition>` or `/clients/<client>/...`. A review holds `changes` (each place
with what it `was` and `is`), `impact`, `asks`, `evidence`, `inFlight` and `parts`; `saw` is the hash of all of it. When a change lands,
`Host::tell` hears of `contract` (for each role whose contract differs) and `revision` (for each client that changed).

## What it holds to

- **Who** wrote a change is the connection's to say, never the message's. An assistant is
  `agent/<name> of <person>`, so two people's assistants of one name are two authors, and the permissions' `agent/<name>` is either.
  In a served app a grant narrows this too: whoever holds a part of somebody's rights (`:may`, `:when`) decides nothing, and an
  agent that may read all its person reads still proposes. One with a `:when` reads neither the program nor who ran what.
- **Nobody decides what they wrote,** and an assistant decides nothing. What the permissions don't allow, somebody is asked.
- **An assistant can't propose** a change of the rules, the middleware, the roles, the ways to sign in, the secrets, the
  connections, the resources or the origins, unless the app's `:permissions` say so. A change is judged by what it does: a
  function that a rule calls is part of the rule, wherever it is written.
- **No revision changes the permissions,** its owner's neither, nor holds steps to run or files.
- **Nobody reads through a change what they may not read.** Those who keep the app (`server::keeps`) are shown a review; what it says of
  the records, how many there are and whether they fit, is told of models that they read whole, and to whoever decides. Anyone else is
  told that their change was sent, or can't be made. No review quotes a record.
- **Who decides nothing holds up nobody.** A person and their assistants have 3 proposals open and make 30 in an hour; all such people
  together have 10 open, and the rest of the room is for those who decide (`ProposingLimits`).
- **What lands is what was shown.** A decision names the hash of the review and is signed over it, with the server, the
  proposal and the words, by a key the server only knows the public half of.
- **A widening is always said:** `impact.access.widened`, with a sentence for each: of the rules, the roles, the checks, the routes, the
  work that runs as a role, a field that isn't private any more, the systems called, the limits. A record that a migration writes, and a
  role read from it, count as widened, because what they then say isn't judged.
- **A client asks for what its people are offered.** A change of clients alone that makes a query or a topic come from something the
  roles the client is for (`:for`) aren't offered is refused, with a sentence. Where its code names one, or the same change touches the
  server, the review says so.
- **An unfinished check isn't a good one.** A verdict is `proven`, `bounded`, `sampled`, `broken` or `unknown`, and says what was done.

## When a change lands

- A run that has begun ends on the program it began with; the next call is on the new one. Watches are asked again.
- The records follow their models' migrations, and what they were is archived. Taking the change back brings them back; values that no longer
  have a field are set aside.
- **Who holds an older contract** is answered by the migrations read backwards (`server::Request::knows`), and a query or a
  command answers to the name it had while it says `:was`. What nothing answers is refused as `behind`.
- If the server refuses the program, nothing lands.
- **Who uses what** comes from the clients themselves. A hello names a list of uses by its hash; a list is asked for when nobody
  with that role has sent it, kept once under its own hash, and kept only while somebody seen has it. A query's fields are
  followed into the models they come from, so a review names a client whose field goes, and not one that never asks for it.
  One person is at most 16 callers, whatever names they give, so nobody can push the others out.

## Not there yet

- A history is one process's. `affrescoui serve` changes nothing while it runs on a store that several processes share, says so as it
  starts, and refuses `propose`, `review` and `decide`.
- A command's arguments aren't carried across a migration: such a change is named `breaking`.
- What becomes of a workflow that is under way isn't chosen: the review lists it, and it goes on with its own steps.
- Recorded calls are the host's to hand over. `affrescoui serve` does, and a review says how many are answered otherwise, never whose they are
  or what they said: `affrescoui evidence --runs` shows that to whoever has the file.

Tests: `tests/server/change_*.cpp`; `tests/exchanges/change`; `tests/fuzz/change_message.cpp`.
