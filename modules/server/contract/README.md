# contract: what a server offers one role

A contract is a server seen by one role, as data (RFC 0009, section 4): the models and the fields it may read, what it
may ask, do and hear, the rules that apply to it by name and sentence, and what is said of a command before it is run.
It is derived from the built program and named by its commit. Clients, agents and every binding go by it, and nobody
writes one by hand. Pure functions: no socket, no clock, no file. Target: `affrescoui::contract` (uses `server_core`,
`notation`, `core`).

## Public headers (`include/affresco/contract/`)

| Header | Offers |
|---|---|
| `Contract.hpp` | `Contract` and its parts; `contractOf` (from a `server::Program`, for a role); `toJson` and `contractFrom`; `write` and `read`, the text of `<role>.contract.lisp` |
| `Compare.hpp` | `compare` (two contracts: same, additive, bridged or breaking, with the reason for each difference); `bridgesOf` (what the models' migrations still answer) |
| `OpenApi.hpp` | `openApiOf` and `writeOpenApi` (OpenAPI 3.2); `schemaOf` (a type, or arguments, as JSON Schema 2020-12) |

## What is in, and what is out

- **In:** what a rule with `:may` gives the role. A field is `:required` only if every rule that lets the role read the
  record gives it. A type on what is read says what it is; its bounds are on what is given, as an argument.
- **Out, and not named:** other models, fields, queries, commands and topics; the resources, secrets, connections,
  workers and routes; every rule's condition. A reference to a hidden model is a `(string)`, a pull leaves out what leads
  to one, and a command that answers with a hidden record says nothing of its answer.
- **An agent's** (`contractOf` with `agent`) also leaves out every `:private` field, and the queries and relations that
  go by one.
- **Sentences are people's.** A definition's sentence is given as written, so it shouldn't tell what the role may not
  know.

## A command's hints

They are derived from the code it reaches (`server::Program::effects` and `outside`), so they can't flatter it.

| Hint | Says |
|---|---|
| `:reads true` | It writes nothing, enqueues nothing, publishes nothing and starts nothing |
| `:undo` | `true`, or until when: the `:note` beside the command's `:while` |
| `:refuses` | The middleware that stands before it for this role, then the `:always` and `:never` rules on the models it writes |
| `:outside` | The sentence of each worker its messages go to, and of each step of the workflows it starts, that calls a connection |

## Comparing

What a caller is given may only grow, and what is asked of it may only shrink; anything else is breaking, unless a bridge
answers the old shape. A contract holds a rule's name and not its condition, so a condition made narrower isn't seen here.

Tests: `tests/server/contract_*.cpp`; `tests/fuzz/contract.cpp`.
