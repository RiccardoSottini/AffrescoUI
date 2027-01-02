# channel: peers and the live protocol

`channel` connects the app to other programs. Its transports implement `core`'s `Channel` (one message per line, both
ways): `SocketChannel` and `SocketServer` over a local socket that only this user may open, `ProcessChannel` to a
child process, and `StdioChannel` over the app's own stdin and stdout (how MCP clients start servers). On top of any
of them, `Session` speaks the live-document protocol (`SCREEN_FORMAT.md`, "Peers and the live protocol") for one
peer: it reads the document and its history, sends revisions, and, if the document lets it review, decides on
proposals. It only sees `core` interfaces (`VersionControl`, `ScreenImages`), so it works with any document format.
Its `convert` message reads and writes the Lisp notation for a peer (`notation`, a leaf that knows only text and
JSON), so that revisions and the history stay JSON. Target: `affrescoui::channel` (uses `core`, `notation` and
nlohmann/json; Winsock on Windows).

## Public headers (`include/affresco/channel/`)

| Header | Offers |
|---|---|
| `Sockets.hpp` | `SocketChannel` (`connect` to a path, or wrap a connected socket; a bounded send queue) and `SocketServer` (listen; `onConnection`; a `PeerCheck`, `peerIsThisUser` by default) |
| `Channels.hpp` | `ProcessChannel` (a child process's stdin and stdout) and `StdioChannel` (this process's) |
| `Session.hpp` | `Session`: the protocol for one peer over a `Channel`; `send`, `author`, `onRelay`; the host's answers it can't give itself (`setUsage`, `setFileChanges`, `setPicks`, `setSource`) |
| `Limits.hpp` | `PeerLimits` (what one peer may send: message size, messages and changes a second) and `TokenBucket` |

## Invariants

- **A peer is who it was connected as.** Everything it sends is authored by the session's `author` (followed by the
  name it gives itself after a `/`), so a peer can't claim to be someone else. Review messages are honoured only for
  authors the document lets review.
- **Untrusted input has limits:** a line longer than `maxMessageBytes` (96 MiB) closes the channel, on every
  transport and system (they share `Lines.hpp`); every message is parsed with `parseUntrusted` (nesting 256, in time
  in proportion to its text); a malformed or refused message gets an `error` or `rejected` answer and never ends the
  session; `render` and `getEvidence` take a scale from 1 to `ScreenImages::maxScale` (2).
- **Evidence comes from the host:** `getEvidence` answers with `ScreenImages::evidence` (pictures, region, behaviour
  lines, scenario results, changed texts); nothing in it comes from the proposal's author.
- **Picks and sources come from the host:** `getPicks` answers what `setPicks` gives (the elements the person pointed
  at and has not sent or removed) and `getSource` what `setSource` gives for its `at` (a text of 1 to 512 bytes,
  checked before the host is asked: `#id`, a JSON Pointer or a definition's address). The session knows nothing of
  windows or nodes; without a callback it answers `rejected` ("this host keeps no picks", "this host can't tell a
  node's source"), and what the callback throws is answered `rejected` with its message. Any peer may ask: they are
  reads and change nothing.
- **A peer whose reads are limited is refused the reads that show the document whole** (`showsWhole`: `diff`,
  `fileChanges`, `exportChanges`, `render`, `getEvidence`, `blame`, `getPicks`, `getSource`), never given a shorter
  answer: a node's definition and its bindings tell what the paths hidden from it hold.
- **Commands are run through the host's `CommandService`, never decided here** (`SessionCommands.cpp`): without one
  (`setCommands(nullptr)`) every command message is refused with "this host runs no commands". The session checks
  each field and passes on only those the service knows; holds `runCommand` and `undoRun` to `runsPerMinute` (120)
  and `arguments` to `maxArgumentBytes` (64 KiB as JSON), and a `runCommand` with `"evidence": "picture"` to the
  rate of pictures too; and refuses `allowRun`, `denyRun` and `revokeRun` from a peer that may not review. A run that
  waits is answered again, with the `id` of the `runCommand` that asked, through a token the session drops when it
  leaves the service; leaving first denies its runs that wait ("the peer went away"), so a yes given later never runs
  a command for a peer that can't hear it. A peer withdraws a run of its own that still waits with `withdrawRun`
  (`run`), denied in its own name, so the app no longer asks about it; another peer's run is refused. There is no
  message that runs as the person.
- **A peer whose reads are limited is told less of commands:** `getCommands` lists only those whose
  `/actions/<name>` it may read; a run's `evidence` is always `none` for it, and `ran` and `undone` carry the count of
  `changes`, never what changed or a picture.
- **The inspector is a reviewer's:** `inspect` turns on `ScreenImages::inspect` only for a peer that may review; it is
  off by default.
- **Rates (`PeerLimits`):** messages of any kind, changes (they rebuild the screen) and pictures (`render` draws it, and
  builds a proposal's and main's again; `getEvidence` draws two) each have a token bucket of their own; pictures use the changes' rate.
- **Only this user can connect.** On POSIX, the socket file is `0600`; on Windows, its access list has one entry, for
  this user. Each connection is checked when it is accepted: a program of another user is refused, closed and
  logged (`SO_PEERCRED`, `getpeereid`, or on Windows the peer's process and its token). (The programs in
  `examples/` also check that the socket folder belongs to this user: `apps/ui/shared/SocketDir.hpp`.)
- **A peer is held to `PeerLimits`** (88 MiB a message, room for a revision of 64 MiB of assets in base64, refused unparsed; 100 messages a second; 120 changes a
  minute, and as many pictures; see the rates above), and one that reads slower than the app writes to it is
  disconnected once 64 MiB wait for it.
- **`repair` is relayed to the host only:** `onRelay` gives it to the screen, which answers the sender (see
  `vcs::ChangeSetRepairs`); it never reaches the other peers as it is.
- **`request` and `reply` aren't interpreted:** they come out of `onRelay`, stamped with `from`, for whoever connects
  peers to each other (`affresco::Screen` passes them to the other peers).
- **Closing a `ProcessChannel` ends the child and everything it started** (a process group on POSIX, a job object on
  Windows), and the child inherits no other pipe.

## Threads and ownership

Each transport has a thread of its own that only reads (or accepts) and posts what arrives to the `Executor`; a
`SocketChannel` also has a writer thread, which writes what `send` queued, so the main thread never waits for a peer.
Everything else runs on the main thread: `onMessage`, `onClosed`, `onConnection`, `send` and the whole `Session`.
A channel being destroyed stops its threads; deliveries still queued for it do nothing.

Each transport owns its socket, pipes or child process, and closes them when it is destroyed; a `SocketServer`
also removes its socket file. A `Session` borrows its `Channel`, its `VersionControl` and its `ScreenImages`: the
owner (`affresco::Screen`) destroys the session before any of them.

## Errors

- Failing to start (connect, listen, start a process, a socket path too long) throws `std::runtime_error` with the
  reason.
- After that, transport problems don't throw: the channel closes (`onClosed`) and the owner decides what to do.
- Protocol problems are answers to the peer: `{"type": "error", "message": ...}` for a malformed message,
  `{"type": "rejected", ...}` for a refused change, with the `id` the peer gave. A refused revision's `error` names
  the operation, the path and a hint from the format (`... no node with id 'logoo' (did you mean '#logo'?)`), so a
  peer can fix it without reading the screen again.
- The session knows nothing of nodes: narrow reads (an outline, one node by `#id`, a search) are made by the peer on
  the document `getDocument` returns, as the MCP server does (`find_nodes`, `get_screen` with `outline`, `at`,
  `depth`). Only what crosses the local socket grows with the document, not what an agent reads.
- The number of peers isn't bounded, and neither is the queue a socket's reader hands lines to the main thread
  through (`SECURITY.md`, known gaps).

## Extension points

- **A new transport:** implement `Channel` (`core`). `Lines.hpp` has the line framing the transports share (a reader
  thread that posts each line, the length limit, and `dropCarriageReturns` for CRLF line breaks).
- **A new protocol message:** see the recipe below. `Session::handle` passes each message to its group:
  `handleChange` (revisions, restore, revert, undo), `handleReview` (accept, reject, preview, mode, revoke: it checks
  that the peer may review, then `decide` carries the decision out) or `handleQuery` (document, catalog, history,
  diff, change sets, render), then `handleBlame`, `handlePickRead` (getPicks, getSource), `handleConvert` and
  `handleCommands` (the command messages).

## Files

```
include/affresco/channel/   Sockets.hpp, Channels.hpp, Session.hpp, Limits.hpp
src/
  transports/               the byte streams: one message per line, both ways
    Lines.hpp               line framing shared by the transports
    Sockets.cpp             SocketChannel and SocketServer, written once over SocketPlatform.hpp
    SocketPlatform.hpp      what differs between POSIX and Winsock: socket calls, socket files, peer checks
    SocketPlatform.cpp      those functions, once for Windows and once for POSIX
    Channels.cpp            ProcessChannel and StdioChannel; the process platform layer (POSIX and Windows)
  session/
    Session.cpp             the live protocol: reading, answering, base64 pictures, relaying
    Convert.cpp             the convert message: text in a notation into its value, and back
    Picks.cpp               getPicks and getSource: what the person pointed at, and where a node is written
    SessionCommands.cpp     the command messages (getCommands, runCommand, undoRun, withdrawRun, allowRun, denyRun, revokeRun)
CMakeLists.txt              the affrescoui_channel target and its sources
```

## Recipes

**Add a protocol message.**
1. Handle it in the right group in `session/Session.cpp`; read its fields with `expect::` so errors name the place.
2. If it changes anything or reaches outside the document, check who may do it (as `handleReview` does for
   reviewers), and ask the maintainer: it touches the security model.
3. Document it in the protocol table of `SCREEN_FORMAT.md`, and in the MCP server (`modules/shared/mcp`) if agents use it.
4. Add unit tests to `tests/unit/channel.cpp` (the `MemoryChannel` in `tests/unit/Helpers.hpp` needs no socket), and
   seeds for the `session` fuzz target (`tests/fuzz/corpus.py`).

**Talk to the app from another program.** Connect to the host's socket (`affrescoui_launcher --socket <folder>`), send
one JSON object per line, and read the answers: `hello` first, then `committed`, `review` and `event` messages as
they happen. `tests/e2e/mcp_harness.py` has a small one in Python, and `affrescoui mcp`
(`modules/shared/mcp`) is a complete one.
