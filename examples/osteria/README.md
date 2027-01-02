# Osteria

A small restaurant, as one app: a server written in Lisp ([`server`](server)), and the clients that show it
([`clients`](clients)). A guest orders from the table, the kitchen's board follows by itself, and the table is told when
a dish is ready.

| Client | For | On |
|---|---|---|
| `guest` | A table: the menu, the basket, how far each dish is, the bill | A phone, or a wide window |
| `kitchen` | The pass: tonight's lines, waiting, cooking and ready; a touch moves one forward | A tablet, or a phone |

Both are in English and Italian, light and dark. [`clients/shared`](clients/shared) holds what they have in common: the
colours, the door where someone signs in, and what is said of the connection.

## Try it

Serve it on this computer, with an evening's dishes, and let a table and a cook in. Each `grant` prints a code once:

```sh
affrescoui serve examples/osteria --given examples/osteria/evening.given.lisp \
  --answers examples/osteria/infrastructure/cases/payments.answers.lisp \
  --answers examples/osteria/infrastructure/cases/printer.answers.lisp
affrescoui grant examples/osteria --code table-7 --role guest --name table=7
affrescoui grant examples/osteria --token ada
```

With `--answers`, the card's provider and the kitchen's printer are made up: nothing leaves this computer, and nobody is
charged. Then open the two clients, and write the first code at the guest's door and the second at the kitchen's:

```sh
affrescoui run examples/osteria --client guest
affrescoui run examples/osteria --client kitchen
```

The kitchen takes orders from six in the evening until eleven at night, in Rome. Before that, an order is refused in the
rule's own words, and comes back into the basket. Stop the server while a client is open: what it showed stays, an order
waits, and goes by itself when the server is back.

## What is here

| Folder or file | Holds |
|---|---|
| [`app.lisp`](app.lisp) | The app: its server, its clients, where it may run |
| [`server/`](server) | A folder for each area: `people`, `menu`, `orders`, `kitchen`, `payments`, `days`. Each is split into `models`, `rules`, `controller`, `service`, and `work`, `middleware` and `connections` where it has them |
| [`contract/`](contract) | What a guest and the kitchen are offered, and the guest's again as a GraphQL schema and as OpenAPI |
| [`clients/`](clients) | The two clients, and what they share |
| [`spaces/kitchen/`](spaces/kitchen) | The kitchen's own list of what to get ready: nobody else sees it |
| [`infrastructure/`](infrastructure) | Where it runs: `laptop` (unless you say another), `memory` and `container` can be served; `aws` can be checked and planned; `gcp` and `azure` are written, and refused by name |
| [`evening.given.lisp`](evening.given.lisp) | The dishes and the people of an evening to begin with |
| [`whole-app.cases.lisp`](whole-app.cases.lisp) | Scenarios with several people at once. No command plays them yet |

[SERVER.md](../../SERVER.md) explains the words of the server, and [a tutorial](../../website/pages/tutorials/first-server.md)
builds a smaller one from nothing.

## Look further

What each client may ask and do is in [`contract`](contract), made from the server's program
(`affrescoui contract examples/osteria --write`). `affrescoui check examples/osteria` checks both clients against it.

```sh
affrescoui evidence examples/osteria       # plays the rules' cases, and looks for a way to break a rule
affrescoui map examples/osteria aws        # an infrastructure as a diagram
affrescoui run examples/console --server http://127.0.0.1:7420   # its records, runs and traces, for the owner
```

The [Console](../console) asks for the owner's token: `affrescoui grant examples/osteria --token rosa` prints it. The app's
`:console` opens nothing by itself yet.

`tests/clients/osteria.py` plays an evening on both, against a real server.
