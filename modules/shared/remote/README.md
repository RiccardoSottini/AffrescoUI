# remote: a client of a server

`remote` is a client's side of the client-server standard ([the live binding](../../server/live/README.md)): the
contract a server offers a role, what the client uses of it, and one connection that carries every query it watches,
every topic it hears and every command it runs. It draws nothing, knows no screen and opens no socket itself: it talks
through `core`'s `Network`, so a test gives it a wire made of texts. `modules/shared/document` builds the `connections`,
`queries` and `topics` of a screen on it (`src/servers/`). Target: `affrescoui::remote` (uses `core`).

## Public headers (`include/affresco/remote/`)

| Header | Offers |
|---|---|
| `Contract.hpp` | `Contract`: a server's queries, commands and topics by name, checked against what a client writes (`checkArguments`, `checkPull`), and what an answer looks like (`shapeOf`); `mismatch`, the first thing wrong with a value |
| `Fit.hpp` | `Fit`: whether what a client asks of one contract still fits another, name by name, with a sentence for what doesn't |
| `Uses.hpp` | `Uses`: the queries, fields, commands and topics a client names, and their hash |
| `Messages.hpp` | `readMessage` (a server's message as plain values), `applyPatch` (an answer stays within the nesting of a document), `Refusal`, `helloText` |
| `Connection.hpp` | `Connection`: watches, topics, commands with their keys, signing in, and coming back |

## How a connection behaves

- **It comes back.** A lost wire is opened again after a wait that doubles, from half a second to thirty seconds,
  with a part by chance so that a server that restarts isn't met by every client at once. A wire that answers nothing
  for twenty seconds is taken for lost.
- **Watches outlive the wire.** Each keeps its last answer. When the wire is back it says the version it has
  (`since`), and gets what changed.
- **Commands wait, in order.** One given while the wire is down is sent when it is back. Each has a key of its own,
  sent again as it was if the answer never came, so the server does it once. They are kept in memory: closing the app
  forgets them.
- **`state()`** is `Live` when every answer is as of now; `Behind` while it connects or catches up; `Offline` when the
  server can't be reached. A question asked for the first time on a live wire doesn't make it `Behind`.
- **A server that changes.** Told that there is another contract (a `contract` without an `id`, or a `welcome` that names
  a commit it doesn't hold), a connection with a role (`Options::role`) asks for it once, and hands it to its owner
  (`Told::contract`), who decides. `take()` goes on with it over the same wire: a second hello, then every watch is asked
  again, 16 at a time, and each keeps its last answer meanwhile. Commands aren't touched. Without `take()` the server
  goes on answering as the old contract says. If the server no longer knows the old one (`behind` in its welcome),
  watches and commands are held until the new one has been handed over, refused, or hasn't come in time.
- **What it uses.** A hello says the hash of `Uses`. A server that hasn't seen it says `"wants": ["uses"]` in its
  welcome, and is sent the list: `{"type": "uses", "hash", "uses": {"commands", "queries", "topics"}}`, which needs no
  answer. The hash is the first 16 hexadecimal digits of the SHA-256 of the list as JSON, with no spaces, those three keys in
  that order and every name sorted; a server works it out again (`Uses::fromJson`). A server that doesn't know the word is
  sent nothing more.

## Invariants

- **What a server sends is data.** Nothing received is evaluated, and a message that can't be read is passed over.
- **Everything is bounded:** a message at most 8 MiB, 256 watches, 256 commands waiting and 16 on the wire, 64 answers
  (16 MiB) kept of queries no longer watched, and a contract of at most 16,384 names nested 8 deep.
- **A patch fits whole or not at all.** `copy` and `move` are refused. One that doesn't fit makes the client ask for
  the whole answer again.
- **Secrets stay out of sight.** A code or a token is given to `signIn` and sent in a hello; what comes back is a
  session, handed to the host to keep (`Told::session`). None of them is logged or shown.
- **Nothing of one person reaches the next.** When somebody else signs in, or the person signs out, the answers kept
  and the commands not sent yet are forgotten before anything else is asked.

## Tests

`tests/unit/remote_connection.cpp`, `remote_contract.cpp` and `remote_fit.cpp` (a wire made of texts, `RemoteWire.hpp`),
`remote_exchanges.cpp` (the recorded exchanges of `tests/exchanges/live`), and the fuzz target `remote_message`.
