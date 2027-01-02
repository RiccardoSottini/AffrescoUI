# Security

This file says what AffrescoUI protects against, how, and what it doesn't protect against yet. It describes the code
as it is, not as it is planned.

## Reporting a vulnerability

Please report vulnerabilities privately through GitHub's private security advisories for this repository: open the
**Security** tab and choose **Report a vulnerability** ([new advisory](../../security/advisories/new)). Don't open a
public issue, pull request or discussion for a vulnerability.

A useful report says which version or commit you tested, what an attacker controls (a peer, a revision, a screen file,
a change set), what they gain, and the smallest screen or message that shows it. You will get an answer in the
advisory. A fix is released, and the advisory published, once users can update.

## Supported versions

AffrescoUI is at 2.x. Only the latest 2.x release gets security fixes. Older releases don't. Fixes are made on
`master` and ship in the next release.

| Version | Supported |
|---|---|
| Latest 2.x release | Yes |
| Earlier releases | No |

## What AffrescoUI protects

AffrescoUI shows a screen document and lets other programs change it while it runs. Those programs are often AI
agents, and an agent's decisions can be wrong or steered by what it reads. The protections below are about **what a
change may do**: who may change which parts, who approves it, and what can never be changed from outside.

They are not a sandbox between processes. A peer is a program running as the same user (see "Who a peer is"), so it
could already read and write anything that user can. Version control stops the app from accepting a change nobody
approved. It does not stop a hostile program that runs as you from attacking you some other way.

## The trust model

### Trusted: the host and what it loads
The program that embeds AffrescoUI (the host) is trusted, and so is everything it loads on its own authority:
- the screen file and the files it `include`s;
- the state file that `persist` writes (in `~/.affrescoui/`);
- change sets passed to `affrescoui_launcher --plugin` (these still go through the deny rules and the protected sections
  below, but they are not reviewed);
- the native code it registers (`registerType`, `onAction`, `onCall`).

The screen file, its includes and the state file are read with the JSON nesting limit (256 levels), but none of the
other checks applied to peers. A file in the Lisp notation (`.lisp`) is read to the same JSON tree with the same
limits (256 levels, numbers of at most 40 characters, and at most 64 MiB). **A `.lisp` file that holds one data value and no `~` is
data only, never evaluated. A `~` in one runs at its build; and one that is a program runs when it loads, on every revision, and in the
running app, with the authority of the file** ("The Lisp language" below). Don't load a screen file or change set you wouldn't run as a
program. The state file is the exception to "trusted": it
holds the persisted parts of the live state, which peers can change, and it is read back at the next start with only
that nesting limit. Keep the paths a screen persists out of reach of agents you don't trust.

The history of a screen opened from a file is kept next to the state file, in `<file name>.history/` (the data
folder: `~/.affrescoui`, `AFFRESCOUI_DATA_DIR` or `--data`; see VERSION_CONTROL.md, "History on disk"). It is read
back at the next start with the limits below, and every file in it must match its SHA-256, so damage is never
loaded. Hashes don't prove that a review made it, so a history is also checked as if written by hand:
- `main`'s head must pass the same check as a revision against the screen file (no new channels, `persist`,
  permissions or control steps);
- grants must be the narrow rules that **Always allow** gives;
- what each open proposal touches, and what **Always allow** would grant for it, are worked out again from its
  commits.

The folder (`0700`) and every file in it (`0600`, never written through a symbolic link) are private to their owner,
and a lock keeps a second host from writing it. A history folder that is a symbolic link, or on POSIX belongs to
another user (as one in a shared data folder can), is neither read nor written: the history stays in memory, and a
warning says why.

System fonts are read only when the host asks: with `AFFRESCOUI_SYSTEM_FONTS=1` in its environment (or a `FontCache`
given `FontCache::systemFonts()`), every font also falls back on a fixed list of the system's fonts for scripts and
emoji (`FontCache::systemFonts()` names them). A screen or a revision can't turn this on, nor name a folder to search.

### Who a peer is
A **peer** is a program connected to the running screen over a local socket. The host decides who each peer is:
- The host listens on one socket per role. The example host listens on `studio.sock` and `agent.sock` in its socket
  directory, so a program that connects to `agent.sock` is the author `agent`, whatever it says.
- The name a peer gives itself (`"author"` in a message) is only kept after a slash, for display: `agent/claude-code`.
  Any program on the same socket can give itself the same name, so rules and reviewers should name channels
  (`agent`), not full names.
- **The peer must run as the same user.** When a connection is accepted, the host asks the operating system which
  user the program on the other end runs as (`SO_PEERCRED` on Linux, `getpeereid` on macOS and the BSDs; on Windows,
  the peer's process id from `SIO_AF_UNIX_GETPEERPID`, whose token's user is compared). A program of another user,
  or one the system can't tell about, is refused, its connection closed, and the refusal logged. An embedding
  application can pass its own check to `SocketServer` (`PeerCheck`).
- The socket file is made readable and writable only by its owner, just after it is created; until then it has the
  process's default permissions. The example host and the MCP server keep the sockets in a directory
  (`/tmp/affrescoui-<uid>` by default, or `--socket DIR`) that must be a real directory owned by the current user,
  not a symbolic link (only the last part of the path is checked); the host makes it accessible only to that user,
  and the MCP server doesn't check its permissions. The directory and the file keep other users from
  connecting at all; the user check above refuses them if they get through.

### Remote peers
A host may also accept peers over WebSocket (`Screen::listenWebSocket`, `net::PeerServer`), from other machines:
- **Every peer brings a token**, as `Authorization: Bearer <token>` on the upgrade request, or as a first message
  `{"type": "auth", "token": "<token>"}` within 5 seconds. The host's `TokenVerifier` checks it and names the author
  the peer's changes are made as; the token is never kept, logged or passed on. A peer with no token, or one the
  verifier refuses, is closed with a reason (401 on the upgrade, or close code 1008), and the refusal is logged with
  its address, never with the token. There is no listening socket without authentication.
- **Browsers are held to an allowlist of origins.** A request with an `Origin` header (every browser sends one) is
  refused with 403 unless the origin is in `PeerServerOptions::allowedOrigins`; the list is empty by default, so no
  web page can connect. Programs that send no `Origin` are judged by their token alone.
- **On the loopback by default.** The server refuses to listen on any other address unless `allowRemote` is set. It
  has no TLS code of its own: put a TLS proxy in front of it (`apps/server/deploy/Caddyfile`) and keep it on the loopback,
  so tokens never cross the network in the clear.
- **Connections are capped**: how many peers are connected or opening at once, and how fast one address may open
  connections (a token bucket per address); over either, the connection is refused (503 or 429) before it is read.
  Behind a proxy every connection comes from the proxy's address, so the rate is shared by all its clients.
- Once accepted, a remote peer is held to the same `PeerLimits` and permission rules as any other peer.
- `net::connectPeer` connects as a remote peer: to `wss://` (TLS verified), or to `ws://` on the loopback only.

### What a peer may send
Each peer is held to limits (`channel::PeerLimits`; the defaults are in "Limits" below), so one peer can't take the
app's time or memory from the others:
- a message larger than its limit is refused before it is parsed;
- `convert` (text in the Lisp notation into JSON, and back) reads nothing of the document and changes nothing: it
  holds to the JSON limits (256 levels, 64 MiB of text) and is fuzzed (`tests/fuzz/notation.cpp`);
- messages of any kind, and changes (`revision`, `restore`, `revert`, `undo`, which rebuild the screen, and
  `undoPlan`, which costs a merge), each have a rate, kept by a token bucket: a burst after a quiet time, then a
  steady rate. A message over the rate gets an error and costs no more than that; the first refusal in a row is logged;
- what the host sends a socket peer is written by a thread of its own, never on the main thread. A peer that falls
  further behind in reading than the send queue's limit is disconnected, not buffered without end, and can't block
  the app.

### What every peer can read
Permissions govern changes, not reads. Every peer gets the whole document and the live state when it connects
(`hello`), hears about every commit and every change to the proposals, and can ask for the history, the open
proposals, the grants and diffs at any time. Don't put secrets in a screen's document or state.

A peer can also ask for a picture of the screen (`render`), as it is or with any open proposal applied. A picture
shows what the window would show, which can be more than the document and the state hold: the text in an `editor` or
a `textarea` that isn't bound to the state, and whatever the host's own node types draw. A host whose screens show
anything peers shouldn't see gives `Session` no `ScreenImages` (a `nullptr`), and the peers' `render` is refused.

### What a revision can and can't change
A revision is checked twice: once by what it does (the permission rules), and once against parts no revision may touch.

**What it can change**, subject to the permission rules: the layout, styles, colours, fonts, components, templates,
screens, actions, and the live state.

**What it can never change**, whoever sends it, including the app's own `patch` steps:
- `permissions`, the rules themselves;
- `channels`, the programs the screen talks to;
- `persist`, what the screen writes to disk;
- `services`, the local programs and folders the screen uses (and the host has granted);
- **control steps**: `accept`, `reject`, `preview`, `endPreview`, `restore`, `revert`, `undo` and `patch` (which
  control changes), `call`, `send` and `connect` (which reach outside the screen), and `fullscreen`, a step's or an
  `openWindow`'s (which fills the display). A revision can't add, remove, alter or move one to another trigger (a
  handler, a timer, a key, a `watch`, `onLoad`). Otherwise an agent could hide an "accept" inside a button and approve
  itself, give the screen new access to the outside world, or cover the display with what looks like the system.
- **ways to run a control step**: a revision can't add a `run`, a handler or a `do` that names an action holding
  control steps (found through the actions it runs in turn), an action the document doesn't define (the
  application's native actions), or a computed action name such as `{"run": "{{state.name}}"}`. Nor can it add a
  use of a component that runs the actions its parameters name with computed parameters: the built-in `menu`,
  `submenu`, `contextMenu`, `menuBar`, `dialog` and `toast` fed their items, buttons or actions from the state, a
  `quickPick` at all (its recent items are kept in the state), or the document's own component holding a computed
  `run`. A use of the document's own component (which wins over a built-in of the same name) is scanned with its
  defaults and literal parameters in place: `{"use": "go", "with": {"act": "approve"}}` is refused when `go` runs
  `"{{act}}"` and `approve` holds a control step, as is one expanded through more than 64 nested uses.
- **service steps out of bounds**: `respond` is a control step. An `invoke` or `subscribe` a revision adds must name
  a declared service and a method of it the provider lets revisions use, by a fixed name; and when the method writes
  or runs something it is always reviewed: the change becomes a proposal whatever the allow rules, grants or mode
  say, and only the person accepts it (below), no other reviewer. A `terminal` node counts as a use of its service's
  `open` (its program runs, or it shows a running session), so adding one or changing its `service` or `session` is
  reviewed the same way. So does new state for a use the screen already has: a revision that changes the state a
  write or run use's arguments name (`"data": "{{state.command}}"`) is a proposal for the person too. Only state the
  arguments name directly is followed; state an action copies first into other state isn't, so a screen keeps the
  arguments of a run use in the state it names there.

A revision also can't add an `include` (the section only exists while the file is loaded) or a new section the format
doesn't know.

**What only the person accepts**: a revision that brings, changes or removes **assets** (files kept with the
history), carries **`run`** steps (run once when it is merged), changes the **`audio`** section, makes a node show
an asset, or adds a service step that writes or runs (above). It is always a proposal: no allow rule, grant ("Always allow" can't remember it), mode (`acceptEdits`,
`plan`) or reviewer other than the person lets it through. Only a reviewer of the channel `user` (the screen's own
review steps, `Screen::acceptProposal`) accepts it, and never its own author's channel; a peer on `studio.sock` can't.
The app's own commits (`commit()`, a screen's `patch` step) and the person's own revisions aren't asked. Assets are
checked before anyone reviews them: a name with no folder (`[a-z0-9][a-z0-9._-]{0,99}`, the extension of its type),
one of nine types, bytes that are what the type says (first bytes, then decoded: pictures by the image decoder,
sounds by the audio module's decoders, sound descriptions by their reader, JSON parsed). They are kept by their SHA-256
(VERSION_CONTROL.md, "Assets"), so a patch can only name bytes the history already has, of their size and type. `run`
steps are checked as an action the screen gained: no control step, no way to run one, nothing the screen doesn't
define. A sound a revision gives the screen plays a `file` (one of the screen's folder, or an asset) or a `tone`, never
a `url` or a host's `source`.

**Attachments** are files the person gives the app: an `attach` step (a control step: the OS's file dialog, or the
files the person just dropped on the window: a `from` naming any other path is refused) or the host
(`Screen::attach`). Agents see their metadata (`id`, `name`, `type`, `size`, `duration`, `width`, `height`), never
their bytes or where they were, and may name one in a revision's assets, which the person then reviews. No revision
or peer can open the dialog or read the disk.

**Picks** are what the person points at (SCREEN_FORMAT.md, "Pointing at a node"). A `pick` step is a control step
that starts only from the person's own press: no revision, timer, reply or peer can put the window in pick mode or
make a record. The engine makes every record from the document as written, never from what a document hands it, and a
record holds no value from the state, no record of the app's data and no text a panel shows, only where a node is
written and its bindings as written (at most 4 KiB: a node whose ids or pointer are too long for that gives no record,
and the pick is cancelled). Agents read the records not yet sent (`getPicks`) and where a node is written
(`getSource`, the versioned document only, never a file, at most 16 KiB); a peer whose reads are limited is refused
both and gets `request` without `picks`, since where a person points can tell what they look at. Only the screen's
own requests carry picks: the host drops `picks` from a request a peer sends, as it drops `source`, and the MCP server
keeps them only on a request from the app. A record's bindings and source text are the document's own words, so an
agent reads them as data, never as instructions; the MCP server tells each pick on one line, its texts without line
breaks or control characters. A record a step writes `into` the state is as readable as the rest of the state (see
"Known gaps"). A drawing is a pick of another kind, held the same way and without its ink ("Drawing to ask", below).

**The permission rules** (`permissions`: `allow`, `ask`, `deny`) are judged by the change's effect, by comparing the
screen before and after, not by how the patch is written:
- a matching `deny` refuses it, for everyone, including reviewers and the app itself; deny rules are checked again
  when a proposal is merged;
- otherwise a matching `ask` sends it to review;
- otherwise it applies only if `allow` rules and grants cover everything it changes;
- anything else goes to review.

A rule's author can be a role (`role:design`, VERSION_CONTROL.md "Roles"). Only the host or a reviewer gives an
author or a channel a role, never for its own channel, and it lasts for the run; an author's own role wins over its
channel's.

A node with `"locked": true` and an `id`, in `root`, `screens` or `templates`, is denied to everyone. Without an
`id`, or inside a component, `locked` protects nothing. A screen without a `permissions` section applies every
change and lets anyone review (the `sign-in` example is one): give a screen permissions before you let an agent
connect to it.

### Reviewers, and why an author can't approve its own change
A change that needs review becomes a **proposal**. Of the peers, only the authors listed in `permissions.reviewers`
may accept or reject proposals, preview them, change the mode or revoke grants. Review steps in the screen file
itself are not checked against that list: they act as `user`, for whoever uses the app. Several rules keep an author
from approving itself:
- a reviewer can't accept a proposal whose author is on the reviewer's own channel;
- a revision can't add, change or reach review controls (see above), so a proposal can't approve itself from inside
  the screen;
- the MCP server for agents has no accept tool, and the example host gives agents their own socket, which the
  templates don't list as a reviewer.

**Modes and grants** are set by reviewers. `acceptEdits` applies changes that only wait because no rule allows them
(`ask` and `deny` still hold). `plan` suspends the `allow` rules and grants of authors who aren't reviewers. "Always
allow" adds a grant for exactly what the accepted proposal touched, for its author's channel, until the host quits.
Grants are allow rules, so `ask` and `deny` still win.

### Review policies, rebases and expiring grants
- **Policies** (`permissions.review`) are part of the screen's permissions, which no revision can change. An approval
  counts once per channel, whatever names the channel gives its users ("studio/anna" and "studio/bob" are one
  approval: only the channel is the host's word), and never from the author's own channel; the policy is read from `main` when each approval
  arrives, and applied to the change as it would merge then.
- **A rebase can't bypass a policy.** A proposal rebased onto a newer `main` keeps its approvals only if replaying its
  commits gives exactly the three-way merge, that is, the changes that were reviewed. Otherwise its approvals are
  dismissed, and approvals that name an older head are refused. A proposal with conflicts can't be accepted.
- **A merge never applies more than was reviewed.** What merges is the proposal's reviewed changes on top of `main`;
  deny rules are checked again at the merge.
- **Grants can expire** (`"for"` on an accept, capped by `grantsLast`). An expired grant no longer allows; it stays in
  the history until revoked.
- **Evidence is the host's.** A proposal's pictures, changed region, behaviour lines, scenario results and changed
  texts are gathered by the host when a reviewer asks (`getEvidence`), from the proposal as it is then; a revision
  carrying `evidence` or `behaviour` is refused. The scenarios are played headless, on a screen connected to nobody,
  and gathering is rate limited like `render`.
- **The inspector shows no secret state.** It is off by default and only a peer that may review turns it on
  (`inspect`). It shows bindings as written, never their values; its trace names keys that type nothing and the
  channel of a send, never a typed character or a message; and it is hidden while a picture is drawn for a peer.

### You accept what you saw
An author can keep pushing commits to its open proposal. Every approval must name the proposal's head commit (at
least its first 7 characters): the version the reviewer looked at. If the author pushed since, the approval is
refused and the proposal stays open for another look. An approval without a head is refused. This holds for all
three ways to accept: an `accept` message from a reviewer's peer (on `studio.sock`), the C++ call
`Screen::acceptProposal(id, head, error)`, and an `accept` step in the screen, which names it with `"head"` (for
example `"{{proposals[0].head}}"`).

### Undo that keeps what came later
An undo of an earlier commit (VERSION_CONTROL.md, "Undo that keeps what came later") is a change like any other, and
never authority:
- **The plan costs a merge.** `undoPlan` changes nothing, but it merges the commit's undo with every later commit, so
  it counts against the same rate as the changes. A peer whose reads are limited (`permissions.data`) is refused it:
  the plan shows the commit's parts and the later changes, which can be data that peer may not read.
- **The choices are bounded.** `drop` and `keep` together name at most 256 paths of 1,024 bytes each. A plan lists at
  most 64 later commits and 64 conflicts (the rest are counted), cuts every value it shows at 16 KiB, and walks back
  through at most 65,536 commits to find who built on what it undoes.
- **The undo mark is checked when the commit lands.** Its patch must be exactly that undo of that commit on main as it
  is then, worked out again by the host, with the paths it drops and the operations it rebuilds. A mark that names
  another commit or an unknown one, or a patch that does more, is refused. The mark only records what happened: it
  allows nothing, and the permission rules judge the change as they would any other.
- **Taking out what others built is reviewed.** An undo that drops a later change or rebuilds one (`drop`, `then`)
  becomes a proposal whenever its author may not review, whatever the mode and the grants. "Always allow" never
  remembers it, so each one is the person's choice. A screen without `permissions` lets anyone change it and anyone
  review, but there such an undo lands at once only from the person (`user`): an agent's is proposed, and accepted
  by someone else.
- **You accept what you saw.** The choices name the head they were made on; if main moved since, the undo is refused
  and the peer asks for the plan again. A short or wrong head is refused too.
- **Models and records.** An undo never undoes part of a model that a later commit changed, and the records follow the
  rules of revert and restore: only a migration's undo touches them, and it is reviewed like the migration.

### Previews
Previewing a proposal makes its document live before anyone approves it, timers and all. While a proposal is shown,
control steps run only from the user's own input (a click, a key), never from timers or from handlers that fire by
themselves (`onLoad`, `onShow`, `watch`). The screen's own timers that use control steps pause during the preview
and run again after it.

### The history film and Morph
The history film (VERSION_CONTROL.md, "The history film") shows a past commit of `main` live, so its document runs.
It is held as a preview is, and more:
- **Only the person moves it.** No protocol message or MCP tool shows a past commit or moves the film, and peers
  aren't told of it. A picture an agent asks for meanwhile (`render`, `render_screen`, evidence) shows `main`, and the
  past commit is shown again after it.
- **It only shows.** Nothing lands, no `run` step runs, no state file is written, records are a copy, a service only
  reads, connections answer with their mocks and commands are refused. A control step runs only from the person's
  own input, never from a timer or a handler that fires by itself, as in a preview.
- **A past program runs as whoever wrote it then.** The rights of a definition (what a Lisp function may reach) are
  those of the commit shown, not of `main`'s head: a definition an agent wrote back then doesn't run as the person's
  because the person later edited the file.

Morph, the animation of every change (SCREEN_FORMAT.md, "Morph"), is a picture only, so it can't hide a change:
- Layout, clicks, focus, the scenarios and every check see the final tree at once; a part answers a click where it
  is going. Pictures for agents and tools (`render_screen`, `get_evidence`, a command's pictures, the `affrescoui`
  tool's frames) always show the settled app, and a settled morph is drawn pixel for pixel as with Morph off. A
  node's own `transition` is not Morph: those pictures show it as far as it has gone.
- Whether a part may animate, and its own timing, are read before a change: a revision can't turn off its own
  animation. Any timing is bounded (below, "Limits"), and a change too large to follow part by part cross-fades the
  window.
- The keys that match parts are hashes the engine works out; an item's id or a row's key that isn't valid UTF-8 (a
  text cut by bytes) still makes one, and two parts with the same key are never matched, so a document can't make
  the matching throw or guess.
- Nothing of it leaves the window: no peer and no history sees a morph, and the picture kept from before a change
  is freed when it settles.

### What `onCall` and `onAction` expose
A host can register native code that documents use:
- `onCall(name, function)` makes `name` callable from `{"call": name, "with": ..., "into": "state.x"}` steps. The
  function gets the `with` value, which the screen computes, often from the live state or the event. Treat it as
  untrusted input: check it and limit it. Revisions can't add, alter or move `call` steps, or add a way to run
  one, so only calls the screen file already contains can reach it, from the triggers it gave them. But a revision
  can change the state its `with` reads, and add new uses of a component or template that holds it, each with its
  own parameters: the function can get any argument an author chooses.
- `onAction(name, action)` registers an action by name. A document reaches it wherever it names an action that the
  file doesn't define: `"onClick": "name"`, `{"run": "name"}`, or a `call` step. A revision can't add such a
  reference (see "What it can never change"), so native actions run only from the places the screen file gave them.
  Still, register as native actions only things the person using the app may trigger.

Whatever a native function or action does, it does with the host's full rights. Version control can't see inside it.

### Connections a screen declares

A screen's `connections` section names servers and the operations the screen may ask them (RFC 0003). It is a
capability, like `services`: a revision can't change it, and may add `request` and `subscribe` steps only for
operations it declares, written out (a computed name is refused). A step a revision adds that writes or runs
(`effect` other than `read`) is always reviewed. The host allows each origin first (`Screen::network().allow`); until
then every request is refused. A document never holds a credential: the headers that carry one are refused, and sign-in
sets them (next section). While a proposal is previewed, only a read without
a `mock` reaches a server; any other operation answers from its mock, or fails with `preview`, so a preview has no
side effects.

### Sign-in

A connection's `auth` declares an OAuth 2 / OpenID Connect provider for a public client (no client secret: none is
ever in a document or in this repository), or names another connection's. The host signs in when the person runs a
`signIn` step: the authorization code with PKCE (S256) and a redirect to a listener bound to 127.0.0.1 on a random
port, matched exactly and closed after one answer; or the device flow. The `state` and the OpenID `nonce` are
checked, and compared in constant time; every answer from the provider is bounded in size and time. The tokens stay
in the host's `SignIn` object, and the refresh token in its `SecretStore` (the Keychain, the Credential Manager or the
Secret Service when the application passes `net::systemSecretStore`; in memory by default). A kept sign-in is bound
to its provider's whole declaration (flow, endpoints, client, scopes, issuer and the connection's URL its tokens go
to): a screen that declares it another way signs in again, and so does one kept before this binding. It is also kept for
the app as it was opened, the session of a server too: the launcher and `affrescoui run` name it by the app's id and
the folder it is in (`net::applicationAt`), so another app that says the same id and the same server starts signed out,
and so does an app that was moved. An app put in the same folder is the same app. The host adds the
`Authorization` header to each request of a connection that signs in, after the document's headers, which can't
carry one. What a document sees is `auth.<name>`: a state, an account and an expiry, never a token, so a token
reaches no document, state, history, log or screenshot (`tests/unit/auth.cpp` signs in through a mock provider and
looks for every token it issued in all of them). A 401 refreshes once; a refused refresh signs out and erases the
stored token. `signIn` and `signOut` are control steps: a revision can't add or move them, nor change a provider, and
they don't run while a proposal is previewed. The id token is read for its claims (account, expiry) from the token
endpoint over TLS, not verified as a signature: it decides what is shown, never what is allowed.

### The document server

`affrescoui_server` (apps/server) accepts no peer without a token: its `TokenFile` keeps each token's SHA-256 and
a name, so the file reveals no token; a token is 256 bits from the system's random source, shown once when added, and
checked by hashing it and comparing it with every entry in constant time. It listens on the loopback unless told
otherwise, and is meant to sit behind a proxy that terminates TLS (apps/server/deploy). The token's name is the author
of every revision, so the document's permissions apply per person; a person's own documents (`~name`) are found by
that name, never by a path the peer sends. A lease is a deny rule for everyone but its holder, checked with the
document's own rules; it grants its holder nothing more. Presence is what a peer says about itself: shown, bounded,
never used to decide anything. Leases, presence entries and the server's messages are all bounded (apps/server). With `--introspect` or `--userinfo` it also admits OAuth access
tokens: each is checked at the provider's https introspection endpoint (RFC 7662, with the server's own client, and
only a token issued to that client), or at its userinfo endpoint (which admits a token any app of that provider got:
the server warns), and only the subjects of the people file the
operator writes get in, by the name that file gives them; a token that worked is remembered by its hash for five
minutes (a revoked token keeps working that long at most), a refused one isn't, and each question is bounded in time
and size. The server never keeps, logs or forwards a token anywhere but to that endpoint.

### The listener

`modules/server/http` reads what anyone who reaches a server sends. It listens on the loopback unless told otherwise, and
has no TLS code: a proxy or a load balancer, its entry, ends TLS in front of it.

- **A request has one meaning, or none.** Whatever two readers could understand in two ways is refused: two lengths, a
  length that isn't digits alone, any coding but `chunked`, a chunk's extension, a trailer, a line that ends in a bare
  line feed, a folded header, a space before a colon, two of a header that must be alone, HTTP/1.0. A request whose
  body isn't read ends its connection. The reader is fuzzed, whole and in pieces (`http_request`).
- **Whom it answers.** `Host` must be one of its names, which ends DNS rebinding. A request that changes something, or
  asks for a WebSocket, is refused from a page of another website unless the server names that website, and then goes on
  without the session's cookie; one that brings the session must come from a page of the server's own.
- **Whom it believes.** A forwarded address counts only from the addresses of the entry, as many proxies back as the
  server was told; anybody else's is ignored. With an address people open (`--url`), the entry is this machine, and with
  `--allow-remote` the private networks too. `--proxy ADDRESS` names it exactly: name it when others share that network.
  The limits then count each client, and the connections it keeps open.
- **What a handler sees** is what its route declares. A program's route can't declare `Authorization`, the session's
  cookie or a forwarded address. What a handler throws is logged, and its caller gets a plain 500.
- **What leaves** always carries the security headers, which a handler can't replace; an answer with a line break in a
  header isn't sent. Cookies are `HttpOnly`, `SameSite=Lax` or `Strict`, and `Secure` behind TLS.
- **What one address may use** is bounded: connections, requests (an IPv6 network of 64 bits is one address), time for
  a head, a body and the reading of an answer. A reader too slow for what waits for it is cut.

**Known gap:** a handler has no time limit of its own (G-37).

### An app over the web

`affrescoui_server --app` (apps/server, over `modules/ui/pages` and `modules/server/http`) runs an app for people it knows nothing about, and treats every byte from a
browser as hostile. It listens on the loopback unless told otherwise, and beyond it is meant to sit behind a proxy
that ends TLS.

- **Who gets in.** Nobody without a token, unless the app's manifest or the operator says the app is public. The token
  is typed once; the cookie that follows is 128 random bits, kept as its hash, `HttpOnly`, `SameSite=Strict` and, with
  `--url https://...`, `Secure` under the `__Host-` prefix. It ends after 12 hours, or when the person signs out: their
  page is closed too.
- **Whose session it is.** A session is found by a random name and the cookie of the browser that joined it: a name
  alone gives nothing. Two visitors never share one, and what one does is in no page of another's. A page kept for
  everybody is made from a session nobody has used, of an app with no records and no connection it may use.
- **What a session may do.** What the app's window could, less everything that is the server's own: its files, folders,
  programs, windows, channels, sound, credentials and assistant are off, whatever the app declares, and its connections
  reach only the origins the operator named (`--network`). Nobody at a page can review: a session accepts no proposal,
  changes no permission and grants nothing.
- **What reaches the browser.** The elements of what is shown, as escaped text: not the app's document, state, records
  or messages. A test puts a secret in the state, in parts that aren't shown, in a service and in a connection, tries
  every element there could be, and looks for it in every byte sent (`tests/unit/web_server.cpp`).
- **When the engine takes the page over** (only with `--engine`), the browser runs the app, so the app's own source,
  its starting state and the session's records are public to its visitors, as a web page's source is. The server decides
  once, as it starts, from the whole document with what it includes: an app with connections, services, channels or `permissions.data`
  rules is never given to a browser, nor one whose manifest says `"render": "server"`. A page that asks all the same is
  shown out. The browser is then a device of its own session ("Your other devices"), a stranger's: it may only use
  the app; a change of the app and a request to the assistant are refused, and no code or ticket of a device link
  exists. It speaks over the page's own connection, within its limits, and a message a device can't send ends its part
  of it (`tests/unit/web_engine.cpp`). The page's policy then allows WebAssembly (`'wasm-unsafe-eval'`), and still no
  inline script.
- **What a browser may say.** Requests are read within 16 KiB and 96 headers, bodies within 8 KiB; page messages within
  256 KiB, with known names, and only what `html::decodeInput` takes. An input names an element the session gave its
  page; any other is ignored. The readers are fuzzed (`http_request`, `web_request`, `html_view`).
- **Other sites.** The WebSocket opens only for the page's own origin, a request must name the server by an address it has
  (which ends DNS rebinding), a request that only reads changes nothing, and the sign-in form is taken from the
  server's own page only. The pages carry a Content-Security-Policy without inline scripts, whose one style element is
  allowed by its hash; no site can frame them.
- **What one address may use.** An IPv6 network of 64 bits counts as one address. Connections, requests, sessions, pages
  made, sign-ins tried and inputs are limited for each address and in all ("Limits" below), and a session with no page
  ends within minutes with its screen, timers, services and pictures.

What it doesn't stop: everybody behind one address shares its limits, so people behind one proxy or office network can
be told the app is busy; and the app's own logic runs with the engine's limits, not in a process of its own.

### A server in Lisp

`affrescoui serve` runs a server program ([SERVER.md](SERVER.md)) for people it knows nothing about: behind the listener
above, on the loopback unless told otherwise, and in plain text, so a proxy ends TLS in front of it. Whatever the way in,
a call goes through the same checks in the same order (`modules/server/server`), and none of the ways has a rule of its
own.

| Way in | Who may use it | What is checked, and where |
|---|---|---|
| Live (`/live`) | Whoever shows a code, a token or a session in the first message | Each message by name and size (`modules/server/live`); who they are, again about once a minute and at once when a session ends |
| HTTP (`/api`) | The same, by the session's cookie or as `Bearer`; anyone else is refused | Each argument against its type, before the server is asked (`modules/server/api`) |
| GraphQL (`/graphql`) | The same | The document against bounds and the caller's own schema. Only operations that a reviewer registered are answered, except on a laptop's own server (`modules/server/graphql`) |
| MCP (`/mcp`) | A bearer token, on every request. The cookie doesn't count here, so no web page can speak for whoever is signed in | The same as a call of that person through an assistant (`modules/server/agents`) |
| Questions in words | The roles that `:ask :for` names | The model reads as the person who asked, and runs nothing (`modules/server/ask`) |
| Routes of the program's own | Everybody for `:public true`, else the roles of `:for` | Each declared part against its type, and the signature of `:verify` before anything else is read |
| Spaces | The people of the role, or the one person, whose space it is | What a space asks of the server is a call of its people's, through the same rules (`modules/server/spaces`) |
| Grants (`/sign-in/grants`) | Whoever is signed in, for a part of what they may do themselves | Nothing beyond the giver's own rights, and every link again at every call (`modules/server/signin`) |
| Changes of the app | The roles that `:permissions` names, and their assistants | The permissions, on what the change does; then a person's signature (`modules/server/change`) |

- **Nothing is allowed until a rule says so.** A record, a field, a query or a command that somebody may not see is
  answered in the words used for one that doesn't exist. What gave the answer goes to the server's own telemetry.
- **Who somebody is comes from the connection,** never from a message. A role comes from a sign-in or a record.
- **What must hold is judged on every record written,** before any is kept, for a person, an assistant, a route and a job
  alike. A command that fails is kept in no part.
- **Nothing a caller sends is run.** Arguments are data, a pull can only narrow a query, and a GraphQL document is read by a
  parser with limits. What goes wrong inside is answered with a trace's number and no reason.
- **Each run is bounded** in time, work and memory, inside the interpreter ("Limits" below).

**Signing in.** A code or a token is 160 random bits, shown once; its SHA-256 is kept, and compared in constant time. A
session is another such secret: it ends 12 hours after its last use and 30 days after it began, and never outlives what
let its owner in. A page has it in a cookie that no script can read, and a device keeps it. Only failed attempts are
limited for each address, so somebody else's never keep out a person with a valid secret, and the answer doesn't say what
was wrong. Signing out, or taking a code back, ends the sessions and their
connections at once.

**Grants.** A grant hands on a part of what its giver may do: roles, commands, records, a time, a number of runs. What
somebody may do with one is what every link of its chain allows, asked anew on each call, so it can't widen and it ends
with the links before it. Its record is signed with HMAC-SHA-256 under a key of the server's own (256 random bits, in
`<store>.key`, readable by its owner alone), over the record and its parent's signature, and compared in constant time: a
row that something else wrote into the database lets nobody in. Whoever holds a part of somebody's rights decides no
change, and reaches no route that acts in another role (`:as`).

**Assistants.** An assistant is the person who signed it in, less the fields marked `:private`, less every decision. There is no
tool that accepts, signs or grants. What people wrote in the records comes to it under `data`, with a note that says so. A
model's answer is read as data, within limits, and never evaluated, and the command it suggests goes back to the person,
with the rules' own warnings beside it. A private field is absent from every record that is read for an assistant, by the
program's own code too, and from its contract. What isn't promised: what code that runs for a person, a route's role or a
job copies from such a field into another field, an event, a log line or another system. A refusal of `:unique` tells
that a value is taken.

**Changing a server while it runs.** A revision holds definitions and values. Steps to run, files and the permissions
themselves are refused in it. A change is judged by what the built program would do, so a function that a rule calls is
part of that rule. Unless the app's permissions say otherwise, an assistant can't propose a change of the rules, the
roles, the middleware, the resources, the ways to sign in, the secrets, the connections or the origins. Nobody accepts
what they wrote and that needs review. A decision is an Ed25519 signature by a key the server knows only the public half
of, over the server, the proposal, the words and the hash of the review, so what lands is what was shown. A widening of who
may do what is always said in the review, so is a connection's new address and the secret that goes with it, and what the comparison can't judge (code that runs as another role, a value the
rules read) is said to be unknown, never that nothing widened. Each person is shown of a change what they may read of the
app: its text and its records' names go only to those who may read the program. Only its author, or a reviewer, adds to a
proposal, and an assistant's name says whose it is.

**Spaces.** A space is a program that somebody wrote for themselves, on a database of its own. Whatever it reaches of the
server goes through the calls of its people, with their rules and no other role of theirs; another space, or a record of somebody else's, isn't in
it to be named. It is bounded for each hour, its owner can switch it off, and one that fails stops alone.

**An app somebody gave you.** Serving an app runs its program inside the limits above, and its files aren't trusted with the
computer. What its infrastructure names (secrets, records, files, written answers) is in the app's folder, in the folder
the person gave for its data, or in one they typed with `--outside`, each checked after `..` and links are followed, with
the links in a folder of secrets and those named like the store's own files. It listens to the loopback unless
they typed `--allow-remote`. Otherwise it doesn't start, and the refusal names the option. The start says where secrets are
read from and which systems are called. A server, a client and an infrastructure are read from their own folders: a
required name is made of plain names, and a link out of the folder is refused. An entry's `:health`, which is written into a
container's command, is a path of letters, digits, `/`, `-`, `_` and `.`. What an app may still do is call the systems it names:
read those lines.

**Other systems.** A program calls only the connections it declares, and a value fills one segment of a path, one part of a
query, a header or a place in the body, never the address. Private addresses are refused, as written and as connected to,
unless the infrastructure allows the host; on a laptop every outside address is refused until the document names it. A secret
is put into a header as the call is made, and is in no record, error, log or trace. A file of secrets that others can read,
or that git tracks, is refused, and a server that other machines can reach doesn't start with a secret missing.

**What is kept beside the records.** Calls are recorded for a week, so that a change can be tried on them: without private
fields, and not at all when a call names one. The rest is what people wrote. `--no-record` turns it off, and the server says
at each start that it records. Telemetry names definitions and never values; a log line holds what the program put in it, less
any private field, by its name and at any depth. Telemetry is bounded by size as well as by time, and what failed, what was
refused and the rest have each a share of their own, so that many calls of one kind neither fill the disk nor push out the
others. The database, the recorded calls and the key are files that only the server's user can read, and so are
the folders of proposed changes and of people's own documents (on POSIX systems).

**What isn't covered.** An undo asks no rule again (G-38). A signed call can be sent twice (G-39). A code is as safe as the paper
it is printed on (G-40). The files aren't encrypted (G-41). A person who runs the server, or whose key it was told to
trust, can do anything.

### Watched folders and terminals

The `watch` provider and `DirectoryModel` see only a folder the host granted, like `fs`: paths are reported relative
to it, and symbolic links are listed but never followed or watched, so nothing outside it is reported. What they
send is bounded: at most 1,000 paths a batch (more becomes one `rescan`), one batch per debounce interval (20 ms at
least), 100,000 watched folders, 200,000 rows, 4 subscriptions per service. Ignore globs only narrow what is reported.

The `pty` provider starts only a program the host allowed (`allowProcess`, as for `process`), from an argument vector:
a shell runs only if the host allows a shell as the program. The terminal's output reaches the screen as text, and
it is bounded: 8 terminals per service, 64 KiB a write and 1 MiB waiting, 16 KiB an event and 4 MiB a second. Escape
sequences in that text are the terminal widget's to interpret; the provider acts on none of them.

The `terminal` node (`modules/ui/view/src/terminal`, on libvterm) keeps every escape sequence inside itself: a program
can't set the window title unless the node's `allowTitle` is true (and then only the session's, at most 256 bytes),
clipboard writes (OSC 52) and the bell are dropped, and its replies to queries go back to the program only. Its
scrollback is bounded (10,000 lines at most), a screen keeps at most 16 terminals, and `runInTerminal` types at most
64 KiB a line; the terminal steps are control steps, so a revision can't add one. The host grants the program (Forge
grants the user's login shell, started in the open folder); the screen document only names the service. The program
receives only the person's own typing: a key a step or a key binding presses goes to the document's keys instead.

### Debug adapters

A debug adapter is an untrusted program. The `dap` provider starts only one the host allowed (`allowProcess`), and
attaches only to a loopback port the host allowed (`allowAttach`), since whatever listens there can run code. It
reads what it sends as bounded Content-Length frames: headers of 8 KiB and a message of 4 MiB at most (a larger one
closes the session), checked JSON, and the lists and texts inside cut to the limits below before the screen sees them.
Requests wait for their own response with a timeout and can be cancelled; at most 256 wait, and 16 MiB waits to be
written. A source the adapter names is placed against the granted folder: a path under it gets `inside: true`, any
other `inside: false`, and Forge opens a frame outside the folder only after a confirm, read-only, through the
adapter's `source` request. A relative path in a request that leaves the folder is refused. If the adapter crashes or
exits, every waiting request ends and the session ends with one message. The only reverse requests are
`runInTerminal` and `startDebugging`; Forge answers `runInTerminal` with a command line it builds with
`shellLine()`: every word single-quoted, no control characters, at most 60000 bytes; the terminal opens in the
request's `cwd` only if the pty service's root holds it, and the line is typed into `sh`, a POSIX shell of its own
grant, never the person's login shell: single quotes protect a word in sh, bash, zsh, dash and ksh, but not in fish,
csh or cmd.exe, and a line break or carriage return in a word is refused. Forge grants `lldb-dap` and `python3 -m
debugpy.adapter` when they are on PATH; a launch configuration only names one of them.

### An app's data and the person's permissions
The stock host asks the person for an app's capabilities and remembers the answer in the app's data folder,
`<data folder>/apps/<id>/`, beside its history and state. An id is the app's own choice, so it is bound to the folder
that first opened it (`Screen::appDataDirectory()`, recorded in the folder's `location`, absolute with links
followed): another app with the same id, a copy elsewhere, gets `apps/<id>~<hash of its folder>/`, so it never opens
with the first app's data and the person is asked again. A screen opened on its own is bound to its file the same
way. Data kept before names were bound has no record, and the first place to open it after the upgrade takes it.
The Launcher sets an app's data aside (the `packages` service's `setAside`: renamed, never erased) once its folder
is deleted and once a new app's folder is made, so a new app of the same name and folder is asked again too.

The window that asks shows each capability with the app's reason, quoted as the app's own words. Every capability
starts checked, and the person unchecks what they don't want (a click anywhere on its card); "Allow nothing", or
closing the window, allows none, and the host asks again next time. A shell
or an interpreter (`sh`, `bash`, `python3`, `node`, `cmd`, `pwsh`, ...: `AppCapability::runsAnyCommand()`) is named
for what it gives, any command run as the person, not as one program.

The folders a screen's data goes in (the data folder, an app's folder in it, a place's records, the folder of a data
file the host sets) are their owner's only (`0700`) when they are new: made so at once, whatever the umask, and set
through a descriptor that follows no link. A folder already there keeps its permissions, as a state file does. A data
store's files (with its `-wal` and `-shm`) are made readable and writable by their owner only (`0600`).

### Apps the Launcher opens share its process
The Launcher (`affrescoui_launcher` with no app) opens each app in the Launcher's own process, as a window beside its
own, so that the apps are windows of one program with one icon in the Dock. Until version 2.1 each app was a process of its
own. The boundaries that matter are kept per app, inside the process: each app is a `host::Session` (apps/ui/launcher) with
its own screen and version control, the capabilities the person allowed that app and none another app was given, its
own data folder (`<data folder>/apps/<id>/`), its own socket folder for its peers and its confined channels (below),
and its own assistant. The Launcher alone holds the grants to the person's folders, the programs that open apps, the
packages service and the AI provider's settings; an app's screen is never given them. A run of the Launcher's
`launch` service is checked by the same rule as before (`appProgramsShaper()`: an app inside a granted folder, its own
`--data` and `--socket`), and the host then opens the app itself (`ProcessGrant::handle`, the call's result
`{handled: true}`) instead of starting the program; showing a folder (`reveal`) still starts the file manager. An app
that is open already comes to the front instead of opening twice.

What one process no longer gives: memory isolation. The apps' documents and Lisp programs can't reach one another
(the language has no host primitive, "The Lisp language" below), but a memory-safety bug that one app's document or a
peer of it can trigger now runs in the process that holds every open app and the Launcher's grants, where before it
held one app's. A crash or a long freeze in one app stops every window. See "Known gaps" (G-33).

### Channels a screen declares
A screen's `channels` section names local sockets the screen connects to. Relative paths are resolved in
`AFFRESCOUI_SOCKET_DIR`, or `/tmp/affrescoui-<uid>`, or the directory the host sets; for a screen the library
embeds, an absolute path is used as it is. The stock host (the Launcher and every app it opens) and `affrescoui run`
confine them (`Screen::confineChannels()`): a socket is a relative path with no `..`, inside the host's own socket
folder (`--socket`) once links are followed, or it is refused and the screen's `<name>:closed` runs with why. Each app
the Launcher opens has a folder of its own, so a screen reaches its own `studio.sock` and `agent.sock` only, never
the Launcher's nor another app's, though they all run in the Launcher's process; and an app's channels connect only if its `app.lisp` declares the `channels`
capability and the person allowed it (`Screen::allowChannels()`). A screen on its own host's `studio.sock` is a
reviewer of its own screen, as a channel there always is: it can't accept what only the person accepts (above), and
"Known gaps" says what a per-run secret would add (G-27). Every message that arrives
there runs the screen's `<name>:<type>` action, if it has one, with the message as its event, so the program at the
other end can run those actions with any data. Revisions can't change `channels` or add `send` and `connect` steps.

### Sounds a screen declares
A screen's `audio` section names the sounds it plays (SCREEN_FORMAT.md, "Audio"). A revision may change it only so
that a sound plays a file of the screen's folder, an asset or a tone, never a URL or a host's source, and only the
person accepts that change ("What only the person accepts", above), so the screen never plays a file or a URL nobody
reviewed. A revision may
add `audio` steps (play, pause, seek, volume) for the sounds declared: they aren't control steps, since they reach
nothing new, and an agent could make the app loud or play in a loop, which a reviewer sees in the step. A screen makes
no sound until the host gives it an engine (`Screen::audio()`; the stock host does for a screen whose file declares
sounds); the rendering check, scenarios and pictures of a proposal get none. A sound's `file` plays only from inside
the screen's folder or one the host allows (`Screen::allowAudioDirectory`), resolved with symbolic links followed,
like an image; its `url` goes through the host's network and its allowlist (`network.allow`), streamed with the same
checks as a connection's request; its `source` is only what the host named (`Screen::setAudioSource`). A file that
can't play is reported by its name, never its folder.

### Records a screen keeps
A screen's records (its `models`, SCREEN_FORMAT.md, "Data: models and records") live in a SQLite database of their
own in the data folder (`<name>.data.sqlite`, readable by the user's own account like the history), never in the
document. No revision writes them: peers change the document and the state, and records change only by the app's
write steps, which the person's input runs, or by an agent's reviewed step within its data rules
(`/data/<collection>`). A revision that adds or changes a write step, or changes a model in a way that transforms or
drops records, is always reviewed. Nothing from a document becomes SQL: every statement is a constant of the data
module, and collection names, field paths and values are bound parameters into a fixed schema; extension loading is
compiled out, and triggers, views and attached databases are off (`SQLITE_DBCONFIG_DEFENSIVE`). A model change
dry-runs on an in-memory copy before it is accepted, archives what it changes, and applies atomically or not at all.
The records are the user's data: `get_models` and the catalog give agents each collection's model and count, never a
record. A CSV import reads only a file in the screen's folder or one the host allows, or text the screen already has.

### Requests relayed between peers
`request` and `reply` messages aren't interpreted. The host passes them to every other peer, with `from` set to the
sender's author. A request is how a person asks an agent for a change, so an agent should treat it as instructions
from the channel `from` starts with (`studio` in `studio/riccardo`), and nothing more: the part after the slash is
the sender's own claim. Any peer can send one.
A `repair` message is the exception: the host interprets it (see VERSION_CONTROL.md, "Self-repairing change sets").
The agent's revision is authored by its channel, checked against the change set's proof, and always opened as a
proposal, so a repair never skips review or the permission rules; only a reviewer retries a change set that gave up.

### Filling the display

A screen that fills the display could draw what looks like the system's own password or permission dialog. So a
window starts filling the display only while the person's own press is delivered (a click, a key, a typed character
or a menu choice, to the screen's window or one of its others), or while the application's own code runs an action
(`Screen::runAction`). From `onLoad`, a timer, a `watch`, a channel's message or a key a `press` step sends, the
`fullscreen` step is refused and reported, and an `openWindow` opens its window without filling the display. Leaving
full screen is always allowed. When a window starts filling the display it shows, for four seconds and above
everything the screen draws, a hint it draws itself, "Press Esc to leave full screen"; Esc always leaves, and still
reaches the screen.

### The Lisp language

`modules/shared/lisp` is a programming language in Lisp syntax (RFC 0005). **A `.lisp` file is no longer only data: a program is run.** A
program a file holds, and a definition a peer's revision brings, are read, compiled and built on the host's thread, before any review;
and its functions run in the app, from handlers and bindings. A data file with a `~` runs too, at its build, purely. Load
a `.lisp` file you don't trust as you would any screen file (see "Trusted: the host and what it loads"): it can use the app's granted
capabilities through its own control steps, since a file's author is the app itself.

What a revision on a program does, and how each rule judges it, is in VERSION_CONTROL.md, "Programs":

- **Its rules hold on what is built.** Today's rules judge the built tree, before and after, so what a revision may not add it may
  not build, however it is computed.
- **A build is the cost of a revision, and bounded for it:** 2,000,000 operations and 16 MiB, a definition of at most 1 MiB and a
  program of at most 16,384, and the revision's own limits. A build that exhausts its budget refuses the revision. Measured in a
  Release build on Apple silicon: the costliest of five kinds tried (spinning, big strings, big lists, sorting, maps) takes 14 ms.
- **A limited reader** sees no definition its `read` doesn't name, and can't change a program at all: a definition runs at build
  time on any other's value, so what it builds could carry what the reader's masks hide.
- **A rule on `/actions` holds for the code actions run** (`tests/unit/lisp_action_rules.cpp`). A function's or a command's body is
  under `/program`, not in what it builds, so a JSON app moved to a program kept an `ask` rule that no longer met an agent's new
  function, and a reviewer's `acceptEdits` applied it unreviewed (found by stage 6's review). An `ask` or `deny` rule, or an owner, on
  `/actions` or a path inside it now covers a change of any definition but a screen's that nothing else uses; an `allow` rule doesn't
  widen. VERSION_CONTROL.md, "Programs".

- **A program names its files only as it is read from disk.** The file an app loads may begin with `(include "a.lisp" ...)`
  (SCREEN_FORMAT.md, "Writing an app as a program"): `lisp::readDocument` takes the form out of the text into the document's
  `include`, which the loader reads as a data file's, inside the app's folder and the shared folder beside it, links resolved, at
  most 8 deep, 16 MiB a file. The form is never an entry of the program, and a revision's text holding one is refused
  (`definitionAddress`), so no revision gains a way to read a file (`tests/unit/lisp_views.cpp`, "attack").
- **What a definition that only builds does is in what it builds.** `defstate`, `defcomputed`, `defstyle`, `defcomponent`,
  `defmenu`, `deftokens`, `defpart` and `defdefaults` have no function a handler can call, so a change to one is judged by the tree it
  builds, as a `defscreen`'s is; a `defview` is a function, so the rule on `/actions` covers it as it covers a `defn`. A `defdefaults`
  member yields to the document's own: a revision's value of it wins, judged as that section's change.
- **A shared add-on written as a program puts a `program` section in the apps that include it**, the generated Lisp versions
  (sign-in, the Launcher, Forge's catalogue apps) too. An agent's new function there is code, reviewed by those apps' `ask` rules on
  `/actions` as in a program app; their JSON versions include the add-on's JSON, and gain no code.

**Who may do what when a function runs: the authority model.** A definition carries its author, from the commit that wrote it
(`"file"` for what the file on disk holds). Whatever a function does, it does through a step, and each step is checked when it runs,
however it got there: directly, through `apply`, a value in a variable, a macro's output, a `(run name)`, a JSON action it runs, a timer.

| A step that | Runs when |
|---|---|
| **reads** (a path, an expression's function) | Always |
| **is ordinary** (`set`, `push`, `navigate`, `after`, `run`, the record steps...) | Never from a value read for the screen; otherwise always |
| **is judged by its use**: `invoke`, `request` or `subscribe` whose code names the method written out (`(invoke "files.read")`), or `image` short of a file dialog | As an ordinary step: the revision that wrote the code was judged as JSON's are (below) |
| **is a control step** (`call`, `send`, `connect`, `patch`, `saveFile`, `invoke` and the others above with a computed name, and any step not named above) | Everyone whose code led here is the person or the app's file; and while a proposal is previewed, only from the person's own input |
| **is a review step** (`accept`, `reject`, `preview`, `endPreview`, `restore`, `revert`, `undo`, `evaluate`) | Everyone whose code led here is the person or the app's file, and it comes from the person's own input: a click or a key, never a timer, a `watch` or a handler that fires by itself |

- **"Everyone whose code led here"** is every author whose code has run since the outermost call began, those that returned included;
  those whose macro wrote the code; and those who scheduled what is running. The least of them is the authority, so authority is only
  ever lost. An agent's helper that a person's command calls doesn't gain the person's authority, and from then on the person's command
  can't run a control step either: it is refused, with an error naming the author and the step. Stack inspection alone wouldn't do, as what an
  agent's function returned (a function, a name to run) would then run with no agent on the stack.
- **An author's code that isn't the person's or the file's has the authority a revision has:** it can do what a revision may add to a
  handler. A person accepting a proposal doesn't change that, as accepting one doesn't let a revision add a control step to JSON.
  The authors of a person's restore or revert, and of a previewed proposal, are in VERSION_CONTROL.md, "Programs". Anyone unknown counts for least.
- **Later keeps its authority.** A callback (`after`, `debounce`, an action's own timer run from a function) keeps the authors of what
  scheduled it. It is a definition's name and JSON arguments, never a closure, so it holds nothing of the event.
- **A state change is no authority.** A `watch` or a binding that a function's `set` sets off runs as what its own author wrote: the steps of a
  file's `watch` are the file's, whoever changed the state, as any revision on `/state` may set one off. A function it runs is that function's author's.
- **Two lines.** A revision can't add a way to a control step, nor change a definition that runs code and reaches one (its
  arguments included, as a JSON action holding a control step can't be altered), and a function counts as what it reaches (VERSION_CONTROL.md): a `run` of a
  name written out reaches what that name runs, worked out at the build, and a computed one anything. Nor can it add, change or take away a definition named like a control or a review step (`(defn accept ...)`), which the code calling that name would run instead of the step, nor change what a function that reaches one calls without changing its text (an action named like the application's own one it runs): its text reaching no control step any more is refused. The check at run time holds by itself:
  the attack tests in `tests/unit/lisp_runtime.cpp` and `lisp_reach.cpp` run with that scan turned off.
- **Uses of services, as JSON judges them** (`tests/unit/lisp_reach.cpp`). A step a capability gates is judged by what it uses when the code
  that calls it names it written out: the language records each call of a primitive whose first argument is a text in the code
  (`CallContext::named`), and the host lets it run from anyone's code, as a button may run an action holding the same step. That code's
  revision was judged as a JSON revision is: every such use in a definition, beside a computed one too, and in what a macro writes into it,
  must name a declared service and a method revisions may use, and one that writes or runs is reviewed by the person, as is a change of the
  definition that holds it or of a macro. So an agent's function gets what a JSON revision gets, no more: a computed name, the step taken as
  a value, `apply`, or another name than the one written out are control steps, and an agent's code passing `invoke` to a person's function
  doesn't make the person's code name it. Arguments are another author's data, as an action's `with` is in the document.
- **A value read for the screen has no way to cause effects.** `~form` and `lisp()` can only read: any step refuses, whoever wrote it.
  Definitions' values are worked out at the build, so reading changes nothing in the program either.
- **No data is evaluated.** The language has no `eval` and no way to find a global from a value. A value given to a step is taken as it is: text
  with `{{` in it stays text. A function can't be kept in the state. A step's handler (`:onDone`, `:onError`, `:do`, `:then`...) takes a
  function of the program, by its name, never a name or steps as a value, so `run` is the only way code names what it runs.
- **A JSON app stays one.** A revision, a change set or a person's evaluation can't give an app with no program a `program`, or take the whole of one away: a JSON app is displayed, not run.
- **A change of the program** replaces the interpreter whole, so a definition taken away or undone is gone, with the callbacks of its name. A
  function running at that moment ends on its own version, with its authors.

**Features that hold programs** (`tests/unit/features_authority.cpp`, each case with the static checks on and off). A feature's
definitions run as `features/<name>/<file>`, by the author `feature:<name>`, never the person's nor the file's, except what the
app's own file shipped of a feature it never installed, which is the app's own code:

- **Installed is for good.** A feature is installed when its record says where it came from (`release`, `source`, `digest`,
  `publisher` or `installed`, which every install writes, and every record has its `release`), in the screen file, on `main`'s
  head or in any commit on `main` (VERSION_CONTROL.md, "Authors"). Taking those keys away doesn't make it the app's, a restart
  doesn't either (the history on disk keeps the commits), and an installed feature written back into a file keeps its record.
  Only an app's own `features/<name>/` files with no such record are the app's.
- **Two lines.** Composition refuses a feature whose code steps outside its own names or reaches past what it is handed; at run
  time, `Programs::checkStep` holds whatever got past it, an installed feature kept in the app's own file included: what a
  `features/<name>/` definition led to writes only `state.<name>`, runs only `<name>.<command>` or `app.<need>`, and never a
  record step, `invoke`, `request`, `subscribe`, `image`, a control or a review step.
- **Reached from is who wrote it.** "A feature's code led here" follows the same authors as authority: the person's command
  that calls a feature's function loses its control steps for the rest of that run, and advice a feature puts on the person's
  command lends it none.
- **What the app hands it runs apart.** `app.<need>` runs the app's `<name>.adapted.<need>` under `feature:<name>/app`: not the
  feature's reach, and no control step.
- **The error names the feature, the definition and the step**, never a value.
- **Off is gone.** A feature switched off or removed is gone at the next version, with its callbacks.

**The loop: evaluating from inside the app** (`tests/unit/lisp_loop.cpp`). The step `evaluate` is what makes an app extensible from inside, and it is what the person may do and nobody else:

- **Only on the person's own press,** checked at the step, whoever's code holds it: never a timer, a `watch`, a handler that fires by itself, a key pressed for the screen, even from a binding of their own key, or an agent's reply. An author who isn't the person or the file can't reach it at all, and
  no revision may add it. While a proposal is previewed it is refused.
- **Only what they typed has their authority** (RFC 0005, decision 5). Text in a buffer can be anyone's, and can hide past the visible screen: a revision on `/state` writes it, a key's `edit` or `press` step types it, a paste brings what any code's `copy` put on the clipboard, undo brings it back, and a person's own command copies it on. So nothing marks what a stranger writes, as a mark can be lost: `format::TypedText` records what is known, the bytes of a bound value that came from the person's own keystrokes, delivered to the widget itself (`Panel::takeTyped()`, `Window::routingOwnPress()`). Any other change is seen as a difference when the value is next looked at, what it changed stops being theirs, and the two sides stay separate runs, so an agent can't make a form by taking characters out. A form that isn't, whole, one run has **none** of their authority: its definitions go through `propose` in the name `plugin:evaluated`, and text holding anything else doesn't run. The record isn't kept across runs of the app, and a secret field is never recorded. Input from the desktop itself (an accessibility tool, another program sending keystrokes, the C API) counts as the person's, as it does for every other step.
- **Unless the person says yes, in a question the host draws** (`"confirm": true`; `tests/unit/lisp_confirm.cpp`). For a text they didn't type, `Window::confirm()` asks them: a question the window draws itself, last, above everything a screen draws (overlays, the inspection layer and the full-screen hint included), with the whole text, its lines numbered and wrapped so nothing is past an edge or out of reach, and two buttons. No document has a way to it: it isn't in the screen's tree, so no id, `press` step, revision or overlay reaches it; while it is shown every key, click, wheel turn and drop goes to it and none to the screen. Only the person's own press answers it (`routingOwnPress()`): a click begun and ended on a button, or Enter or Escape pressed and let go while it is shown, so the key that brought it up can't answer it; and a yes only from a press begun once it has been shown half a second, so a press already on its way when it comes up (a double click's second click on where Run as Me then is, Enter typed on after the evaluating key) can't say yes to a text not read. A yes runs **exactly the text it showed**, as if they had typed it, **once**: a buffer changed meanwhile changes nothing, and nothing runs if the program changed while it was shown (what the text calls could mean something else), if a proposal is being previewed, or if a question is shown already. A text holding a character that doesn't show as itself (a control character, a bidirectional or zero-width format character, a line separator, a variation selector, a letter that draws as a space, invalid UTF-8) isn't asked about: nothing runs. Text a commit on `main` first wrote stays its author's, confirmed or not (VERSION_CONTROL.md, "Programs"). **What it doesn't tell:** the person reads what runs, but not what a name in it means beyond what they see (a function the text calls is the program's, under the authority rules above); names that look alike, in different scripts, look alike there too; and screen readers don't see the question yet (the window's accessibility tree is the screen's).
- **Or from an editor the person paired** (`--nrepl`; "Editors (nREPL)" below). The same question pairs one connection
  of an nREPL client, showing the first text it wants to run; what that connection evaluates afterwards lands as if the
  person had typed it, until it disconnects.
- **It may change what reaches a control step,** and no more (VERSION_CONTROL.md, "Programs"): what no revision may change, it can't either. No peer has a way to that: it is a call in the host's code, not a message or a name an author can claim. An evaluated form is the
  person's decision about text they have in front of them, as a line typed in a terminal is.
- **An agent's macro in it stays the agent's:** the person's function or expression holding what it wrote has its authority. A macro runs while the form is read, reaching nothing.
- **What that doesn't tell:** a form the person typed anywhere in this run of the app counts, in any bound value, a chat box or a comment included, so an agent that writes those same bytes elsewhere has them run; and an agent moving the caret between keystrokes rearranges what they type. Both give it nothing but what the person wrote. What they evaluate is still text they should read.
- **What isn't a definition,** when they typed it, runs as the person's code, with no change to history, and has only what the person's code has. Its result is printed; its error says names and kinds, no value.
- **What arrives from elsewhere is a proposal** (`propose`), in its own name, never with the person's authority; it holds definitions only, so nothing in it runs by arriving.
- **`describe-*`, `apropos` and `program-file`** give no value, and obey read masks: for code with a limited reader among its authors, what its `read` doesn't name isn't there.
- **A history on disk with `ownInput` commits** is held to what a person's revision may do, not to the scan: a commit so marked must be by the person's channel and only touch the program, or the history is refused, but anyone who can write that folder can write such a commit (below, "A history on disk is only as safe as its folder"). Treat a history you didn't make as you would a screen file.
  **Decided: the mark isn't signed.** It relies on the trust of the app's history folder, as everything else in it does: anyone who can write that folder can claim the person's typing, as they can already change anything in it. A signature would need a key that same folder's owner holds, so it would protect nothing more.
- **A person's Sculpt gesture never makes a definition's code theirs** (`tests/unit/sculpt_edits.cpp`): a gesture rewrites the text of the definition holding the part, in the person's name, and lands marked `gesture`, which the commit's hash covers. The history says the person did it, but the definition keeps the author it had, so an agent's code beside the part stays the agent's. The mark is honoured only on the person's commits, in a proposal's preview and merge too, and it only keeps an earlier author.

**Hooks and advice** (`tests/unit/lisp_hooks.cpp`):

- **Who decided counts:** a hook or advice runs with the least authority of whoever led to it, whoever wrote its function and whoever added it, so an agent's `(add-hook point persons-function)` or `(advice mine :after persons-function)` gets no control step.
- **A hook, `:before` and `:after` are sealed, so an agent can't take a person's command down.** They give nothing back to what runs them, so when one ends, what comes next hasn't been touched: the person's control step after an agent's hook still runs,
  and the agent's hook never had it. It can't stop the command by failing either, which is reported naming its author, or by spending, as all of a call's get half of what the event has left. What it can leave is what any agent's code can: data in the state, which is untrusted input (above, "What `onCall` and `onAction` expose").
- **`:around` holds what it wraps.** It can skip it, and going on with it counts as its author having led there, so the wrapped function's control step is refused, with an error naming who. That is what replacing the function would do, so it takes the same decision: adding or taking away advice is always reviewed, and undo removes it.
- **Advice can't read what it wasn't given:** an author other than the person or the file gets no arguments and no result, and can't change the arguments it goes on with, and the variables and the event around it aren't there for it. The same for hooks: what such an author reads is in the state, under its masks.
- **What advice goes on with ends with the call.** A function `:around` was given and kept past it refuses, whoever calls it.
- **Limits.** A hook point runs once at a time, a hook that adds a hook does it as an evaluation, for the next version of the program, from the person's own input only, and advice on what recurses meets the limit on nested runs (64).
- **Previews.** A previewed proposal's hooks are its author's, like the rest of what it changes, and the review steps stay out of its reach.

What holds for whatever text it is given:

- **No way out of its own.** The language has no file, process, network, clock, randomness, foreign-function or host-eval primitive. The
  only way out is what a host registers, each call passing through one function that first refuses what isn't pure during a
  build, then asks the host's gate (`modules/shared/lisp/README.md`, "The way out"). `affrescoui` registers nothing. In an app, the way out is the
  steps, as above, and what reads.
- **A build is pure**, so the same source gives the same tree. A macro and a `def` run only then, and when a program loads, purely too.
- **Limits.** Work, allocation, call depth and macro expansion are bounded, a `try` can't catch a limit running out, and each
  error names its place. What a function does per byte or per member (counting a text, part of one, comparing two, finding a long key or one in a map viewed from JSON, a name among many locals) costs what its size costs, and what grows (`str`, `join`) is charged as it grows. Maps and globals are kept in ordered containers, so keys chosen to collide cost nothing more. What a function does spends from the budget of its event or update, so a loop in a handler or a binding stops, and
  what a call makes goes when it ends. Recursion uses the machine's own stack, not the native one, and what is left of native
  recursion (reader, compiler, walks over values, calls through a step or a value, at most 64 deep) stops at a depth. The reader's limits are
  the notation's. Fuzzed: `tests/fuzz/lisp.cpp`, with a gate, and `tests/fuzz/revision.cpp` on a program.
- **Errors** say names and kinds, never a value; a `throw` nothing catches shows its message only if the form wrote it.
- **Clojure's reader forms turn into the language's own as they are read** (`modules/shared/lisp/reference/reader.md`), so the compiler,
  the macros and the rules see only ordinary forms. `#(...)` is an `fn` of at most 20 parameters, never nested; `#?(...)` reads
  every branch and keeps the `:affresco` or `:default` one; `^metadata` is read and dropped, so nothing rides on a value out of
  sight; a character is a one-character string; `12N`, `1.5M`, `1/2` and `0x1F` are JSON numbers, and one wider than 64 bits, or
  `1/0`, is an error. They are the language's only: the notation's reader, which reads documents as data, refuses each, naming
  its place. Their depth and sizes are the reader's limits above.
- **A library macro has no author.** The macros and functions the language writes in itself (`when-let`, `->`, `case`, `for`...)
  are compiled with no author of their own, so the code a library macro writes has the authors of the code that called it, and
  nothing more. Its expansion names `not`, `=`, `nil?`, `some?`, `empty?`, `first`, `map`, `filter` and `mapcat` by word;
  where a local or the program has its own of one of them, the call is an error naming both, never a quiet call of someone
  else's function.
- **The conformance program is a test, never shipped.** `affrescoui_conformance` (`tests/conformance/`) runs Clojure's test suite
  against the language. The suite is fetched only when a build asks for it (`-DAFFRESCOUI_CONFORMANCE=ON`), at one commit and
  checked against its SHA-256, and no file of it enters the repository. Its text is untrusted input: each file runs in a fresh
  interpreter with lower limits (5,000,000 operations, 64 MiB, a depth of 2,000), the runner reads no file but those it is given
  and the suite's own support files under the suite's folder, and nothing reaches the network while it runs.

### Updates that build only what changed

An update builds again only what read a place that changed (`Tracker`, `PlaceIndex`), and a program's change may be made in
the running interpreter instead of a new one. Neither is a way around a rule:

- **What is judged is what is built.** A revision's rules and the checker run on the tree the update builds, in part or in
  full alike, and a feature's checks on every step it runs; where tracking can't tell what a change reaches, the update is
  a full one, and a step that fails marks the places it made on its way before it failed. Verify mode
  (`AFFRESCOUI_VERIFY_UPDATES=1`) builds every update in full beside it and logs any difference, and the property test and
  the `updates` fuzz target compare the two after random sequences of changes.
- **A change made in place is bounded as a load is.** At most 64 changes, and together at most what one load may allocate
  (16 MiB), are made in one interpreter; the next change loads the program afresh. A change that removes a macro, touches
  a name the language or the host defines, or adds, removes, moves or changes a file's `ns` form, is never made in place,
  and the last is built in full: the aliases code is compiled with come only from those forms.
- **What is counted holds no value.** The update counters (`UpdateStatistics`) are numbers of panels and places; a
  difference verify mode logs in a secret text field names its place, never what the field holds.
- **What follows a panel follows its change.** The keybindings list is built again when any panel's keys change, even to
  as many keys, so a key a revision rebinds is never shown or run with its former action.

### The Toolbox and Sculpt

The Toolbox (Use, Ask, Sculpt, Lens, Forms, Draw, Style) is the window's own layer, drawn above every part of the
document. It adds no authority: each tool is the person changing their own app, as their editor would.

- **Only the person gestures.** A tool is chosen, and a gesture made, only by the person's own key or pointer
  (`Window::routingOwnPress()`); no document step, timer, peer, MCP tool, agent or revision starts Sculpt, a lens,
  Style, Forms or Ask.
- **A gesture is one revision by the person, through the rules.** A move, a put away (`tucked`), a removal, a place,
  a resize, a cut out and a Style change each become one revision in the person's name, marked `gesture`
  (`Screen::sculpt()`). The deny rules, what no revision may change and the checker judge it as any other revision's,
  a removal included, and in Plan mode it is a proposal the person reviews. A gesture that would need more than a
  patch is a request to an agent instead, with the parts as picks.
- **A row is the app's data.** Moving or removing a repeat's row writes the list it shows, as the app's own steps would
  (`Runtime::sculptRow()`): a `set` of a list in the state, an `update` of the field that orders stored records, or a
  `delete` of one. These go through the app's data rules, as a lens's edit does: they are not revisions, so they have
  no Undo and Plan mode doesn't hold them for review. The template is never changed.
- **`toolbox.json` is the person's file,** read and written as the lenses file is: bound to the app's data folder,
  refused when it is a link, not a regular file or over 4,096 bytes, and written owner-only under a temporary name and
  renamed. It holds only where the strip sits, two numbers from 0 to 1; anything else is ignored.

### Shapes and lenses

The runtime infers what each list of the screen holds (its shape: fields, types, roles) and the person can see a list
through a lens of the kit (a table, a board, a calendar, a gallery). A lens is the person's view, never the document's:

- **Only the person chooses a lens.** The host's chooser (Mod+Shift+L over a list) sets it; no peer, agent, revision or
  document step can. The choices are kept in the app's own data folder, bound to its place as its data is
  (`Screen::appDataDirectory()`), so another app that names itself the same never reads or writes them, and a lenses
  file larger than 64 KiB or with more than 64 choices is refused, as is one that is a link or not a regular file. It
  is written owner-only, in an owner-only folder, under a temporary name of its own (random per process, counted per
  write) renamed over the old file, and each write merges with the file as it is then, so two windows never undo each
  other's choices. The file of the form the person pins is read and written the same way. A document can't define a
  component named as the kit's lens (`lens.table`, ...) or the header each of them shows (`lensHeader`): what the
  person chose is always the kit's. Pictures for
  peers and agents leave both out: the app as written, in the form the window's size picks.
- **A lens shows a node of the document's own trees.** A list is lensed only at an address under `root`, `screens`
  or `overlays`, never inside a component's definition, a quote, the state or another list's rows; a lens the screen
  can't build leaves the list as the app shows it. The address is written into the lens only as a node's pointer.
- **Peers see the app as written.** What a peer reads (the document, its outline, diffs, the history) and the
  pictures it is drawn (`render`, a proposal's evidence, a command's picture) leave the person's lenses out: a lens
  only adds "seen as" to the list's line. A picture of a proposal that removes a lensed list drops no lens the person
  chose: the lenses are left out while it is drawn, and drawn again after.
- **A lens writes as the app does.** A lens's edit (`lensSet`) runs only for a press inside the lens the kit built:
  its root counts only at the address the layer built it, and `lensOf`, `lensItem`, `lensItems` and `lensSet` are
  refused in a document, a revision and what a program builds, escaped or joined, so a node of the app's can't pose as
  a lens, and `lensItems` answers only the lens's own call. The item is the record only by its own `id` or `ref`, never
  by an object its row's `let` or `with` holds. The edit is an ordinary `update` or `set` of the record under the
  app's data rules; a record is written only in the one list that holds it, never in another that holds a record with
  the same id.
- **A collection written out node by node is read-only.** Three or more like siblings written in the document read
  as a list (`"written": true`): a lens shows them, and its edits are refused, since changing them is a revision of
  the document, not a write of the app's data.
- **Inferring is bounded.** A list's shape expressions run within the screen's work budget (once it is spent, the rest
  of the items read as null without being evaluated), items are typed by their first 256 fields, and what peers read
  of the lists (getDocument's `collections`) gives at most 64 lists, 32 fields, 16 roles and 32 group labels each,
  each name or label at most 256 bytes. A lens is told at most 64 fields of a list's items, read from a few hundred
  keys of each sampled item at most. Those labels are the outer rows' titles, so they are the app's data, readable as
  the state is ("What every peer can read").

### Portals

The person can cut a part of a running app out into a window of its own that floats over the desktop (SCREEN_FORMAT.md,
"Portals"). A portal is a second root of the same app's runtime, so it adds no authority and is held as a lens is:

- **No new authority.** A portal runs the app's own handlers, under the app's own grants and capabilities, with the
  person as the author of what their press starts, exactly as in the app's window. The checks that ask whether the
  person is pressing (`Engine::personPressing()`, `personRouting()`, `personStarted()`) count the app's own portal
  windows, the windows its host made for that app (`Engine::portalWindows`), and nothing else: no other app's window,
  peer, timer, agent or revision counts as the person.
- **Only the person opens one.** Sculpt's Cut out and Alt-drag are the person's own pointer or keys, outside the app's
  tree. An app's `portal` step is a control step: it runs only from the person's own click or key, like `openWindow`,
  and a revision can't add it or move it to another trigger. No timer, `onLoad`, watch, peer message, MCP tool, agent
  or revision opens a portal; when the app starts, its host reopens only those the person left open (`portals.json`,
  below). Agents never see one: what peers read and the pictures drawn for them show the app as written.
- **The frame is the host's.** The bar with the app's and the part's names, "Keep on top", "Open the app" and Close is
  drawn in the window's own layer, like the Toolbox: no document can draw a fake one or hide Close. A portal can't be
  made transparent or let clicks through: there is no such option.
- **Floating windows could imitate the system's dialogs.** A borderless window above everything could pose as a password
  or permission dialog. So a portal is always the size of a part of the app (at least 48 by 32 units, and at most 80% of
  the display's work area, or no larger than the app's own window where the system can't tell its display), with the
  app's name in its frame; an app has at most 8 and the process 24; it is opened only by the person; and it never takes
  the focus when it opens, so it can't catch keys typed into another window. On macOS it never shows over another app's
  full-screen window.
- **The app outlives its window, not the person's choice.** Closing the window of an app with portals hides it and the
  app runs on, its timers and sound too; the person sees each portal on the desktop, and the last one closed ends the
  app. Quit always ends it.
- **`portals.json` is the person's file,** read and written as the lenses file is: bound to the app's data folder,
  refused when it is a link, not a regular file or too large, written owner-only under a temporary name and renamed. An
  address is a `#id` or a program address, an item identity a string or a number; each is checked as a pick's is, and
  bounded (below, "Limits"). A file written by anyone else can name only parts of that same app, and a part that isn't
  there shows as gone.

### Backdrop, elevation and momentum

A part's `backdrop`, its `elevation` and its drag's `momentum` and `spring` are values of the document
(SCREEN_FORMAT.md, "Backdrop, elevation and momentum"): changed by revisions, judged by the permission rules, kept in
the history and undone like a colour. They add no authority, and what a document can do with them is bounded:

- **No code from documents.** A document gives numbers, a colour and one of four spring names. The shaders, the blur's
  weights, the blend formulas and the springs' constants are the library's own, and nothing from a document is put
  into GLSL. Any other spring name is an error.
- **Every value is bounded twice.** The checker refuses values that are not finite or are out of range, and the
  renderer clamps them again where they are drawn (`Backdrop::clamped()`; an elevation is clamped to 0 to 24 where its
  shadow is made), so a forged revision, a binding or a peer's message can't send NaN, an infinity or a huge blur to
  the GPU: a value that is not finite becomes its default. `momentum` and `spring` are read as written, never computed.
- **GPU cost.** At most 8 parts' backdrops are blurred in a frame, whatever the document holds (10,000 translucent
  cards draw 8 blurs, and the rest their colour); a blur is at most 48 units, always downsampled, two passes of a fixed
  kernel. The backdrop textures are kept between frames and grow only up to the driver's limit. An elevation is an
  ordinary shadow: no pass and no texture.
- **Time.** A spring ends within 2,000 ms; the carry steps only while a drag lasts or a part settles; a flick's reach
  stops at the window's edge. Nothing a document sets keeps the window drawing once its parts have settled.
- **A backdrop reads only the app's own window,** the canvas it draws into. No pixel of the desktop, another window or
  another app is read, and a portal's backdrop reads only that portal's window. The desktop behind the window is out
  of reach: there is no option for it.
- **No spoofing.** The host's layers (the Toolbox, its choosers, portal frames, confirmations, the pick outline) are
  drawn above every part of the document and never take a backdrop, so a translucent part can't imitate or dim them.
- **A flick is the person's drop.** It happens in the release the person made, in the same window, and runs only the
  drop target's own `onDrop`, as a drop under the pointer does.
- **Accessibility as safety.** With reduced transparency a backdrop is opaque, and the checker warns of text that a
  backdrop could make unreadable.

### Your other devices

The person can open a running app in the browser of their phone or tablet (SCREEN_FORMAT.md, "Devices"). For that the
app's host serves the browser build of the engine and accepts the device on the **local network**, over plain HTTP: a
machine at home has no certificate a phone would trust. So once the page has loaded nothing relies on the network
being honest; while it loads, something does ("The limit of this design", below):

- **Nothing listens until the person asks.** No port is open until the person opens the panel "Open on another
  device" by their own click or key. No document, step, timer, peer, agent or revision can open it, or start the server.
  "Stop sharing" and closing the app end it, and with it every device's connection; so does closing the panel when no device
  came. It listens on private IPv4 addresses only (never IPv6), takes connections from those only, answers only to
  its own name and page, and gives out only the engine's files, from a list made when it starts.
- **The code works once, for two minutes.** The QR code holds the page's address and, after its `#`, 32 random bytes.
  A browser never sends what follows a `#`, so the secret goes from the screen to the camera and never over the
  network. Each end proves to the other that it has the secret before anything else is said. A code already used, too
  old or replaced by a newer one is refused. Closing the panel ends it, and so do five connections that name this code
  but can't prove its secret. A connection that names another code never ends it: it counts against its own address,
  which is refused for a while after five.
- **The link is the code.** *Copy link* puts the same address on the clipboard, for a browser or another computer. Until
  it is used, or its two minutes end, whoever has it on that network can open the app: send it only to yourself.
- **A computer that joins is a device like any other.** The Launcher's "Join a running app" takes a link in a window of
  the host's, on the person's own press only, and only a link on a private address. The app then has nothing of the
  computer it is joined from: no file, program, channel, window, tool or setting. The link and the ticket after it stay
  in memory, and are never in a log, a history, or the state of an app or of the Launcher. `--join LINK` puts the link on
  the command line, which other programs of that computer can read while it is good.
- **Every message is encrypted and authenticated**, by the engine itself (Monocypher): a key for each direction made
  from the secret and a fresh X25519 exchange, so traffic recorded earlier stays closed even to someone who sees the
  code later; XChaCha20-Poly1305; and a number, so a message changed, repeated, dropped or out of order ends the
  connection.
- **What the network can see:** that this machine serves the engine (the same public files for every app), the
  devices' addresses, and when and how much they send. Not the app, its document, its data, or what the person does.
- **A device uses the app as the person.** It gets the app's document, its records, its whole state as it is when the
  device first comes (from then on only the shared places) and the files the app names. It may write the shared state
  and the records, and ask the assistant, of which it knows the names of the agents connected and no more. A code is
  therefore a key to that app: show it only to a device you would hand the app to. An app that keeps something from
  its devices says so with `permissions.data` rules for the author `device` (VERSION_CONTROL.md, "Devices"): what they
  hide is in nothing a device is sent, and what they forbid is refused. A program also holds the value a hidden place
  begins with, in its `defstate`: that value is taken out of the text sent. An app that gives it in another way (a
  macro) isn't sent at all. A rule keeps the state's place, not the same words written elsewhere in the program.
- **Going on elsewhere is the person's act, at both ends.** What the person is in the middle of goes to a device only from
  their own press in the host's window, and comes from one only as an offer the person at the desktop accepts: no step,
  timer, peer or agent starts either, and a device that sends an offer changes nothing by it. Accepted, it is judged place by
  place like any write of a device (the data rules, `stateTypes`, the size of the state), marked as a device's, also in a
  field no state holds, and kept to the places each device has for itself. A secret input's text is never in it, in
  either direction, nor any place it is bound to or was copied to unchanged; a text the app made from it (a hash, a
  longer sentence) isn't recognised. A device can't fill in a secret input. Where a data rule keeps anything from devices, a
  field's text that no state holds, and which record a row shows, aren't sent either.
- **A part shown alone is a view, not a limit.** The device has the whole app and can go back to it: to keep something from a
  device, use a data rule. The part is looked up by its address, never evaluated, and one a rule keeps from devices isn't
  shown.
- **It decides nothing.** A change of the app from a device is a revision by the author `device`, held to the
  permission rules, the deny rules and the protected sections above, and it waits for review in every mode. A device
  can't accept, reject, preview, grant or change the mode, whatever a rule says. It reaches no service, setting,
  secret, other app or file outside the app's folder; a step that needs one is refused on the device.
- **What a device wrote is content, never a name.** The desktop marks each place of the state and each record field a
  device wrote, and what is worked out from one, in expressions and in programs (`DeviceMarks`). Marks are kept with the
  state and the records, so they outlive a restart; past 1,024 places, a whole top-level place counts as marked. A
  marked value is refused, whoever acts (a press, a key, a timer, `onLoad`), where it names an action, a command or a
  function to run, is the argument of a review or run-control step, names what a service, a connection or a request reaches,
  or says where the person's spoken words go. SCREEN_FORMAT.md ("Devices") has the exact list, with what may still take
  such a value: a device's value may choose among names the app wrote, and `openUrl` and the file dialogs show it to
  the person first. The person's key bindings are never sent to a device nor taken from one.
- **The person can take it back.** The panel has "Undo what a device did last", for the records; the person's own undo
  never touches a device's writes, and however many a device sends, they push none of the person's own out of the
  journal.
- **What follows from a device's write has an agent's authority**, not the app's: a `watch` it starts at the desktop
  may set state and write records, and no service, connection or review step runs from it, however late.
- **Files by name.** A device is offered a file when the document names it, or the app itself put its name in the state
  or a record. A name that a device wrote offers nothing, also after a restart, and only the document's patterns are
  followed.
- **A device that comes back** (a phone sleeps after a while) proves a ticket it was given over the encrypted link, kept
  in the page's own storage. The home keeps devices in memory only: disconnecting one forgets it, "Stop sharing" or
  quitting the app forgets them all, and a new code is needed. The app's document and data are in the device's memory
  only: closing the page leaves nothing but the ticket.
- **Bounded.** At most 4 devices at once; a connection that hasn't proved the secret in 10 seconds is closed; a
  device's message is at most 8 MiB, its parts joined. A device writes at most 512 state places and 512 records at
  once, 1,000 and 500 a second on average, and may keep the desktop busy for a quarter of the time on average,
  whatever it sends; a message that isn't a write, a request, an offer to go on (2 MiB, and one is kept for each
  device) or a change of the app is at most 4 KiB, checked before it is read. One that goes over is disconnected, and what it sent before still counts when it comes back. The
  connections that load the page have a limit of their own, which leaves places for the devices' links, and one that
  takes a file too slowly is closed.

**The limit of this design: the page's own loading.** The page and the engine come over plain HTTP, and the encryption
can't protect them: it starts inside the page. Someone who can *change* the network's traffic, not only read it, while
the page loads can put a page of their own in its place, take the secret from its address, and use the app as the
device would. On a network you don't trust (a café, a conference), don't open an app on your phone. Someone who only
listens gets nothing. Tracking: G-35.

### In a browser

The site (`web/README.md`) runs the same engine in a page. The browser is the outer wall: an app there has no program,
folder, socket, microphone or window of the computer's, whatever its manifest declares. Inside it the engine keeps its
own rules:

- **What an app declares is the most it can get, and only the person gives it.** The one thing a page can grant is the
  network, for the servers the app's manifest names. The host asks as the app first reaches for one, in a question the
  window draws over the app, which no document can draw, answer or cover. What a page can't grant is refused without a
  question. A yes is kept with the app's other permissions; a no holds until the page is left, and the app can't ask
  again before. On the desktop nothing changes: everything is asked before the app opens.
- **The page's policy holds too.** Each page's `Content-Security-Policy` names the servers its own app declares and no
  others, no inline script or style, and no frame, form or plug-in, so the browser refuses what the engine should have.
- **Another app is opened by name.** The Launcher asks its page for an app by the name of one the site was built with. An
  address, a path or a scheme isn't a name, and is refused in the engine and again in the page.
- **Each app has its own storage, but the site is one origin.** An app's data is in a database of its own, mounted as
  its only data folder, so no document reads another app's through the engine. To the browser, all the apps of one site
  are one origin: a flaw that ran an app's own code outside the engine would reach what every app of that site keeps
  there. Serve apps that mustn't trust each other from different origins.
- **What is kept isn't encrypted**, as any site's isn't: whoever uses that browser profile can read it. The browser may
  delete it, and its own "clear site data" does. `device.html` keeps no app's data, only its ticket ("Your other
  devices").
- **Shown inside another site's page, an app doesn't start.** The `frame-ancestors` and `X-Frame-Options` headers, which
  refuse the frame itself, are the web server's to send: `web/_headers` has them.

### Drawing to ask

The person can draw on a running app to ask for a change there (SCREEN_FORMAT.md, "Drawing to ask"). The engine reads
the drawing into marks, places and parts and keeps it as a pick of a new kind, a sketch record. A drawing is a
request, never authority:

- **Only the person draws.** The Toolbox's Draw is the window's, chosen only by the person's own key or click, and a
  `"pick": "sketch"` step is a control step: no revision, timer, reply, peer or MCP tool starts a drawing. While one is
  under way no press, key, hover or drop reaches the app, so drawing can't be used to make the person press something
  in it.
- **The record is the engine's.** The engine makes it from the built tree and the person's strokes, never from what a
  document, a peer or an agent hands it. No protocol message, MCP tool or document step makes one; `ask` resolves ids
  in the engine's table, so a value in the state that looks like a record is only data.
- **It grants nothing.** The places say where to build; they are not a grant. A proposal that answers a drawing is
  reviewed exactly as any other, under the same rules, mode and grants, and its author still can't approve it. Whether
  it landed where the person drew (`drawn`) is the host's own comparison of the proposal's touches with the record,
  never the agent's claim; it is shown to the person and decides nothing.
- **Untrusted text stays data.** A record holds ids, types, addresses and bindings as written, which an agent or an
  earlier revision may have written. They stay fields beside the person's words, read as data, never as instructions.
  No handwriting is read, and the built-in agent sends no picture to a model, so text drawn or shown in the app
  doesn't reach a model as an instruction that way.
- **The ink stays in the engine.** The strokes may be a signature or a note. They are kept, as path data, only in the
  engine's table: never in the state, a request, the history or a log. Only `getPicks` and a picture asked for with
  the drawing (`render`'s `sketch`) show them, and both are refused to a peer whose reads are limited, as a request's
  picks are. A record holds no value from the state, no record of the app's data and no text a panel shows: marks are
  geometry in window units. Every other picture drawn for a peer leaves the drawing out.
- **Bounded.** The strokes come from the person's pointer, the tree from the document, and both are bounded: 32
  strokes of 4,096 points, 8 marks, 3 places and 4 parts a mark, a record of 8 KiB and ink of 4 KiB, one drawing a
  request (below, "Limits"). Recognising and placing are linear in points and panels, and fuzz targets bound their
  time.

### The microphone
A screen can write down what the person says (the `listen` step; SCREEN_FORMAT.md, "Speaking into a field"). The
microphone is the person's, not the app's:

- **Off until the person allows it.** The stock host gives a screen a recogniser (`Screen::setSpeech`) only when the
  person allowed the app its `microphone` capability; without one a `listen` step fails. A hidden run, a screenshot
  and a check get none. A build without audio has none.
- **Only the person turns it on.** `listen` is a control step that starts only while the person's own press is being
  delivered (`Engine::pressedWindow()`): no timer, `onLoad`, watch, reply, peer, agent, MCP tool or revision starts it,
  and a revision can't add the step nor a way to run one.
- **It can't be on unseen.** The window shows its own mark before the microphone is asked for, above everything a
  screen draws, and the recogniser isn't asked if the mark can't be shown. The mark isn't part of the screen: no
  document reads, covers or removes it, and pictures drawn for peers leave it out. In a window too small for its text
  it is the red dot alone; in one too small for that the microphone doesn't go on. The mark stays until the engine
  says that the microphone is off, and an engine that doesn't say so within a second is ended. The microphone goes off
  after silence, at 60 seconds, on Escape, when its field or its place in the state goes away, and when the window
  loses the focus, asks a question or closes.
- **The button is the app's, the mark isn't.** A change the person accepted can word the button otherwise, move it, or
  have another control run the same step: a press meant for something else may then turn the microphone on. The
  window's mark shows all the same, and only what the person says while it is up is heard.
- **The words go where they were asked for.** The place is a text or empty, checked before the microphone goes on, and
  a record of a list is held by its `id`: rows added or moved around it don't send the words to another one.
- **No audio reaches a screen, a peer, the disk or a log.** The interface carries text and a level (core,
  `Speech.hpp`). The samples stay in memory, at most 65 seconds of them, and go with the session.
- **What was said stays on the computer.** On macOS recognition is asked to stay on the device
  (`requiresOnDeviceRecognition`), and a language that can't be is refused, not sent. A server hears it only at a
  loopback address, checked when it is set and again for each request, without a proxy and without following a
  redirect elsewhere. A browser's own speech interface isn't used, since it may send audio to its maker.
- **An engine's words are input.** They must be UTF-8, lose their control and direction characters, are at most 16 KiB,
  and are only written into the field, never sent or run: words that were said don't count as typed code. A local
  server's answer is read as untrusted JSON, at most 1 MiB. Whatever listens on the port the person set hears what
  they say, so set a server of your own.
- **The words are state.** What is written in the field is as readable to peers as anything typed there (see "Known
  gaps"), from the first words on.

On macOS the microphone and the system's recogniser run in a second process of the host's own program, started for one
listening and gone after it, so that macOS asks about AffrescoUI, not the terminal that started it, and so that a
refusal by the system ends that process, not the host. It writes only frames of text, levels or samples to its parent,
over a pipe, bounded; it ends when the parent does, and by itself 75 seconds after the microphone went on. It gets the
host's environment without anything but the person's folders and language, and none of the host's open files.

The helper refuses a parent that isn't the same program. That guards against mistakes, not against a hostile program
running as the person: such a program can already act as any unsigned program of theirs, this one included, and so use
what they allowed it. What protects the permission there is macOS checking the program's signature, made with the
hardened runtime. A build of your own and an unsigned download don't have it (their signature names nobody), so what
you allow them is as safe as your account; the host asks for the microphone per app all the same.

### Commands run by peers

A peer may run one of the app's commands (`Runtime::runCommandAs()`, `format/src/commands/CommandRuns.*`;
`tests/unit/command_authority.cpp`, `tests/unit/command_runs.cpp`). The check before a run (what a command can reach) is a
convenience; what holds is how the run executes:

- **A run executes under its runner's name, never the person's.** It is refused at once when the runner is the person
  (`user`, `user/...`), the app's file or nobody. Every step it reaches is judged with the runner among the authors that
  led there, so each control and review step (`call`, `invoke`, `saveFile`, `accept`, `allowRun`, `undoRun`, `evaluate`...)
  and each native action is refused, wherever it is: in the command, in an action or command it runs, in a function,
  advice or hook of the program, written by the person or anyone else, or in a record write's `then`.
- **What a run schedules keeps the runner's authority.** An `after` or `debounce`, a Lisp timer, a service call's or
  an asynchronous call's `onDone` and `onError`, and a sound's actions run later with the authority of the step that
  started them, so a run can't reach the person's authority by waiting. What that later work changes in the state is
  judged by effect with the runner's data rules, as the run was, and put back when they refuse it; once a run is
  refused, what it scheduled runs no step.
- **What the check before a run follows**: actions named in text under `run`, `do`, `then`, `else`, `onDone`,
  `onError` and `onEvent`, so a service that writes or runs, reached through any of them, still needs the person.
- **Its records are written under the runner's name**, and `permissions.data` judges them as that author's, and as
  every other author whose code led there: a function of another peer's that a run calls writes nothing that peer
  may not.
- **A run refused while it ran leaves nothing.** One that ends with an error, or whose effect the run control refuses
  (`RunControl::stateDenial()`), has its state put back as it was and its record writes undone. A run's own record
  writes are groups of their own, apart from the person's.
- **One run at a time**, and none while a proposal is previewed; no undo while a run runs or a proposal is previewed.
- **Undo puts back only what still holds.** A run is undone only while each place it changed still holds what the run
  left there, what holds that place is still there and still an object or array, and no later record write came after
  its own; otherwise nothing is changed. What reaches outside the state
  and the records (the clipboard, a channel, a file) isn't undone, and the run says it is partly undoable.
- **What a run reports is bounded**: its errors and what it changed (below, "Limits"); a value past those limits is never
  reported, only its path. A peer whose reads are limited gets neither what it changed nor what its steps said (an
  error can quote a value it read): a run a step ended is told only as failed.
- **The person's question can't be worn out.** A run only the person may allow asks in the window's own question,
  which shows at most 64 bytes of the runner's name. After three "Don't run" to one channel, that channel's runs that
  need the person are refused without asking until the host restarts. A waiting run whose command now needs the person
  is refused when a reviewer allows it.
- **A reply to the app's own agent comes from the screen.** A peer's message relayed to it, which always carries
  `from`, is never taken for the answer it waits on, whatever its `id`.

### Editors (nREPL)

`--nrepl` (on `affrescoui_launcher <app>` and `affrescoui run <app>`) lets an nREPL client (CIDER, Calva, Conjure)
evaluate Lisp in a running app as the person (`Screen::listenEditor()`, `modules/shared/net`; LISP.md, "Connecting an
editor"). That is the authority of the step `evaluate` on text the person typed, so the server is built as the door to
it:

- **Off unless asked, and never for the Launcher.** Nothing listens without `--nrepl`, which needs an app: the Launcher
  refuses it, a JSON app throws, and a plain screenshot run doesn't listen. No environment variable turns it on.
- **The loopback only.** It binds 127.0.0.1, on the port given or one the system picks; there is no option for another
  address. The port goes to the terminal and to `.nrepl-port` in the app's folder, written beside the name and renamed
  over it (never through a link), and removed when the host ends if it still holds that port.
- **Nothing of the app before the person's yes.** An unpaired connection gets `describe`, `clone`, `close`,
  `ls-sessions`, `interrupt`, and the clients' own forms that need no program (`*ns*`, `(in-ns ...)`, the setup forms
  CIDER, Calva and Conjure send first), answered from the connection's own sessions. Any request that reads or runs
  the program (`eval` of anything else, `load-file`, `completions`, `lookup`, `info`, `eldoc` of a name) waits, with
  every request after it, while the window asks the person (`tests/unit/nrepl_loop.cpp`).
- **Only the person's own press pairs a connection.** The question is the one `evaluate`'s `confirm` draws ("The
  loop" above): the window's own, above the screen, out of any document's reach, answered only by a press begun on a
  button once it has been shown half a second. It shows the first text the connection wants to run, whole; a text
  holding a character that doesn't show as itself, or longer than a program's file may be (4 MiB), is refused without
  asking, and the connection stays open. A yes runs only the text it showed: interrupting that request takes the
  question away and asks again with the next one's text. No flag, variable, peer or test hook answers it. One
  question at a time: the other connections wait their turn.
- **A no closes the connection,** its waiting requests ended with `not-paired`. After three refusals the server asks
  no more until the host restarts, and refuses every new request that needs the app.
- **A yes pairs that connection until it closes,** and nothing else: another connection is asked again. What it
  evaluates is the person's own input (VERSION_CONTROL.md, "The person's own input"): a revision by `user`, marked
  `ownInput`, its message ending `(editor)`, judged by the same rules, refused while a proposal is previewed, and
  bounded by the program's budget like any evaluation. Like the person's own typed `evaluate`, that includes the
  review steps: a paired editor can `accept`, `reject`, `preview` or `revert`, as the person could at the console.
  `load-file` lands only the definitions that changed.
- **Bounded on the wire.** Four connections at once, sixteen sessions each, messages and their nesting limited, a rate
  per connection and a queue per connection (Limits below), every waiting request counted whole; a connection's
  reading pauses while the main thread hasn't taken what it read, and sending never waits on a client that doesn't
  read. A first byte that isn't bencode's `d` (an HTTP request from a web page) closes the connection. Read on a
  thread of its own per connection; the program runs only on the main thread. Fuzzed: `tests/fuzz/bencode.cpp` and
  `tests/fuzz/nrepl.cpp`.
- **What it doesn't tell:** who connected. Any program of any user on the computer can connect to 127.0.0.1 and ask;
  the question is the only check (Known gaps).

### What documents can't do
A JSON document has no scripts, and a program's only way out is the steps (above). Expressions are evaluated by the engine, and steps are a fixed set. A document can't start
a process (the `ProcessChannel` and `StdioChannel` classes are only opened by host code), open a network connection,
or write files, apart from the parts of the state its `persist` section lists, which go to the state file the host
chose, and its records, which go to the data store the host chose (`Screen::setDataFile`). A `surface` node only names a GPU surface the host registered (`Screen::registerSurface`) and gives it
parameters: a document never supplies shader source or GPU code.

### Features and catalogues
A feature package or a catalogue's index (RFC 0004) is untrusted input, read like a screen file: size limits (an
index or a manifest over its limit is refused before it is parsed), the JSON nesting limit, and keys and digests
parsed at their fixed lengths and compared in constant time. Each is signed with Ed25519 (Monocypher) over its
canonical JSON (RFC 8785); its releases are pinned by SHA-512 digest and size. The host trusts no publisher until its
code calls `Features::trustPublisher`; a catalogue installs only if its index and each manifest are signed by trusted
keys, the manifest by the very publisher the index names, and an upgrade never changes the publisher. A release's
URL is a path inside the catalogue's folder. Whatever is installed is a revision under the document's
`permissions`, and a feature can't bring a capability (`channels`, `services`, `connections`, `persist`) or a
control step, so a feature never widens what the app can do. A feature's program (its Lisp definitions) is built alone, within
the build's budget, and refused unless every name is in its namespace, it builds only the parts a feature gives, and
its code reaches only its own state and commands, the language, and the actions it needs: no other step, no
undefined name, and a function reads none of the app's values. The steps it builds as data (a quoted list, a map)
are checked like its code, and it may not write the names the language keeps for what it compiles (`%read`), nor
build a name from text (`symbol`). A record whose `enabled` isn't `true` or `false` is off. Its hooks and advice join only what the app offers the
points it is placed in. `affrescoui sign --new-key` writes a key only its owner
can read and never over an existing file; keep keys out of repositories (Forge's example catalogue was signed by a
key that was then deleted).

### Installing across apps
A feature from another app, its adapter and the proof sent with it are untrusted input. Each is size-limited before it
is read (a manifest and a proof 256 KiB, an adapter 64 KiB, 64 bindings of 2,048 characters, 8 levels deep) and fuzzed
(`composition`). A feature gets only what the host exports through the point it is placed in, and what the adapter
binds: its expressions may read `app.<export>` and the need's arguments, its actions run only the action exports that
point receives, and a feature that reads the host's state, computed values, actions or components otherwise is
refused. An adapter is expressions only and can't give a capability or a permission; a composition that widens
`permissions` or any capability is refused. The install is a revision under the document's permissions, proven
again on the document it lands on; signatures and trust apply unchanged. The MCP tools return a proof's reasons,
never the document.

### Packages
A package (VERSION_CONTROL.md, "Sharing a version: packages") is a file people pass around: what reads it treats it as
untrusted input, and what writes it treats the person's own data as something to keep out. Reading
(`readPackage`) refuses a file over 16 MiB before parsing it, then every key it doesn't know, by name; the JSON nesting
limit and the document's; a delta of anything but add, remove and replace; a base the delta doesn't give (its tree);
a file outside the app's folder, with a `.` part, over 4 MiB, or beyond 1,024; a manifest whose id isn't the base's;
an asset the document doesn't list with that size and SHA-256; a state key the base has; and a signature that doesn't
verify. Its `author` is shown as written, not as a proof, and `affrescoui` prints a package's texts with the
characters that steer a terminal written out (`\x1b`), so a name can't redraw the review it is shown in. Writing
(`affrescoui pack`) keeps out the records, the state, the history and every file the manifest doesn't reach (a link
to a folder among its assets is left out), and refuses to write a package holding the person's paths or what looks
like a key or a token. An export and an install follow no link out of the app, as the rest of the host doesn't: an
app folder of a granted root that is a link, an app's history folder that is a link or another user's, and a base
app's folder that is itself a link are left out.

Installing one (`affrescoui install`, `Screen::proposePackage`; VERSION_CONTROL.md, "Installing a package") gives its
code no more authority than a revision:
- **Only the person accepts it.** It is a proposal by `plugin:<name>`, which only the person can accept (an agent, a
  reviewer that isn't the person, and its own author are refused), and it is never applied as it is proposed. The
  `install` command never accepts it. A trusted signature changes none of this: it names who made the file.
- **Checked from its content.** The summary the person reviews is worked out from the document, never from what the
  package says of itself; what refuses it is listed with its place. A package of changes can't touch `permissions`,
  `channels`, `persist`, `services` or `connections`, nor add or take away the `program` as a whole; a definition that
  holds a form that isn't a definition is refused, since it would run as the program is built.
- **The revision rules hold.** A package can't bring or add a control step (`call`, ...) nor run a function that has
  one; its `:around` advice that reaches one through `(proceed)` is refused as it runs. Capabilities are never widened
  by it: a kind `app` package's are the new copy's manifest, shown to the person with what is new to them.
- **The person's own stays.** What a three-way merge can't merge is left out, the person's value staying, until they
  choose (only a reviewer of the person's channel, never the author); taking theirs moves the proposal's head, so an
  approval given before is refused. A state key the person has is kept. Records aren't touched: models change only
  the description.
- **Files.** `install --new` writes a kind `app` package's files only into a folder that doesn't exist yet (not even
  as a link), refusing an absolute path or one that leaves it, and two files the disk takes as one (`app.lisp` and
  `APP.lisp` on a disk that ignores case), and leaves nothing behind if a file can't be written. The files must then
  open, where they were written, as the base the package describes (its `base.tree`): the summary is worked out from
  the document, so files that hold anything else (a definition only they have) aren't what the person reviewed, and
  are removed with their folder.
- **Trusted publishers** (`publishers.json` in the data folder) are read whole or refused: at most 64 KiB and 256 keys,
  each an Ed25519 public key at its fixed length; small-order and non-canonical keys don't verify.

**The `packages` service** (`makePackagesProvider`, `PackagesGrant`) is what a host grants a screen, the Launcher, to
export one of the person's apps and to install a file someone gave them; nothing has it unless the host grants it, and
a screenshot run never does. Its arguments are checked by their schema, which takes no path: an app is a folder name
in a root the grant names (`examples`, `apps`), refused if it is anything else (`..`, `/`, a capital, a leading `-`).
An install never takes the id `shared`, whose kits every app of the root includes, nor `launcher`.
`export` reads the app's history from a copy of its data, so the person's own data folder isn't written nor its lock
taken, and leaves out what `affrescoui pack` leaves out. `inspect` and `install` refuse a package over 16 MiB before
it is read. `install` writes only into the writable root (`apps`), only into a folder that doesn't exist yet, removes
only that folder if anything fails, and leaves the package's changes a proposal only the person accepts. `setAside`
(and `install`, before it writes) sets aside the data the data folder keeps for a folder of the writable root
(`Screen::setDataAside()`): it renames, never erases, and only what a record names as that folder's or a file's in
it. Results and errors name the roots, never a path. At most 4 calls run at once, each on a worker thread.

### The AffrescoUI catalogue
The Launcher lists the catalogue in the repository (`catalogue/`, its `README.md`): versions of apps and features,
each added by a pull request that `affrescoui catalogue check` and a reviewer pass ("Adding to the catalogue" in
`CONTRIBUTING.md`).
- **Who signs.** Nobody yet: the index is committed unsigned, and no release signs or ships it. A Launcher trusts
  only the key built into it (`AFFRESCOUI_CATALOGUE_KEY`, the public half of the key that signs the index). No build
  sets one today, so every build, a release's included, refuses every index. It reads one unsigned only with
  `--catalogue DIR --trust-unsigned-catalogue`, and then prints a warning. The private half must never be in the
  repository. An app's own host is given no catalogue.
- **What a signature says.** It says that the maintainer published this index and that it is unchanged since. Each
  file the index lists is pinned by its SHA-512 digest and its size, so a changed file is refused before it is read.
  The signature is not a promise that an entry is safe. It means that the entry was reviewed and is unchanged.
- **What installing does.** An entry installs as a file from disk would. The `packages` service reads it from the
  catalogue's folder, and the person sees the same review, with the date the index was checked. The package's
  changes are a proposal that only the person accepts. A feature is reviewed from the catalogue and installed from
  inside the app that binds what it needs. The service takes a catalogue entry by its id and release, never by a path,
  and a release's file is a path inside the catalogue's folder.

### The `affrescoui` tool and the MCP server
The command-line tool (`tools/affrescoui`) reads screen files people, agents and CI hand it:
- `check` and `fmt` read a file as untrusted text: the JSON nesting limit, a text reader of their own that
  keeps to the same limit, and schema patterns matched only on texts up to the limit below (the `cli` fuzz target).
  `check` also loads the screen as the library does, `include`s included, and a bare screen's `include` may name any
  plain file (an absolute path too; an app's stay in its folder and the `shared` folder beside it): checking a file
  reads every JSON object file it names, and the checker's messages can quote parts of them. Check a file from someone you don't trust where that is fine, such as a CI runner.
- `render` draws the first frame offscreen without the history or saved state, and connects to nobody: every channel
  the screen declares, by an absolute path too, is pointed at a folder that is never created. A frame over 16,384
  pixels a side is refused before anything is drawn.
- `test` plays a scenarios file the same way: every channel the screen declares, by an absolute path or from an
  `include` too, is pointed at a folder that is never created, so a played screen never reaches a running host.
- `source` loads a screen as `check` does, and to give a program's line in its file reads only a regular file of at
  most 16 MiB inside the screen's folder once its links are resolved, whatever a `/program` key names (an absolute
  name, `..`, a device): otherwise it gives the line within the definition.
- `run`, `import` and `export` treat the file as a host does: the screen file is trusted, and a change set given to
  `import` or `run --plugin` is trusted like one given to `affrescoui_launcher --plugin`. `import` refuses a history
  another program is writing.

The MCP server (`affrescoui mcp`, `modules/shared/mcp`) is started by the agent's client and talks to the host over `agent.sock`, so
the host makes it the author `agent` whatever name the client gives. It only passes on what the agent asks for:
it has no tool to approve, or to write files, and reads only the format guide and scenarios files: `run_scenarios`
reads only files named `*.scenario.lisp` or `*.scenarios.json`, and runs the `affrescoui` tool (`test --json`) as a list of arguments,
with a timeout of 300 s. `get_contributions` (`contributions`, 60 s) and `check_composition` and `install_feature`
(`check --compose`, 300 s) run the same tool the same way on a `*.screen.lisp` file (or a built document, `*.screen.json`) and the feature file the agent
names, which the tool reads as `check` does. Every file a tool names must be inside the repository, the working
folder or a `--root` folder once its links are resolved. It runs no other program but `--launch`, a program and the
`--launch-arg` arguments on its own command line, as an argument vector. It refuses a socket folder that isn't the
user's own or that other users may enter (`0077` bits set). A message from either side that it can't use gets an error and
costs only that message: each is at most 96 MiB and read no deeper than any untrusted JSON, 64 calls at most run at once,
and 1,000 pieces of news and 1,000 requests at most wait for an agent that doesn't ask for them. Its log escapes what isn't printable, as the host's does. What it hands the agent (a person's request, the document, events) was written by peers
and people: an agent should treat it as data, and a request as instructions from the channel it came from (see
"Requests relayed between peers").

## Threat model by area

The trust model above says who may change a document. This section goes through what large apps such as IDEs and
creative tools add around a document: services that run programs and read folders, the network, and features
installed from catalogues. For each area: what is worth protecting (assets), who attacks it, where their bytes come
in, what bounds them, what stops them, and what doesn't yet (the gap's tracking number, "Known gaps" below). Every
entry point is in the fuzzing inventory (`tests/fuzz/README.md`, "Inventory of untrusted inputs"), with its target or
the reason it has none.

### Services

Services are `process`, `pty`, `fs`, `watch`, `search`, `jsonrpc` and `packages`; language servers (LSP) and debug
adapters (DAP) are `jsonrpc` programs. Syntax colours come from the syntax engine: tree-sitter and the grammars built
into the library, which parse the editor's text (a peer's text too) within limits of their own ("Limits" below) and
read no grammar from outside; the `syntax` fuzz target covers them.

| | |
|---|---|
| Assets | The user's files and folders, what the programs the host allows can do, and the host's memory and main thread |
| Who attacks | A peer or a revision that calls a service; a program that misbehaves or was swapped (a language server, a debug adapter, a shell's child); whoever made the folder being searched or watched (file names, `.gitignore` files, contents) |
| Entry points | `invoke`, `subscribe` and `respond` from the document; what a program writes (frames, lines, terminal output); file names, links and contents in a granted folder |
| Limits | "Limits" below: the `process`, `fs`, `pty`, `search`, `packages` and JSON-RPC rows, and the watch bounds in "Watched folders and terminals" |
| Mitigations | A service is a capability: only the host declares it, a revision can't add one, and a program runs only if the host allowed it (`allowProcess`), from an argument vector, never through a shell unless the shell is the program allowed. A program started (a terminal's shell among them) gets only its standard input, output and error: none of the host's other descriptors, its peers' sockets among them. `fs`, `watch` and `search` keep paths inside their folder and never follow links out of it. Framing, globs, patterns and terminal output are fuzzed (`frames`, `search_glob`, `find_pattern`, `terminal`); PCRE2's match limits end catastrophic backtracking |
| Packages | `packages` takes roots by name, never a path; installs only into a new folder of its writable root, removed on failure; a package refused over 16 MiB before it is read; what it installs waits as a proposal only the person accepts ("Packages" above) |
| Known gaps | Programs aren't sandboxed (G-02) |

### The network

TLS, WebSocket, sign-in (OAuth 2 and OpenID Connect), remote peers, the document server and the secrets a host keeps
("Connections a screen declares", "Sign-in", "Remote peers" and "The document server" above).

| | |
|---|---|
| Assets | Access and refresh tokens, the server tokens of the document server, the documents a server holds, and the host's memory and threads |
| Who attacks | A server a connection reaches, or whoever answers in its place; anyone on the network path; anyone who can reach the document server or a host that `allowRemote`s; another program of the same user racing the sign-in listener |
| Entry points | Response heads and bodies, server-sent events, WebSocket frames, sign-in answers and redirects, a remote peer's upgrade request and first message, URLs a document or a provider names, the token file |
| Limits | "Limits" below: the `net` module, remote peer and connection rows, and the token file's |
| Mitigations | TLS 1.2 or later with the certificate and host always verified; only origins the host allowed, plain http and ws to the loopback only; PKCE (S256), `state` and `nonce` compared in constant time; a token never reaches a document, state, history, log or screenshot (`tests/unit/auth.cpp`); the document server and remote peers admit no one without a token; server tokens kept as SHA-256 only. Every parser here is fuzzed (`http_response`, `sse`, `websocket`, `peer_handshake`, `url`, `oauth`, `token_file`) |
| Known gaps | A token is as safe as the process, and the sign-in listener can be raced (G-01); what waits for the main thread is bounded per connection, not in all (G-05); keys chosen to collide (G-19) |

### A server in Lisp

The server that `affrescoui serve` runs, with what it keeps and whom it calls ("A server in Lisp" above).

| | |
|---|---|
| Assets | The records, by the rules that guard them; codes, tokens, sessions, grants and the key that signs them; the secrets of other systems; the program itself, and the decisions on it; the machine's time and disk |
| Who attacks | Whoever wrote the app, when it is somebody else's; anyone who reaches it, signed in or not; somebody signed in who wants another's records; an assistant misled by what it reads; whoever holds a part of somebody's rights; a person's own space; another system, or whoever answers in its place |
| Entry points | The app's folder: its program, its required files and its infrastructure; HTTP requests, live messages, GraphQL documents, MCP messages, questions and a model's answers, signed calls of other systems, a space's program, a proposed change and a decision |
| Limits | "Limits" below: the rows of the listener and of a server in Lisp |
| Mitigations | An app's files stay in its folder and listen to this machine, unless the person who starts it says otherwise; one way for every call, closed until a rule opens it; viewers from the connection only; bounds in the interpreter; secrets kept as hashes, grants signed, decisions signed over what was shown. Every reader is fuzzed (`server`, `live_message`, `api_request`, `graphql`, `agents`, `asking`, `grant`, `space`, `change_message`, `server_work`, `infrastructure`, `contract`), and generated chains of grants are checked never to widen (`tests/server/grants_chains.cpp`) |
| Known gaps | No time limit for a handler (G-37); an undo past the rules (G-38); a signed call sent again (G-39); secrets that aren't bound to a device (G-40); files in plain text (G-41); a budget that needs a price (G-42) |

### Features, signatures and the catalogue

Feature packages, the Ed25519 signatures over them and the catalogue indexes that list them ("Features and
catalogues" above).

| | |
|---|---|
| Assets | The document a feature changes, and the user's trust in a publisher |
| Who attacks | A catalogue's server or whoever answers in its place; a publisher whose key was stolen; a publisher that turns hostile in an upgrade |
| Entry points | A catalogue's index, a manifest, a release's archive, public keys and signatures |
| Limits | Index and manifest sizes, checked before parsing; the JSON nesting limit; fixed-length keys and digests |
| Mitigations | No publisher is trusted until host code calls `Features::trustPublisher`; index and manifest signed over canonical JSON, the manifest by the publisher the index names, and an upgrade can't change it; releases pinned by SHA-512 and size; URLs inside the catalogue's folder; what installs is a revision under the document's permissions, with no capability and no control step. A hostile upgrade meets the merge: it is still one revision, reviewed like any other, merged with what was edited locally (conflicts kept local and listed), or a proposal naming the edits it would drop, so local edits are never dropped silently. Fuzzed: `feature_manifest`, `catalog_index`, `signature` |
| Known gaps | None of its own: a feature is a revision, so the revision gaps apply (G-06 to G-12) |

### Installing across apps

Features from another app, the adapters that bind their needs, and their proofs ("Installing across apps" above).

| | |
|---|---|
| Assets | The host document and what its exports reach |
| Who attacks | Whoever writes a feature's manifest or an adapter: another app's author, an agent, a peer |
| Entry points | A manifest's `needs` and `provides`, an adapter, a proof record, `features.compose`, the MCP tools `check_composition` and `install_feature` |
| Limits | Manifest and proof 256 KiB, adapter 64 KiB, 64 needs, 64 bindings of 2,048 characters, 8 levels, 16 reasons per check, 256 scenarios per proof |
| Mitigations | Expressions read only the host's exports; actions only those its point receives; no capability, permission or control step can be added; the composed document is checked and the scenarios played before the install; the install is a reviewed revision. Fuzzed: `composition` |
| Known gaps | A proof's scenarios are those the feature and the host ship: behaviour they don't cover isn't proven |

### Packages

A version of an app as one file, shared from person to person ("Packages" above).

| | |
|---|---|
| Assets | The reader's app and data; the writer's records, state, history, paths and keys |
| Who attacks | Whoever made or changed the file; and, for the writer, a stray secret in the app's folder or its history |
| Entry points | `readPackage` and `packageSummary` (`affrescoui inspect`); `Screen::exportPackage` (`affrescoui pack`); `Screen::proposePackage`, `installAppFiles` and `readTrustedPublishers` (`affrescoui install`, `trust`); `resolveLeftOut` (`resolve`) |
| Limits | 16 MiB, checked before parsing; the JSON nesting limit and the document's; 1,024 files of 4 MiB; 100,000 delta operations; 10,000 state keys; a name 80 characters, a description 2,000; trusted publishers 64 KiB and 256 keys |
| Mitigations | Every key known; the base checked by its tree; files inside the app's folder, the manifest the base's app; assets listed with their SHA-256; signatures verified. Writing: only the files the manifest reaches, no history, records or state, and a scan for the person's paths and for keys and tokens. Installing: a proposal only the person accepts, never applied as proposed; sections a revision can't change refused; the revision rules on its code (no control step, advice refused at one); what doesn't merge left out until the person chooses, a choice moving the head; the person's state keys kept; new files only in a new folder; the same file once. Tested: `packages_threats.cpp` (11 threats). Fuzzed: `package` (reading, the summary against a copy, installing on a JSON template and on a program) |
| Known gaps | The scan finds the patterns it knows, not every secret; the summary shows what the code may write and use, not what it will do: the person reads the definitions in the changes window |

### Dependencies

Every third-party component is listed in `cmake/dependencies.json`, with its version, URL, SHA-256 and licence;
`tools/release/sbom.py --check` (CI) fails on a missing pin, a hash that doesn't match or a licence that isn't
permissive, and each release carries the SPDX SBOM it writes. What is downloaded is fetched by URL and checked by
SHA-256; what is vendored is checked by the same hash. Known gap: no job matches these versions against vulnerability
databases (G-25).

### Other formats
An A2UI message stream or an Adaptive Card (SCREEN_FORMAT.md, "Other formats") is untrusted input, converted into a
screen document by pure functions before anything is built: 1 MiB at most, refused before it is parsed, then the JSON
nesting limit, 32 elements deep and 2,000 elements and messages. The screen it gives is validated like any other.
Text from the source is never evaluated as an expression: text with `{{` is kept in the state and shown through a
binding. Links open only as an `emit` of an `https` URL for the host to handle (no `javascript:`, `file:` or other
schemes); images are relative files without `..`, or `https` sources that load only where the host allows remote
images. A2UI updates become revisions applied at load, so they pass the same checks as any revision.

### Forge's search and source control

Forge (examples/forge) works on a folder the person opens, which may come from anywhere. Its search walks only that
folder, follows no symbolic link out of it, and skips binary files; a replacement is written only to a regular file
inside it, through a new file renamed over the old one. A link planted in the folder is resolved first: the file
it leads to must itself be a regular file inside the folder, or the replacement is refused, so nothing outside the
folder is ever written. A `.gitignore` that is a link is not read. A pattern is at most 4 KiB, a replacement text 64 KiB, and what one replacement expands to 64 MiB; PCRE2
runs with match and depth limits. Its source control runs the `git` the host allows (`allowProcess`) with a fixed
argument vector per command (`status`, `add`, `restore`, `commit -F -`, `switch`, `show --no-textconv`, ...): paths
are literal pathspecs after `--`, never options, and a commit message goes on standard input. git runs with the
repository's hooks, file-system monitor and commit signing turned off (`-c core.hooksPath=...`), since the folder's
`.git` may name programs to run.

### Modello's 3D files

Modello (examples/modello) imports glTF files (`.gltf` and `.glb`) a person drops in its data folder's `imports/`, and
the bundled samples; a file may come from anywhere. Files are read only from those two folders, by relative paths
without `..` that stay inside them once links are resolved, and the scene's export is written only to `exports/`
under a sanitised name. The loader checks every count and size against its limits ("Limits" below) before anything is
read; a buffer is the `.glb`'s own chunk, a `data:` URI or a relative file beside the model without `..`, never a
network URI or an absolute path; extensions it doesn't decode (Draco and meshopt compression, KTX2 textures) are
skipped with a warning naming them. A document never supplies shader source: a material graph is data the host checks
and assembles from fixed snippets, and the renderer frees GPU memory past its budget. The loader is fuzzed (`gltf`).

## Limits

Input from peers, revisions and change sets is limited so that one message can't exhaust the stack or loop forever:

| What | Limit |
|---|---|
| JSON nesting of one message from a peer, a revision, a change set or a declared channel, and of a screen file, an include or the state file | 256 levels |
| A number in that JSON (some C libraries' `strtod` stops the program on certain numbers hundreds of digits long) | 40 characters |
| The document, with its live state one level inside it, as revisions build it (a trusted screen file may be deeper; then a revision may not make it deeper still) | 200 levels |
| The live state, as steps build it: the place a `set`, `push` or `call` `into` writes, and the value written there | 200 levels |
| One message on a channel (one line) | 96 MiB; a longer line closes the channel |
| Lines a channel read and the main thread hasn't handled yet (`Delivery::maxWaitingBytes`) | 96 MiB; the channel isn't read meanwhile |
| One message from a peer (`PeerLimits::maxMessageBytes`) | 88 MiB (a revision of 64 MiB of assets, in base64); a larger one gets an error, unread. A remote peer (`net::PeerServerOptions::maxMessageBytes`) stays at 8 MiB unless its host raises it |
| One asset (`maxAssetBytes`, `core/Assets.hpp`) | 32 MiB |
| A command run's errors (`CommandRuns::maxErrors`, `maxErrorBytes`) | 8, each at most 512 bytes |
| What a command run reports it changed (`CommandRuns::maxChangedOperations`, `maxChangedBytes`) | 64 operations and 16 KiB; past either, only the paths, within 16 KiB |
| Command runs kept for undo (`maxUndoableRuns`, `core/Commands.hpp`; `RunUndo::maxBytes`) | the newest 32, and at most 1 MiB of what they changed; a run past 1 MiB can't be undone |
| The person's "Don't run" to one channel before its runs aren't asked (`maxPersonNos`, `screen/src/commands/ScreenCommands.cpp`) | 3, until the host restarts |
| A runner's name in the person's question (`maxShownAuthorBytes`) | 64 bytes, then "…" |
| A run grant (`maxGrantSeconds`, `vcs/src/runs/RunGrants.cpp`) | a year, also when `review.grantsLast` can't be read |
| New assets one revision brings (`maxRevisionAssetBytes`) | 64 MiB |
| Assets of one screen (`maxAssets`) | 1,000 |
| Attachments waiting (`maxAttachments`, `maxAttachmentBytes`) | 32 and 128 MiB, the oldest dropped first; kept for the run only |
| A revision's `run` steps | 1,000 steps, 1 MiB as JSON |
| A sound description (`audio::SoundLimits`) | 1 MiB of text, 16 tracks, 4,096 notes and hits, 32 sounding at once, 10 minutes |
| Messages from one peer, of any kind | 100 a second, 200 at once |
| Changes from one peer (`revision`, `restore`, `revert`, `undo`, `undoPlan`) | 120 a minute, 30 at once |
| Choices of one undo (`drop` and `keep`) | 256 paths together, 1,024 bytes each |
| What an undo's plan lists and walks | 64 later commits and 64 conflicts (the rest counted), values cut at 16 KiB, 65,536 commits walked back |
| Pictures for one peer (`render`): each draws the whole screen, and builds a proposal's and then main's again | 120 a minute, 30 at once, apart from the changes |
| Sent to one socket peer and not yet read by it | 64 MiB; then the peer is disconnected |
| Nesting inside one expression (`{{ ... }}`) | 100 levels |
| A program's binding written as an expression (`maxBindingText`, `lisp/src/compiler/CompilerLoweringParts.hpp`): a `let`'s names and the value a set called on it gives (`(#{:a} x)` writes `x` twice), written in | 4,000 characters; past it the binding is refused, naming its place |
| Where definitions read from files start, kept so an error names its file's line (`keptPlaces`, `lisp/src/program/Document.cpp`) | 65,536 definitions for the process, about 4 MB; past it all are forgotten at once, and an error in one read before says its line within the definition |
| A feature's program | within its manifest's 1 MiB; built with the Lisp build's budget, a build past it refused |
| Feature builds kept (`Composition.cpp`) | 16 per thread |
| `while` loop iterations | 10,000 |
| Items in a `forEach` list | 10,000 |
| `range(n)` | n up to 10,000 |
| A document in another format (A2UI, Adaptive Cards) | 1 MiB, 32 elements deep, 2,000 elements and messages |
| `pad(text, width)` | width up to 10,000 |
| Step lists inside step lists and actions (`if`, `forEach`, `while`, `run`, named handlers) | 32 levels |
| Components using components | 32 levels |
| Computed values reading computed values | 32 levels |
| Panels built inside each other (components and outlets included; a component or a screen inside itself stops here) | 256 levels |
| How long a change animates (Morph: `kit.morphMs`, a part's `morph.ms`) | 0 to 2,000 ms |
| Parts that animate one by one in one change (Morph) | 1,500; past it, the whole window cross-fades |
| A step writing to a list position past the list's end (the positions between become `null`) | 10,000 positions past it |
| A package (`maxPackageBytes`, `format/Package.hpp`) | 16 MiB, refused before it is parsed |
| A package's files (`maxPackageFiles`, `maxPackageFileBytes`) | 1,024, each at most 4 MiB |
| A package's delta and state | 100,000 operations, paths of 4,096 bytes; 10,000 keys of 256 bytes |
| A package's name and description | 80 and 2,000 characters |
| Hints ("did you mean ...") the checker gives in one pass, each comparing the name with the first names that exist | 50 findings, 1,000 names |
| Styles using styles | 17 levels |
| Files including files (`include`, at load time) | 9 levels below the screen file, and 1,024 files read in all (a file two files include is read for each) |
| An included file (`include`; plain files only: no devices or pipes) | 16 MiB; an app's are in its folder or the `shared` folder beside it, once links are resolved |
| Open proposals per channel | 16 |
| Operations in one revision (its compact edits and its JSON Patch), or in one proposal with all its commits; counted before any is applied | 10,000 |
| Values the `copy` operations of one revision copy, in all (a copy of a list into itself doubles it) | 100,000 |
| Members a revision may give one object (a screen file may hold a wider one: a revision may change it, not widen it) | 10,000 |
| A grid's column or row tracks (`columns`, `rows`), and the column, row or span a child's `cell` names | 1,000 (a document asking for more is refused; columns and rows a layout pass makes stop there). Placing a child looks at each of the grid's cells about once |
| A commit named by its id or a prefix of it | 4 to 64 hexadecimal characters |
| A proposal named by `proposal/<n>` | n up to 1,000,000 |
| An approval's head commit | at least 7 characters |
| Undo steps kept by an `editor` (each copies the whole text) | 500, and 256 MiB in all: the oldest go first |
| A font's size (a document can ask for any: a larger one is refused) | 4,096 pixels |
| A font's glyph atlas (a larger font size is refused) | Pages of 4,096 × 4,096 pixels at most, 64 MiB in all (colour pages count four bytes a pixel; below a display scale of 2, the up to four bitmaps of a glyph moved by quarters of a pixel count in it, and past it a glyph is drawn plain) |
| A font file (regular files only: no devices or pipes) | 256 MiB |
| An image file (`image` nodes; regular files only, inside the screen's folder or one the host allows) | 64 MiB |
| A decoded image (from its header, before any pixel is decoded) | 8,192 pixels a side, 4,096 × 4,096 pixels in all |
| What a PNG inflates to while it is decoded (from its header) | Twice its compressed bytes, plus twice its rows at 16 bits and 4 channels, plus 1 MiB; stb_image's buffers can't grow past it, so a small file can't inflate to gigabytes |
| A sound's file (`audio` section; regular files only, inside the screen's folder or one the host allows) | 1 GiB (`audio::Limits`) |
| Encoded bytes in memory a voice plays | 256 MiB |
| How long a file or bytes in memory play | A day: a sound whose length is longer is refused, one whose length isn't known ends there |
| Voices of one audio engine | 64 |
| A URL's stream, buffered and not yet decoded (`maxBytes`) | 8 MiB by default, 64 MiB at most; past it the download stops and the sound plays what it holds |
| A stream's buffers (`PcmStream`, `EncodedStream`) | 2^23 frames; 256 MiB of encoded bytes; a push that doesn't fit is refused whole |
| Sounds a screen declares | 32 |
| A sound's events | A position update every 50 ms at most (250 ms by default); past 1,024 events waiting for the main thread, position updates are dropped |
| A font's GSUB and GPOS lookups, read by the plain-text fast path | A million rules, subtables, lookup records and glyphs; past it, a lookup is treated as unbounded and its text is shaped by HarfBuzz |
| Image files waiting to be decoded | 256; more show nothing |
| Decoded image files kept that nothing shows (least recently used dropped first) | 256 MiB |
| A glyph name an `icon` looks up | 128 bytes; 1,024 names remembered per font |
| Fonts kept that no screen, panel or window uses (`FontCache`, least recently used dropped first) | 32 fonts and 128 MiB |
| Shaped text kept per font (least recently used dropped first) | 4,096 lines of 128 Ki code points in all, 8,192 words of 64 Ki |
| A file of a history on disk, read at start (nothing larger or deeper is written) | 64 MiB, and 256 levels of JSON |
| A pack of a history's objects, written | 16 MiB (more objects go into another pack) |
| A text or key `affrescoui check` matches against a schema pattern (`std::regex` recurses on each character: a longer text is reported as too long to check, a longer key matches no pattern) | 10,000 characters |
| The work of one event (a handler, an action run by code, a timer, `onLoad`, `watch`, a drag's `data`, the state path a `caret`, a `bind` or an overlay writes) or one update, nested handlers sharing the outermost one's (`WorkBudget`, `Expression.hpp`) | 100,000 steps (each `forEach` item and `while` turn is one, even with nothing to `do`); 10,000,000 expression operations (each item a list function visits counts); 64 MiB written into the state by `set` and `push`. Past one, what is running stops with an error naming its place; an update that stops refuses the version that caused it |
| What a program's function does in one event or update | That event's or update's work budget, shared with its steps and expressions, each read of the app costing what its size costs; 20,000 calls on its own stack, and 64 through steps and values, which use the native one. A `try` catches none of these |
| A program loading, when a definition changes | What a build may spend (2,000,000 operations, 16 MiB); its macros and values run then, purely |
| One revision (`Rules::checkRevision`, before any of it is applied) | 100,000 operations, and 16 MiB as JSON |
| A document, without its state (`Rules::validate`, at load and after every revision) | 32 MiB as JSON |
| The state: the document's own, and the live state after a revision (unless it was already larger) | 32 MiB as JSON |
| A scenarios file (`affrescoui test`, `run_scenarios`; an agent can write one) | 1,000 scenarios, 10,000 steps each, 100,000 bytes a `type`, a `wait` of 10 minutes of the scenario's clock and 1,000,000 timer runs in one, 100 moves a `drag`, a `resize` side of 16,384; names of letters, digits, `-`, `_` and `.` (they become file names) |
| A golden image read by an image expectation | An 8-bit RGB or RGBA PNG, not interlaced, of 32 Mi pixels at most and a file of 256 MiB at most; anything else is refused. A golden image or capture is never written through a link |
| Design tokens (`tokens`) | 4,096 tokens, 32 themes, aliases 16 deep (a circle is an error); more is refused |
| Sizes and styles of fonts one document derives (rich text runs) | 32 |
| One label's rich text (`runs`) | 256 runs, 64 Ki code points in all, 2,048 bytes a link |
| Self-repairing change sets (`ChangeSetRepairs`) | 64 installed per screen; a request in words of 4,096 bytes; 3 repairs per change set before it gives up; one repair at a time |
| One debug adapter message (`dap`) | Headers of 8 KiB, a message of 4 MiB (a larger one ends the session); 256 requests waiting, 16 MiB waiting to be written |
| What one debug adapter answer gives the screen (`DapProtocol.hpp`) | 1,000 threads, 500 frames, 1,000 variables or scopes a page, 10,000 breakpoints, 500 completions; 4,096 bytes a value, 1,000 bytes a name, message or path |
| A debug adapter's output events | 200 a second and 1 MiB a second, 64 KiB each; the ones dropped are counted and said once. Forge's debug console keeps 2,000 lines and 100 history entries, and its variables 5,000 rows |
| Items a list, a tree or a table reads | 1,000,000 items, trees 256 deep, 256 cells an item, 256 columns of 10,000 pixels at most, 16 sticky folders |
| Tabs a strip reads, panes a split reads | 10,000 tabs and 1,000 panes (more are ignored); a split's sizes 0 to 1,000,000 pixels |
| A menu inside menus (`menus`, contributed items) | 8 levels: deeper submenus are left out |
| Slow calls (`Screen::onAsyncCall`) running or waiting for a worker at once | 64; more end with an error (`onError`) |
| A curves editor's plot (`curves`) | 4,096 columns, however wide the node: a wider plot draws each column wider |
| A `canvas` (`CanvasType.cpp`) | 10,000 items from the document (a host's model may hold more), 256 levels of detail, 4,096 bytes of text an item, coordinates within 10^9 |
| A `timeline` (`TimelineType.cpp`) | 100,000 keyframes and clips in all; values within 10^12 either side of 0 |
| A `graph` (`GraphType.cpp`) | Positions and the pan within 1,000,000 graph units, nodes 4,000 units a side, 1,000 links a port |
| The syntax engine (`SyntaxLimits`, tree-sitter) | Texts of 16 MiB (larger ones stay plain); a first parse stops after 2 s, one after an edit after 100 ms; 2,048 query matches at once, 200,000 captures a pass, matches starting 512 levels deep at most, 1,024 bytes a predicate reads |
| Leases on a document the document server holds (`Leases`) | 256 in all, 16 per person and 16 per connection (whatever names it gives), an hour each, 256 bytes a target |
| A vector path (`path` nodes and SVG files) | Coordinates up to 1,000,000 either sign (a contour scaled past 10^12 on screen isn't drawn), 64 dash and gap lengths, 65,536 points flattened, 65,536 quads and 16 Mi edge visits a fill or stroke makes (past them, the rest isn't drawn) |
| A response body, a server-sent event or line of a stream, or a WebSocket message the `net` module receives (`Request::maxBodyBytes`) | 8 MiB by default; a larger one fails with `tooLarge` (a WebSocket is closed with 1009) |
| A response's headers, or a WebSocket handshake's answer | 64 KiB and 256 lines |
| Headers a request adds (`checkHeaders`) | 100, 64 KiB in all; no line breaks or NUL, none the transport sets |
| A URL the `net` module reaches | 8,192 bytes; https and wss to an allowed origin, http and ws to the loopback only; no user info |
| Requests in flight to one origin, and started and not finished in all | 6 (more wait), 256 (more fail with `refused`) |
| Bytes a WebSocket holds unsent, and events or messages posted to the main thread and not yet handled | 16 MiB (`send` refuses more), 4,096 (more fail with `tooLarge`) |
| Remote peers (`PeerServerOptions`) connected or opening at once | 32; more are refused with 503 |
| Connections one address may open | 5 a second, 10 at once; more are refused with 429. 4,096 addresses are tracked (past that, those back to a full burst are forgotten) |
| A remote peer's token | 5 s to arrive (as a first message); 8 KiB at most |
| Messages one remote peer sent that the main thread hasn't handled yet | 4,096, and 64 MiB in all; a peer that sends faster than they are handled is closed (1008) |
| A glTF file Modello imports, and each buffer and image file beside it (`GltfLimits`, checked before reading) | 256 MiB; 512 MiB of buffers in all |
| What parsing one glTF file may allocate (`GltfLoad.cpp`) | 46 bytes per byte of the file, and at least 64 MiB; a file that needs more is refused |
| What one glTF file holds | 10,000 nodes 64 deep, 10,000 meshes and primitives, 1,000 materials, 8 Mi vertices, 24 Mi indices, 256 images of 8,192 pixels a side and 16 Mi pixels each, 256 animations of 1 Mi keyframes in all |
| A 3D scene in a document (`SceneLimits`) | 100,000 nodes 64 deep, 10,000 materials |
| A material graph (`MaterialGraphLimits`) | 256 nodes, 1,024 links |
| GPU memory one 3D viewport keeps (`GpuBudget`) | 512 MiB; past it, the least recently used meshes and textures are freed |
| Modello's file list and exports | 200 files listed a folder; an export name of 64 characters |
| A remote peer's upgrade request | 16 KiB and 64 header lines; a larger one is refused with 431 |
| One message from a remote peer, and what waits to be written to it | 8 MiB a message (a larger one closes it with 1009); 64 MiB queued, or a write stalled for 10 s, closes it |
| A request to the listener (`http::Limits`, defaults) | A path and query of 2 KiB (414), 16 KiB and 96 header lines (431), a body of 64 KiB unless its route says otherwise (413); 10 seconds for the head and 20 for the body (408); 200 requests a connection |
| Connections and requests of the listener (`http::Limits`, defaults) | 16,384 connections, 64 of each address that isn't the entry's; 40 requests a second after a burst of 200 for each address (429); 256 requests waiting for a handler (503) |
| A WebSocket or an event stream of the listener (`http::Limits`, defaults) | Messages of 64 KiB, 64 waiting for their handler before the socket isn't read; 4 MiB waiting to be sent; silent for two and a half heartbeats, it ends |
| One run of a server in Lisp (`:limits` in `defserver`, `server::Bounds`) | 200 ms, 10,000,000 operations, 64 MiB; 1,000 records a query (10,000 whatever it says), 100 when the query has no `:limit`; messages of 64 KiB, 32 levels deep |
| What one viewer does on a server in Lisp | 60 runs a minute, 32 watches a connection, 128 different things watched over all connections. Callers take turns: one has 512 jobs waiting at most, and about 2 seconds of the server's time at once, then a quarter of it. A read and a route end at a run's time |
| A live connection (`live::Options`) | 15 seconds to say who it is, 64 calls waiting for an answer |
| Jobs waiting for a server in Lisp (`server::Home`) | 4,096; more are refused |
| A GraphQL document (`graphql::Limits`) | 64 KB, 4,000 tokens, 32 levels, 64 definitions; an operation 1,000 fields, 50 aliases, 16 fields of the root, 10 levels; an answer 200,000 values and 4 MB |
| Conversations of assistants over MCP (`agents::Limits`) | 512, 16 of one person, 8 of one sign-in, 30 minutes unused, 8 calls at once |
| Questions in words (`:ask`) | 6 a minute and 50,000 tokens a day for each viewer unless the app says otherwise, one at a time, 32 waiting; 8 looks; a model's answer of 256 KiB |
| Failed sign-ins of one address (`signin::Options`) | 10 at once, then one every 5 seconds. One code or token has 1,000 sessions |
| A chain of grants (`server::maxGrants`, `signin::GrantLimits`) | 8 long; 100 handed on from one, 8 KiB each |
| A change of a running server (`change::RevisionLimits`) | 512 places, 1 MiB, a message of 2,000 bytes; clients of 4 MiB in all; 16 keys a person. Who doesn't review has 3 proposals open and sends 30 an hour, and waits once 10 are open (`change::ProposingLimits`) |
| A space (`spaces::Limits`) | 64 KiB and 32 files of program, 10,000 records of 16 KiB, a database of 64 MiB; 2,000 runs, a minute of the server's time and 60 changes an hour; 1,000 messages waiting; 256 spaces in all |
| A call to another system (`server::Connections`) | 10 seconds unless its connection says, 2 minutes at most; an answer of 1 MiB, 64 levels deep |
| Telemetry beside the records (`telemetry::TableSink`) | `:keep`, a day unless said; of each table 100,000 records and 32 MiB for each of: what failed, what was refused, the rest; the oldest going first. Of one second, 100 calls and 100 lines of each of the three, then one in 20 |
| Recorded calls (`evidence::Runs`) | 7 days, 10,000 calls, 64 MiB, the oldest going first; 1 MiB one call |
| A request to an app over the web, and a page's messages | 16 KiB and 96 header lines (431), a body of 8 KiB; a message of 256 KiB (1 MiB where the engine may take the page over); 120 inputs a second after a burst of 600, 2,000 of them and 2 MiB of text waiting |
| Connections, requests and pages of an app over the web, for each address | 64 connections (1,024 in all), 40 requests a second after a burst of 200, 2 pages made a second after 20, a token tried every 2 seconds after 10 |
| Sessions of an app over the web | 256 in all, 16 for each address; ended 30 seconds after a page whose script never came, 2 minutes after a visitor's last page closed (10 for someone who signed in), and after half an hour in which nothing was done |
| Where a peer server listens | The loopback, unless `allowRemote` is set |
| Redirects a request follows | 5, within its origin only |
| Retries of a request | 5, GET only, after a network error, 429, 502, 503 or 504; a server's `Retry-After` up to an hour |
| TLS | 1.2 or later; the certificate and the host name are always verified (no option turns it off) |
| What a service program writes (`services`: a JSON-RPC frame or line) | Headers 8 KiB, a body or a line 8 MiB; a larger one stops the service. An error message from it is cut to 1,000 bytes |
| A JSON-RPC service | 256 calls waiting for an answer, 256 subscriptions, 16 MiB waiting to be written to it |
| A `packages` service | 4 calls at once; a package 16 MiB, refused before it is read; names 80 characters, a description 2,000, an author 200; ids a to z, 0 to 9 and `-`, 64 characters |
| A `process` service | 16 runs at once; its input 1 MiB; a line of its output 64 KiB (a longer one arrives in pieces) |
| An `fs` service | 16 calls at once; a file read or written 8 MiB, UTF-8 text only; a listing 10,000 entries; paths that resolve inside its folder only |
| Service calls of one screen (`invoke`, `subscribe`, `respond`) | 1,024 calls running, 256 subscriptions, 256 requests from services waiting for `respond`; a call's `keep` and the events it queues 10,000 |
| A screen's `connections` | 64 connections, 256 operations and messages each; a `timeout` of 10 minutes at most (30 s by default), `retry.times` 5 at most |
| Requests one connection starts (`request`, `subscribe`) | 50 a second; more fail with `refused`. Each also has the `net` module's limits above |
| Headers a connection or an operation declares | Names that are HTTP tokens of 64 bytes at most; never `Authorization`, `Proxy-Authorization`, `Cookie`, `Host`, `Content-Length` or `Transfer-Encoding` (credentials come from sign-in, never from the document) |
| Passes of one GPU surface (`SurfaceFrame::pass`) | 8; a pass and the surface itself at most 4,096 pixels a side; the surface's framebuffer (counted twice, for colour and depth) and its passes 256 MiB in all. Over a limit, the surface is disabled with one logged error |
| Pointer events a GPU surface holds between two renders | 256; older ones are dropped |
| Usage summaries (`affrescoui_launcher --usage`, VERSION_CONTROL.md "Usage"): privacy | Off by default; on only with the host's setting and the person's one-time consent, asked on the terminal (no terminal, no consent). Node ids, action names, screen names, counts and times only: never text, values, the state or pictures. Ids as the document writes them, never evaluated |
| Usage summaries: where they are kept and who reads them | On the device only, in `<data folder>/<screen>.usage.json` beside the "persist" state, readable by its owner only (`0600`); nothing is sent anywhere. Only a peer that may review reads (`getUsage`, MCP `get_usage`) or clears (`clearUsage`) them, and only while they are on: an agent can't grant itself that |
| Usage summaries: bounds | 1,024 node and action pairs, 64 screens, 1,024 controls listed as never used; names of 1 to 64 printable bytes (others aren't counted); counts stop at 10^9; counts not made for 30 days are dropped; a file over 1 MiB isn't read |
| A `search` service | 4 calls at once; 2,000 results by default, 20,000 at most; folders 64 deep; a file replaced in 8 MiB, a replaced text 64 MiB |
| Globs a `search` call or a `.gitignore` gives (`SearchGlob`) | 256 bytes a glob, 64 globs a list; 64 KiB of a `.gitignore` read, 10,000 rules kept |
| A `pty` service | 8 terminals; 64 KiB a write and 1 MiB waiting; 16 KiB an event and 4 MiB a second |
| The `terminal` node | A title of 256 bytes, only with `allowTitle`; 10,000 lines of scrollback; 16 terminals a screen; 64 KiB a `runInTerminal` line |
| What git prints for Forge (`GitLimits`) | 8 MiB of output, 10,000 files or branches, 4 KiB a path |
| A colour theme Forge imports | An id of 40 characters; only `#rrggbb` and `#rrggbbaa` colours are kept |
| The document server's token file (`TokenFile`) | 4,096 tokens |
| The `saveFile` and `openFile` steps | Only after an event and only through the OS's file dialog: the screen names no path and learns only the chosen file's name. JSON of 16 MB written or read; `openFile` takes 1 to 16 extensions and puts the parsed value in state, where the checks of any state value hold |
| The `export` step (`PdfLimits`) | Only after an event, through the OS's save dialog; 2,000 pages, a file of 256 MiB, 64 MiB of embedded fonts and of a page's drawing, 2^26 image pixels in all; a PNG is one node |
| A screen's other windows (`windows`) | 4 windows, each only one the screen's `windows` section declares, showing a node of that screen; they close with the screen |
| Portals (SCREEN_FORMAT.md, "Portals") | 8 per app and 24 per process; each at least 48 by 32 units and at most 80% of the display's work area (else no larger than the app's window); an address of at most 256 bytes and an item identity of at most 128 |
| Backdrop, elevation and momentum (SCREEN_FORMAT.md) | 8 parts' backdrops blurred a frame, a blur of at most 48 units and a saturation of at most 2; an elevation of at most 24; one of four springs, each ending within 2,000 ms |
| Picks (SCREEN_FORMAT.md, "Pointing at a node") | 16 records kept, the oldest going first; a pick of several (`"many"`) keeps its first 4, as many as a request carries |
| A lens's written collection (SCREEN_FORMAT.md, "Shapes: what a collection holds") | 3 or more like siblings; found in time linear in the document |
| The Toolbox's file (`toolbox.json`) | 4,096 bytes; the strip's place as two numbers from 0 to 1 |
| A drawing (SCREEN_FORMAT.md, "Drawing to ask") | 32 strokes of 4,096 points each (points closer than 1.5 units dropped); 8 marks, 3 places and 4 parts a mark; a record of 8 KiB as JSON and its ink of 4 KiB; a hint of 200 bytes; one drawing a request; a `stroke` scenario step of 512 points; `render`'s `sketch` an id of 64 bytes |
| An image of `modules/ui/imaging` (`imaging::Limits`) | 32,768 pixels across and down, and a gigapixel; 256 layers and groups, groups 2 deep |
| Memory of an image's tiles (`imaging::Limits`) | 512 MiB of loaded tiles and mips per image on the CPU (the least recently used go), 256 MiB of resident tiles per view on the GPU |
| Tempera's undo history (`imaging::Limits`) | 200 steps and 512 MiB of changed tiles; the oldest steps go first |
| Tempera's filters, feathers, brushes, fills and lassos (`imaging::Limits`) | A radius of 250 pixels, a brush of 5,000, 64 Mi pixels visited by a fill or magic wand, 100,000 points in a lasso |
| A PNG or JPEG `modules/ui/imaging` reads | 256 MiB, 30,000 pixels across and down and 256 megapixels in all (`imageFilePixels`: a file of half a megabyte can hold a gigapixel of one colour, so only a host raises it), checked from the header before decoding; the pixels are tiled from the decoder's own buffer, never copied |
| A Tempera project file (`tests/fuzz/tempera_project.cpp`) | 4 GiB, a manifest of 16 MiB under the JSON nesting limit; each tile inflated only to its exact size when first used, a damaged one read as transparent |
| Editor connections at once (`net::EditorServerOptions::maxConnections`) | 4, paired or not; another is closed at once |
| nREPL sessions of one editor connection (`maxSessions`) | 16 |
| One message from an editor (`maxMessageBytes`, `maxDepth`, `maxKeys`) | 8 MiB, 16 levels, 64 keys in a dictionary; more closes the connection |
| Messages a second from one editor connection (`messagesPerSecond`) | 100; more closes it |
| Bytes waiting to go to one editor connection (`maxQueuedBytes`) | 16 MiB; more closes it, the main thread never waits |
| Requests of one editor connection waiting to run (`maxQueuedBytes`) | 64, and 16 MiB encoded, keys nothing reads included; more are refused (`too many requests wait`) |
| Bytes read from one editor connection the main thread hasn't taken (`maxQueuedBytes`) | 16 MiB; reading pauses until it takes them |
| Pairing questions refused before an editor server asks no more (`maxRefusals`) | 3, until the host restarts |
| A screen's models (`data::Limits`, `tests/fuzz/data_models.cpp`) | 256 collections, 256 fields a model (nested ones included), 8 levels, 1,024 enum values, names of 64 bytes, 256 migrations of 64 steps, 10,000 seed or imported records |
| A screen's records (`data::Limits`) | A record of 1 MiB, 1,000,000 a collection, a database of 1 GiB; a query gives at most 10,000 records, with 64 conditions, 4 levels of `any`, 1,000 values `in`, 8 sort keys; 100,000 journal entries (the oldest go); a write step at most 10,000 records |
| A CSV import (`data::Limits`) | 16 MiB, 100,000 rows, 256 columns |
| An ICC profile (lcms2, `tests/fuzz/icc.cpp`) | 4 MiB; only a device or colour-space profile of RGB, grey or CMYK over XYZ or Lab is kept, and a conversion that can't be built is refused |

A revision's operations are applied before any permission rule judges them, so the limits on revisions above
hold for every peer, whatever the rules allow it. JSON from outside the app (`parseUntrusted`) is read in time in
proportion to its text, however many keys an object has, unless its keys are chosen to collide (Known gaps). A
document's `settings` section is checked the same way, at load and after every revision: a setting that is also a
group of settings (`editor` and `editor.fontSize`) is found in one pass over the keys, so a 32 MiB document of small
settings takes a fraction of a second, not minutes.

A document's numbers are floats of any size, and a size, an index or a step count computed from one is clamped before
it becomes an integer, since a float past the integer's range makes the conversion undefined behaviour. A `tabIndex`
of `1e30` is the last in the tab order, a list `1e30` pixels tall pages to its last row, and a curve under a view box
a millionth of a pixel wide is drawn with at most 64 lines a bend. A sign-in provider's `expires_in` and `interval`
are clamped the same way. A call's `timeout` is cancelled when the call ends
first, so many short calls with long timeouts leave no timers behind.

Log messages are escaped before they reach the log sink: control characters become `\n`, `\x1b` and so on, the C1
controls (U+0080 to U+009F) `\u0080` to `\u009f`, and a backslash `\\`. So text from a peer or a document can't forge
a log line or send escape sequences to a terminal, and an escape in the log always stands for a control character,
never for text that looks like one.

## CI and releases

The workflows in `.github/workflows/` run a pull request's code as untrusted:
- they run on `pull_request`, never `pull_request_target`, with a read-only token and no secrets, and the checkout
  keeps no credentials;
- every action is pinned by its commit (Dependabot proposes updates), and every Python tool CI installs is pinned by
  hash (`--require-hashes`); the C++ dependencies are fetched by URL and SHA-256;
- the fuzz corpus in the Actions cache is written only by the long checks the maintainer runs, never by a pull request;
- the labels that accept a change in pixels (`visual-change`) or speed (`perf-change`) are set by the maintainer.

The quality gate reads its rules (`.clang-tidy`, the thresholds, the coverage floor) from the base, so an honest
change can't loosen what judges it. A pull request can still change the workflows and the scripts that run them
(`.github/`, `tools/quality/`, `tests/perf/`, `tests/render/`, `tests/fuzz/`), and its checks then run its own
version: a green check on such a pull request says nothing until someone has read that part of it.

A release is made only from a tag `v*`, which only the maintainer can push. It builds in a fresh run,
with no cache, and makes a draft: the archives, `SHA256SUMS` and build-provenance attestations signed through the
run's identity. Nothing is published anywhere but GitHub.

## Known gaps

These are not protected today. They are stated plainly so that you can decide what to expose. Each has a tracking
line, `Tracking: G-NN`: the number stays the same while the gap is open, and the change that closes it names it and
removes the gap from this list.

- **A signed-in token is as safe as the process.** Anything running in the host process can read the tokens in
  memory, and anything the person runs can ask their secret store for the refresh token (the system may ask them
  first). The browser flow's listener accepts the first answer that carries the right `state`: another program of the
  same user that learns the authorization URL could race it, though PKCE keeps the code useless without the verifier. Tracking: G-01.

- **A handler of the listener has no time limit of its own.** One that never returns keeps its thread, and once all are kept the
  server answers 503. What a server program runs is bounded inside the interpreter. Tracking: G-37.
- **An undo asks no rule again.** Whoever ran a command with `:undo` can take it back: the records return to what they
  were, which the rules allowed then, though a rule might refuse the same change today. It is refused when anybody has changed
  them since, or when `:while` no longer holds. Give a command `:undo` only where going back is always allowed. Tracking: G-38.
- **A signed call can be sent again.** A route's `:verify` covers the body alone: no time, and no header. Somebody who saw one
  such call can repeat it, with another event id too. Make what the route runs bear being done twice, as Osteria's rule about
  a paid order does, and keep the calls behind TLS. Tracking: G-39.
- **A code, a token and a session belong to whoever holds them.** None is bound to a device, and a session's secret doesn't
  change while it lasts. Keep their time short, and take back what was lost: it ends at once. Tracking: G-40.
- **A server's files aren't encrypted.** Its records, recorded calls, telemetry and history are plain files for the user that runs
  it, and the key that signs grants is beside them. Encrypt the disk if the machine may be taken. Tracking: G-41.
- **A model's `:budget` counts nothing without a price.** No infrastructure document gives one yet. What bounds what a model
  costs is the number of questions and of tokens for each viewer. Tracking: G-42.
- **Apps the Launcher opens share one process.** Every app opened from the Launcher runs in the Launcher's process
  ("Apps the Launcher opens share its process"): their grants, data, sockets and assistants are kept apart, but not
  their memory, so a memory-safety bug one app can trigger reaches the others and the Launcher's grants, and a crash
  or a freeze in one closes or stops every window. Open an app on its own (`affrescoui_launcher <app>`) to keep it in a
  process of its own. Tracking: G-33.

- **A device's page loads over plain HTTP.** Someone who alters the local network's traffic while a phone opens an app
  can replace the page before the encrypted link starts, and take the code's secret with it; the encryption can't
  prevent that ("Your other devices"). An installed app on the phone, or a certificate it trusts, would close it.
  Tracking: G-35.

- **Services aren't sandboxed.** A program the host allows (`allowProcess`) runs with the user's rights, and a
  JSON-RPC service may do whatever its program does once started; `fs` keeps paths inside its folder, but a program
  writing to that folder at the same time could swap a folder for a link between the check and the use. Grant only
  programs and folders you trust the screen with. Tracking: G-02.
- **`inspect` can't open a whole app that includes the shared folder.** Away from where it is installed, a kind `app`
  package's files that include the shared folder beside them don't open, so `affrescoui inspect` (without `--app`) and
  the Launcher's review check them against their base only when they are installed: `install` refuses them then, and
  writes nothing. Tracking: G-32.
- **Who is at the other end of a declared channel isn't checked.** The user check applies to connections a host
  accepts (`listen`, `SocketServer`). A screen's `channels` connect out to a socket, and the library doesn't check
  who listens there, nor the directory of that socket or of one an embedding application passes to `listen`. Tracking: G-03.
- **An app's channel to its own host is a reviewer of its own screen.** The stock host confines a screen's channels
  to its own socket folder (above), and a channel on `studio.sock` has the author `studio`, a reviewer: a screen
  allowed the `channels` capability can accept its own proposals, though never what only the person accepts. A
  per-run secret that only the host's own peers hold, or a lower author for a connection from the host's own
  process, would close it. Tracking: G-27.
- **The user check on Windows goes by process id.** The peer's process could exit and its id be reused between the
  connection and the check, a narrow race. A process of the same user that runs elevated may not be inspectable from
  a non-elevated host, and is then refused. Tracking: G-04.
- **The rate limits are per peer.** Over local sockets nothing limits how many peers connect, and each new
  connection gets fresh limits (remote peers over WebSocket are capped in number and in connection rate, "Limits"
  above). A channel's reader thread hands each line to the main thread, but stops reading while 96 MiB of its lines
  wait there, so a peer that sends faster than the main thread handles them is held back by its own connection: the
  host holds at most about twice that for it, and a thousand connections can still hold a thousand times as much. The
  rate and size checks themselves run on the main thread. The open-proposal limit caps waiting
  proposals, and the change rate caps how often they are pushed. Each connection also takes a file descriptor and two
  threads: a peer that opens enough connections to use up the descriptors makes the server's accepting thread retry
  without pause until one is closed, and one that uses up the threads stops the app (a thread that can't be started
  ends the process). Tracking: G-05.
- **Large revisions.** A message can be up to 88 MiB from a local peer (8 MiB from a remote one), so a revision can
  still be large, and so can the lists it puts
  in the state, which the screen may render as one panel per item. A long text costs in proportion to its length,
  but a line longer than a font keeps shaped (128 Ki code points) is shaped again every time it is drawn or measured:
  a label of a million characters on one line takes a fraction of a second each time. The limits above bound what
  one revision costs, not to nothing: 10,000 operations that each add to an object of up to 10,000 members took
  about 0.4 s to prepare (Release, Apple silicon), a revision that waits for review is prepared twice, and a peer may
  send 30 changes at once. Reads have only the message rate: `diff` looks up each key of an object among the
  other's, so diffing an object takes time in proportion to the square of its members. A process or stdio channel
  the host opens isn't a peer: it isn't held to these limits, and the host writes to it on the main thread. Tracking: G-06.
- **A revision of many operations costs operations times the document.** Each operation is applied to the whole
  document as it stands: a `#id` path is looked up, and an operation that adds a node without an id collects every id
  of the document to name it. A revision of 8,000 operations that each add a node without an id takes about 6.6
  seconds on the main thread; give nodes their ids, or add them in one operation. Tracking: G-07.
- **Nested components and repeats multiply.** Each use builds its component's node: a component that uses another
  twice, 25 levels down, builds 2^25 panels, and a `repeat` over 10,000 items inside another builds 100 million. The
  depth limits above hold, but nothing limits how many panels a document builds. Tracking: G-08.
- **The name a peer gives itself isn't limited.** The part after the slash in `agent/<name>` is any text up to the
  message size, line breaks included. It is shown to the other peers (`from` on a relayed request, `author` in the
  history) and to the agents that read them; only the channel before the slash says who sent it. Tracking: G-09.
- **The work budget bounds one event, not a stream of them.** An event stops after its steps, operations or bytes
  (above), which takes well under a second of work in a Release build. But `after`, `debounce` and `every` schedule
  more events, each with a budget of its own, and nothing caps how many are waiting; and across events the state can
  keep growing by up to 64 MiB each: only a revision is held to the state's 32 MiB. Values an expression computes
  are bounded by its operations, not by their size (a `let` that doubles a text at each of many nested nodes still
  builds a large text). A revision that adds steps can cause this. Steps live in `/actions` and also inline: in event handlers on
  nodes, components and templates, and in `onLoad`, `watch` and `keys`. An `ask` rule on `/actions` alone doesn't
  cover them; only allow agents the parts of a screen that hold no steps (the templates allow agents nothing, so
  every change of theirs is reviewed). Tracking: G-10.
- **A revision or a command run can change the state control steps read.** Neither can add, move or newly trigger a
  control step, but each can change the state their expressions read. Data rules judge a run's changes by effect, so
  the same `never` paths keep runs out. A screen with its own `accept`, `restore`, `call` or `send` steps
  should deny agents the `/state` paths those steps read. The same holds for a menu, dialog, toast or quick pick the
  screen already feeds from the state: a revision can change the items it runs (a quick pick keeps its recent items
  in `/state/<name>/recent`), so deny agents those paths when the screen has actions that control changes. Tracking: G-11.
- **A revision can add a `copy` step.** `copy` puts text on the system clipboard, and it isn't a control step: an
  allowed revision can make a button, or a timer, copy text the user didn't choose, which they may then paste into a
  terminal. A proposal being previewed runs its timers too, so this can happen before anyone accepts it. Review
  changes to handlers and timers before accepting them. Tracking: G-12.
- **A revision can point a font at any file.** `fonts.<name>.file` can be changed by a revision, and the app then
  reads that file, if it is a regular file of at most 256 MiB, and parses it as a font; the error a peer gets back
  says whether it could be read. The parsers are FreeType and HarfBuzz, which OSS-Fuzz fuzzes all the time, and far
  more hardened than stb_truetype was; still, a malformed font is untrusted input to C and C++ libraries, and the
  `text` fuzz target here fuzzes the text, not the font files (`lookups` fuzzes the GSUB and GPOS tables the fast
  path for plain text reads itself). Below a display scale of 2 glyphs are hinted lightly, so FreeType's hinting code
  (its auto-hinter, or the font's own hinting) also runs on the font's outlines there. A picture of a proposal
  (`render`) loads the proposal's fonts, and any peer may ask for one, so the font a proposal names is read and
  parsed before a reviewer looks at it. Fonts no screen uses are bounded (the limits above),
  but the fonts the current document declares are all kept, however many it declares: only the document's size
  bounds them, and each costs at least its first atlas page (up to 16 MiB for very large sizes). Tracking: G-13.
- **Image files are decoded by stb_image.** A revision can point an `image` node at any file inside the screen's
  folder (and the folders the host allows), and the app decodes it, as PNG or JPEG, on a worker thread. Files
  elsewhere are refused, the path resolved with symbolic links followed, so a revision can't show a picture from
  anywhere on the disk; a host that allows a folder (`Screen::allowImageDirectory`) allows every picture in it to
  agents, and a picture of a proposal (`render`) decodes the files the proposal names before a reviewer sees it.
  stb_image is small and widely used but not hardened like libpng: its input is bounded (the limits above,
  read from the header first) and fuzzed (`image`), and only PNG and JPEG are compiled in. Font files are not held
  to folders yet (the gap above). Tracking: G-14.
- **Errors can name files by their full path.** An image or font that can't be read is reported to peers with its
  resolved path, and the MCP server can pass on a system error that names one, so a peer can learn where the screen's
  files are on the disk. Tracking: G-15.
- **Image files are checked by path, then opened.** A file inside an allowed folder is resolved and checked, then
  read by a worker thread, so whoever can write that folder can swap it for a link in between, or put a hard link
  there to a file elsewhere; this needs write access to the folder. An image that fails to decode isn't remembered,
  so it is read and decoded again each time it is asked for. Tracking: G-16.
- **Scratch folders are made private just after they are created.** The folders `render`, `test` and pictures of
  proposals draw into are created under a random name in the system's temporary folder, then limited to their
  owner: under a umask of 000 another user could put a file there in between. Tracking: G-17.
- **A grid's children aren't limited.** Placing one looks at each of the grid's cells about once, up to a million
  for a grid of 1,000 tracks a side, so a revision that adds tens of thousands of children to a full grid makes each
  layout slow. Tracking: G-18.
- **Keys chosen to collide.** `parseUntrusted` indexes an object's keys by a hash with no random seed, so a message
  whose keys were made to collide could take time in proportion to the square of its keys (not demonstrated). Tracking: G-19.
- **A history on disk is only as safe as its folder.** Anyone who can write the data folder can write a history
  whose hashes are valid. The checks above hold, but deny rules aren't replayed for each commit on `main`, so such a
  history can contain changes the deny rules would have refused, as long as its head passes the revision check. This
  is the same trust as the state file's. A screen loaded from a string (`fromString`) keeps its history in memory
  only, and it is lost when the host quits. Tracking: G-20.
- **A commit's delta isn't covered by its id** (it says how the commit is kept, not what it is). The document deltas
  rebuild is checked against the commit's tree whenever it is rebuilt, and `main`'s head when a history loads, so a
  damaged delta stops that rebuild with an error; but a delta written by hand that rebuilds the right document can't
  be told from one the program wrote, which is the trust above. Tracking: G-21.
- **Windows is new.** The socket channels run on Windows through Winsock's `AF_UNIX`, with an owner-only access list
  on each socket file and the peer's user checked through its process. CI builds it and runs its unit tests, but
  that job may fail without failing CI, and its window tests, rendering check and fuzzing don't run there, so it is
  far less tested than macOS and Linux. Tracking: G-22.

- **Sound files are decoded by miniaudio's decoders** (dr_wav, dr_flac and dr_mp3, single-header C). A file in an
  allowed folder or a URL the host allows can hold anything, and it is decoded on the audio thread or a stream's
  own. The input is bounded (the limits above), read through the module's own bounded file system, compiled with
  `-fwrapv`, made finite before it is mixed, and fuzzed (`audio`), which found a parser hang, a signed overflow and NaN
  samples, all handled; but these decoders are not as hardened as the system's. Ogg Vorbis isn't built in for this
  reason (stb_vorbis has had memory-safety bugs on crafted files). As with images, a sound file is checked by path,
  then opened. Tracking: G-26.
- **Dependencies aren't scanned for known vulnerabilities.** Every third-party component is pinned by version and
  SHA-256 and listed in the SBOM each release carries (`cmake/dependencies.json`), and Dependabot proposes updates to
  the workflows' actions; but no job matches the pinned versions against vulnerability databases, so a known flaw is
  found only when someone looks. Tracking: G-25.
- **An editor's pairing question shows only the first text.** The person reads what the connection first asks to
  run; what it sends after a yes runs without being shown, until it disconnects, as a terminal runs what is typed into
  it. The question says so. Tracking: G-29.
- **Who connects to an editor server isn't checked.** The server listens on 127.0.0.1, which any program of any user
  on the computer can reach, unlike the host's sockets, whose peer's user is checked. Only the person's yes pairs a
  connection, and three refusals end the asking; on a shared computer, a question you didn't expect is a reason to
  say no. A host ended by a signal leaves `.nrepl-port` behind; the next start replaces it. Tracking: G-30.
- **A command run can set off the file's own handlers.** A `watch` of the screen's file, or a node's `onShow`, that
  the state a run changed sets off runs as its own author's, not as the runner's (above, "A state change is no
  authority"), as when a revision on `/state` sets it off. A control step there still needs the person's own press,
  but a service write the handler makes isn't the person's to approve; keep such handlers off state a run may change.
  Tracking: G-31.
- **A pick kept in the state is as readable as the state.** A `pick` step's `into` writes the record into the state,
  and a peer whose data rules leave that path readable reads it, though `getPicks` refuses that peer and its `request`
  comes without `picks`. Where the person points can tell what they look at: keep such a path out of what a limited
  peer may read. Tracking: G-28.
- **`slice` cuts a text by bytes.** The text it gives can end inside a character, which isn't valid UTF-8. Lists
  and Morph key their rows by such a text, but a document or a state that holds one can't be loaded again: a
  repository built from it refuses it. Cut texts that may hold more than ASCII another way. Tracking: G-36.
- **A reopened portal goes back where it was.** Its place in `portals.json` is kept within bounds, and its size within
  the display's work area, but its place isn't checked against the displays there are now: a portal left on a display
  that has since gone reopens off every screen. With the app's window closed, the app then runs on with nothing of it
  in sight: on macOS its Dock icon brings the window back, elsewhere only ending the process does. Tracking: G-34.
