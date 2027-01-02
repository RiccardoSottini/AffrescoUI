# server/agents: a server program for the agents people use

The Model Context Protocol binding (RFC 0009 section 6.3), over its streamable HTTP transport, on `modules/shared/mcp` and
`modules/server/http`. Target: `affrescoui::agents` (uses `server_core`, `http`; `ask`, `contract`, `mcp`, `net` inside).

```clojure
:serve {:mcp "/mcp"}
```

| File | What it is |
|---|---|
| `Agents.hpp` | `Agents`: the conversations; `addTo`: its routes, `POST`, `GET` and `DELETE` at one path |
| `src/Offer.*` | What some roles are offered, derived from their contracts; the address of a query as a resource |
| `src/Tools.cpp` | The engine's own tools |
| `src/Conversation.*` | One conversation: which answer each message goes out with, and the resources it follows |
| `src/Reach.*` | The way to the server, and how records are marked as data |

## What an agent is offered

| It | Is |
|---|---|
| A command | A tool: its sentence, what it reaches outside and its rules as the description; `readOnlyHint`, `destructiveHint` and `openWorldHint` from its code |
| A query | A tool that only reads, and a resource: `app://queries/menu`, or `app://queries/order/{id}` when it must be given something. Following one is a watch |
| `find`, `definition` | Words in, definitions out; one of them, by its address |
| `changed`, `trace` | For those who may change the app, or review its changes |
| `ask` | The app asked in words, where `:ask` says so and a model is provided |
| `propose` | A change of the app, which a person decides |
| `undo` | Takes back a run of its own |

A command or a query named as one of the last seven keeps its name, and the engine's tool is then `app_find`.

## Invariants

- **There is no tool to decide,** and none that signs, accepts or grants.
- **An agent is a viewer.** Every call goes through `server::Server` as the person who signed it in, with an agent's name:
  the same rules and middleware, and no private field.
- **It signs in with a bearer token, on every request.** The session's cookie doesn't count here, so no page can speak for
  whoever is signed in. The listener checks `Origin` and `Host`.
- **A conversation's name is 256 random bits, and names no one.** It goes on only with the sign-in and the roles that began
  it: for anyone else it isn't there (404). It ends when they do.
- **What people wrote in the app is data:** results have it under `data`, beside a note that says so.
- **Bounded:** 512 conversations, 8 of one sign-in (its oldest ends), 16 of one person however often they and their agents sign in
  (the oldest ends of the grant that has the most), 30 minutes unused, 8 calls at once, messages of the program's `:bodyKb`, 32
  messages waiting for who doesn't listen.
- **The same message sent again is the same run:** the run's key is made of the conversation and the message's id.
- **A call that takes long holds no thread** (`ask`, `propose`): its answer comes on an event stream.

Not here yet: signing in with an account (OAuth's metadata), topics as notifications, and a stream that goes on after it
broke (`Last-Event-ID`).

Tests: `tests/server/agents.cpp`, `tests/server/agents_served.cpp`. Fuzzing: `tests/fuzz/agents.cpp`. Conformance:
`tests/exchanges/mcp/`.
