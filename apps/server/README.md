# The server

`affrescoui_server` serves documents, or an app over the web, with no window and no GPU:

- [**An app over the web**](#an-app-over-the-web): an app written in Lisp, opened by a link like a web page.
- [**A server in Lisp**](#a-server-in-lisp): an app's own server (RFC 0009), with `affrescoui serve` or `affrescoui_serve`.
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

`app.lisp` may say how it is served (SCREEN_FORMAT.md, "Apps: app.lisp"); every key has a default:

```json
"web": {"render": "auto", "public": false}
```

| Option | |
|---|---|
| `--app DIR` | The app: its folder, or its `app.lisp` |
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

## A server in Lisp

```sh
cmake --build build --target affrescoui_serve            # or the tool, affrescoui, which has the same commands
./build/affrescoui_serve serve examples/osteria --given examples/osteria/evening.given.lisp   # http://127.0.0.1:7420
./build/affrescoui_serve grant examples/osteria --code table-7 --name table=7   # prints the code, once
./build/affrescoui_serve trace examples/osteria order_8c2              # what wrote that record
```

What a server's program can say is in [SERVER.md](../../SERVER.md). An app whose `app.lisp` names a `:server` is served by one process that keeps everything in one SQLite file beside the app,
or by several that share a PostgreSQL (below)
(its infrastructure's, or `<server>.sqlite`): its records, who may enter, and a day of telemetry. `--data` names another file.
`--infrastructure` names one of the infrastructures the app has ([`modules/server/infrastructure`](../../modules/server/infrastructure/README.md)):
`laptop` unless it says so.

| Path | |
|---|---|
| `/live` | The live binding, where `:serve {:live ...}` says ([`modules/server/live`](../../modules/server/live/README.md)) |
| `/api`, `/api/openapi.json` | The HTTP binding, where `:serve {:http ...}` says ([`modules/server/api`](../../modules/server/api/README.md)): the contract, every query and command, event streams, and the program's own routes |
| `/graphql`, `/graphql/schema` | The GraphQL binding, where `:serve {:graphql ...}` says ([`modules/server/graphql`](../../modules/server/graphql/README.md)). An operation nobody registered is answered on this computer only: not with `--allow-remote` or `--url` |
| `/sign-in`, `/sign-out` | A page's sign-in, for its cookie; with `"device": true`, a session that a device sends as `Bearer` |
| `/.well-known/affrescoui` | The app's name, the bindings it is served with and the ways to sign in |
| `/livez` (and `/healthz`), `/readyz` | Whether the process is alive, and whether it takes requests: its store answers, and it isn't stopping |

- **To begin with:** `--given` is a map of models to lists of records, `{:dishes [{:id "dish_1" :name "Carbonara"}]}`, put in a
  store that has none of them.
- **Secrets** (`defsecret`) are in `.secrets.lisp` beside the app, a map of names to texts that only its owner may read. A
  missing one is said by its name as it starts, and a server that other machines reach doesn't start without it.
- **What an app's folder can't decide:** its infrastructure leads to the app's own folder, links followed, and listens to this
  computer. `--outside FOLDER` (repeatable) lets it lead to one more folder, `--allow-remote` lets it listen to other
  machines, and a server that would need either says so and stops. `grant`, `key` and `trace` take `--outside` too. With an
  app somebody gave you, type them only for a reason of your own.
- **Telemetry** is kept for `:keep`, and within a size: of each table, 100,000 records and 32 MiB of what went well, as much
  of what was refused, and as much of what failed. It goes to the infrastructure's collector as well, when it is reached
  over https or is on this machine.
- **Stopping** (SIGTERM, SIGINT): it is no longer ready, its clients are told to connect elsewhere, the runs under way end, and
  what is known of them is written.
- **Calls are recorded,** so that a change can be tried on them: `affrescoui evidence <changed app> --before <app> --runs osteria.calls.sqlite`
  asks each one again and says which are answered otherwise. They are in `<id>.calls.sqlite`, beside the records, for a week, 10,000 of
  them and 64 MiB at most, the oldest going first. A model's `:private` fields are left out, and a call that names one isn't
  kept at all; the rest is what people wrote, so the file is as private as the records. The server says so as it starts, and
  `--no-record` turns it off. Watches, the bodies of the program's own routes and the work beside them aren't recorded.
- **Changed while it is served** ([`modules/server/change`](../../modules/server/change/README.md)): over the live
  binding, whoever the app's `:permissions` name proposes a change, sees what it does, and signs a decision on it.
  - The versions are in `<id>.sqlite.changes`. Served again, the app is what they say, until its files change: then a new
    history starts from the files, and the old one is kept beside it.
  - `affrescoui_serve key examples/osteria --person leo --add ed25519:...` says whose key signs, `--take-back` that it no
    longer does, and `--list` which there are. The key itself never leaves its owner's device.
  - `grant --token leo --agent assistant` makes a token for leo's assistant: it proposes, and never decides.
  - `:serve`, `:origins`, `:bodyKb` and where each connection leads are read as the server starts: a change of one, or a new
    connection, is refused, and says so. So is a program that needs a secret the infrastructure must give and doesn't.
- **Work:** queues, workflows and the clock's jobs run beside those who ask, on a thread and a store connection of their own
  ([`modules/server/work`](../../modules/server/work/README.md)). What they write reaches whoever watches it.
- **People's own spaces** ([`modules/server/spaces`](../../modules/server/spaces/README.md)): an app with a folder `spaces/kitchen/` gives the
  people of that role a small program of their own beside the server's, and `:spaces {:alone [kitchen]}` gives each of them one.
  They are kept in `<id>.spaces/`, beside the records.
- **Other systems are called only where the infrastructure says so.** On a laptop, a `defconnection` outside this
  machine is refused until the document provides it, and the server says which as it starts, with the line to add:
  `:connections {:payments {:url "https://sandbox.example"}}` leads it to a sandbox (or, with its own address, to the real
  one, on purpose), and `{:printer {:private true}}` allows one on this machine's own network. An infrastructure that
  other machines reach calls each at its own `:url` unless told otherwise. A call that is refused isn't tried again: the
  work is set aside, with why.
- **For a try:** `--connection payments=https://sandbox.example` and `--private-host printer.local` say the same on the
  command line, and `--answers` (repeatable) reads what every system would answer from a file like
  `examples/osteria/infrastructure/cases/printer.answers.lisp`: then no call leaves the process.
- **Several processes** share a store that is a PostgreSQL, in a build with `-DAFFRESCOUI_POSTGRES=ON`
  ([`modules/server/postgres`](../../modules/server/postgres/README.md)). `--process` names which of the infrastructure's
  `defprocess`es this one is: it answers the bindings it `:runs`, and does its workers, workflows and jobs. Whatever one writes or
  publishes, the clients of the others are told, and a message is taken by one of them at a time.
  - **A new program beside an older one** begins at once when it only adds to the models. One that changes them in a way the
    older can't read waits, not ready, until the older are gone (a minute at most, then it says which it waited for and
    stops, for the platform to start it again); from then on the older program doesn't start.
  - **A process that dies** is known to be gone when its lease ends, `--lease` seconds after its last sign of life (15), and what it
    was doing is taken up by another. In a SQLite file it is the work's own lease that ends, four times as long.
  - **What is one process's is refused there**, and the server says so as it starts: a change while it runs (`propose` is answered that
    a change arrives as a new version), and people's own spaces. Calls aren't recorded, and its telemetry is in memory.
  - **Who may enter** is signed with the key that the store's `:signing` names, the same for every process. A grant taken back at one
    ends what was open with it at the others within about a second.
- **Nothing is lost when a process is killed.** A call that may or may not have been answered is made again, under the same
  idempotency key: `tests/server/kill_osteria.py` kills servers at every step, and counts.
- **Objectives** (an infrastructure's `:objectives`) are looked at every two seconds, each process judging the calls it answered
  and the queues it works for, since it started. One that breaks is a line of the log, and an event of the program's topic
  `objectiveBroken`, if it has one: `(deftopic objectiveBroken "..." :fields {:rule (string) :says (string)} :who [owner])`. A
  share or a quantile is judged from a hundred calls on.
- **Not there yet:** a `:rollout`'s steps are checked and not followed, a binding of `:serve` that this server doesn't speak is said as
  it starts, and an infrastructure with a database, a queue or files this build can't use is refused by name.

**In a container.** [`serve/Dockerfile`](serve/Dockerfile) makes the image, with no graphics in it. The file that runs it is written from the
app's infrastructure:

```sh
docker build -f apps/server/serve/Dockerfile -t affrescoui-serve .
affrescoui infrastructure plan examples/osteria container --write out      # out/compose.yaml
mkdir out/secrets && printf %s "$KEY" > out/secrets/paymentsKey            # one file for each secret
APP_FOLDER="$PWD/examples/osteria" APP_URL=https://osteria.example.com docker compose -f out/compose.yaml up -d
```

The command in the file holds `--outside /data --outside /run/secrets --allow-remote`: the folders and the network are the
container's own. To let somebody in, say them again:

```sh
docker compose -f out/compose.yaml exec all affrescoui_serve grant /app --infrastructure container \
  --outside /data --outside /run/secrets --code table-7 --name table=7
```

The container's user is 10001: on Linux the secrets' files have to be readable by it. The port is published on the machine's
loopback, for the proxy that holds the certificate ([`deploy`](deploy/README.md)).

The code is in [`serve`](serve): `Serving` joins the parts, and a `Part` is what a binding or a worker implements to join
them. `tests/server/serve_osteria.py` does most of the above, `tests/server/evidence_osteria.py` tries a change on recorded calls, and `tests/server/conform_osteria.py` plays the standard's
recorded exchanges (`tests/exchanges`) against it.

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
| `documents/<name>.screen.lisp` | The shared documents (or `.screen.json`, a built one), as loaded at start (the history holds what changed since) |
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
