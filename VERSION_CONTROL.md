# Version control: a history and approvals for a live app

AffrescoUI apps can be changed while they run, by the app itself, by the user, or by outside programs such as an AI agent.
Version control is what makes that safe enough to use: **who may change what, who approves it, what happened, and how to
go back.** It is built into the engine, so every app gets it.

It has two halves:

- **The history:** every applied change is a commit named by its SHA-256 (`a3f9c21` for short). `main` is the live
  branch, what the app shows, and it only grows. A **proposal** is a branch (`proposal/<n>`) its author can keep
  updating; accepting it makes a merge commit whose author is the proposer and whose committer is the reviewer. `log`,
  `diff`, `revert`, `restore` and names like `HEAD~1` work as their names say, and a run of commits exports as a change
  set ("plugin").
- **The approvals:** `allow`, `ask` and `deny` rules like `agent(#board)` in the screen file, where deny beats ask beats
  allow and anything else asks; modes `default`, `acceptEdits` and `plan`, set by the reviewer; **Always allow**, which
  accepts and allows that kind of change until a reviewer revokes it; and **Reject** with a reason, which the agent hears
  and can propose again.

## Revisions
A revision is one change to the running screen:

```json
{ "author": "mcp/claude-code", "message": "Add a filter to the task list", "parent": "a3f9c21",
  "add": { "#taskList/children/0": { "id": "filter", "type": "textarea", "bind": "state.filter" } },
  "set": { "/state/filter": "" } }
```

- Changes are written as **compact edits**: `set` (replace, or add where nothing is yet), `add` (insert; `/-` appends),
  `remove` (a list of paths) and `move` (from → to), applied in that order. Or as standard **JSON Patch (RFC 6902)**
  in `patch`, applied first, when the order of operations matters. Either way they are stored as plain JSON Patch, so
  history, diffs, reverts and change sets have one form.
- Operations apply one at a time. Paths can address nodes by **id** (`#taskList/...`, or `#filter` for the node
  itself), so they survive layout changes, even nodes an earlier operation in the same revision added. `/state/...`
  changes live data; everything else changes the document (layout, styles, actions, components, screens, fonts,
  colors).
- **Atomic:** if anything is wrong, nothing changes, and the error names the operation, the place and a hint:
  `revision.patch[0] (set #nope/color).path: no node with id 'nope' (did you mean '#note'?)`.
- **Ids in the commit:** a node the revision adds without an `id` gets a readable one (`label-blocked`), and a node
  that replaces another keeps that one's id. The stored patch has them, so history, diffs, reverts and change sets
  always show them. A revision that gives a node an id another node has is rejected (the checker's finding).
  `DocumentRules::nameNodes` and `pathHint` are the format's hooks for both.
- **Checked:** a revision that refers to something the screen doesn't define (a state path, a variable, an action, a
  style, a component or its parameter, a font, a colour, a screen), or whose expressions don't parse, is rejected
  before any reviewer sees it, with each place and a hint: `revision: the checker found: root.children[2].text:
  'state.cardz' doesn't exist (did you mean 'state.cards'?)`. Only what the revision brings in counts
  ([SCREEN_FORMAT.md](SCREEN_FORMAT.md), "Errors").
- **`parent`** (optional): the revision it was based on, as a number or a commit id. If `main` has moved on, it is
  rejected as a conflict.
- **`proposal`** (optional): push onto your own open proposal instead of opening a new one.

## Assets
A revision can bring files and make something happen once: what a person asks for when they say "load this song" or
"a sea with the moon at night to paint on". Both are reviewed by the person, always.

- **`assets`**: `[{name, type, text}]` (SVG, JSON, text, a sound description), `{name, type, data}` (base64) or
  `{name, attachment}` (a file the person attached). Each becomes an operation `add /assets/<name>` with
  `{type, size, sha256}`, first in the stored patch, and its bytes a **blob** named by their SHA-256. The manifest is
  part of the document, so the commit id covers every asset's hash, and history, diffs, reverts, restores, proposals,
  previews (a proposal's assets show while it is previewed), rebases and blame cover assets as any other change. A
  patch may remove an entry, or put one back whose bytes the history holds (a revert, a restore); naming bytes it
  doesn't hold, or the wrong size or type, is refused. Names, types and bounds: SCREEN_FORMAT.md, "Assets".
- **`run`**: steps run once on the live screen when the revision lands on `main`: when its proposal is merged (the
  merge commit carries its commits' steps, in order), never while it is previewed. They are kept in the commit, and
  its id covers them (`CommitInfo::run`); a restore or a revert is a commit of its own and never runs them again, nor
  does loading the history.
- **Only the person accepts** such a change: a revision with assets or `run`, or one that changes the `audio`
  section or makes a node show an asset (`DocumentRules::personLines`), is a proposal whatever the rules, grants or
  mode say, "Always allow" can't remember it, and only the channel `user` (the screen's own review steps,
  `Screen::acceptProposal`) accepts it, never its author. The proposal lists `assets` (name, type, size), `run` and
  `person` (why). The app's own commits and the person's own revisions aren't asked. Every other capability
  (`services`, `permissions`, `connections`, `channels`, `persist`, `images`, `points`) stays protected as before.
- **On disk** the blobs are files of their own, `blobs/<ab>/<cd…>` (never packed), written before the commits that
  name them, hashed again when read, and refused if damaged; a history whose `main` or open proposals name a blob
  that isn't there, of its size, isn't loaded. Blobs of rejected proposals stay, like their commits.
- **Attachments**, the person's files (an `attach` step, a drop, `Screen::attach`), wait in memory for this run only
  (32, 128 MiB), checked like assets; agents see their metadata in the request and name them in `assets`, which copies
  the bytes into the history.
- **Change sets** carry patches only: an exported change set that adds an asset doesn't apply elsewhere, since the
  other history lacks its bytes.

## Commits and `main`
Every applied change is a commit on `main`. A commit records the document (kept as a delta from its parent's: see
"History in proportion to the changes"), its parents, the author (who wrote
the change), the committer (who applied it: the author, or the reviewer who accepted it), the time, the message and
the patch (compact edits written out as JSON Patch). Its id is the **SHA-256** of all of that, parents included, so an id stands for exactly one
history.

- Revision **numbers** are positions on `main`: `0` is the file as loaded.
- A revision can be named by its number, its commit id or any unique prefix of 4+ characters, `main` / `HEAD`,
  `HEAD~2` (two back on `main`), or `proposal/3` (that proposal's newest commit).
- `main` is append-only. Undo, restore and revert all add commits, so the history is an **audit log** nobody can
  rewrite, including the reviewer.
- The live state (`/state`) is data, not code: commits keep the document, and state changes aren't undone (an undo
  takes back a commit's own change to it only while nothing changed that part since, in the run that made it).

## Permissions: allow, ask, deny
The screen file decides, in a `permissions` section that no revision can change:

```json
"permissions": {
	"allow": ["studio"],
	"ask": ["agent(/actions)"],
	"deny": ["*(#statusBar)"],
	"reviewers": ["studio"]
}
```

- A rule is `author` or `author(pattern)`.
  - **author**: `*` (everyone), a channel name (`agent` covers `agent/claude-code`), or a full name.
  - **pattern**: what the rule covers, with everything inside it. A JSON Pointer (`/colors`, `/state/cards`), a node
    (`#board`, `#board/children`), with `*` for one segment (`/actions/*`). A trailing `/**` means the same as none.
    No pattern covers the whole screen.
- **Precedence:** a matching `deny` refuses the revision. Otherwise a matching `ask` sends it to
  review. Otherwise it applies only if `allow` rules (and grants, below) cover *everything* it changes. Anything else
  is reviewed. Without a `permissions` section every change applies and anyone may review.
- **Rules judge what a change does, not how its patch is written.** The engine compares the screen before and after.
  A protected node that ends up identical wasn't changed, even if its siblings moved. A change to it is caught even
  when the patch replaces a whole parent list. And a change outside the allowed areas is caught even if the patch
  never names it.
- **Locked nodes:** `"locked": true` on a node is short for `deny: ["*(#id)"]`. Deny rules hold for everyone,
  including the app's own changes and the reviewer.
- **Protected controls:** no revision may change `permissions`, or add or alter steps that control changes (`accept`,
  `reject`, `preview`, `endPreview`, `restore`, `revert`, `undo`, `patch`). Otherwise an agent could hide an "accept"
  inside a button and approve itself. Nor may it move one to another trigger (from a button into a timer), or add a
  way to run one: a `run` or a handler that names an action with control steps, an action outside the document (the
  application's native actions), or a computed `run` (`{ "run": "{{state.name}}" }`). That includes a use of a
  component that runs the actions a parameter names (its `"runsActions"`, as the kits' menus, toolbars and dialogs
  declare) with that parameter computed.
- **Protected capabilities:** no revision may change `channels` (the programs the screen talks to) or `persist` (what
  it writes to disk), or add or alter `call`, `send` and `connect` steps. An agent can rearrange how the app uses the
  outside world, never give it new access to it.
- **Authors are assigned by the channel.** A program on a channel is that channel's author (`studio`, `agent`),
  whatever it calls itself. The host decides that, e.g. by which socket a peer connects to. The name a peer gives
  itself is kept after a `/` for display (`agent/claude-code`), and it is chosen by the peer. Give rules to channel
  names: those are the trusted part.
- **Reviewers** (`reviewers`) are the authors who may decide on proposals, set the mode and revoke grants. Without a
  `permissions` section anyone may; with one, only those listed.

### Budgets
`permissions.budgets` caps how much one author changes at once: the most nodes it may add, remove and change in one
revision, and in one proposal, which is judged whole when it merges.

```json
"budgets": [
  { "author": "agent", "added": 20, "removed": 5, "changed": 50 },
  { "author": "role:design", "changed": 10, "over": "ask" }
]
```

- `author` is a rule's author without a pattern: `*`, a channel, a full name, or a role (`role:design`, below).
- Nodes are counted by id, before and after, in `root`, `screens` and `templates`: a node is changed when its own
  keys differ (not its children), however the patch was written.
- Over a budget the change is refused (`"over": "deny"`, the default) or sent to review (`"over": "ask"`). The reason
  names the budget: `over the budget "agent: 20 added, 5 removed, 50 changed": 21 new nodes, at most 20`.
- A budget applies to changes that would apply on their own; a change that already goes to review is judged by its
  reviewers. Deny rules still come first.
- At most 64 budgets; each limit is between 0 and 100,000.

### Data rules
`permissions.data` says which paths in `state` and in the sections an author may read, write, or never touch:

```json
"data": [
  { "author": "agent", "read": ["/state/cards", "/state/board"], "write": ["/state/cards"],
    "never": ["/state/token"] }
]
```

- `read`: if given, the only paths of their part (`/state`, `/colors`...) the author reads; its `write` paths are
  readable too. `write`: if given, the only paths of their part it changes. `never`: paths it neither reads nor
  changes. Paths are JSON Pointers, `#id` nodes or `*` patterns, as in rules; state is at `/state`.
- **Writes are judged by effect**, like every rule: a change to a path outside `write`, or to a `never` path, is
  refused with the rule (`data rule: 'agent' may never touch /state/token`), even when the patch never names it.
- **Reads are masked.** An author whose reads are limited gets the screen and the state without what it may not read
  (array elements read as `null`, so positions stay). It can't ask for a diff, its files, export, render, evidence or blame of
  the whole screen, and proposals it sees list no changes. A revision that names an unreadable path (a `test` or a
  `copy` from it would tell its value) is refused.
- **Records:** a screen's records (its `models`, SCREEN_FORMAT.md, "Data: models and records") are never in a
  revision; an author other than the person writes them only through reviewed write steps, and only where its data
  rules let it write `/data/<collection>` (`/data` or `/data/*` for all; `never` refuses them).
- At most 64 data rules, each with at most 64 paths of at most 256 bytes.

### Policy tests
A `*.policy.lisp` file beside a screen holds example revisions, their authors and what they should get:

```lisp
{:screen index.screen.lisp
 :roles {"agent/claude-code" design}
 :cases [{:name "the agent recolours a card"
          :revision {:author agent :set {"#card1/color" "#1e293b"}}
          :expect allow}
         {:name "21 new panels" :revision {:author agent :add {"..." {}}} :expect deny :reason "over the budget"}
         {:name "the agent moves a card"
          :run {:author "agent/claude-code" :command moveCard :arguments {:card c1 :to done}}
          :expect allow}]}
```

`affrescoui policy test <files> [--json]` judges each revision against the screen as it is (nothing is applied) and
compares `allow`, `ask` or `deny`, and a part of the reason if given. A case has a `revision` or a `run`, never both: a
run names its `author`, a `command` and its `arguments`, which are checked as a peer's would be, and is judged by the
screen's `permissions.run` (Running commands) without running; it expects `allow`, `ask`, `person` or `deny`, and an
unknown command or wrong arguments are a `deny` that says why. Exit codes are those of `affrescoui test`: 0 all
passed, 1 a case failed or a file is malformed. CI runs every `*.policy.lisp` in the repository, and each template has
one. The MCP server explains a denial with the rule that matched.

### Roles
A role says what an author is in this run for (`design`, `data`, `builder`), and rules, budgets and data rules can
name it as `role:design`.

- **Only the host or a reviewer sets a role** (`setRole`), never a revision, and nobody sets the role of their own
  channel. An agent can't give itself one.
- Roles last for the run; a policy test file gives its own (`"roles"`). `role:` never covers a reviewer's decisions
  or a grant.

```json
{ "type": "setRole", "id": 7, "author": "agent/claude-code", "role": "design" }
```

### Devices
A phone or a tablet the person opened the app on (SCREEN_FORMAT.md, "Devices") is the author **`device`**. What it
does is of two kinds, and only one is a revision:

- **Using the app** (a record added, a shared state place set) is the person's use of it, as on the desktop. It makes
  no commit and asks nobody.
- **A change of the app itself** (its layout, its actions, its program) is a revision by `device`. It becomes a
  proposal and waits for the person at the desktop, whatever the mode, an `allow` rule or a grant say; a `deny` rule
  refuses it, and the sections no revision may touch stay closed to it.

`device` is never a reviewer, whatever the rules say: a device can't accept or reject a proposal (its own or
another's), change the mode, give a grant, set a role or start a preview. Every device has this one name, so a rule
for `device` covers them all. A request typed to the assistant on a device is a request like any other, and the
agent's proposal waits at the desktop. An app that wants none of its program changed from a device says so:

```json
"permissions": { "deny": ["device(/program)"] }
```

**`data` rules hold for `device` too**, for the use of the app as for its changes: what it may not read is in nothing
it is sent (the document, the state, the records, a commit), and what it may not write is refused.

```json
"permissions": { "data": [{ "author": "device", "never": ["/state/accountNumber", "/data/salaries"] }] }
```

A program's text is hidden from a limited author unless `read` names it, and a device can't show an app without it. So
in an app that is a program, a rule for `device` also says `"read": ["/program", "/state"]`. A device limited this way
gets the app's new versions without their messages and without who wrote what. The value a hidden place begins with is
taken out of its `defstate` (`(defstate token nil)`); an app that gives it where it can't be taken out, in a macro, isn't
shown on the device.

**What a device wrote never decides.** A proposal's id, a head, a mode or a role that a device wrote is refused by the
steps that review (`accept`, `reject`, `restore` and the others), also when the person at the desktop presses
(SCREEN_FORMAT.md, "Devices").
A `deny` rule for `device` at a place of the state refuses its writes there as well.

### Leases
Several agents at once claim the parts they work on, so one doesn't undo another's work:

```json
{ "type": "lease", "id": 8, "author": "ada", "target": "/state/columns/0", "seconds": 300 }
{ "type": "leased", "id": 8, "target": "/state/columns/0", "seconds": 300 }
```

- `target` is an `#id` or a JSON Pointer; `seconds` is 1 to 3600 (300 by default). Asking again renews it;
  `release` ends it, and so does the holder's connection closing or the time running out.
- **A revision that changes another holder's part is refused, naming the holder:** `permission denied: 'agent/ada'
  holds a lease on /state/columns/0; wait for it to end`. Judged by effect, like every rule. A part already leased by
  someone else, or overlapping one, can't be leased.
- **A lease can't reach beyond its holder's rules:** a part the holder may not change at all is refused. One name holds
  leases on one connection only.
- A reviewer ends anyone's lease (`endLease`, with `target`). Every `review` message carries `coordination`: who is
  connected and their role, the leases with the seconds left, and the roles. A reviewer's client shows it, and ends a
  lease or gives a role with `endLease` and `setRole`; the MCP server has `lease_part`, `renew_lease` and `release_part`.
- At most 256 peers and 256 leases, 16 per holder and 16 per connection; targets are at most 256 bytes, holder names 64.

### Usage
Usage summaries say which controls people use, so whoever improves a screen can see what runs, what fails and what
nobody touches. They are **off by default**: `affrescoui_launcher --usage` switches them on, and the host asks the person
once, on the terminal, whether to count (without a terminal or a "yes", nothing is counted; the answer is kept).

- Counted per node id and action (`onClick`, `onClick:addCard`): runs and errors, the first and last time; the screens
  navigated to; and, when asked, the controls (nodes with an id and a handler or a `bind`) never used.
- **Never content:** ids as the document writes them, action and screen names, counts and times. No text, values,
  state or pictures. Kept only on the device, in `<data folder>/<screen>.usage.json` beside the "persist" state; counts
  not made for 30 days are dropped.
- Bounded: 1,024 node and action pairs, 64 screens, names of 1 to 64 printable bytes, counts up to 10^9.
- **Only a reviewer reads them,** and only while they are on: `getUsage` answers `{ "type": "usage", "usage": {...} }`,
  `clearUsage` forgets the counts (the consent stays). An agent can't read them, nor grant itself that. The MCP
  server has `get_usage`.

## Modes
A reviewer sets how much they are asked with a mode (`affrescoui_launcher --mode`, or `setMode` over the live
protocol):

| Mode | What happens |
|---|---|
| `default` | The rules decide. A change no rule allows waits for review. |
| `acceptEdits` | A change that would wait only because no rule allows it is applied. `ask` and `deny` rules still hold. (`--auto-accept`) |
| `plan` | Authors who aren't reviewers can only propose: their `allow` rules and grants are suspended. |

Proposals already waiting stay until someone decides on them. The mode a reviewer sets is kept with the history, and
the next start uses it. `affrescoui_launcher`'s `--mode` and `--auto-accept` apply to that run only
(`Screen::setModeForThisRun`), so a one-off `--auto-accept` never sticks.

## Review: proposals are branches
A revision that needs review becomes a **proposal**, the equivalent of a pull request:

1. The author is told `proposed` (with the proposal number and its head commit) and keeps working. Every peer gets the
   new list of proposals (`review`): who, the title, how many commits and operations, **what it touches** (`#board`,
   `/state/columns`), **its changes as lines** a person can read (`set #statusBar/color to @topBar`,
   `add at #card/children/-: {...}`, `remove #badge`), and why it waits.
2. The author can **push** more commits to it (`"proposal": 3` in a revision), e.g. when the person asks for more
   while it is still open. The branch is rebuilt on the current `main` each time.
3. A reviewer can **preview** it (the running app shows exactly what accepting would produce, then goes back) and
   **diff** it (the JSON Patch accepting would apply). While a proposal is previewed, control steps (`call`, `send`,
   `connect`, `patch`, review and history) run only from the user's own input, never from a timer or a handler that
   fires by itself (`onLoad`, `onShow`, `watch`): the proposal's document runs, but it can't act for the user.
4. The reviewer **accepts** it: a merge commit lands on `main`, still checked against the deny rules, with the agent
   as author and the reviewer as committer. Or **Always allow**: accept it and add a **grant** (below). Or **reject**
   it with a reason.
5. Every peer, the author included, hears the decision (`applied` / `rejected` with the proposal number).

**Closed proposals.** A proposal rejected, or accepted when it no longer applied, is kept closed: its id, author,
title, base and head, the outcome (`rejected` or `failed`), the reason (cut to 1 KiB) and when it closed
(`VersionControl::closedProposals()`). The last 50 are kept, in the history on disk too, each with its branch's
commits; the oldest goes with its branch. A closed proposal can only be read: preview, accept, settling what a merge
left out and the name `proposal/<n>` all name open proposals only. It is as readable as an open one, by the person and
by any peer allowed to read the change (`fileChanges` with `proposal` and `head`), so a reason is no place for a
secret. Ids restart with a history kept in memory only, so a closed proposal is named by its id and its head.

Who reviews is up to the application. In the examples it is the person, on the proposal's card in the app's
assistant chat, or in any client connected on `studio.sock` (author `studio`). A screen can also have its own review
controls (`accept`, `reject`, `preview` steps).

### "Don't ask again": grants
Accepting with **Always allow** (`"dontAskAgain": true`) adds a rule for exactly what the proposal touched, for its
author's channel: e.g. `agent(/state/columns)` and `agent(#board)`. From then on, changes from that channel that stay
inside those areas apply without asking.

- Grants are never written into the screen. They are kept with the history, so for a screen opened from a file they
  survive a restart ("History on disk", below). Reviewers see and **revoke** them.
- They are allow rules, so `deny` and `ask` rules still win, and `plan` mode suspends them.
- Not every proposal can be remembered. A proposal can't be remembered if it touches parts an `ask` rule covers, or
  if it changes something as broad as the whole layout (`/root`) or a whole section (`/actions`).
- **Grants can expire.** An accept can say how long its grants last (`"for": "8h"`: minutes `m`, hours `h` or days
  `d`, at most a year), and a review policy can cap it (`grantsLast`, below). Each grant then carries `expires`
  (UTC); from that time on it no longer allows, and changes like it are proposed again. Without either, a grant lasts
  until a reviewer revokes it.

### Review policies
A screen says what a proposal needs before it merges in `permissions.review`, like a repository's branch protection
and `CODEOWNERS`:

```json
"permissions": {
  "reviewers": ["studio", "human"],
  "review": {
    "approvals": 1,
    "behaviourApprovals": 2,
    "owners": { "#board": ["human/anna"], "/colors": ["studio"] },
    "grantsLast": "8h"
  }
}
```

- `approvals`: how many reviewers must approve (1 when it is missing). Reviewers count once per channel: "studio/anna"
  and "studio/bob" are one approval, since the channel names its own users.
- `behaviourApprovals`: how many when the proposal changes **behaviour**: an action, a shortcut, a watch, `onLoad`, a
  computed value, or a node's handlers (`onClick`...), `keys`, `every`, `check`, `when`, `repeat`, `drag` or bindings.
  Each proposal lists those changes as lines (`behaviour`: "adds onClick of #title", "changes the action 'save'").
- `owners`: parts of the screen and who owns them. A proposal that changes a part needs, besides the count, an approval
  from one of its owners (an author or a channel name).
- `grantsLast`: the longest a "don't ask again" grant lasts.

Each approval counts once per reviewer, and never from the author's own channel. Until the policy is met, an accept
records the approval and the proposal stays open; every peer sees `approvals`, `policy` (what it needs, e.g. "2
approvals (it changes behaviour), one from an owner of #board (human/anna)") and `reason` (what is missing). The
approval that completes the policy merges it. The policy is the one `main` has when the approval arrives, judged on
the change as it would merge then, so neither an older policy nor a rebase lowers the bar.

### Several authors on one proposal
A document's rules may let others than its author add to an open proposal (`DocumentRules::severalAuthors()`: [an app's
server](#an-apps-server) does, a screen doesn't). An assistant adds a field, and the owner adds the line of the rule that lets guests read
it; one decision then lands both, or neither.

- **Each part is judged under its own author's rules,** on the document as it was before that part. A part that a `deny`
  rule refuses is refused, whoever else is on the proposal.
- **The proposal says them apart** (`parts`: `[{"author", "message", "touches", "decision", "reason"}]`).
- **Nobody accepts a part that they wrote and that asks for review.** Somebody who wrote a part that their rules allow may
  accept the others'.
- When `main` moves, the parts are judged again before anything is accepted.

### Rebasing
When `main` moves on (a commit, an accepted proposal, an import), every open proposal rebases itself onto the new
head with a **three-way merge**: of the document it was built on, `main`'s document now, and its own. Objects merge key
by key, and lists of nodes merge **by id**, so two peers who change, add or remove different nodes never conflict,
wherever the nodes moved. A list reordered differently on both sides, or a value both sides changed differently, is a
conflict.

- **Exact rebase.** If replaying the proposal's commits on the new `main` gives what the merge gives, its commits are
  replayed as they were (new ids, same changes). Approvals stay, and the head a reviewer saw (pinned in the approval,
  "You accept what you saw") still counts: what merges is what was reviewed, plus `main`'s own changes.
- **Merged rebase.** If the commits no longer give the merge (e.g. an operation that adds at a position that has moved),
  the branch becomes one commit with the merge's changes, "Rebase onto ...". That is a change nobody reviewed:
  **its approvals are dismissed**, and an approval naming an older head is refused. Reviewers look again.
- **Conflict.** The proposal stays where it was, and lists its conflicts (`conflicts`: `[{"path", "reason", "base",
  "main", "proposal"}]`, paths from the nearest node, e.g. `#title/text`), for a reviewer to see side by side. It
  can't be accepted until its author pushes again (which rebuilds the branch on the current `main`); it can be
  rejected.

An object's keys keep `main`'s order, and a key only one side added lands after the key it followed on that side, so
a definition added in the middle of a program file stays in the middle; a definition's text is never merged inside,
it conflicts whole. A host can also open a merge of another version of the document as a proposal (`proposeMerge`):
what merges cleanly is its change, and each conflict is listed in its `leftOut` (in the shape of `conflicts`, `main`'s
value kept there), which, unlike `conflicts`, never blocks accepting it and stays as recorded when it rebases.

### Evidence
A reviewer can ask the host for a proposal's **evidence** (`{"type": "getEvidence", "proposal": 3, "scale": 1}`), and
gets it back as `evidence`:

```json
"evidence": {
  "before": {"format": "png", "data": "...", "width": 1280, "height": 800},
  "after": {"format": "png", "data": "...", "width": 1280, "height": 800},
  "region": [x, y, w, h],
  "behaviour": ["adds onClick of #title"],
  "scenarios": [{"name": "opens", "passed": true, "message": ""}],
  "texts": [{"node": "#title", "original": "Tasks", "modified": "Today", "language": "text"}]
}
```

- `before` and `after` are the screen drawn on `main` and as accepting would leave it, off screen; `region` is the
  smallest rectangle (in those pictures' pixels) holding every pixel that differs, `[0, 0, 0, 0]` when none does.
- `behaviour` is the proposal's lines of behaviour change (as in "Review policies").
- `scenarios` are the results of the screen's scenarios (`<name>.scenario.lisp` beside the screen) played on the
  proposal's document, headless: those that need no pictures. The host decides whether to play any.
- `texts` lists each text the proposal changes, added or removes, by node, for a diff view that shows them side by
  side.

**The host gathers all of it itself**, when asked, from the proposal as it is now: a revision that carries
`evidence` or `behaviour` is refused, so an author can never supply or forge it. Gathering draws two pictures, so it
counts against the same rate as `render`.

**A proposal that answers a drawing** (SCREEN_FORMAT.md, "Drawing to ask") says where it landed: when a reply
brings proposals for a request that carried a drawing, the host compares what each one touches with the drawing's
places and parts, and the reply's `drawn` says whether it is inside them and how many of its touches are not. The
card shows it in one line ("Where you drew", "Also changes 2 other parts", "Not where you drew"), and its preview
shows the drawing faintly over the app. It is the host's own comparison, never the author's, and it changes nothing in
the review: the proposal waits for the same rules, mode and grants as any other, and its author still can't accept it.

### Inspector
A reviewer can turn on the host's **inspector** (`{"type": "inspect", "on": true}`): a
debug overlay on the screen's window. For the panel under the pointer it shows its node, bounds, bindings as written
(`{{state.count}}`, never the value) and handlers, and the commit that last changed it (`blame`); then the last frame's
time and draw calls, the last update's time and panels rebuilt and created, and the latest events: clicks and scrolls
by node, keys such as Enter or Escape (never a typed character), sends by channel (never the message), commits and
decisions. It is off by default, a peer that may not review can't turn it on, and the overlay is never in a picture
drawn for a peer. The host answers `done`, or `rejected` with no window or no inspector. In C++:
`Screen::setInspector()` and `Screen::inspectorTrace()`. It is the reviewer's tool. A person points at an element of
their own app and reads its source on the changes window's Source page (below, and SCREEN_FORMAT.md, "Pointing at a node").

## Running commands
An agent can do more than change an app: it can use it, by asking the running app to run one of its commands (an
entry of `actions` that describes itself; in Lisp, a `defcommand`). That is a **run**. A run executes under the
runner's name (`agent/claude-code`), never the person's, even after the person said yes: it can't approve, widen a
permission, or reach what its runner may not. A run is never a revision: it changes the live state and records, so
it is in the `runs` log and not in the history.

Who may run what is said in `permissions.run`, with lists of its own that no change rule ever sees. A rule is
`author` or `author(command)`: the author is `*`, a channel or a full name, as in change rules (a `role:` author
covers nobody here); the command is a name, a prefix ending in `*` (`card-*`), or left out for every command.

```json
"permissions": {
  "allow": ["studio"], "reviewers": ["studio"],
  "run": { "allow": ["agent(move-card)", "agent(card-*)"], "ask": ["agent(archive-*)"], "deny": ["*(clear-board)"] }
}
```

```clojure
:permissions {:allow [studio] :reviewers [studio]
              :run {:allow ["agent(move-card)" "agent(card-*)"] :ask ["agent(archive-*)"] :deny ["*(clear-board)"]}}
```

A run is judged in this order; the first that applies decides, and every refusal or question says which rule or step
decided:

1. A `run.deny` rule matches: **denied** (`denied by the run rule '*(clear-board)'`).
2. The command reaches a control or review step, a native action or a computed `run`: **denied**, for every peer
   (`'export' reaches the control step "call", which only the person may run`).
3. The mode is `plan` and the runner may not review: **denied** (`plan mode: commands don't run; say what you would
   run`).
4. The command uses a service that writes or runs (files, terminals, requests that write): **the person decides**,
   in the window's own question, each time; no reviewer's yes counts, and it is never remembered. After the person
   says "Don't run" three times to one channel, its runs here are refused without asking until the host restarts.
5. The runner may review: **allowed**.
6. A `run.ask` rule matches: **asked**.
7. A `run.allow` rule matches, or a run grant that hasn't expired: **allowed**.
8. The document has no `permissions` section at all: **allowed**, as changes are.
9. Anything else: **asked**, saying the rule that would allow it (`no run rule allows 'move-card' for 'agent'; a rule
   "agent(move-card)" in permissions.run.allow would`).

**Modes.** `plan` refuses runs by authors who aren't reviewers (row 3). `acceptEdits` has no effect on runs.

**Waiting runs.** An asked run waits for a reviewer or the person (the `runs` variable, the steps `allowRun` and
`denyRun`, a reviewer's `allowRun` over the live protocol). A reviewer never allows a run from its own channel; the
person (`user`) always may. At most 16 runs wait at once, and 4 of one channel: past that a run is refused (`too many
runs are waiting`). A run nobody answers in 120 seconds expires, refused. The `runs` log keeps the newest 64 runs,
waiting or done, dropping the oldest finished one first and never one that waits; each keeps its arguments cut to
4 KiB of JSON text, a larger value shown as `"(too large to show)"`. Runs are numbered from 1, per screen and per
start of the host.

**Grants.** "Always allow" on a waiting run adds a grant for the runner's channel and that one command, shown as
`agent(run:move-card)`. Its duration is read as an accept's `"for"` (`"30m"`, `"8h"`, `"7d"`) and capped by
`review.grantsLast`, and by a year when that can't be read. A grant can be revoked, and lives in memory: it ends when the host quits. It never beats a
`deny` rule, an `ask` rule, `plan` mode, a control step or a service use only the person allows (rows 1 to 4 and 6),
and a run the person alone may allow can't be allowed "always".

**State changes.** What a run changes in the state is judged by effect with the runner's data rules
([Data rules](#data-rules)): a path outside its `write` paths, or a `never` path, rolls the whole run back.

## The changes, file by file

Preview shows what a change looks like, and not what it does: a changed handler can look the same on screen. So a reviewer
can also read it the way git shows a diff, every file it touches with its lines before and after.

**Files.** Includes are merged when a screen loads and revisions patch the result, so a change has no file of its own.
The screen keeps a map beside the document of which file holds each entry it merged: a section's member, or a member of a
member for `menus` and `strings`. A deeper path belongs to its nearest entry, and an entry no file holds yet is listed
under the screen's own file. The map is not part of the document, so it changes neither the document nor its hashes.

**Text.** Each file's entries are printed before and after, in JSON or the Lisp notation, and compared. The layout is the
notation's standard one, so a line number can differ from the hand-formatted file on disk, which stays as it was loaded:
the history is kept apart from it. The live state is left out except for what the change touches. A side over 4 MiB is
listed without its text.

**How to ask.** `Screen::fileChanges(request)`, the protocol's `fileChanges`, or MCP's `get_diff` with `files`. The
request names a `proposal` (with its `head` for a closed one, read from its base to its head), or a `to` and optionally a
`from` (default: the commit's parent), with `notation` and the `file` to give the text of. An author whose reads are
limited is refused, so a list is never silently shorter than the change. What a change did to the live state, which no
file and no committed document holds, is listed as one more row, `live state`: the operations its commits made there,
as they were submitted, oldest first (`VersionControl::stateOperations()`).

**The window.** `affrescoui_launcher` shows it in a window of its own (`examples/shared/host/changes.screen.lisp`, read from the host's assets; `apps/ui/launcher/ChangesWindow.cpp`), opened by a screen's `{"call": "changes.open", "with": {"proposal": id}}`, as the assistant's
cards do, or `{"commit": id}` (a commit on main, by its full id, as the assistant's review history does), or
`{"proposal": id, "head": id}` (a closed proposal, shown read-only with how it ended and why), or by
Ctrl+Shift+D (Cmd+Shift+D on macOS). Asked again, it comes to the front; a change it doesn't know leaves the one shown
as it is. It lists the proposals waiting, the changes applied (and an older one asked for) and the proposals closed
without being merged, scrolls to the one shown, shows each file's diff, and offers preview, accept and reject, or undo
for an applied change.

- **Nothing in the change can alter it.** While a proposal is previewed, the running document is that proposal, so a
  review panel inside it could be restyled or covered. The window is the host's screen, read from the host's assets and
  fed only by the host from version control; a revision can't reach it. The shortcut works whatever a preview has done to
  the app's own buttons.
- **It accepts only what was read.** Accepting names the head the window showed, and an older head is refused. If the author
  pushes while it is open, it says so, shows what is there now, and hides Accept until the person has seen the update
  by choosing the change again.
- **It adds no way to approve.** Its buttons are the person's, through the same `acceptProposal`, `rejectProposal` and
  revert the rest of the library uses, and the deny rules and review policies apply to them as ever.

**In words.** The person reviews in *Simple* until they choose *Advanced*, in the assistant or in the Launcher's
Settings, and the window follows: it asks the host for `assistant.view` whenever it opens or lists its changes again,
and has no switch of its own. All of the above is *Advanced*. In *Simple*, where the files were, it says what the change
affects: how many parts look different, in how many places what the app does changes, the files it brings or removes,
what it does once when accepted, whether it alters what is in the app now (`impact.state`), and what it does to the
person's records, in the danger colour when some are lost. It says that their data stays only when neither is
touched and nothing is run once, which could touch either.
Paths, commit ids, the diff and its layout and notation are left out; the list, the film, Preview, Accept, Reject and
Undo stay, with the same rules and the same head.

- **It hides code, never a warning.** A warning whose text names a path is said as a sentence or a count instead: what
  only the person can accept and why, a conflict, a part a merge left out, a feature an undo leaves out.
- **An undo is still chosen.** The later changes built on it are listed by title and author, with the same choices.
- **A source asked for shows the changes**, since the Source page is code. *Advanced* shows it again.

A host that gives the window no data folder shows the files, as *Advanced* does.

**The film.** A strip at the bottom of the window plays the app's history: see [The history film](#the-history-film).

**The Source page.** `{"call": "changes.open", "with": {"source": at, "line": n}}` opens the window on where an element is
written instead of on a change. `at` is a pick record's `source.address` or a node (`"#id"`, at most 512 bytes), and the
optional `line` (from 1, within that text) is the line to mark. For a program, the page shows the definition that built
the element. For a JSON document, it shows the node, from the file that holds it. The page also says when the text comes
from a shared add-on, was cut at 16 KiB, or is a proposal being previewed, and it names the commit that last changed it
(`blame`, from main) with a button that shows that change. The text comes from `Screen::source()`, the versioned document
and never a file on disk, and the page only reads it: a read-only editor, scrolled to the marked line. A `source` that is
not a text of at most 512 bytes is ignored, and the window opens as before. Choosing a change in the list goes back to it.

## Programs

A document can hold a program (RFC 0005, [SCREEN_FORMAT.md](SCREEN_FORMAT.md), "The Lisp language"): definitions, each kept as
its exact text with its comments, in a section `program`:

```json
{ "program": { "killring.lisp": { "kill-line": ";; Kills.\n(defcommand kill-line \"Kills.\" :title \"Kill\" [] nil)" } } }
```

**A program is there from the start.** A revision, a change set or a person's evaluation can't give an app with no program a `program`, or take the whole of one away: a JSON app is parsed and displayed, and gains no code.

**Definitions are ordinary values, so nothing about the history changes.** Revisions, commits, hashes, revert, restore,
proposals, rebases, change sets and blame work on `/program/<file>/<name>` as on any path (`/` in a name is `~1`, `~` is
`~0`). The source is what is hashed and kept; what it builds is worked out from it. `VersionControl::document()` is what it
builds with `program` kept, for the renderer and whatever reads a screen, and `sourceDocument()` is the source.

**Rules judge what is built.** On a revision that touches `program`, the source before and after is built, purely, and every
rule of this file judges the built trees, with `program` in them. So a definition that builds a `permissions` section, a
protected step, or a `channels` or `persist` change is refused as it is in JSON, however it is computed: by a macro, a function, a
keyword edit. A build that fails or exhausts its budget (2,000,000 operations, 16 MiB) refuses the revision, and the error
names the definition. So does:

- a text that isn't one form with the name of its address, or a name another file defines;
- a definition over 1 MiB, or a program of more than 16,384 definitions;
- taking away a definition that another's body still uses, which the build alone wouldn't notice;
- an edit of what is built (`#title/text`, `/actions/kill-line`): it says to change its definition;
- a `def` or a `defcustom` whose value can't be worked out, used or not: it is worked out at the build, purely;
- a section both written and built with different contents (but a `defdefaults` member or a `defstate`'s key, which the written
  one replaces, as a revision on `/state/lanes` does; and a list
  such as `persist`, which joins), or a program building `include`, `assets`, `features` or `program`. So what a program
  builds is never read back as a document: a composition proof, a scenario played on a document passed in, and every
  tool (`affrescoui check --compose`, `affrescoui contributions`, the MCP tools) take a program's source, as
  `sourceDocument()` and the `source` of `hello` and `document` give it, and build from it what they check; a built tree
  passed in its place is refused ("pass the source document: this one holds what its program built");
- an `(include ...)` form: the file an app loads names its others with one, read with the file, and it is never an entry.

A document can hold other sections beside `program` (a JSON screen that includes a program, an asset a revision brought): they
are merged member by member with what it builds. **A definition's `state` is what a key starts from, and a person's data is never
lost to a change of the program:** a key with no live value gets it, a key still at the definition's old value follows the new one,
and a key that was changed keeps what it holds, through the change and through its undo. What that does to the live state is judged
as a revision on `/state` would be.

**The keyword edit.** Replacing a whole form costs far more than a small change is worth, so a revision can address one keyword's
value inside it: `{"set": {"/program/killring.lisp/kill-line/:title": "Kill"}}`, and `.../main/:window/:title` inside a map.
It reaches the options of `defcommand`, `defscreen` and `defcustom`, never a function's body. A string stays a string,
another value is written in the notation, and `{"$form": "(str 1)"}` is exactly one form, or refused. Every other byte of
the text stays, and history holds a plain `replace` of the entry, so RFC 6902 holds and text and structure can't disagree.

**`allow`, `ask`, `deny`** cover `/program/...` paths and nodes alike, and `allow` must cover all a change does: an author allowed
`/program/app.lisp` can change a function's body alone, but a change of what is built is reviewed unless that is allowed too.
Each definition is one area, so "Always allow" remembers that one definition.

**A rule on `/actions` covers the code an action runs.** A command's body, and the functions it calls, aren't in what it builds, so
an `ask` or a `deny` rule on `/actions`, or on a path inside it (`/actions/save`, `/*/save`), and an owner of one in `review`, also cover a
change of any definition that can run when an action would: a function, a command, a key, a `def` or a `defcustom`, a macro, a hook or
advice, added, changed or taken away. Only a screen's definition (`defscreen`) that no other definition uses by name is left to what it
builds: a function can't be in a tree, so all a screen does is there, judged as a JSON node is. So is a definition that only builds
a section (`defstate`, `defcomputed`, `defstyle`, `defcomponent`, `defmenu`, `deftokens`, `defpart`, `defdefaults`); a `defview` is a
function, and counts as code. A program that can't be built counts
every change. The code isn't told apart by action, so a rule on `/actions/save` covers all of it: that is the simple sound side, where
following what one action reaches through names, keys and hooks would be more to get wrong. So a JSON app's `"ask": ["agent(/actions)"]`
goes on asking for an agent's new function after the app becomes a program, in every mode; the person's own evaluation, never
reviewed, meets `deny` rules only, as their own change of an action in JSON does. **An `allow` rule on `/actions` doesn't allow code:**
widening an allow by what an action may run would let through definitions its author never named, so whoever may change the code is
allowed `/program` (or a file or definition of it) by name. The examples written as programs name `/program` in their `ask` rules too,
which says the same. Data rules (`never`, `write`) and leases on `/actions` are judged on the tree alone.

**Data rules.** `read`, `write` and `never` work on `/program/...` and on the built tree, by effect. What a limited reader gets
was a choice, made to deny rather than leak:

- **A limited reader sees no definition its `read` doesn't name**, whatever its other limits are: a text may hold a value that is
  masked elsewhere, or show how a function reads a masked path. What is built reaches it masked by its rules as any tree does.
  A definition a `read` names is given whole, literals included.
- **A limited reader can't change a program at all.** A definition runs when it is built, on any other definition's value, and
  its result lands in what its author reads, so the masks wouldn't hold. Its revision is refused, saying so. An author with
  only `write` rules isn't a limited reader, and may write what they name.

**Impact and behaviour.** Impact per layer counts the built trees' view, logic and model changes, and to the logic each changed
definition that does more than what it builds (`defn`, `def`, `defmacro`, `defcommand`, a hook or advice); `behaviourLines` lists them
(`changes the definition 'kill-line' of killring.lisp`).

**The changes, file by file.** The file view lists each changed `.lisp` file with its definitions' texts, comments included, and
a row marked `"built": true` with the trees they build, side by side. Diffs and `proposalDiff` are the source's patch.

**A history goes on when only the order of a file's keys changed:** the same content, in another order, is the same screen. A program replacing an app's Lisp version (Streak, Calamaio, Flow, Haven, Tempo, Arcadia, Quaderno, Orrery, Tempera, Sinopia and Modello, in this release) is another screen: that version's old history is kept aside, as for any changed file. Their JSON versions, the same files as before, keep theirs (Calamaio has none).

**Blame** answers per definition. A node a program builds has no commit of its own: blaming it says to blame its definition.

**Authors.** `VersionControl::programAuthors()` gives who wrote each definition: the author of the commit on `main` that last changed
it, and `"file"` for what the file on disk had. Three things can't move a text to someone with more authority:

- **Accepting** isn't writing: a merged proposal's definitions stay its author's.
- **The person's own restore or revert** that brings back a text someone else wrote leaves it theirs: for an entry the person's commit last
  changed, the author is the first writer of that exact text on `main`.
- **A preview**: what the proposal shown changes is its author's, for as long as it is shown.

A feature's definitions are named as they run, `features/<name>/<file>` (`lisp::effectiveProgram`), and their author is whoever made
the commit on `main` that last changed `/features/<name>/provides/program/<file>/<definition>`, or that installed the record, by the
same three rules. What the app's own file shipped of a feature it never installed is the app's own code: its entries stay `"file"`,
as an app that keeps its parts in `features/<name>/` files has them. A feature is installed when its record says where it came from
(`release`, `source`, `digest`, `publisher` or `installed`, which an install from a catalogue or a package writes, and every record has
its `release`), on `main`'s head, in the screen file or in any commit on `main`: taking those keys away later changes nothing, nor does a
restart, since the history on disk keeps the commits. Every other entry of an installed feature that would be `"file"`, and what the
person installed, restored or accepted, counts as `feature:<name>`.

**Control steps in functions.** A revision can't add a way to run a control step, and a function counts as what it reaches: nothing runs
but what a name reaches, and the language has no way to find a global from a value, so the build can say exactly which definitions reach a
control or a review step. A `run` of a name written out (`(run "save")`) reaches what the run step finds by that name: the document's action,
worked out back and forth with the actions until neither grows, with any advice on it; else the program's function; else the application's
own action, which may do anything. A `run` of a computed name reaches anything, and so does a definition that uses `run` any other way (as a
value, through `apply`). A step's handler in a function (`:onDone`, `:do`...) takes a function of the program only, never a name or steps
as a value, so `run` is the only way code names what it runs. So a handler, a key, a timer or `onLoad` a revision adds can't name one, as
with an action that holds such a step. **Nor may a revision change a definition that runs code and reaches a control or a review step**, or
take one away, as no revision may alter a JSON action holding one: its arguments included, so `(signIn "exampleId")` can't become
`(signIn "other")`, nor a function that gives one its argument what it gives. A view, a screen and a section's definition build a tree,
judged as any (`format::alteredControlDefinition`).

**Uses of services in functions are judged as JSON's.** `invoke`, `request` and `subscribe` naming their method or operation written out
(`(invoke "files.read" :with {...})`), and `image` short of a file dialog, are judged by what they use, as in a document: a revision that
adds one, or changes the definition that holds one or a macro, is checked against the declared services and connections, refused for a
method revisions may not use, and reviewed by the person when it writes or runs; then any author's code may run it, as a button may run an
action holding one. A function using one doesn't count as reaching a control step. Computed, the same steps stay control steps. That is the first line. The second is at run time, however it got there: code by anyone but the
person or the app's file may not run a control step at all ([SECURITY.md](SECURITY.md), "The Lisp language"). So an agent's accepted function may
do what a revision may add to a handler, and no more, as a proposal can't add a control step to JSON either.

**The person's own input.** Evaluating a form **they typed** in a running app is a revision by the author `user` (`VersionControl::commitOwnInput()`, reached only from the step
`evaluate`, or from `undo`, `revert` or `restore`, each on the person's own press; what they didn't type is a proposal, below, and SCREEN_FORMAT.md, "What the person typed", unless they say yes to it in the question the host draws, `evaluate`'s `confirm`, which lands the same way). It only touches `/program/`, and it lands marked `ownInput`, which the commit's hash covers. It is judged as any revision
but for one rule: **what reaches a control step may change**, as that is what only the person may do. Everything else holds: what no revision may change (`permissions`, `channels`,
`persist`, `services`...), deny rules, what it builds, and the limits. No peer has a way to it: a revision that says `"author": "user"` is scanned as any other, and a channel can't name its author so. Text that a commit on `main` first
wrote stays that author's even if the person evaluates exactly it. An agent's revert of the person's change stays refused when it would change what reaches a control step.
An **editor the person paired** (`--nrepl`: an nREPL client such as CIDER, Calva or Conjure, after the person's yes in the
window's question; SECURITY.md, "Editors (nREPL)") evaluates the same way: its definitions land as one revision by `user`, marked `ownInput`,
with the message `Evaluate <name> (editor)`, and `load-file` lands only the definitions of the file that changed, in that file.

**What arrives from elsewhere** is a proposal. The step `propose` takes definitions as text (an `init.lisp`) or a change set, and proposes them in the name `plugin:<name>`, whatever the rules would let it do; the step `evaluate` does that with what the person didn't type, in the name `plugin:evaluated`. Accepting
doesn't move them to anyone with more authority, as with any proposal: its code has what a revision has, so a control step in it is refused when it runs, and one a key or a handler reaches is refused when it arrives. A form that isn't a definition can't be in it. So
an **init file is a change set**: what a person evaluated is exported (`exportChanges`, `only`), imported (`importChanges`, as `plugin:<name>`, no `ownInput` mark, the scan on) and undone like any customisation, and a copy somewhere else gets
no more authority than a change set has. To have a function's control step work there, the person evaluates it themselves.

**Hooks and advice** (`defhook`, `add-hook`, `remove-hook`, `advice`) are entries like any other: they merge, blame says who added which, and undo removes them. **Adding, or taking away, any advice, or a hook whose hook point meets a
control step (a definition reaching one that also runs hooks, or an action that does), is always reviewed, as `reviewLines` says:** the same review changing what it joins takes. A function counts as reaching what its advice reaches, and
`run-hooks` what every hook reaches, so the scan refuses advice or a hook that would give a key's function a way to a control step. A hook or advice may only name a function of the program, and advice only what the program or the document's `actions` have: a step or a primitive can't be
named.

**Records.** A new or changed definition that uses a step that writes records (`insert`, `update-record`, `delete`, `undoData`, `redoData`,
`importCsv`) is always reviewed, as a new write step in a handler is.

**Features.** A feature may hold a program's definitions (SCREEN_FORMAT.md, "A feature written as a program"). They
live in its record, at `/features/<name>/provides/program/<file>/<definition>`, never in the screen's `/program`: an
edit to one is a revision of that path, blame says who wrote it, and undo takes it back, as for the record's other
parts. Each composition builds the program again and checks it, so an edit that steps outside the feature's namespace
or reaches past what it is given is refused like a new install.
The program that runs is the screen's own, then the merged features' files (`lisp::effectiveProgram`): a feature switched off
or removed is gone at the next version, with its callbacks. Installing, changing, switching on or off, or removing a feature
is judged as a change of those definitions: review lines, behaviour, impact, the `/actions` rule and "no longer defines"
read the effective program before and after; a hook or advice a feature adds or takes away is always reviewed; and a
definition named like a control or a review step is refused. At run time, what a feature's definition leads to may write
only `state.<name>`, run only `<name>.<command>` or `app.<need>` (which runs the action the app adapted for it,
`<name>.adapted.<need>`, with neither the feature's reach nor the person's authority), and no record step, `invoke`,
`request`, `subscribe`, `image`, control or review step: the error names the feature, the definition and the step
([SECURITY.md](SECURITY.md), "Features that hold programs"). Anywhere else, `app.<...>` names nothing.

## Impact per layer

A screen is four layers: the view (nodes, styles, bindings), the logic (actions, `computed`, `queries`, the
short-lived state), the model (`models`) and the data (the records, in a store of their own; SCREEN_FORMAT.md, "Data:
models and records"). Every change is classified by the layers it touches, computed from what it changes, and every
proposal carries it, as do diffs (`get_diff`) and the MCP server's proposals:

```json
"impact": { "view": 2, "logic": 1, "model": [{ "collection": "songs", "field": "artist",
  "change": "songs: moves the field 'artist' (a migration)", "class": "transforming" }], "data": "migrates 312 records", "state": 0 }
```

- `view`: the nodes added, removed or changed in their look, and the entries of styles, components, colours, tokens,
  fonts, strings changed. `logic`: the nodes whose handlers, `bind`, `repeat` or `when` changed, and the entries of
  actions, computed values, watches, keys, menus, settings, queries, state types and state.
- `model`: each change to the models, **compatible** (a new optional field, a new collection, a widened enum),
  **transforming** (the records must change: a rename, a new type, a newly required field) or **destructive** (a
  field or collection removed, a type narrowed, a drop).
- `data`: `"none"`, or what a dry run on a copy of the store says: `"migrates 312 records"`, `"destructive: 12
  records change, 12 archived (restorable)"`, or why it is refused.
- `state`: how many entries of the live state the change alters or takes away (also counted in `logic`): what the person
  has in the app now, where an app keeps it in its state and not in records. An entry it adds isn't counted. So
  `"data": "none"` says that nothing of theirs changes only with `"state": 0`. A change
  already made leaves `state` out when it added whole entries and altered nothing else: whether one took the place of an
  entry of that name isn't recorded.

**Migrations.** A transforming change is refused unless the same revision raises the model's `version` and adds a
migration from the old version to the new (`"migrations": [{"from": 3, "to": 4, "steps": [...]}]`), and every change
to the models is refused if a record wouldn't fit (the dry run names it: `id 17: songs[17].duration: expected an
integer`). A migration already applied is history: no revision changes or removes it. A transforming or destructive
change, and a new or changed write step (`insert`, `update`, `delete`, `importCsv`), is always reviewed, whoever
makes it: for a destructive one the person's acceptance is the confirmation it needs. When the version lands, the
store archives the records the migration changes, migrates them in one transaction and checks each, or the version
is refused and rolled back.

**Revert and restore never touch the records**, except to undo a migration: a commit that migrated is reverted by
the inverse of its steps (a rename back, the `inverse` expressions, a drop's values from the archive), or, without
an inverse, by putting back the records archived before it (those written since that the older model can't hold are
archived, restorable). A field a revert takes out of a model keeps its values, unread, so a later commit that brings
it back finds them.

## An app's server
An app with a server of its own ([SERVER.md](SERVER.md)) is one document: the server's program and its clients', each
definition at a place of its own (`/server/program/menu/models.lisp/dishes`, `/clients/guest/...`). What is said above
holds for it: one history, permissions, proposals, merges and reverts. What differs is written here, and the code is
[`modules/server/change`](modules/server/change/README.md).

```clojure
:permissions {:allow [owner]
              :ask ["agent(/queries)" "agent(/commands)" "agent(/models)" "agent(/work)"]
              :deny ["agent(/rules)" "agent(/middleware)"]
              :reviewers [owner]}
```

- **Who is writing** is the connection's to say: a role and an id (`owner/anna`), or an assistant and whose it is
  (`agent/assistant of anna`). No message can name an author. Only whoever wrote a proposal, or a reviewer, adds to it.
- **A server with no `:permissions` is changed by nobody while it runs.**
- **A rule is judged by what a change does.** It covers the built program, and a function that a rule calls is part of the
  rule, in whichever file it is written.
- **Denied to assistants unless the app names them:** `/rules`, `/roles`, `/middleware`, `/resources`, `/signIn`, `/secrets`,
  `/connections` and `/origins`. No revision changes the permissions, whoever writes it.
- **A person's own allowed change** is shown first (`checked`), and lands when they send it again, signed. Anything else
  waits for a reviewer (`proposed`).
- **A decision is signed** with the person's own Ed25519 key, over what they were shown: the server, the proposal, the hash
  of the review, the decision and their words. The server knows public keys only, which
  `affrescoui key <app> --person <id> --add ed25519:...` gives it. A review that has changed since must be shown again.
- **Nobody accepts a part that they wrote and that needs review,** an assistant decides nothing, and somebody who holds only
  a part of another's rights doesn't either.

**What a review says.** Each place with what it was and is; what the change does to the records, to who may do what, and to
each role's contract; the clients it breaks, by name; the evidence, with the recorded calls that would now be answered
otherwise; and the workflows under way. Each piece of evidence says how strong it is, a widening of who may do what is
always said, and so is what couldn't be judged. Whoever may not read the program is told only that the change waits, or that it
can't be made so.

**When it lands.** A call that has begun ends on the program it began with, and the next one is on the new. Watches are
asked again. The records follow their models' migrations. A client with an older contract goes on where a migration can be
read backwards, and is refused as `behind` where nothing can answer it.

**Taking it back** is a revert, with the records' values as they were. Values that no longer have a field are set aside and
come back with it.

**What needs a restart.** `:serve`, `:origins`, `:spaces`, `:bodyKb`, a connection's address and a new connection are read as
the server starts, and a change of one is refused with that sentence. So is a program that needs a secret which the
infrastructure doesn't give.

**On disk.** The history is in `<id>.sqlite.changes`, beside the records, and one process writes it. If the app's files have
changed when it is served again, a new history starts from them and the old one is kept beside it.

## What keeps it safe
- **Nobody approves their own change.** Agents aren't reviewers, the MCP server has no accept tool, revisions can't
  create review controls, and a reviewer can't accept a proposal from its own channel.
- **You accept what you saw.** Every accept names the proposal's head commit: over the live protocol (`head`), in an
  `accept` step (`"head"`) and through `Screen::acceptProposal(id, head)`. If the author pushed since, the approval
  is refused and the proposal stays open for another look.
- **A rebase never carries an approval further than what was reviewed.** It keeps approvals only when the proposal's
  changes are exactly the ones reviewed; otherwise it dismisses them. A conflicted proposal can't be accepted.
- **Deny is final.** Deny rules are checked when a revision arrives *and* again when it is merged, against the
  current `main`.
- **The history can't be rewritten.** `main` only grows, and commit ids chain every commit to its parents.
- **No flooding:** a channel can have at most 16 open proposals. On an app's server, somebody who doesn't
  review has three open at once, their assistants' among them, and sends 30 an hour.
- **A revision costs in proportion to its size.** Its operations are applied before any rule judges them, so they are
  bounded first: at most 10,000 operations (its compact edits and its JSON Patch together; a proposal with all its
  commits too), at most 100,000 values copied by its `copy` operations in all (a copy of a list into itself doubles
  it), and no object given more than 10,000 members. A screen file may hold a wider object: a revision may change
  it, not widen it.
- **Evidence comes from the host.** Pictures, behaviour lines and scenario results are gathered by the host from the
  proposal itself; a revision can't carry any.
- **Merges never guess:** a proposal that no longer applies to `main` is closed with the reason, and a revert whose
  parts changed later lists them as conflicts and waits for the person's choice for each.

## History
- **Log:** every commit on `main` with its author, committer, message, time and parents (two for a merged
  proposal). It is available to the screen (`history`) and to agents.
- **Diff** any two revisions, or a proposal against `main`.
- **Revert** a revision: one new commit that undoes it, keeping everything after it (`git revert`). It undoes what the
  commit changed in the document and, in the run that made it, in the live state (the live state starts again with
  every run, so after a restart only the document is reverted). Where a later commit changed the same parts, the
  person chooses (below). **Undo** reverts the latest revision.
- **Restore** a revision: a new commit that makes the whole screen equal to it again (`git restore --source`), and the
  live state as it was then, where commits of this run changed it since (as a revert undoes them).
- Reverts and restores made by agents follow the same permissions as any other change.
- **Blame** a node or a value (`git blame`): the commit on `main` that last changed it, with its author, committer
  (who applied or approved it), message and time. The target is a node (`#board`, or `#board/text` inside it) or a
  path (`/colors/accent`). A commit changes a node if it changes the node, something inside it, or where it is (moved,
  or replaced along with what holds it); an item added or removed before it in a list only moves it. A path under
  `/state` gives the last commit whose patch reached that part of the live state (actions that change the state
  aren't commits). What no commit changed gives revision 0.
- **Changes move.** Whatever lands (an accepted proposal, an undo, a revert, a restore, a peer's revision) and a
  preview shown or hidden animates in the window by itself: parts glide to their new place, new parts grow in, removed
  ones dissolve ([Morph](SCREEN_FORMAT.md#morph-changes-that-move-by-themselves)). It is a picture only: the commit,
  its checks and what agents see are the settled result, at once.

### The history film
The person can play an app's past in the Changes window. A strip at its bottom, shown once `main` has more than one
commit, has a slider over every commit, oldest to newest, with the message and author of the commit above the thumb
and "now" at its right end. Dragging it shows the running app at that commit, settled, and the list beside selects it.
Between two commits the app moves part of the way from one to the next
([Morph](SCREEN_FORMAT.md#morph-changes-that-move-by-themselves)), so it follows the thumb. **Play** runs through the
versions from the chosen commit to now (**Pause** stops it), **Back to now** (or Escape) returns, the arrow keys step
one commit, and **Restore this version** makes the app that version again with the usual `restore`, judged as the
person's own.

- **The live state as it was.** Each commit is shown with today's state, with what the later commits of this run did
  to it undone, newest first, as a revert undoes it: a column an agent added to the state comes and goes with its
  commit. The state isn't kept per commit, so a change from before the run (it starts again with every run), or a
  part the person changed since, stays as it is today. `restore` brings back that state too.
- **It only shows.** Nothing lands, no `run` step runs, neither `onCommit` nor `onDecision` is called, and no state
  file is written. What the person changes in the live state while it shows stays from commit to commit, and is
  dropped when it ends.
- **The past app is sandboxed.** Records are a copy of today's, a service only reads, connections answer with their
  mocks, and commands are refused until it ends.
- **Only the person can use it.** It lives in the host's window: no protocol message or MCP tool shows a past commit
  or moves the film, and peers aren't told of it. A reviewer's `endPreview` ends a proposal's preview only. Pictures
  for agents show `main`.
- **Any landing ends it,** a peer's included, and so do `endPreview()` and a proposal's preview.
- **The API.** `documentAt(revision)` gives the document the screen renders at a commit on `main`, built by its
  program where there is one. It is read-only: one rebuild from the nearest snapshot (at most 64 changes).
  `previewCommit(revision)` shows that commit live, swapped in as a proposal's preview is, and `previewedCommit()`
  names the commit shown. `Screen::endCommitPreview()` goes back to now. They are C++ only.

## Undo that keeps what came later
Undoing an earlier commit is a three-way merge: the commit's own document is the base, main's head is one side and the
document before the commit the other, keyed by node id like a rebase (lists of nodes by id, objects key by key, a
definition of a program whole). What no later commit touched is undone; later changes to other nodes, or to other
properties of the same node, stay. A part a later commit changed too is a **conflict**: the undo is refused until the
person chooses for it, and `undoPlan` (`Repository::undoPlan`, the protocol's `undoPlan`) shows the plan first.

- **The plan** lists each conflict (its value as the commit left it, as it is now and as it was before, the later
  commits that changed it, oldest first), the later commits it involves, the parts a later change removed (nothing to
  undo there), what happens to the live state, and how many later commits stay exactly as they are. Lists stop at 64,
  with how many more.
- **The choices:** `drop` takes the later changes to a conflict out too, back to the part before the commit; `keep`
  leaves them, so the commit's part there isn't undone. Each names conflict paths, or `"all"`. `then` is a JSON Patch
  applied after, in the same commit, to rebuild a dropped change on what is left. `head` is main's head the choices
  were made on: if main moved since, the undo is refused ("look again"). Without choices, an undo with conflicts is
  refused, naming them.
- **One commit.** The undo is one commit, with a message that names it (`Revert "…"`, and the later revisions whose
  changes it drops). Its `undo` mark (`CommitInfo::undo`, in the log and the history folder, covered by its id) says
  `of` (the commit undone), `drop` (the paths dropped) and `then` (how many of its last operations are the rebuild).
  The mark is checked when the commit lands: its patch must be that undo of that commit on main as it is now. It gives
  no permission of its own.
- **Never part of a model.** If a later commit changed a model the commit changed, the undo is refused, naming that
  revision: undo it first. The records follow "Revert and restore never touch the records" above.
- **A rebuild or a drop is a proposal** when its author may not review (on a screen without `permissions`, where
  everyone may, when its author isn't the person, `user`): an undo that takes out what later changes
  built, or rebuilds one, goes to a reviewer even when the rules would allow the change, never remembered as a grant
  (`ProposalInfo::undo`, and a reason naming what it takes out). A plain undo is judged like any other change.
- **The live state** a commit changed is undone with it while every part is as the commit left it; otherwise it is all
  kept as it is, and the plan says so.
- An undo of an undo brings the change back; a merge commit is undone whole, against its first parent.

## History on disk
A screen opened from a file (`Screen::fromFile`, which `affrescoui_launcher` uses) keeps its history in
`~/.affrescoui/<file name>.history/`, next to its `persist` state file. Restarting the app brings back `main`, the
open proposals, the closed ones kept (see "Closed proposals"), the grants and the mode. A screen loaded from a string (`fromString`) keeps its history in memory
only, as before, unless `Screen::setHistoryDirectory` (or `vcs::Repository::openHistory`) gives it a folder. Either
is called once, before the first change, so a screen from `fromFile` keeps the folder it was given.

The data folder is `~/.affrescoui` unless `AFFRESCOUI_DATA_DIR` names another (`Screen::defaultDataDirectory`), and
`affrescoui_launcher` takes `--data DIR`. Parallel sessions should each use a folder of their
own, as they do for sockets: one history per file name lives there, so two copies of a template that differ would
keep moving each other's history aside. `fromFile(path, dataDirectory, Screen::History::InMemory)` keeps the
history in memory only. The host does that for a plain screenshot run (`AFFRESCOUI_SCREENSHOT` without
`AFFRESCOUI_SCREENSHOT_AFTER`), which draws the file as it is and leaves no history behind.

```
kanban.history/
  lock                  held by the program that writes this history
  refs.json             main's head, the open and the closed proposals, the grants, the mode, the change sets
                        applied, the packs, a checksum
  objects/e1/6ecc8085…  commits and documents not yet packed (loose), each named by its SHA-256
  packs/9b2f04c1…       loose objects packed together, named by the SHA-256 of the file
```

- **Objects.** Each commit is one object named by its id, holding everything the id covers (the parents,
  author, committer, time, message, patch, and the id of its document, its tree), then its delta (below). A document
  is an object of its own, named by the SHA-256 of its JSON, written only for a snapshot; commits that leave the
  document as it was (a change to the live state, a merge of a branch that main hadn't passed) share it. The commits
  written are those a ref reaches when the history is saved: `main`'s, the open proposals' and the closed ones
  kept. Once no ref reaches them (a closed proposal past the last 50, or a branch before it was rebuilt), they stay
  but are never read again: nothing deletes them yet. Each field of a closed proposal is checked as it loads (ids
  below `nextProposal` and none an open one's, commit ids, the outcome, texts within their bounds, at most 50, a head
  that leads to its base on main); a history written before they were kept loads without them.
- **Packs.** Objects are first written loose, a file each. Once 256 are loose, they are written together into a pack,
  one line per object (`<id> <JSON>`), which the refs then name; only after the refs are on disk do the loose files
  go. Opening a file costs far more than reading a small one, so a history reads a few files, not one per commit.
- **Atomic writes.** Every file is written to a temporary file, synced to disk, then renamed over the old one, and
  the rename is synced too (its folder). Commits are written before the refs that name them, so a crash leaves the
  history as it was before the change or after it. On macOS a sync only reaches the drive, whose cache may write in
  any order, so the refs are written after a barrier (`F_BARRIERFSYNC`). A power cut there may lose the latest
  changes, but never leaves refs that name a lost commit. (`F_FULLFSYNC` would keep them too, at about 4 ms per file.)
  A write that fails is logged; the change stays in memory, and the next change tries again. Nothing is written that
  loading would refuse (a file over 64 MiB, or JSON nested more than 256 levels deep, which a screen file may be):
  the history on disk then stays where it was, and the error says why.
- **Verified on load.** Every commit and document read is hashed again and must match its name, and so must every
  pack. A delta isn't covered by its commit's id (it says how the commit is kept, not what it is), so the document
  that deltas rebuild is hashed and must match the commit's tree: `main`'s head when the history loads, any other
  commit when it is rebuilt. The refs file must match its checksum, and each proposal's branch must lead from its head
  to its base on `main`. A damaged history is never loaded: the app stops with an error that names the file, e.g.
  `AffrescoUI history: …/objects/e1/6ecc8085…: its content doesn't match its SHA-256: the file is damaged`. Moving
  the folder aside starts a new history, and keeps the old one for inspection.
- **Checked again, as if written by hand.** Hashes prove a file isn't damaged, not that a review made it. So `main`'s
  head must pass the same check as a revision against revision 0 (no new channels, `persist`, permissions or control
  steps); grants must be the narrow `<channel>(<one node or area>)` rules that **Always allow** gives; and what each
  open proposal touches, and what **Always allow** would grant for it, are worked out again from its branch instead
  of read from `refs.json`.
- **One writer.** The program that writes a history holds its `lock`, which the system releases if the program ends.
  Another program that opens the same screen file meanwhile loads the same history but never writes it. A warning
  says so (`in use by another program (process 3495)`), and its own changes stay in memory.
- **Private.** The folder is made readable by its owner only (`0700`), and every file in it is created `0600`, never
  through a symbolic link left in its place. A history folder that is a symbolic link, or on POSIX belongs to another
  user (in a shared data folder), is neither read nor written: the history stays in memory, and a warning says why
  (`is a symbolic link, not a folder`, `belongs to another user`).
- **When the screen file changes.** A history belongs to the version of the file it began with: its revision 0. If the
  file differs (a template update, a hand edit, a changed `include`), the old history is moved aside, whole, to
  `<file name>.history.replaced-<UTC time>/`, a warning says where, and a new history starts from the file as it is
  now. Customisations are never replayed onto a file they weren't made for.
- **What it doesn't keep.** The live state is data, not history: after a restart it starts from the document's
  `state`, and then the `persist` paths are loaded from the state file. A preview ends when the app quits.
- **Versions.** This is version 2 of the history (`"version"` in `refs.json`): deltas, snapshots and packs. A
  version 1 history, where every commit's document is an object of its own, still loads, and goes on as version 2;
  what it wrote stays as it was. A program older than version 2 refuses a version 2 history (it isn't a version 1
  history), and changes nothing in it.
- **Cost.** Measured on the Kanban template (macOS, Apple silicon, Release), small commits (a label's text):
  - a change takes about 1 ms with the history in a folder, against 0.26 ms in memory; most of it is waiting for the
    disk (the macOS barrier is about 0.4 ms);
  - 10,000 commits take 6.8 MB on disk, 675 bytes per commit (with version 1: 103 MB, 10,259 bytes per commit, in
    20,004 files);
  - loading them takes 114 ms (with version 1: 2.2 s).

## History in proportion to the changes
A commit doesn't keep a copy of its document. It keeps its **delta**: a JSON Patch from its first parent's document
to its own, worked out exactly (keys in the same order, 1 and 1.0 apart), so that applied to the parent it gives the
document its id names. Lists keep their common start and end, so adding or removing one item is one operation. Every
64th commit along first parents (and revision 0) is also a **snapshot**: it keeps the whole document. Any other
commit's document is rebuilt from the nearest snapshot before it, with at most 63 deltas, and checked against its
tree. `main`'s head is the working copy, so commits, merges and previews never rebuild anything; diffs, restores,
reverts and loading do.

The interval was chosen by measurement on the Kanban template (10,000 small commits; memory kept per commit in
memory, the worst rebuild as a diff of two commits, and loading from disk):

| Snapshot every | Memory per commit | Worst diff | Load of 10,000 |
|---|---|---|---|
| 16 | 3,614 B | 175 µs | 225 ms |
| 32 | 2,463 B | 202 µs | 161 ms |
| **64** | **2,079 B** | **230 µs** | **123 ms** |
| 128 | 1,696 B | 307 µs | 104 ms |
| 256 | 1,312 B | 463 µs | 96 ms |

Each commit kept 39 KB before (a copy of the document): 10,000 commits held 411 MB, and now 21 MB. A commit takes the
same time at commit 100 and at commit 10,000 (248 and 247 µs), and blame reads every commit back to revision 0 in
2.7 ms. The benchmarks are the `history` workloads in `tests/perf`.

## Change sets: customisations as plugins
The commits on `main` after a point can be exported as a **change set**:

```json
{ "format": "affrescoui-changes", "version": 2, "name": "task filter", "from": 0, "to": 3, "base": "35331cd…",
  "head": "e6636b0…",
  "revisions": [ { "author": "mcp/claude-code", "committer": "studio", "message": "Add a filter to the task list",
                   "commit": "e6636b0…", "patch": [ ... ] } ] }
```

Change sets are portable to other copies of the same screen (id-based paths make them robust to layout differences).
Importing one is all or nothing, still checked against the deny rules, and recorded as `plugin:<name>`. The history
also keeps the id of each change set it applied (the SHA-256 of its JSON; `hasImported`), so
`affrescoui_launcher --plugin x.json` applies a plugin once: on a later start it says so and skips it. This is the
building block for the application-layer vision: start from a rich template, customise it by talking to it, and
share the result as a plugin others can install.

## Self-repairing change sets
A change set can carry what it was made for, the template it was made on, and how to tell it still works:

```json
{ "format": "affrescoui-changes", "version": 2, "name": "blocked column", "revisions": [ ... ],
  "request": "Add a Blocked column before Done",
  "template": { "name": "flow/index.screen.lisp", "commit": "35331cd…", "tree": "9f1c…" },
  "proof": { "scenarios": [ { "name": "blocked", "steps": [ { "expect": "...", "equals": "Blocked" } ] } ] } }
```

These fields travel with the change set when it is exported and imported, and its signature covers them (it covers
the whole change set but `signature`). A host installs such a change set with `ChangeSetRepairs::install`
(`Screen::installChanges`): if its patch no longer applies to the template, or its scenarios fail on the result, the
change set is marked **needs repair** with the reason, left off, and the rest of the screen is untouched. The host
then asks the peers for a repair: a `request` of kind `repair` (the MCP server's `wait_for_request` returns it) with
the request in words, the old and the new base, what failed, the revisions and the proof. The agent answers with
one revision (`{"type": "repair", "request": id, "revision": {...}}`, the MCP tool `answer_repair`); the host checks
it applies and passes the proof, then **always** opens it as a proposal, whatever the mode, and the permission rules
check it as any other revision. Once a reviewer accepts it, the change set is re-recorded on the new base, with
`repairedFrom` naming the change set it replaces (its SHA-256), its old base and the proposal; it carries no
signature until its publisher signs it again. One repair runs at a time; a change set whose repair is refused,
rejected or fails is asked for again, at most three times, and then gives up until a reviewer retries it
(`{"type": "repair", "retry": name}`). `{"type": "repair"}` alone answers with
every installed change set's status (`{"type": "repairs", "changeSets": [...]}`), which is also sent to every peer
when it changes.

## Sharing a version: packages
A person's version of an app (the Kanban board with their Blocked column, a program with a definition they wrote) is
written to one file, a **package** (`.affresco.json`, `"format": "affrescoui-package"`). It holds the version and the release it grew from, and nothing about
the person:

```json
{ "format": "affrescoui-package", "version": 1, "kind": "changes", "name": "Flow with a Blocked column",
  "release": "1.1.0", "engine": "1.0.0",
  "base": { "app": "flow", "name": "Flow", "release": "1.0.0", "notation": "lisp", "tree": "sha256:9f1c…",
            "delta": [ { "op": "remove", "path": "/state/columns/1" } ] },
  "document": { "format": "affrescoui-screen", "version": 2, ... },
  "state": { "blockedReason": "" } }
```

- **`document`** is the version's source document as main has it now (`Repository::versionParts()`); **`base`** names
  the release the history began with, and **`delta`** is the JSON Patch (add, remove and replace only) that turns the
  document back into it. **`tree`** is `sha256:` and the SHA-256 of that base's canonical JSON, so a reader checks the
  file holds the base it names, and a person who has the app learns whether theirs is exactly that release.
- **`state`** has the keys the commits added to the state that the base doesn't have, as the last commit left each (a
  key added then removed isn't there); **`assets`** the assets the version added, with their bytes.
- **`kind`** is `changes`, for a person who has the app, or `app`, which also holds the app's files (`base.files`):
  the ones its manifest reaches (the manifest, its icon, the entry and the parts it includes, themes, models, seeds and
  asset folders) and no other file of its folder. Files the app takes from the shared folder beside it stay behind; a
  file or a link that leads out of the folder refuses the export.
- **Never in a package:** the records, the saved and the live state, the history (commit ids, authors, messages,
  times), the person's paths, keys and tokens. `affrescoui pack` also scans what it would write for the person's
  paths (home, data and app folders) and for what looks like a private key, an API key, a code host's or a chat
  service's token, a cloud access key or a bearer token, and writes nothing if it finds one, naming only the place.
  `author` is what the person typed, if anything, and not a proof; a signature (`affrescoui sign`) is.

`affrescoui pack <app> [--whole] [-o file]` writes one (`Screen::exportPackage`); `affrescoui inspect <file> [--app
<app>]` reads one as untrusted input and says what it holds, and whether its base is the app you have
(`packageSummary`).

### Installing a package
`affrescoui install <app> <file> [--data DIR]` installs a version into the person's copy of its app. It never changes
the app by itself: it checks the file, prints everything installing it would do, and opens a **proposal** that only
the person can accept, in the host's changes window. The package is untrusted input all the way, and its code never
gets more authority than any revision has.

- **The summary** (`affrescoui inspect <file> --app <app>`, `Screen::inspectPackage`) is worked out from the content,
  never from what the package says of itself: whether its base is exactly the person's copy (`base.exact`) and the
  release they have (`base.installedRelease`); its impact per layer; every hook and advice it adds or takes away
  (`extensions`, each `{kind, name, target}`); what its definitions and actions write (`writes`) and the services they
  use (`uses`); the models it changes, with their migrations; for a kind `app` package, its capabilities (`added`
  when the person's copy doesn't declare one), its permissions as lines, and its seed data (each collection's file and
  record count); its `signature`: `none`, `trusted:<name>` or `unknown:<the key's first 16 characters>`; what doesn't
  merge with the person's copy (`conflicts`); and `problems`, empty if it can be installed.
- **What refuses it**, each problem naming its place: anything `inspect` refuses (a malformed file, a base that isn't
  the one it names, a signature that doesn't verify); a package of changes that touches `permissions`, `channels`,
  `persist`, `services` or `connections`, or adds or takes away the `program` as a whole (they come only with the app,
  as a kind `app` package); one made for an app that isn't here ("made for Flow, which isn't here"); a document of a
  newer format than the engine reads; a definition it adds or changes that holds a form that isn't a definition.
- **The proposal** is a three-way merge (`mergeDocuments`) of the package's base, the person's main and the package's
  document, proposed as `plugin:<name>` with the message `Install <name> <release>`, so blame and undo name it like
  any plugin. Its assets go as the revision's assets; its state keys go as `add /state/<key>`, only where the person's
  state has no such key. Only the person can accept it, as with assets (see "Assets"), and it is never applied as it
  is proposed. The package's SHA-256 is recorded, so the same file again says it is already installed.
- **What doesn't merge** is left out of the proposal, main's value staying (`leftOut`, see "Rebasing"), and listed for
  the person in the changes window's **Not merged** section: each part's path, their text and the package's side by
  side, and **Keep mine** or **Use theirs** (`VersionControl::resolveLeftOut`, or `resolve` over the live protocol).
  Only a reviewer of the person's channel settles a part, never the proposal's author. Using theirs adds the operation
  to the proposal as its author's, so a definition taken from the package is still `plugin:<name>`'s; the head moves,
  so an approval of the head before is refused, and the person sees the change again before accepting it. Keeping
  mine just stops the part being listed.
- **What its code may do** is what any revision's code may: a package can't bring or add a control step, nor run a
  function that has one, and its `:around` advice reaching one through `(proceed)` is refused as it runs (`code by
  "plugin:..." led here`). A package's data models change only the description: migrating the records is the person's
  to run ([Screen format](SCREEN_FORMAT.md), "Migrations").
- **A new copy**: `affrescoui install --new <folder> <file>` writes a kind `app` package's files into a folder that
  doesn't exist yet (`installAppFiles`), refusing a path that leaves it or is absolute, checks that they open there as
  the base the package describes (`Screen::appFilesProblem`), removing the folder if they don't, then proposes the
  version on it. A copy of an app that includes the shared folder beside it needs that folder there too.
- **Trusted publishers** are the person's, in the data folder's `publishers.json`: `{"ed25519:<key>": "<name>"}`, at
  most 64 KiB and 256 keys, each key at its fixed length, refused whole if malformed. `affrescoui trust <key> [--name
  NAME]` adds one, `--remove` takes it out, and `--list` lists them. A trusted signature says who made the file; it
  is never authority: the proposal is reviewed the same way.

`install` opens the app with its history and refuses while another program writes that history (a host showing the
app): close it first. It ends by saying to open the app to review the proposal; it never accepts it.

## Features: signed packages
A feature (RFC 0004) is a signed manifest that a catalogue lists. Its whole lifecycle is revisions on
`/features/<name>`, so the history, blame, undo and the permission rules cover it like any other change:
- **install** and **upgrade** go through the `features` service (`features.install {name, version}`,
  `features.upgrade {name}`): it fetches the manifest, checks its digest and signature against a publisher the host
  trusts, and submits the record as a revision by `features`, which the permissions review like any author's;
- **enable**, **disable** and **remove** are revisions too, through the service (`features.enable {name}`,
  `features.disable {name}`, `features.remove {name}`: `replace /features/<name>/enabled`, `remove /features/<name>`)
  or submitted directly. A removal the document's rules refuse is refused with their message;
- **status**: `features.status {name}` reads `{installed, release, newest, edited, enabled}`.

**Editing in place.** An installed record is part of the document: a colour, a title or one of a program's
definitions can be edited like anything else. The record keeps `installed`, the canonical SHA-256 of its `requires`,
`provides` and `needs` as they were installed, so `edited` is a comparison, with no catalogue needed. A record from
before `installed` counts as edited when it differs from its release's manifest, or when that release is gone.

**How an upgrade merges.** A record that wasn't edited becomes exactly the new release's. An edited one is merged three
ways, like a proposal: the installed release's record is the base, the record now is main, and the new release's is
the proposal. A program merges one definition at a time, and the text of a definition is never merged. Where the record
says where it came from (`release`, `source`, `digest`, `publisher`, `installed`) always comes from the new release.

**A conflict.** Where both sides changed the same part, or the new release removed a part edited locally, the upgrade
still applies and keeps the local version there. The commit's message lists each conflict (`Upgrade wordCount to 1.1.0,
keeping local edits; 1 conflict, the local version kept:` then `- /features/wordCount/...: changed locally and in
1.1.0`), and the result's `leftOut` has its path, reason and three values (`base`, `main` for the local one,
`proposal` for the new release's).

**When the base is gone.** If no catalogue lists the installed release with the record's digest any more, there is
nothing to merge against: the upgrade is a proposal, `Upgrade <name> to <release>, dropping local edits:`, naming the
places it changes (twenty at most, then how many more), and the result's `dropped` lists them all. Nothing lands until
someone accepts it, so a local edit is never dropped silently.

An upgrade never changes the publisher (that takes a removal and a new install), and a feature can never widen a
capability or bring a control step: a merged record goes through the same checks as any record.

## Installing across apps
A feature from another app (a part another app ships, such as Sinopia's slide sorter) installs the same way, with its
needs bound to what the host offers ([Screen format](SCREEN_FORMAT.md), "Features from another app"):
- **prove**: `affrescoui check --compose <screen> <feature> [--adapter <file>]`, the MCP tool `check_composition`, or
  `features.compose {manifest, adapter, source}` binds the needs, checks the composed document and plays the
  scenarios. A failed proof installs nothing and names each unmet need. For a program, the proof works on its source:
  the record goes in beside the `program`, and the scenarios it plays may change the definitions that build the tree
  the feature sits in;
- **install**: a proven composition is one revision on `/features/<name>` (or `/features`, when the section is
  missing), its message naming the proof (`Install slideSorter from app:sinopia (proof: slideSorter 1.0.0 from
  app:sinopia, passed, ...)`) and its record carrying the bindings and the proof with the base commit. It is reviewed
  under the document's `permissions` like any author's: Tempera proposes what `features` and `agent` write, and a
  reviewer accepts it;
- **after**: history and blame show the install, and undo or `remove /features/<name>` takes it out. Signatures and
  trusted publishers apply unchanged to a signed manifest.

Over the channel, the revision's author is the connection's: an agent's install through MCP (`install_feature`) is the
agent's, an in-screen `features.compose` is `features`'. A person can ask an agent to install from another app (a
`request`): it reads the contributions, writes the adapter, submits it, and gives the proof in its reply.

## Where it lives in the API

| Concept | C++ (`affresco::Screen`, or `VersionControl` via `versions()`) | Live protocol | MCP tool |
|---|---|---|---|
| Submit a change | `submitRevision` (permission-checked), `applyRevision` (the app's own) | `revision` | `submit_revision` |
| Proposals | `proposals`, `previewProposal`, `acceptProposal`, `rejectProposal`; `proposalDiff`, `accept(id, Approval)` | `proposed`, `review`; reviewers: `preview`, `endPreview`, `accept` (`head`, `dontAskAgain`), `reject` | push with `proposal` (no accept tool) |
| Modes and grants | `setMode`, `setModeForThisRun`; `grants`, `revokeGrant` | reviewers: `setMode`, `revoke` | (none) |
| Runs | `vcs::Runs` (`RunControl`): `judge`, `begin`, `allow`, `deny`, `finish`, `runs`, `grants`, `revoke`, `expire`, `stateDenial` | `getCommands`, `runCommand`, `undoRun`, `withdrawRun` (its own run that waits); reviewers: `allowRun`, `denyRun`, `revokeRun`; `review` carries `runs` and `runGrants` | `list_commands`, `run_command`, `undo_run` |
| History | `log`, `revert`, `undo`, `restore`, `submitRestore`; `resolve`, `diff`, `blame`; the film: `documentAt`, `previewCommit`, `previewedCommit` (the person's only); `vcs::Repository::undoPlan`, `undoRevision` | `getHistory` (`limit`), `diff`, `blame` (`target`), `revert`, `undo`, `undoPlan`, `restore`, `committed` | `get_history`, `get_diff`, `get_blame`, `revert_revision`, `restore_revision` |
| Change sets | `exportChanges`, `importChanges`, `hasImported` | `exportChanges` | `export_changes` |
| Packages | `exportPackage`, `inspectPackage`, `proposePackage`; `resolveLeftOut(proposal, path, theirs, reviewer)` | reviewers: `resolve` (`proposal`, `path`, `take`: `mine` or `theirs`) | (none) |
| History on disk | `fromFile` does it; `setHistoryDirectory`; `vcs::Repository::openHistory` | (none) | (none) |
| Programs | `sourceDocument`, `programAuthors` | `source` in `hello` and `document` | `get_screen`, `find_nodes`, `submit_revision` |
| In the screen file | `permissions` (`allow`, `ask`, `deny`, `reviewers`), `locked`, steps `accept`/`reject`/`preview`/`endPreview`/`restore`/`revert`/`undo`, variables `proposals`/`history`/`preview`/`mode` | | |
