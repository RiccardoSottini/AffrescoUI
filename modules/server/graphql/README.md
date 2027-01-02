# graphql: a server program in GraphQL

A schema for each role, derived from its contract; documents read, checked and answered over the server's own reads and
runs; and GraphQL over HTTP, with subscriptions as event streams (RFC 0009, section 6.2). Nothing is designed by hand, and
no library is used: what strangers send is read here, within bounds. Target: `affrescoui::graphql`.

| Header | Offers |
|---|---|
| `Graphql.hpp` | `addGraphql`: a program's routes, for an `http::Router`; `GraphqlOptions`: what `api` is handed, registered operations, `open` |
| `Operations.hpp` | `Ledger`: registered operations, and who uses what; `openLedger(where)`: tables of its own beside the records |
| `Schema.hpp` | `schemaOf(contract)`: a role's schema; `write`: its text (SDL) |
| `Document.hpp` | `parse`: a document, and its `Limits` |
| `Validation.hpp` | `validate`: whether a schema can answer a document; `partsUsed`: what of the server it uses |
| `Execution.hpp` | `prepare` and `Execution`: a document as calls of a `server::Server`, and their results as an answer |
| `Error.hpp` | A refusal among an answer's `errors` |

```cpp
graphql::GraphqlOptions options{.api = handedToTheHttpBinding, .ledger = graphql::openLedger(file)};
graphql::addGraphql(*router, program, options); // beside api::addApi(), and again for a program that changed
```

## The paths

| Path | Answers |
|---|---|
| `POST /graphql` | `{"query" or "documentId": "sha256:...", "operationName", "variables"}`, with an `Idempotency-Key` for a mutation that may be sent again |
| `GET /graphql?documentId=...&variables=...` | The same, for a query or a subscription |
| `GET /graphql/schema` | The schema of whoever asks, as text |
| `POST /graphql/operations?role=guest` | Registers `{"query"}`: `{"documentId", "role", "operations"}` |

- **Registered operations only.** A server answers the documents that somebody who reviews it (`:permissions {:reviewers
  [...]}`) registered for the caller's role, by their hash or by the same text. `open` answers any, for the computer a
  server is written on. What the schema is may always be asked: a caller learns its own role's, and no other.
- **Statuses** are those of the GraphQL over HTTP specification: 200, 294 when a part of the answer is missing, 400 for
  what can't be read, 422 for what the schema can't answer, 405, 406, 413, 415; and 401, 404 and 429 as `api` has them.
- **A subscription** is an event stream: `next` with the whole answer each time it changes, then `complete`.
- **Who uses what** is counted by day, role and caller, for thirty days: `Ledger::usesOf("/models/dishes/fields/price")`.

## The schema

| Lisp | GraphQL |
|---|---|
| `defquery`, `deftopic` | A field of `Query` and of `Subscription`; a topic is one of `Subscription` only |
| `defcommand` | A field of `Mutation`, with one `input`, and a payload: the record it gives, and `undo`, a token |
| Any command with `:undo` | `undo(token:)`, too |
| `defmodel` | A type, which is a `Node`; `node(id:)` reads one |
| `reference`, `:has` | The other type, and a list of it |
| `enum`, `object`, `dateTime`, a value of no known shape | An enum of upper-case names, a type or an input, `DateTime` (RFC 3339), `JSON` |
| Doc strings and `:description`s | Descriptions |

- **What a role may not see isn't in its schema.** An agent's has no private field.
- **What may be refused may be null:** the fields of `Query` and `Mutation`, and references. The rest of the answer
  is given, and `errors` says why with the server's own words in `extensions`: `kind`, `rule`, `at`, `instead`.
- **A selection is a `:pull`,** within the query's own: what the query doesn't give is refused before anything is asked.
  The server asks its store once for each level, and puts every hop through the rules.

## The bounds

A document has at most 64 KB, 4,000 tokens, 32 levels of nesting and 64 definitions; an operation at most 1,000 fields,
50 aliases, 16 fields of the root and 10 levels, its fragments counted where they are spread; an answer at most 200,000
values and 4 MB of text. They are counted before the server is asked. `Limits` holds them.

Tests: `tests/server/graphql_*.cpp`; `tests/fuzz/graphql.cpp`.
