# spaces: people's own programs on a server

A space is a small server program with records of its own, beside the one everyone shares (RFC 0009 section 11). The kitchen
keeps a list of what to get ready; nobody else needs it, and the owner doesn't have to build it. Its definitions are called
by its name: `kitchen/addPrep`. Target: `affrescoui::spaces`.

| Header | What it is |
|---|---|
| `Spaces.hpp` | `Spaces`, which stands beside a `server::Server` (`stand()`); `ask`, for what people ask about spaces themselves; `turn`, for the work that waits; `Limits` and `Options` |

```cpp
auto spaces = std::make_shared<spaces::Spaces>(server, options); // options.folder: the app's spaces/
server.stand(spaces);
server.call(cook, {.verb = Verb::Run, .name = "kitchen/addPrep", .with = {{"what", "Basil"}}});
spaces->ask(owner, {{"do", "switch"}, {"space", "kitchen"}, {"on", false}});
```

## Who has one

- **The people of a role**, if the app has a folder named as the role (`spaces/kitchen/`), or the host says so (`teams`). The folder is
  what they start with. Once they have changed it, what the app ships doesn't come over it.
- **One person**, where the host allows it (`alone`): everyone calls their own `my`.

**On a server that is served** (`apps/server/serve/SpacesPart.cpp`) both are the app's to say: its folder `spaces/`, and
`:spaces {:alone [kitchen]}` in its `defserver`. Records and programs are kept beside the server's, in `osteria.spaces/`. The live
binding carries a space's names, and `{"type": "space", "do": "list"}` what people ask about spaces. The HTTP and GraphQL
bindings carry neither yet: a contract is the shared server's, so they have no such name.

**On a store that several processes share** (a PostgreSQL) there are none: a space's records are a file beside one process, so each
would have a list of its own. The server says so as it starts, and refuses every name of a space.

## What a space is made of

Models, queries, commands, workers, jobs, rules with `:always` and `:never`, and functions. It reads the server's queries
(`data.menu`), its work runs the server's commands (`(run markSoldOut {...})`) and hears its topics (`:from dishSoldOut`): those
that the server offers its people, and no others. Everything else a server can say is refused by name: a `:may` rule, a
route, a topic, a role, a connection, a secret, middleware, a resource, a workflow. A command of a space runs none of the server's,
since the two would not be kept whole or not at all: its work does.

## What it holds to

- **A space runs as its people, and never as more.** What it asks of the server goes through `Server::call()`, as whoever asks, with
  only the role the space is of (or, for a space of one's own, the roles that may have one): an owner who is also a cook runs the
  kitchen's commands as a cook. Its work runs as the role, or as the person by the roles their record gives them at that moment. So
  it says no `:as`.
- **It can't name anyone else's records.** They aren't in its program, nor in its database, so a name worked out as it runs reaches
  nothing either. One space doesn't reach another.
- **Who isn't one of its people is told there is no such thing**, in the words used where there is none.
- **A grant into a space names what it is for** (`:may [kitchen/addPrep]`), and ends at once when taken back. One for some records
  of the server only (`:when`) opens no space.
- **It is bounded** (`Limits`): records and their size, its database, runs and the server's time in an hour, what waits, and its program.
  Past them it waits for the next hour, and the server goes on. What is built for somebody counts, whether it can run or not.
- **Its people change it, and take changes back**: each version names the one before it and is kept under its hash. An agent
  proposes; a person accepts.
- **The owner sees** that it is there, what its program says and what it costs, never what it holds, and **switches it off**.
- **The owner adopts it**: `adopt` answers with the revision that would give the server the same definitions, its work
  with `:as`, and a rule for its people. A served app whose changes are kept proposes it at once, in the
  owner's name, and it is judged, reviewed and decided as any other. Its records stay where they are.
- **It can't stop the server.** One that no longer fits another program of the server's stops, says why, and waits for its people.

## Where things are

`Text.cpp` says what a space's files may hold; `Space.cpp` runs one; `Kept.cpp` keeps its versions and counts its records;
`Spaces.cpp` lets people in; `Asked.cpp` answers what is asked about spaces; `Adopting.cpp` writes the revision.

An hour's count starts again with the server. What a space hears is what a watch hears: an event told just as the server stops may be lost.

Tests: `tests/server/spaces.cpp`, `tests/server/spaces_refused.cpp`, `tests/server/spaces_served.cpp`; `tests/fuzz/space.cpp`.
