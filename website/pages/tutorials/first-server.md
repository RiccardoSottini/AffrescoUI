# A first server and its client

An app for more than one person is two programs. The **server** says what is kept, what can be asked and done, and who
may. The **client** says how it looks. This tutorial builds both, from nothing: a shopping list that a household shares.
Every file and every command on this page is run by a test ([`tests/server/tutorial.py`](https://github.com/RiccardoSottini/AffrescoUI/blob/master/tests/server/tutorial.py)).

Build the command-line tool in a clone of the repository, and make the folders:

```sh
cmake -S . -B build && cmake --build build --target affrescoui_cli
export PATH="$PWD/build:$PATH"
mkdir -p shopping/server/list shopping/clients/list
```

## The server

`app.lisp` says what the app is made of. For now, that is a server:

```clojure title="shopping/app.lisp"
;; app.lisp: a shopping list, and the server that keeps it.
{:format affrescoui-app
 :version 1
 :id shopping
 :name "Shopping"
 :description "One shopping list for a household."
 :server "server/index.server.lisp"}
```

The server's first file says how it is served and how people sign in. `:serve` names the bindings: what isn't named
isn't spoken. `list` is an **area**: a folder of its own, whose files the `:require` brings in.

```clojure title="shopping/server/index.server.lisp"
--8<-- "website/tutorial/shopping/server/index.server.lisp"
```

**What is kept.** A model is a kind of record. Each one also has an `id`, which the server makes.

```clojure title="shopping/server/list/models.lisp"
--8<-- "website/tutorial/shopping/server/list/models.lisp"
```

**What can be asked and done.** A query is a shape: from which model, which records, in which order. A command is the only
way a record changes, and it is kept whole or not at all. `:undo {}` lets whoever ran it take it back.

```clojure title="shopping/server/list/controller.lisp"
--8<-- "website/tutorial/shopping/server/list/controller.lisp"
```

**Who may, and what must hold.** Nothing is allowed until a rule says so. A rule with `:never` holds whoever runs the
command, and its sentence is what they are told.

```clojure title="shopping/server/list/rules.lisp"
--8<-- "website/tutorial/shopping/server/list/rules.lisp"
```

**Cases** say what the rules are for. Each names a viewer, a call and the answer expected:

```clojure title="shopping/server/list/access.cases.lisp"
--8<-- "website/tutorial/shopping/server/list/access.cases.lisp"
```

Play them. `evidence` also takes each rule out in turn, and names those whose loss no case notices:

```sh
affrescoui evidence shopping
```

```text
cases       sampled: 3 written cases got the answer they expect
watching    sampled: Without any one of its rules, a case gets another answer
states      proven: boughtOnce is judged on every record written, and reads no other: no command breaks it
```

The other three lines say `unknown`, with why: nothing is recorded yet, and this server has no work that waits.

## Serving it

In a terminal of its own:

```sh
affrescoui serve shopping
```

It answers at `http://127.0.0.1:7420`, for this computer only, and keeps the records in `shopping/shopping.sqlite`. Nobody
can sign in until they are let in. This prints a code, once, and the server keeps only its hash:

```sh
CODE=$(affrescoui grant shopping --code home)
```

The same queries and commands answer over HTTP, each at its name. Sign in with the code, then ask and run:

```sh
SESSION=$(curl -s http://127.0.0.1:7420/sign-in -H "Content-Type: application/json" \
  -d "{\"code\": \"$CODE\", \"device\": true}" | python3 -c "import json, sys; print(json.load(sys.stdin)['session'])")
curl -s http://127.0.0.1:7420/api/addItem -H "Authorization: Bearer $SESSION" -H "Idempotency-Key: first" \
  -H "Content-Type: application/json" -d '{"name": "Milk", "count": 2}'
curl -s http://127.0.0.1:7420/api/toBuy -H "Authorization: Bearer $SESSION"
```

```json
{"value":[{"id":"item_ash9iqjvwwjwvea0","name":"Milk","count":2,"bought":false,"addedAt":1798855376249}],"version":1}
```

The `Idempotency-Key` names this run: the same key sent again gets the first answer and adds nothing. Times are in
milliseconds since 1970.

Without a sign-in, the server answers nobody:

```sh
curl -s http://127.0.0.1:7420/api/toBuy
```

```json
{"type":"/api/refusals/signIn","title":"Sign in first.","kind":"signIn"}
```

## The client

What a client may ask and do is the **contract** of its role, made from the server's program. Write it down:

```sh
affrescoui contract shopping --write
```

```clojure
--8<-- "website/tutorial/shopping/contract/member.contract.lisp"
```

The client is an app like any other. It has no model, no rule and no secret:

```clojure title="shopping/clients/list/app.lisp"
--8<-- "website/tutorial/shopping/clients/list/app.lisp"
```

Its data names the server, the contract and one query. That query stays up to date by itself:

```clojure title="shopping/clients/list/data.lisp"
--8<-- "website/tutorial/shopping/clients/list/data.lisp"
```

The screen reads `data.items` as it would read its own records. `(request "home.buyItem" ...)` runs a command of the
server, `(may? home/buyItem)` says whether the contract offers it, and a refusal is shown in the server's own words:

```clojure title="shopping/clients/list/index.screen.lisp"
--8<-- "website/tutorial/shopping/clients/list/index.screen.lisp"
```

`app.lisp` names it, with the role it is for:

```clojure title="shopping/app.lisp"
--8<-- "website/tutorial/shopping/app.lisp"
```

Give it a font, check it against the contract, and open it. Write the code at its door (`echo $CODE` shows it):

```sh
cp examples/shared/fonts/Roboto-Regular.ttf shopping/clients/list/
affrescoui check shopping
affrescoui run shopping --client list
```

The milk is there. Leave the window open and run `addItem` again with another key and another name: the window shows it
at once, because the server tells every client that watches `toBuy`. Press **Bought**, and the item leaves the list
everywhere. If someone else was quicker, the line at the bottom says "Somebody has bought this already."

## Changing it

Add a query at the end of `controller.lisp`:

```clojure title="shopping/server/list/controller.lisp (at the end)"
(defquery bought "What was bought, the last thing added first."
  :from items
  :where {:bought true}
  :sort [{:field addedAt :descending true}])
```

The contract on disk is now behind, and `--check` exits with 1 to say so, which is what a build needs. Write it again, and
play the cases:

```sh
affrescoui contract shopping --check || affrescoui contract shopping --write
affrescoui evidence shopping --only cases,watching
```

Stop the server with Ctrl+C and serve it again: the records are as they were, and `/api/bought` answers.

What has the server done to a record? `trace` tells it from the record's id, in the program's own sentences:

```sh
ITEM=$(curl -s http://127.0.0.1:7420/api/toBuy -H "Authorization: Bearer $SESSION" \
  | python3 -c "import json, sys; print(json.load(sys.stdin)['value'][0]['id'])")
affrescoui trace shopping $ITEM
```

## Where to go next

- [Servers](../reference/server.md) has every word of a server, its limits and its commands.
- [Osteria](https://github.com/RiccardoSottini/AffrescoUI/tree/master/examples/osteria) is a whole one: six areas, three
  roles, payments, a printer and two clients.
- [The threat model](../security.md) says who a server answers, and what it doesn't protect against.
