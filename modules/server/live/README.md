# live: the live binding

Every verb of a server over one WebSocket (RFC 0009 section 5): one JSON object in each message. It joins a server's
home (`modules/server/server`), its sign-in (`modules/server/signin`) and the listener (`modules/server/http`), and
decides nothing itself. Target: `affrescoui::live`.

| Header | What it is |
|---|---|
| `Messages.hpp` | The messages, apart from any socket: a text in, what it asks out; an answer in, its text out |
| `Binding.hpp` | `Binding`: its route, its connections, `on()` for a verb that a package adds, `moving()` |

```cpp
live::Binding binding(home, signIn, {.path = "/live"});
binding.on("ask", [](server::Server&, const server::Viewer& viewer, const live::Other& asked, const live::Reply& reply) {
	// from a job of the home: what takes time answers later, from any thread
});
binding.add(*router);
```

## The messages

A client's first message is `hello`, with a `code`, a `token` or a `session`; a page's session is its cookie's.
A `token` is whatever the same device would send over HTTP as `Bearer`: its token, or its session.

| A client sends | It is answered |
|---|---|
| `hello` again, with only a `contract` | `welcome`: from here on it is answered as that contract says. Until then a connection keeps the one it came with, whatever changes ([`modules/server/change`](../change/README.md)); `behind` says that the one it named is too old, or unknown |
| `hello` | `welcome`: who the viewer is, the contract's commit, the version. A device is given its `session` and `until`; a page never is, since a script could read it: it signs in with `POST /sign-in` |
| `read` (`query` or `node`) | `result` |
| `watch` (`query` or `node`) | `result`, then a `change` with a JSON Patch each time. With `since`, a `change` with an empty patch if nothing changed, else a fresh `result` |
| `watch` (`topic`) | Nothing until an `event` |
| `unwatch` | Nothing |
| `run` (`command`, `key`) | `done`, with `undo` if it can be undone |
| `undo` (`undo`, `key`) | `done` |
| `contract` (`role`) | `contract`, with the `commit` and the whole `contract` that the program gives that role now, as `affrescoui contract` writes it; without a `role`, the first of the viewer's. `refused` as `missing` for a role that isn't theirs, and for who holds only a part of one |
| `signOut` | The connection ends, and every other of the session |
| `uses` (`hash`, `uses`) | Nothing, or `done` if it has an `id`: the list of what the client uses, whose hash its `hello` named. It is sent when `welcome` says `"wants": ["uses"]`, which is when nobody with that role has sent it yet |
| `ask`, `propose`, `review`, `decide`, `space` | What a package does (`Binding::on`); until one is there, `refused` |

The server also speaks unasked when the program has changed: `contract`, with no `id` (the `role`, its new `commit`, and
the `kind` of change), and `revision`, for a client that the same change holds
([`modules/server/change`](../change/README.md)). A client that wants the new contract asks for it, then names it in a
second `hello` and asks its watches again; one that says nothing is answered as before.

A refusal is `refused`, with the call's `id`, its `kind` and a sentence. `moving` says that the server is stopping: the
client connects again, with its session and each watch's `since`.

## How it works

- A message is read on the listener's thread, and done as a job of the home, one at a time. What is said goes out from
  the home's second thread, so a slow client never holds a run.
- `done` leaves before the `change`s that the run caused.
- A change that many watch is written out once.
- **Limits:** a message's size (`:bodyKb`), 64 calls of one connection waiting at once, 15 seconds to say `hello`. A client
  that doesn't read is cut by the listener (`Limits::queuedBytes`).
- **Who may** is asked again: about once a minute for each connection, and at once when a session ends.
- A member that a call doesn't have is refused by its name; one that `hello` doesn't have is passed over, for a newer
  client to be welcome.

Tests: `tests/server/live_messages.cpp`, `tests/server/live_served.cpp`; `tests/fuzz/live_message.cpp`.
