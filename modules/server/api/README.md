# api: a server program over HTTP

Every query, command and topic of a program at a path with its name, and the program's own routes (RFC 0009, sections
3.6 and 6.1). Nothing is designed by hand: the paths are those of the OpenAPI document that `contract` derives. The
module gives routes to the listener (`modules/server/http`), and calls to the server (`modules/server/server`); it owns
neither. Target: `affrescoui::api`.

| Header | Offers |
|---|---|
| `Api.hpp` | `addApi`: a program's routes, for an `http::Router`; `ApiOptions`: the server, who is signed in, the secrets |
| `Reading.hpp` | A request as a call: `readQuery`, `readRun`, `readPull`, `readValue`. No socket and no server |
| `Writing.hpp` | Results and refusals as answers, and the events of a stream. No socket and no server |
| `Streams.hpp` | `Relay`, `streamAnswer`: a watch as an event stream, for any binding |
| `Routes.hpp` | A `defroute`: what it declares, what its body is given, its caller's signature, its answer |

```cpp
auto router = std::make_shared<http::Router>();
api::addApi(*router, program, {.ask = askTheServer, .post = leaveForTheServer, .signIn = whoSent});
http::Server listener(router, {.listen = "127.0.0.1:7420"});
```

`server::Server` lives on one thread, and handlers run on several: `ask` and `post` are the way from one to the other. A
program that changes gets a new router (`http::Server::setRoutes()`).

## The paths

| Path | Answers |
|---|---|
| `GET /api/<query>?course=main&pull=name,price` | `{"value", "version"}`, with an `ETag`; for `Accept: text/event-stream`, a `result`, then a `change` (a JSON Patch) each time |
| `POST /api/<command>`, with `Idempotency-Key` | `{"value", "version", "undo"}` |
| `POST /api/undo/<token>`, with `Idempotency-Key` | The same, once it is taken back |
| `GET /api/nodes/<id>` | One record |
| `GET /api/topics/<topic>` | A stream of the topic's events |
| `GET /api/contract`, `GET /api/openapi.json` | What the caller's role is offered; `?role=` for one who has several |

- **Texts become types.** `limit=3` is a number where the argument is one; a list, a map or an object is JSON. `pull` is
  `state,total,lines(count,dish(name))`.
- **A refusal is a problem** (`application/problem+json`): `type`, `title`, `kind`, `rule`, `at`, `instead`, `trace`.
  Statuses: 422 `shape`, 401 `signIn`, 403 or 409 `rule`, 404 `missing`, 413 or 429 `limit`, 409 `behind`, 500 `failed`.
- **What isn't offered to somebody is answered as what isn't there,** whatever it was asked with.
- **An `ETag` is the version and a digest of the answer,** as the same version answers another viewer, another day or
  another program otherwise. A stream's ids are the version and the program's commit.
- **A stream's watch ends with the stream,** and a session that ends takes its streams along (`ApiOptions::streaming`).
- **`POST /api/ask` isn't served here:** it is refused, and the contract doesn't offer it, until `takesAsks` says that
  another package serves it.

## A program's own routes

- **A body is given what its route declares,** each part checked against its type: `request.path`, `request.query`,
  `request.headers`, `request.cookies`, `request.body` (JSON or a form). The rest is left out, so whoever calls may send
  more one day.
- **`:verify (signature :header "X-Signature" :secret paymentsKey)`** is HMAC-SHA-256 of the body as sent, in hex, with or
  without `sha256=`, compared in constant time before anything is read. A secret that isn't set lets nobody in.
- **An answer** is nothing (204) or `{:status :body :headers :cookies}`. A text is sent as text, anything else as JSON. An
  answer that can't be sent is a 500, and the log says why.
- **Refused when the routes are made,** with a sentence: a path under the binding's own, a path and a `:path` that name
  different things, a header or a cookie that is the engine's, a `:verify` that isn't known.

Tests: `tests/server/api_*.cpp`; `tests/fuzz/api_request.cpp`.
