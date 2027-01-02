# Assistant

A chat with the agents connected to an app, as one JSON file to `include`. A round launcher at the bottom right opens
a panel where the person asks for a change in plain words; the agents answer, and the proposals they open come back as
cards to preview, accept or reject. The JSON version (`assistant.json`) holds no code: it is built from the built-in
chat components (`chatBubble`, `typingIndicator`, `proposalCard`, `chatComposer`, `chatLauncher`), the `ask` step and
the `ask:reply` event ([`SCREEN_FORMAT.md`](../../../../SCREEN_FORMAT.md)). The Lisp version (`assistant.lisp`) is a
program: it draws its own cards, typing indicator and review history in Lisp, and keeps only the bubble, the composer
and the launcher from the built-in ones.

```json
"include": ["../shared/addons/assistant/assistant.json"]
```

The path is relative to the screen file. Everything the add-on adds is named `assistant…`, so it merges into any
screen without meeting the app's own names.

## What the person sees

- **The launcher**, 40 pixels in the bottom right corner, 16 from the edges, with a badge for the replies that came while
  the panel was closed (in the Lisp version, plus the proposals and runs waiting for the person).
  It is always there by default. An app that sets `state.assistant.show` to `false` hides it until an agent connects
  or a conversation is kept. `Ctrl+Shift+A` (`Cmd+Shift+A` on
  macOS) opens and closes the panel from anywhere.
- **The panel**, 380 by up to 560 pixels, which grows in from the launcher (in the Lisp version it shrinks back into it
  as it closes; with reduced motion it just appears and goes). Its header says how many agents are
  connected, or that none is; with none, a note says to set up a provider of intelligence in the AffrescoUI
  Launcher's Settings (the host then runs an agent of its own, `modules/ui/intelligence`, for an app whose `app.json`
  declares the `assistant` capability and that the person allowed it), or to connect an agent over MCP. An empty conversation shows three suggestions
  to ask with a click.
- **Moving and folding it**: drag the header, and the panel follows the pointer, always wholly inside the window; the
  arrow keys move it too, with the header focused. Its place is kept on this computer (`persist`), as its distance from
  the nearest corner, so it stays there when the window's size changes, and *Back to the corner* (in the header, once
  moved) puts it back over the launcher. *Fold* (the chevron), or a double click on the header, leaves only the header,
  which then says how many proposals wait and whether the agent works; the same again, the launcher or the shortcut
  unfolds it, and it opens unfolded. The app under it stays usable: a click outside reaches the app and closes nothing.
  In a window narrower than 480 pixels it stays in its corner.
- **Past conversations**: *New conversation* (the pen in the header) keeps the one shown
  with the past ones and empties the panel, and *Past conversations* (the clock beside it) lists them in place of the
  conversation, newest first, 50 at most, each with its title (its first request, on one line), when it was and how many
  messages it has. A click goes on with one where it was (the one shown joins the list in its place), its bin deletes
  it, and *Delete all* deletes them all. Sending a message goes back to the conversation. What the host was asked to ask
  (its `--ask`, e.g. a new app's first request from the Launcher) starts a conversation of its own.
- **The conversation**, as Claude Code and Codex show one: the person's messages in soft bubbles, the replies as plain
  text, each with *Copy* (to the clipboard) and *Retry* (asks the request it answered again), a typing indicator
  while a request is being worked on,
  and a card for every proposal a reply opened, with its first changes ("set /path to value"). Every other proposal
  waiting for review (one an agent opened without a reply, e.g. from a terminal over MCP) has a card too, after the
  conversation, so the app's assistant is where the person reviews every change. A card's buttons show while the
  proposal waits for review; after, it says *Accepted* (wherever it was accepted: on the card, in the changes window or by
  another client), *Rejected*, or *Closed* (rejected elsewhere, or closed by its author). On a host that has it, *Review changes* opens the host's own window on the change, file by
  file ([VERSION_CONTROL.md](../../../../VERSION_CONTROL.md), "The changes, file by file"); once a proposal is accepted,
  on the commit that merged it (in the Lisp version, a rejected or closed card has no link: nothing landed to open).
- **The cards, in the Lisp version**, flow as a column, so a long title or change never runs over the next part: an
  icon, the title (wrapped), who it is from and how much it changes, the status as a pill (*Waiting*, *Previewing*,
  *Accepted*, *Rejected*, *Closed*, *Undone*), then each change on its own lines, its operation as a coloured tag (`add`, `set`,
  `remove`, `move`), what it changes and the value it gives, each cut to one line. Three show, and *Show all N changes*
  unfolds up to 20 (*Show 20 of N changes* when a proposal has more; *Show fewer* folds them). While a proposal shows in the app, its card is outlined and says so,
  and *Preview* becomes *Stop preview*. The buttons have icons and darken under the pointer and while pressed; the
  conversation's own changes (a card unfolding, a message arriving) move by themselves (`"morph": "all"`). Just after
  the person decides, the card says so for six seconds, then the word fades: *Accepted: the change is in the app now*
  with *Undo* (a `revert` of the commit that merged it, the changes after it kept; the card then says *Undone*), or
  *Rejected: the app stays as it was*. The cards find the commit that merged each proposal in one table
  (`computed.assistantMerges`), not by reading the whole history each.
- **The review history, in the Lisp version**: the header's button with two branches (a badge counts the proposals
  waiting, and pulses once when a new one arrives) shows, in place of the conversation, the proposals waiting, every
  change that landed, and the proposals rejected here. First the proposals waiting, as compact cards to decide on there
  (unfolding one there leaves its card in the conversation folded), then every change decided, newest first, on a
  timeline: *Accepted* (a proposal merged), *Applied* (a change that needed no review), *Undone*, and *Rejected* (one
  the person rejected on a card here, kept with its title, its first 20 changes, how many it had, and its last head,
  the 50 latest; one rejected in the changes window isn't listed). Chips filter them (*All*, *Waiting*, *Accepted*,
  *Rejected*), before the history is cut to its 50 latest, so an old merge still shows under *Accepted*. Each entry
  has its title on one line, cut to its width, and under it what became of it, how many changes (a rejected one) and
  who, then when, short (*Dec 17, 9:05 AM*); its tooltip has them in full, with its number. On a host with the changes
  window (`changes.available`), the history opens there, the git-like diff file by file: *Open the Changes window*
  (with its shortcut, Cmd+Shift+D on macOS, Ctrl+Shift+D elsewhere) under the heading (`changes.open` with `{}`), and
  an *Open diff* button on each entry: a commit's (`{commit}`, its full id; a click on its row does the same), or a
  rejected proposal's, read-only at the head it was rejected at (`{proposal, head}`). A rejected proposal's row unfolds
  its changes in place, with a chevron down (up to fold), and *The first 20 of 45 changes* when it had more. Without
  the window, a commit's row is a plain item (no pointer, no tint) and the heading's note doesn't promise a click. The
  history is main's own (`history`), so it holds the changes made from anywhere, not only from this chat.
- **Runs**, as cards: every run of one of the app's commands an agent asked for (the `runs` variable), after the
  conversation, the last 20. A card says what ran (the command's title), for which agent, its first three arguments
  as the agent wrote them (on one line, cut at 60 characters, never evaluated) and how it ended: *Ran* (with *Undo*
  while what it changed can be put back), *Denied* with the reason, or, while it waits, *Run*, *Always allow* (a run
  grant: the agent runs it again without asking) and *Don't run*. A run only the window may allow (a command that
  asks the person each time, or one that reaches a service that writes) has no buttons: the window asks. The
  launcher's badge counts the runs that wait too. The buttons are the person's own steps (`allowRun`, `denyRun`,
  `undoRun`), refused while an agent's reply runs an action, so a reply never decides a run.
- **Files**, as cards with an icon of their kind (a picture, a sound, any other file), their name and their size or
  length: the files attached to the next message inside the composer (each removable), the files sent with a message,
  and a proposal's assets with its run-once steps.
- **The model picker**, in the composer's bar next to *Attach* (`+`): the model the requests use, at first the person's default from the
  Launcher's Settings, and a menu of the provider's models (the default marked). The choice is the app's own (kept
  with `persist`) and goes with every request as the `ask` step's `options` (`{ "model": "opus" }`). In the Lisp
  version the options also carry `conversation`, the conversation's id (given at its first request), and `earlier`, its
  last six exchanges, oldest first (`{ asked, said }`, each on one line and cut at 100 characters), when it has some,
  so an agent can follow up after a restart. It shows only
  when the host's own agent is connected (the peer `agent`) and answers the read-only native `assistant.models`
  (`{ provider, default, models: [{ id, name }] }`, `Intelligence.hpp` in `modules/ui/intelligence`), which reveals nothing
  secret and changes nothing; elsewhere (MCP-only setups, other hosts) it hides.
- **Pointing**: *Point at something* (the arrow after *Attach*, or `Ctrl+Alt+A`, `Cmd+Alt+A` on macOS, from anywhere)
  lets the person show the agent what they mean. The panel steps aside, a hint says to click what they want to change
  (Escape cancels), and the element under the pointer is outlined; the keyboard walks the elements too (Tab, the
  arrows, Enter). The click picks, and doesn't reach the app; Shift+click (or Shift+Enter) adds an element, outlined,
  and goes on, so a plain click picks the last of several. The panel comes back with each element as a chip above
  the field (its type and where it is written: a program's definition, or a document's node), up to four, each with a
  remove button and, on a host with a changes window, *Show source*. The chips go with the next message, which shows
  them in the conversation. The record says where the element is written, never what it shows (the `pick` step,
  [SCREEN_FORMAT.md](../../../../SCREEN_FORMAT.md)); a commit since drops it quietly, as where it was may have moved.
- **Drawing**: `assistant.draw` (`Ctrl+Alt+D`, `Cmd+Alt+D` on macOS, or the host's Draw tool; no button of its own)
  lets the person draw where something goes: boxes, ellipses, arrows, crosses (the `pick` step's `"sketch"`). The
  panel steps aside as it does for pointing, and comes back with one chip, *Drawing · N marks*, whose tooltip says
  what each mark is and where ("A box at the end of Sidebar"), and the field says *Say what goes there*. One drawing
  per message: a new one takes its place; it counts toward the four. The request carries its id, and the engine sends
  the record, never its ink. The card of a proposal that answers it says whether it landed there (the reply's
  `drawn`): *Where you drew*, *Also changes N other parts* or *Not where you drew*.
- **The composer**, a card with the text above and a bar below: *Attach* (`+`, or drop files on the panel), *Point at
  something* and the model picker at its start, a round send button at its end. While an agent works on a request, the send button is a
  *Stop* button: it cancels the requests in progress (`cancelAsk`), the agents are told, and what they send after is
  dropped. Enter sends, Shift+Enter starts a new line, Cmd+Enter (Ctrl+Enter) sends the draft as a request even when
  it reads as Lisp, Escape closes the panel and gives the focus back to the launcher (in the Lisp version, from the
  review history or the past conversations Escape first goes back to the conversation). Tab goes on
  from the panel to the app.

A chat request is a request, never an approval. The agent's change waits as a proposal, and only the person's
*Accept* on the card (or another reviewing client's) merges it; the reviewer is the person, not the agent.

## The two views

The person reads changes in one of two views, chosen with the `</>` button in the header (lit in Advanced) or in the
AffrescoUI Launcher's Settings. **Simple**, the default, says what a change does; **Advanced** shows its code too, and is
what the rest of this file describes. Simple hides code, never a warning.

| | Simple | Advanced |
|---|---|---|
| A card | *From the assistant*, then what the change affects in words: *Changes how 3 parts look*, *Changes what the app does*, and what becomes of the data. *Your data stays as it is* shows only when neither the records (`impact.data`), nor what is in the app now (`impact.state`), nor a step run once may change it | Who it is from, how many elements changed, and each change with its path and value |
| Warnings | Each in a box of its own, those about losing data and conflicts in the danger colour: data removed or changed (with how many records, and how many can be put back), data the change no longer fits, a change of what is in the app now, a conflict, files it brings or removes, what it does once when accepted, parts it leaves out, *Not where you drew*, and why only the person may accept it. While it clashes with changes made since, there is no *Accept* | As its lines and tags show them |
| After it is accepted | *Undo*, on the card | *Review changes*, where the host has a changes window |
| The review history (Lisp version) | *Accepted*, *Changed*, *Undone*, *Rejected*, with who and when, and *Undo* on each change that is in the app | *Applied* for *Changed*, the numbers, the changes window and *Open diff* |
| The field (Lisp version) | Takes requests only: Lisp is sent as a request, never evaluated | Evaluates Lisp |
| The elements pointed at | Their chips | Their chips, with *Show source* |

The run cards are the same in both. A card keeps the facts it was drawn from, so it says the same once the proposal is
decided; one from before the Simple view says how much it changed, and nothing of the data.

*Undo* on a change made a while ago asks the engine what it would take (the `undoPlan` step in the Lisp version). When
nothing later was built on the change, it is undone at once. Otherwise the card or the entry says so, and *Ask the
assistant to undo it* sends that as a request.

The host keeps the choice, one for every app, through two natives (`modules/ui/intelligence`): `assistant.view`, read when
the panel shows, and `assistant.saveView`, which takes only the person's own press. On a host without them the choice is
the app's own, kept with `persist`. Every request says which view its answer is read in (`options.view`), so an agent can
write for it.

## The input takes Lisp

In the Lisp version (`assistant.lisp`), in the Advanced view, the field also evaluates Lisp. A draft counts as Lisp when `describe-form`
says so: it starts with `(`, reads, and every form is a definition or a call of something the program can run, so
`(+ 1 2)` and `(defn greet [] "hi")` are Lisp, `(please make it blue)` and `make the title blue` are requests.
`computed.assistantForm` holds what `describe-form` answered, `nil` for a request.

- **The preview.** While the draft is Lisp, a line over the field says what Enter would do: *Lisp: defines `greet` in
  `evaluated.lisp`* (or *replaces*, for a name the program has), *Lisp: defines 3 definitions*, or *Lisp: runs 1
  form*, with the names and files in the code font. A draft the person didn't type in the field (pasted, or set by a
  step) adds *You will be asked to confirm: this text was not typed here.* An *Ask instead* link sends it as a request.
  The send button says *Evaluate*. With no Lisp there is no line and the panel is as before.
- **Enter** evaluates it (`evaluate`, with `:confirm true`): the draft joins the conversation as a `code` message,
  then its value as a `result` (`=> 3`) and the field empties. An error shows as a `result` in the danger colour and
  keeps the draft, to fix it; a *no* to the window's question is such an error (nothing ran). Definitions land in
  `evaluated.lisp`, or replace the one of the same name where it is.
- **Who the change is by.** The person: a revision by `user`, as a change made in the editor would be. Only what the
  person typed in the field counts without a question; anything else waits for their yes in the window's own
  question, which no peer can answer. An agent's message can never be evaluated from here, and `describe-form` tells
  only the person's code what a text is.
- **The JSON version** (`assistant.json`) is unchanged: its screens have no program, so the input stays requests only.

`state.assistant.codeFont` names the font of `code` and `result` messages and the preview's names: `"default"` until
the app sets it to a monospace font of its own (`:onLoad [{:set state.assistant.codeFont :to mono}]`), since fonts are
the screen's. The strings are the `assistant.lisp.*` keys.

## State and actions

All in `state.assistant`:

| Field | What it is |
|---|---|
| `open` | Whether the panel is open |
| `lift` | Pixels to raise the launcher and the panel by, over a panel of the app's own at the bottom right (`0` by default), e.g. `{ "watch": { "state.findBar": [{ "set": "state.assistant.lift", "to": "{{computed.findHeight}}" }] } }` |
| `size` | The launcher's diameter in pixels (`40` by default); the panel opens just over it |
| `inset` | Pixels between the launcher (and the panel) and the window's right and bottom edges (`16` by default) |
| `side` | The corner: `"end"` (the bottom right, the default) or `"start"` (the bottom left) |
| `floor` | The height of the app's own bar along the bottom (a status bar), which the launcher and the panel stay above (`0` by default). An app whose corner holds content says where the launcher goes with `side`, `floor`, `inset` and `size`, set as it starts, e.g. `"onLoad": [{ "set": "state.assistant.floor", "to": 22 }]` |
| `floors` | `form → floor`, for the forms whose bar at the bottom isn't as high as `floor` (`{}` by default), e.g. `{ "compact": 60 }`. What the device covers (`window.safeArea`) is added to it and to `inset` |
| `show` | Whether the launcher shows when no agent is connected and no conversation is kept (`true` by default) |
| `draft` | The composer's text |
| `codeFont` | The font of evaluated code and its results (`"default"` until the app names a monospace one) |
| `messages` | The conversation: `{ mine, from, text, time, error }` (a reply also has `asked`, the request it answers, for *Retry*; *Stop* adds one with `note: true`), `{ kind: "files", files }` for files sent, `{ kind: "pointed", items }` for the elements pointed at, and `{ kind: "card", id, title, summary, lines, time }` for a proposal (`summary` ends with whether it landed where the person drew, for a request with a drawing), `lines` being its first three `changes`, and, in the Lisp version, `{ kind: "code", mine, text }` for a draft evaluated and `{ kind: "result", text, error }` for its value or error (at most 200, the oldest dropped) |
| `decided` | `proposal id → "accepted" or "rejected"`, as the person decided on the card |
| `unread` | The replies since the panel was last open |
| `pending` | The id of the last request sent |
| `view` | How the person reads a change: `"simple"` (in words, the default) or `"advanced"` (its code too) (persisted) |
| `viewShared` | Whether the host keeps the view, for every app |
| `undoStuck` | The change an *Undo* couldn't undo by itself, `{ commit }` (and `later`, in the Lisp version: whether later changes were built on it), or `null` |
| `undoing` | In the Lisp version: the commit whose undo is being planned, or `null` |
| `model` | The model the person chose in the picker, or `""` for their default (persisted) |
| `models` | What `assistant.models` answered, or `null` (the picker hides) |
| `modelMenu` | Whether the picker's menu is open |
| `attachments` | The files attached to the next message |
| `pointed` | The elements pointed at for the next message: the `pick` step's records (`id`, `node`, `type`, `source`, `revision`, ...), and at most one drawing's (`kind: "sketch"`, `marks`) |
| `pointing` | Whether the person is pointing now |
| `justPointed`, `justDrawn`, `wasOpen` | The records just picked (a list) or the drawing just made, and whether the panel was open, while pointing or drawing |
| `copied` | The place of the message just copied, for a moment, or `null` |
| `conversation` | The id of the conversation shown, or `""` for a new one until it is kept (in the Lisp version, until its first request) (persisted) |
| `conversations` | The past conversations, newest first, 50 at most: `{ id, title, time, count, messages }`, `time` being its last message's and `count` its messages with words (persisted) |
| `history` | Whether the past conversations show in place of the conversation |
| `reviews` | In the Lisp version: whether the review history shows in place of the conversation |
| `reviewFilter` | In the Lisp version: the review history's filter, `"all"`, `"waiting"`, `"accepted"` or `"rejected"` |
| `expanded` | In the Lisp version: the cards unfolded, `key → true` (`p<id>` a proposal's in the conversation, `w<id>` its compact card in the review history, `r<id>` a run's, `x<id>` a rejected proposal's in the review history) |
| `rejected` | In the Lisp version: the proposals rejected here, newest first, 50 at most: `{ id, title, author, head, base, time, after, lines, total }`: `head` and `base` the proposal's when it was rejected, which open it in the changes window; `after` is the number of the newest commit when it was rejected, which places it in the timeline; `lines` keeps the first 20 of its `total` changes (persisted) |
| `confirmed` | In the Lisp version: what the person just decided on a card, `{ id, kind }`, for six seconds, or `null` |
| `simulate` | For tests only: see below |

Two computed values are an app's to replace with its own, for a launcher that follows what the app shows without the app
writing any state as it does (a form shown must write none):

| Computed | What it is |
|---|---|
| `computed.assistantRise` | Pixels the launcher, and the panel over it, rise above `floor` and `lift` (`0` unless replaced), e.g. over a phone form's sheet. A panel the person moved stays where they put it |
| `computed.assistantLauncherSize` | The launcher's diameter (`state.assistant.size` unless replaced), e.g. larger where a finger presses it |

In Lisp: `(defcomputed assistantRise "Over the sheet of the phone form." (if (= form "phone") computed.sheetHeight 0))`. In
JSON: the same name in the app's own `computed`.

`messages`, `decided`, `model`, `view`, `conversation`, `conversations` and `rejected` are persisted (`persist`); whether the
panel is open, or a list shows, is not. In the Lisp version a card message keeps the proposal's `author` and its first 20
`changes` as `lines`. In both versions it keeps `facts`, what the change affects and warns of (`computed.assistantFacts`,
the same for a proposal that waits), and `drawn`, where it landed.

| Action | What it does |
|---|---|
| `assistant.toggle`, `assistant.open`, `assistant.close` | Open and close the panel |
| `assistant.escape` | While the last words said are awaited, gives them up; in the Lisp version, from the review history or the past conversations, back to the conversation; else closes the panel |
| `assistant.ask` | Sends `text` (with `{ "text": … }`) as a request, as the suggestions do |
| `assistant.start` | Starts a new conversation, opens the panel and sends `event.text` as a request: what the host's `--ask TEXT` runs once the window is up. `event.picks`, the host's records of the parts it kept as picks (`Screen::keepPick()`), show as chips and go with it; a record whose `id` the engine didn't give (`pick-…`) is ignored |
| `assistant.send` | Sends the draft and empties it; in the Lisp version a draft that is Lisp is evaluated instead |
| `assistant.askDraft` | Sends the draft as a request, Lisp or not (*Ask instead*, Cmd+Enter) |
| `assistant.preview`, `assistant.accept`, `assistant.reject` | Review the proposal `id` |
| `assistant.undoAccepted` | In the Lisp version: reverts the commit that merged the proposal `id` (its card's *Undo*) |
| `assistant.setView` | Chooses the `view`, `"simple"` or `"advanced"`; where the host keeps it, only from the person's own press |
| `assistant.loadView` | Asks the host for the view (run each time the panel opens) |
| `assistant.undoMerged` | In the Lisp version: undoes the proposal `id`, accepted a while ago, or says why it takes more than a click |
| `assistant.undoChange`, `assistant.askUndo` | In the JSON version: undo the commit `commit`, or say why not; and ask the assistant to undo it |
| `assistant.openChanges` | In the Lisp version: opens the host's changes window on its own page (`changes.open`); a host without it does nothing |
| `assistant.loadModels` | Asks the host for the models (run when the panel shows) |
| `assistant.pickModel` | Uses the model `id` for the next requests (the default is kept as `""`) |
| `assistant.stop` | Cancels the requests in progress and says so in the conversation |
| `assistant.retry` | Asks `text` again (a reply's `asked`) |
| `assistant.copy` | Copies `text` to the clipboard; `at`, its place, shows *Copied* for a moment |
| `assistant.attach`, `assistant.drop`, `assistant.unattach` | Attach files from the OS dialog or a drop, or remove the file `id` |
| `assistant.point` | Lets the person point at an element for the next message (from a click or a key of theirs: a pick starts only from the person's own input) |
| `assistant.unpoint` | Takes the element `id` (a record's) from the next message |
| `assistant.draw` | Lets the person draw where something goes, for the next message (from a click or a key of theirs, as `assistant.point`) |
| `assistant.listen` | Turns the microphone on, what the person says written in the field at its caret, or off, keeping the words (from a press or a key of theirs); nothing is sent |
| `assistant.showSource` | Asks the host to show where the element `record` is written (`changes.open`); a host without it does nothing |
| `assistant.clear` | Forgets the conversation, without keeping it with the past ones |
| `assistant.new` | Keeps the conversation with the past ones (`assistant.keep`) and starts a new one |
| `assistant.history` | Shows the past conversations, or the conversation again |
| `assistant.reviews` | In the Lisp version: shows the review history, or the conversation again |
| `assistant.filter` | In the Lisp version: filters the review history by `kind` |
| `assistant.expand` | In the Lisp version: unfolds the card `key`, or folds it again |
| `assistant.resume` | Goes on with the past conversation `id`, keeping the one shown in its place |
| `assistant.forget`, `assistant.forgetAll` | Delete the past conversation `id`, or all of them |
| `assistant.allowRun`, `assistant.alwaysAllowRun`, `assistant.denyRun` | Run the waiting run `run`, run it and grant its agent that command, or refuse it, from its card |
| `assistant.undoRun` | Puts back what the run `run` changed |

An app can run them from its own menus or buttons, e.g. `{ "run": "assistant.open" }`, or a menu item that points:
`{ "label": "Point at something", "onClick": [{ "run": "assistant.point" }] }`.

## Speaking a request

The microphone beside the field (Cmd/Ctrl+Alt+V, `assistant.listen`) writes what the person says where the caret is, as
they speak (the `listen` step; SCREEN_FORMAT.md, "Speaking into a field"). A tap turns it on and off, a press held is
let go to stop, Escape puts the text back. Nothing is sent: they read the words, correct them and press Enter. While it
is on, a halo behind the icon grows with the voice (it stays still with reduced motion), and the window shows its own
mark. An app needs the `microphone` capability in its manifest, with a reason, and its host a recogniser; without one
(`listening.reason` is `none`) the button isn't there. Where the person can set one up (`setup`: a speech-to-text server
on Windows and Linux), the button is there and says how. What goes wrong is said in the conversation, by its code
(`assistant.voice.*`).

## Restyling and strings

The colours are the `assistant.*` tokens, each with a light and a dark value: `accent`, `accentHover`, `onAccent`,
`surface`, `raised`, `border`, `text`, `dim`, `dot`, `accentSoft`, `success`, `danger`, `dangerSoft`, `warningBackground`, and in the Lisp version
`successHover` and `successSoft`; `successSoft` and `dangerSoft` are the pale tints behind the status pills, the
operation tags, the review history's dots and the Simple cards' warnings about data. `warningBackground` is
the pale tint behind the note shown when no agent is online and a Simple card's warnings, under `text`: map it to a background colour, not
to a bright warning colour. A screen's own `tokens` win over an included file's, so an app restyles the add-on by
redefining them, e.g. `"assistant.accent": "@accent"`.

The strings are the `assistant.*` keys in English, Spanish and French; the panel follows the screen's direction
(`"dir": "auto"`). A screen adds a language, or rewords one, with the same keys in its own `strings`.

## Tests

The rendering check draws the add-on through `tests/render/screens/assistant.screen.json`, whose runner has no agents:
`state.assistant.simulate` stands in for them, with `online`, `pending` (the ids waiting for review), `working`,
`proposals` (as the `proposals` variable lists them), `models` (as `assistant.models` answers) and `listening` (as the
`listening` variable). `runs` stands in for the
`runs` variable (`test.runs` sets four: one ran, one denied, one waiting and one only the window may allow). An app leaves it `null`, and the add-on reads `peers`,
`requests` and `proposals`.

`tests/unit/assistant_addon.cpp` drives the same screen in a headless window: the keys, the focus, the persisted
conversation, a request to an agent connected in the process, whose proposal the person accepts or rejects with
the card's buttons, and pointing (by mouse and by keyboard alone, the chips, the request's `picks`, the limit of four
and *Show source*), and drawing (the chip, one per message, the request, the card's line, in both notations). `e2e_test.py` runs the whole loop with the stock host and the MCP server as the agent, on
`e2e.screen.json`, where a timer stands in for the person: the offline answer, then a request taken with
`wait_for_request` (`origin: "app"`), the agent's proposal and reply, the card accepted (the change is on main), and a
second card rejected. ctest runs it as `assistant_e2e`.

The test screens open in the Advanced view; `test.simple` shows the Simple one. `tests/unit/assistant_simple.cpp` drives
it in both notations: a proposal with every warning loses none of them and shows no code, a card keeps what it said once
decided, *Undo* undoes a change or says why not and asks the assistant, Lisp typed in the field is a request, the
header's button chooses the view here or on a host that keeps it, where no action without the person's press does, and a
request says its view. The `assistant-simple*` and `assistant-lisp-simple*` scenarios draw it, with `test.warnings`
standing in for the proposal with every warning.

`tests/unit/assistant_runs.cpp` drives the run cards on both test screens, whose command `test.note` an agent
connected in the process asks to run: it waits on its card under the agent's name, *Run* runs it and *Undo* puts it
back, *Always allow* adds a grant, *Don't run* refuses it, the arguments show as written, and a run only the window
may allow has no buttons.

The Lisp input is drawn through `tests/render/screens/assistant-lisp.screen.lisp` (the preview over a typed
definition, and the conversation after an evaluation), its cards (`assistant-lisp-card`, a proposal whose changes
include one with line breaks, folded and unfolded) and its review history (`assistant-lisp-reviews`, with `test.cards`
standing in for a proposal waiting, main's history and a rejected proposal). `tests/unit/assistant_reviews.cpp` drives
them with real proposals: a card's changes each on one line and unfolded, then the review history, where the person
accepts one proposal and rejects another and both stay, filtered and unfolded; on a host with a changes window (its
`changes.open` recorded), a commit's *Open diff* and its row open its full id, a rejected one opens at its head, and
without the window no row is a button; a proposal accepted elsewhere says *Accepted* on its card, one accepted there
can be undone, and the word fades; the *Accepted* filter keeps merges older than the 50 latest commits; Escape steps
back before it closes; and a request carries its conversation's id, and after a resume its last exchanges.
`assistant-lisp-open-diff` and `assistant-lisp-escape` draw the history with the window's buttons, a rejected entry
unfolded with its count, and the panel closed by Escape. `tests/unit/assistant_lisp_input.cpp` drives it with real
keys: a typed definition (one revision by `user`), an expression (no revision), words that stay requests, a pasted
and a step-set form (the window's question, *no* then *yes*), Cmd+Enter and *Ask instead*, an error, an empty draft.
