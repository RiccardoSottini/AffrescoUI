# server/ask: a server asked in words

A person says what they want, and is answered with words, with a command to confirm, or with a proposal (RFC 0009
section 8). The model that answers is a resource behind an interface. Target: `affrescoui::ask` (uses `server_core`,
`server_work`, `telemetry`; `contract` and `data` inside).

| Header | What it is |
|---|---|
| `Asking.hpp` | `Asking`: answers what people ask, on threads of its own; `termsOf`: what `:ask` says; `playedAgain`: an asking with the model's kept answers |
| `Model.hpp` | `Model`, the interface; `Written` (answers in a file, for cases), `Again` (kept ones), `modelOverHttp` (a model that serves `/v1/chat/completions`) |
| `Ledger.hpp` | `Ledger`: what was asked, what came of it, what it used; `openLedger(where)`, a table beside the records |
| `Definitions.hpp` | `Definitions`: `find` (words in, definitions out) and `one` (a definition by its address); `changedBetween` two versions |
| `Dialogue.hpp` | What the model is told, and what it says, read as data |

```clojure
:ask {:answers assistant :for [guest kitchen owner] :keep "30d" :perMinute 6 :tokensPerDay 50000}
```

## Invariants

- **Whoever answers reads as the person who asked,** as an agent besides: their roles, their rules, no private field. What it
  says of the program is the same: only who may change it, or reviews its changes, reads its text (`keeps`).
- **It runs nothing.** A command goes back with arguments that were checked, and with hints from the contract, which the
  model's words can't change. The person runs it.
- **The answer about a proposal is the server's own sentence,** so a model can't say that a change was sent when none was.
- **What a look finds is data:** one JSON object with a note that says so. A record's text can't end it.
- **A model's answer is untrusted:** 256 KiB, 32 levels, read by `readStep` and never evaluated. Eight looks, and three
  answers that can't be used, end an asking.
- **It spends money, so it is bounded three times:** askings in a minute for each viewer, one at a time; tokens in a day
  for each viewer; and the resource's `:budget` for everyone, counted when the infrastructure gives the model a price.
- **What was said is kept for `:keep`,** then forgotten; what was used stays for its day, with nobody's words.
- **The model's answers are inputs:** kept in order with the commit and the version, they play the asking again.
- **Never on the server's thread.** `Asking` reaches the server through the function it is handed, one question at a time.

Tests: `tests/server/asking.cpp`. Fuzzing: `tests/fuzz/asking.cpp`.
