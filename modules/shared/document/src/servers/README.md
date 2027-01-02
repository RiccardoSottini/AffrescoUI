# servers: a screen as a client of a server

A connection with a `server` in place of a `url` makes the screen a client of a server written with AffrescoUI
(SCREEN_FORMAT.md, "Servers: a client of one"). `Servers` holds one `remote::Connection` for each
([modules/shared/remote](../../../../shared/remote/README.md)), and joins it to the parts of the runtime that already
draw records and run steps: its queries are read by `DataLayer` as local ones are, its commands are operations of the
connection's `services::Services` backend, and its topics run the screen's own commands.

| File | Holds |
|---|---|
| `ServerSpec.*` | A connection's `server` and `contract`, and the `topics` section, read and checked |
| `Requests.*` | The queries and commands a document asks of a server, found in it and checked against the contract; what the client says it uses |
| `Servers.*` | The live connections: opened after the document, followed as it changes, signed in and out; the `connection` variable |
| `ServerChanges.cpp` | What the document asks, checked against the contract that the server gives now: taken, or said in `connection.<name>.outdated` |
| `ServerCalls.cpp` | A query watched, read once or let go; a command run; the last one taken back |

**Invariants.** What a server sends is data: an answer becomes a value of an expression, never an expression, an action
or a node. A document asks only what its contract offers; the server decides again. A screen being previewed, checked or
drawn without a host reaches no server. What a
server's new contract no longer offers is never asked as if it did, and the document isn't changed by it. Secrets are
given to the connection and kept by the host's
`identity::Identity`: neither the document nor the state holds them.

Tests: `tests/unit/remote_screen.cpp` (a screen on a wire made of texts), `tests/server/client_follows.cpp`
(a screen against a real server whose program changes) and `tests/clients` (Osteria's two clients
against `affrescoui serve`).
