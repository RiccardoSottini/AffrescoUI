# Prototype for RFC 0009: a server in Lisp, its clients, and the standard between them

What [RFC 0009](../../0009-client-server.md) specifies, written out for one app: **Osteria**, a small restaurant. Guests
order from their table on a phone, the kitchen cooks from a tablet on the pass, and the owner runs the place.

**The app that runs is [`examples/osteria`](../../../examples/osteria).** It began as this folder. The server, its contracts,
its infrastructure and its spaces here are now the same files, corrected where building them proved the first version
wrong. The two clients are still the first sketch: shorter than the ones that run, and never loaded. The folder stays so
that the RFC's examples have a place, its messages can be read, and its sizes can be counted.

Every file a person writes is Lisp. The only JSON is what travels (the messages in `wire/`, the edits an agent sends) and
one document derived for other people's tools (OpenAPI).

## Why a restaurant

- **It has three kinds of people with different rights:** a guest sees one table, the kitchen sees tonight, the owner sees
  everything.
- **It is live:** an order placed on a phone appears on the pass, and a dish marked ready appears on the phone.
- **It has rules that must hold whoever acts:** a dish is never oversold, a paid order never changes.
- **It reaches outside:** a payment provider calls it, and it prints tickets.
- **It has work that waits:** a queue for the printer, a job at three in the morning, a payment in steps.
- **It is small enough to read in one sitting,** and nobody needs it explained.

## The files

| Path | What it is |
|---|---|
| `osteria/app.lisp` | The app: its server, its clients and its infrastructure |
| `osteria/server/index.server.lisp` | `defserver`: what it serves, how people sign in, the middleware it runs, its limits, who may change it. It requires the areas |
| `osteria/server/resources.lisp` | The resources the server uses and doesn't make itself: a store, a queue, a bus, files and a model, each with the promise it asks for, and one secret |
| `osteria/server/<area>/` | A folder for each area: `people`, `menu`, `orders`, `kitchen`, `payments`, `days`. Each is split into the same layers and has only the files it needs |
| `…/models.lisp` | The model layer, what is kept: dishes, tables, orders, lines, staff, days |
| `…/controller.lisp` | The controller layer, what can be asked and done: six queries, eight commands and two routes. Each is a name, its types and one call into the service |
| `…/service.lisp` | The service layer: the plain functions that do the work, each with a sentence |
| `…/rules.lisp` | Three roles, six rules of who may, four rules that must hold |
| `…/middleware.lisp` | Osteria's own checks before a call: the kitchen's hours, a table's code, a bill to pay |
| `…/connections.lisp` | The other companies' systems it calls: the payment provider and the ticket printer |
| `…/work.lisp` | Three topics, a worker, a job and a workflow. Each says who it runs as, and writes only through commands |
| `…/access.cases.lisp`, `…/work.cases.lisp` | Fourteen cases for the rules and the middleware, each with its viewer named, and two for the work, which look at the telemetry |
| `osteria/contract/` | What the server offers a guest and the kitchen, and the guest's contract again as a GraphQL schema and as OpenAPI |
| `osteria/clients/guest/` | The guest's client: a menu, a basket, the table's order, paying, and a notice when a dish is ready; a form for a phone; English and Italian |
| `osteria/clients/kitchen/` | The kitchen's client: the lines that aren't served yet, in three columns; English and Italian |
| `osteria/spaces/kitchen/prep.lisp` | The kitchen's own space on the server: a list nobody else sees |
| `osteria/infrastructure/` | Where it runs: a laptop, memory (for every case), a container, and three clouds. Each is a few small definitions: what each of the server's resources is there, the processes, the entry. `cloud.lisp` holds what the three clouds share, `rollout.lisp` what must hold while a new program is let in, `objectives.lisp` what must stay true while it runs, and `cases/` what the connections and the model answer on the memory infrastructure |
| `osteria/wire/order.jsonl` | An evening on the live binding: sign-in, watches, an order, a read of another table's order answered as missing, an order refused by a rule, an ask, a lost connection resumed |
| `osteria/wire/change.jsonl` | A change to the server and the guest's client: asked, proposed by the assistant, the rule's line added by the owner, judged, accepted, and taken back |
| `osteria/wire/http.txt`, `osteria/wire/order.graphql` | The same order over HTTP and over GraphQL |
| `osteria/wire/trace.txt`, `osteria/wire/telemetry.txt` | The same order as its trace reads, and as it leaves the server: a span, the measurements, two log lines and the journal's entry. The times are an example's |
| `osteria/edits.json` | Five edits that are proposed, to the server, a client, both and the infrastructure (one of them the owner's own), and five that are refused. A running server takes those to the server and its clients; its tests send two of them |
| `osteria/whole-app.cases.lisp` | Three scenarios with five actors: two guests, the kitchen, the owner and the owner's assistant. No command plays them yet |
| `tokens.py` | Counts the tokens the RFC cites |

## Count the tokens

```sh
pip install -r tests/perf/requirements.txt
python3 rfcs/prototypes/0009-client-server/tokens.py
```

The counter is tiktoken's `o200k_base`, a stand-in: compare ratios, not totals.
