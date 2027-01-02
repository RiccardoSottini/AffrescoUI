# infrastructure: where a server runs, as a document

`infrastructure` reads where a server runs (RFC 0009 section 12): which product each of its resources is, what runs
together, where requests come in, and what nothing may exceed. It is a document of its own
(`affrescoui-infrastructure`), written as a few small definitions and checked against the server: a resource left out, or
a product that can't keep the promise the server asks for, is refused by name before anything starts. It opens no
socket and holds no provider's key. Target: `affrescoui::infrastructure` (uses `core`, `notation`, `lisp`, `data`,
`telemetry` and `server_core`).

## Public headers (`include/affresco/infrastructure/`)

| Header | Offers |
|---|---|
| `Infrastructure.hpp` | `readInfrastructure` (a file and what it requires, as a document); `Infrastructure` (the document checked and built: resources, processes, entries, outputs, rules, and what each process may reach); `usualInfrastructure` (the laptop and the memory one of an app that has neither); `reachOf` (what one definition of a server reaches) |
| `Judging.hpp` | `holds`: whether a rule about measurements does, for whoever reads them |
| `Provided.hpp` | `openInfrastructure`: an app's folder and a name, to what `serve`, `check` and the cases need: where the stores are, the address, the secrets, the clock, the faults, where telemetry goes, and where secrets are read from. `OpenStores` opens the stores |
| `Map.hpp` | `mapOf`: the infrastructure as a Mermaid diagram, derived, so never out of date (`affrescoui map`) |
| `Plan.hpp` | `planOf`: what a change between two revisions would make, change, set aside and take away, the rights gained and lost, the promises and what keeps them; `filesOf`: the files a provider's own tools apply (`affrescoui infrastructure plan`) |
| `Products.hpp` | `Product` (what a resource can be, and which promises it keeps); `Adapter` (what knows a provider's products) |

## Invariants

- **Nothing in an infrastructure runs.** A value is data. A plain word that a `def` names is that value, and a rule's
  test is a tree of comparisons over measurements.
- **Every resource of the server is provided, and keeps its promise.** What the server doesn't declare is a warning.
- **Nobody writes a right.** `grants()` follows from what a process runs: a secret, a connection or a queue it doesn't
  reach isn't there for it, and `Provided::secret` gives only those.
- **An infrastructure isn't trusted with the computer.** `provide()` refuses one whose secrets, records, files or answers
  lead outside the app's folder, `ProvideOptions::data` and the folders in `ProvideOptions::outside`, before it opens
  anything. `Provided::allowRemote` is what the document asks for, and whoever serves it decides. The files for a container
  hold both options (`src/adapters/Command.hpp`).
- **A store that is one file has one process.**
- **A secret's value is never in an error, a log or a document.** A file of secrets that others can read, or that git
  tracks, is refused.
- **On a laptop or in memory, nothing outside this machine is called by accident.** `Provided::refused` names each
  `defconnection` the document doesn't provide, with the line that would: another address (a sandbox), `answers`,
  `:private true` for one on this machine's network, or its real address, written on purpose.
- **What this build can't run on is refused by name.** A PostgreSQL is opened by a build that has it
  ([`postgres`](../postgres/README.md)): at its `:url`, or the address in the process's `AFFRESCOUI_RESOURCE_<name>`, with
  the secret that `:password` names, and the one that `:signing` names to sign who may enter. The program is given neither. Signing in with a provider's own identity isn't there.

## The files (`src/adapters/`)

An adapter turns the document into `Thing`s, which the plan compares, and into files. It never applies them.

- **`compose.yaml`** (`Compose.cpp`) for one machine's containers: the image `affrescoui-serve`
  (`apps/server/serve/Dockerfile`), read-only, with no privileges, each secret a file, and a copy of the store beside it
  where `:copyTo` says so. The port is published on the machine's own loopback: the proxy in front holds the certificate.
- **`main.tf.json`** (`Aws*.cpp`) for OpenTofu and Terraform, the same bytes for the same document. Each process has a role
  of its own with what `grants()` says and nothing else; a secret's value is in no file; what holds records can't be
  destroyed, and is set aside when the document no longer has it (`aside.tf.json`: a `removed` block, from version 1.7).
- **Cost** is "unknown": nothing here knows a price.

## Where to add things

- A def-form or a key: the table in `src/Words.cpp`; what it means, `src/Infrastructure.cpp`; its checks,
  `src/Checks.cpp` or `src/ResourceChecks.cpp`.
- A product reached by a protocol: the table in `src/Products.cpp`. A provider, and what only it has: a file in
  `src/adapters/`, the one place where a company's products are named.

Tests: `tests/server/infrastructure_*.cpp`.
