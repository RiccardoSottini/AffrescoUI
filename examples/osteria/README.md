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

What each client may ask and do is in [`contract`](contract), made from the server's program
(`affrescoui contract examples/osteria --write`). `affrescoui check examples/osteria` checks both clients against it.

`tests/clients/osteria.py` plays an evening on both, against a real server.
