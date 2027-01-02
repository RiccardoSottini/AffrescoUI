# Exchanges: the conformance files of a server

Each `.jsonl` file is a recorded exchange with a server that runs the example `examples/osteria`: what is sent, and what
must come back (RFC 0009, section 20). There is a file for every kind of refusal (`http/refused-*.jsonl`).
`mcp/` holds an agent's, over the Model Context Protocol.

```sh
affrescoui conform https://osteria.example --tokens tokens.json \
	--has "the records; an hour when the kitchen takes orders; a server that was given the secret paymentsKey"
```

`tokens.json` says who has which token, or which device's session (`POST /sign-in` with `"device": true`):
`{"guest": "...", "kitchen": "...", "owner": "...", "assistant": "..."}`; `assistant` is an owner's assistant
(`affrescoui grant --token leo --agent assistant`). The server says at `/.well-known/affrescoui` where its live binding is. The command prints `kept`, `broken` with the
line and what differed, or `skipped` with what is missing, and exits with 0 if nothing was broken and something was kept.

## A line

A line is one JSON object.

| Line | Says |
|---|---|
| `{"note": "..."}` | Something for people. The first is what the file is about |
| `{"needs": "..."}` | What must be so from here on, and no message brings about. Without it the file is skipped |
| `{"from": "guest", "method": "GET", "path": "/api/menu", "headers": {}, "body": {}}` | A request over HTTP, as the role; `nobody` isn't signed in. `"stream": "order"` names the event stream it asks for; `"times": 61` sends it that often |
| `{"from": "server", "status": 200, "headers": {}, "body": {}}` | The answer to the last request |
| `{"from": "server", "stream": "order", "event": "change", "id": "...", "data": []}` | The next event of a stream |
| `{"from": "guest", "type": "read", "id": 1, "query": "menu"}` | A message of the live binding. `hello` opens a connection for the role, in place of the one it had, and is given its token unless it says how it signs in |
| `{"from": "server", "to": "guest", "type": "result", "id": 1, "value": []}` | The next message on that role's connection; without `to`, on that of whoever spoke last |

- **A signature** is written as what it signs, `{"signed": {"proposal", "decision", "saw", "words"}}`, and whoever plays
  the file signs that with the person's own key. A command has none, so it skips `change/decide.jsonl`.
- **An answer may say more than is written,** in any object, since the standard grows by adding. A list has exactly what is
  written.
- **A text `<name>` is anything the first time,** and the same from then on. In what is sent, it is what the server said
  there. `<new key>`, or any name that begins with `new`, is a value nobody has used.

## What files need

| Need | How |
|---|---|
| `the records` | The dishes of `records.json`, and an order at the guest's table that isn't paid, or none |
| `an hour when the kitchen takes orders` | From six in the evening until eleven at night, in Rome |
| `an hour when the kitchen takes no orders` | Any other |
| `another program, in which a guest may not hear lineReady` | It is swapped in while the file is played |
| `a server that was given the secret paymentsKey` | Any text, in the app's `.secrets.lisp` |
| `a server that wasn't given the secret paymentsKey` | No such file |
