# The server

`affrescoui_server` serves documents, or an app over the web, with no window and no GPU:

- [**An app over the web**](#an-app-over-the-web): an app written in Lisp or JSON, opened by a link like a web page.
- [**Documents**](#documents): screen documents and their history, shared live with the people a token file names.

## An app over the web

```sh
cmake --build build --target affrescoui_server
./build/affrescoui_server --folder data --app examples/flow/lisp --public    # http://127.0.0.1:7420/
```

Nothing is written for the web: the app runs on the server as it runs in a window, for each person who opens it.

1. **The first page** is HTML: the app's text, layout and colours, readable with no script, in the reader's language
   (`Accept-Language`, among the app's `strings`) and with styles for light and dark colours.
2. **The page is live** when its script (`web/live.js` and `web/view.js`, 11 KB together with gzip) has joined the server over a WebSocket. What the
   person does goes to the server, and what changed comes back as patches. Typing, scrolling and focus are the
   browser's own and don't wait. What is done before the script has joined is kept and sent in order. A broken
   connection comes back to the same session.
3. **The engine takes the page over**, with `--engine`: it loads behind the page once the page has nothing else to do,
   opens the same session as one of its devices, and shows the app at the first quiet moment, with what the person was
   in the middle of. From then on a press is answered in the browser, and the server keeps what is shared.

`app.json` or `app.lisp` may say how it is served (SCREEN_FORMAT.md, "Apps"); every key has a default:

```json
"web": {"render": "auto", "public": false}
```

| Option | |
|---|---|
| `--app DIR` | The app: its folder, or its `app.json` or `app.lisp` |
| `--folder DIR` | Where people's records are kept (`people/<hash of the name>/`), and the token file |
| `--public` | Anybody may open the app, as `"public": true` in its manifest does. Without either, the page asks for an access code: a token of `--add-token`, or whatever `--introspect` or `--userinfo` admits |
| `--network ORIGIN` | Repeatable: an address the app's connections may reach (`https://api.example.com`). None by default |
| `--url URL` | The address people open, when a proxy that ends TLS is in front: `https://app.example.com`. The server then answers that name only, and its cookie is marked `Secure` |
| `--engine SITE` | The site `tools/web/build.sh` wrote (`build-web/site`), whose engine takes the pages over. Without it they stay live from the server |
| `--documents ADDRESS:PORT` | Serves the folder's documents too, on another port |

**What a session is.** A visitor has one of their own, kept in memory and gone two minutes after their last page
closes. Someone who signed in has one session on every page they open; their records are kept in the folder. What
the app may do is what its window could, less what is the server's own: it reads no folder, runs no program, opens no
file, window or channel, plays no sound, has no assistant, and accepts no proposal.

**What the engine gets.** The app itself: its document or its program's source, its whole state and the session's
records. They are its visitors' to read, as the source of any web page is; a page without the engine gets only what it shows.
So an app that has `connections`, `services`, `channels` or `permissions.data` rules is never given to a browser: the server
says so as it starts, and its pages stay live from there (with `"render": "client"` it doesn't start). An app that has
none of these and must stay all the same says `"render": "server"`. A browser without WebGL 2, on a slow connection or
saving data stays at the second stage too.

**What is cached.** A page that is the same for everybody carries an `ETag` and is made again after a minute at most.
A `"render": "static"` one is made once in each language, for wide displays and phones in one document, and has no script.
A page of someone who signed in, or of an app that has records or a connection it may use, is made for that request
and sent with `Cache-Control: no-store`. Fonts and scripts have names that never mean anything else and are kept for good.

**The files.** `AppServer` joins the app's pages to the listener, `modules/server/http`, which speaks HTTP and WebSocket within
limits and answers `GET /healthz` and `GET /readyz` for whatever watches the server. In `modules/ui/pages`, `AppPages` answers
requests and owns the sessions; `AppSession` runs one app for one person; `LivePage` turns its window into messages, and `PageEngine` is the
home of the engine that takes a page over;
`FirstPage` writes the document; `StillPage` writes pages that need no server (`affrescoui site`).

Beyond this machine it needs a proxy that ends TLS ([`deploy`](deploy/README.md)): give it `--url` too. SECURITY.md,
"An app over the web", has the limits and what they protect.

## Documents

`affrescoui_server --folder` keeps screen documents and their history on disk and shares them, live, with the people its
token file names. Every person connects over WebSocket with a token, opens a document and speaks
the live protocol on it (the same one a host's peers speak, `modules/shared/channel`), with the document's permissions
(SCREEN_FORMAT.md, "permissions"), plus presence (who is where) and leases (a part of the document one person holds
for a while).

```sh
cmake --build build --target affrescoui_server
./build/affrescoui_server --folder data --add-token ada   # prints ada's token, once
./build/affrescoui_server --folder data                   # serves on 127.0.0.1:7420
```

Options: `--listen ADDRESS:PORT` (default `127.0.0.1:7420`), `--allow-remote` (accept peers from other machines: only
behind a proxy that terminates TLS, see [`apps/server/deploy`](deploy/README.md)), `--origin URL` (repeatable: the
browser origins allowed), `--introspect URL --client FILE --people FILE` or `--userinfo URL --people FILE` (also
admit OAuth access tokens, below). It stops on
SIGINT or SIGTERM. [`Dockerfile`](Dockerfile) builds a container of it.

### The folder

| Path | Holds |
|---|---|
| `tokens` | One line per token: `<SHA-256 of the token, hex> <name>`. `--add-token` appends one; deleting the line (and restarting) revokes it |
| `documents/<name>.screen.json` | The shared documents, as loaded at start (the history holds what changed since) |
| `history/<name>/` | Each shared document's history (`Repository::openHistory`) |
| `people/<person>/<name>.screen.json`, `.history/` | Each person's own documents, made when first opened (e.g. Forge's settings) |

A name is 1 to 64 of `A-Z a-z 0-9 _ -`. The token file keeps only hashes, so reading it reveals no token; keep it
readable by the server's account alone (`--add-token` makes it so).

### Signing in with OAuth

With `--userinfo https://id.example.com/userinfo --people people`, a peer may also connect with an OAuth access token
from an OpenID Connect provider (what a connection's `auth` signs in to, e.g. Forge's accounts): the server asks the
provider's userinfo endpoint whose token it is (`GET` with the token as a Bearer) and admits the subject only if the
people file names it, one line each, `<subject> <name>` (`#` starts a comment); the name is then the author, like a
token file's. The token file is tried first, and is optional with `--userinfo`. A token that worked is remembered by
its SHA-256 for five minutes, never the token itself; a refused one isn't remembered. Each question is bounded (4 s,
64 KiB), and the endpoint must be `https://` (`http://` reaches the loopback only, for tests).

Userinfo says whose a token is, not which app it was issued to: any app signed in at the same provider for a person
on the list gets in with that person's token, and the server warns at start. Where the provider offers token
introspection (RFC 7662), register the server as a client of its own and use `--introspect
https://id.example.com/introspect --client client --people people` instead: the server posts each token with its client
id and secret (`client_secret_post`) and admits only an active token whose `client_id` or `aud` is the server's. The
client file is one line, `<client id> <secret>`, readable by the server's account alone (`chmod 600`; the server
refuses it otherwise).

### The protocol

On connecting, a peer is told the documents and who its token says it is:
`{"type": "documents", "documents": ["kanban"], "author": "ada"}`. A connection opens one document:

| Peer sends | Server answers |
|---|---|
| `{"type": "open", "document": "kanban"}` | The live protocol's `hello`, then `presence` and `leases`. `"~settings"` is the person's own document of that name |
| `{"type": "presence", "where": "#board", "doing": "editing"}` | `presence` to everyone on the document. `where` ≤ 256 bytes, `doing` ≤ 64 |
| `{"type": "getPresence"}` | `presence` and `leases` |
| `{"type": "lease", "target": "#board", "seconds": 300, "id": 1}` | `leased`, or `rejected` with `error`; then `leases` to everyone |
| `{"type": "release", "target": "#board", "id": 2}` | `released`, or `error`; then `leases` to everyone |
| Anything else (`revision`, `accept`, `history`, ...) | The live protocol (channel::Session), with the token's name as author |

`presence` is `{"type": "presence", "peers": [{"author", "where", "doing"}]}`; `leases` is
`{"type": "leases", "leases": [{"target", "holder", "seconds"}]}`. A lease's target is an `#id` or a JSON pointer;
while it runs, nobody but its holder may change what is inside it (a deny rule each, checked like the document's
own), and it ends when its time is up, when released, or when its holder's connection closes. Leases are bounded
(1 hour each, 16 per person, 256 per document) and so are presence entries (256 per document); the server's own
messages are limited to 20 a second per connection.

`tests/unit/document_server.cpp` runs it end to end: two people and a reviewer, a lease, a proposal accepted, and
the history kept across a restart.
