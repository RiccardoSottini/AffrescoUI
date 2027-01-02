# Servers in Lisp

An AffrescoUI app can have a server of its own, written in [AffrescoUI Lisp](LISP.md) like its screens. The program says
what is kept, what can be asked, what can be done and who may. The engine does the rest: it checks each call, keeps the
records, tells every client what changed, and offers the same queries and commands live, over HTTP, in GraphQL and to
assistants.

This page is the reference. To build one from nothing, follow the tutorial,
[a server and its client](website/pages/tutorials/first-server.md). The code here is that of
[Osteria](examples/osteria), a small restaurant. The design and its reasons are in
[RFC 0009](rfcs/0009-client-server.md), and what protects a server is in [SECURITY.md](SECURITY.md#a-server-in-lisp).

## An app with a server

| In the app's folder | Holds |
|---|---|
| `app.lisp` | `:server`, the server's entry file; `:clients`, each with its `:entry` and the roles it is `:for`; `:infrastructure`, by name |
| `server/index.server.lisp` | The entry: a namespace that requires the areas, and one `defserver` |
| `server/<area>/*.lisp` | The definitions. A folder is an area, and an area owns its models: only its own code should write them, and the engine warns when another's does |
| `server/<area>/access.cases.lisp` | Cases for the rules: who calls, what, and the answer expected |
| `contract/<role>.contract.lisp` | What each role is offered, written by `affrescoui contract <app> --write` and never by hand |
| `clients/<name>/` | The screens ([SCREEN_FORMAT.md](SCREEN_FORMAT.md)) |
| `infrastructure/<name>.infrastructure.lisp` | Where the server runs |
| `spaces/<role>/` | A small program that the people of a role begin with |

Files are split as you like. Osteria uses the same names in every area: `models`, `controller` (queries, commands and
routes), `service` (the functions that do the work), `rules`, `middleware`, `connections` and `work`.

## Definitions

The sentence after a name isn't a comment: a person reads it when a call is refused, a review lists it, a trace tells it,
and an assistant is given it.

| Form | Says | Keys |
|---|---|---|
| `defserver` | How the server is reached, who signs in, its limits | `:serve` `:origins` `:signIn` `:middleware` `:limits` `:ask` `:permissions` `:spaces` `:version` |
| `defresource` | Something the server uses and doesn't make | `:is` (`store`, `queue`, `bus`, `files`, `model`) and what it asks for: `:orderBy`, `:maxMb`, `:budget` |
| `defsecret` | A value kept out of the program | None: its infrastructure gives the value |
| `defmodel` | What is kept | `:fields` `:one` `:version` `:has` `:store` `:seed` `:migrations` |
| `defquery` | What can be asked | `:from` `:where` `:sort` `:limit` `:one` `:pull`, or a body; `:arguments` `:for` `:was` |
| `defcommand` | What can be done | `:arguments` `:returns` `:undo` `:was`, and a body |
| `defrole` | Who plays a part | `:from` `:where` |
| `defrule` | Who may, or what must hold | `:on`, and one of `:may` (with `:who` `:when` `:fields`), `:always`, `:never`; `:instead` |
| `defmiddleware` | A check before a call goes further | `:on` `:for` `:only` `:instead`, and a body |
| `defroute` | A path for callers that speak plain HTTP | `:get` `:post` `:put` `:patch` or `:delete`; `:public` `:for` `:as` `:cache` `:verify` `:headers` `:cookies` `:query` `:path` `:body` `:maxKb` `:answers` |
| `defconnection` | Another system the server calls | `:url` `:auth` `:timeout` `:headers`, and each `(operation ...)` |
| `deftopic` | Something that happens | `:fields` `:who` `:when` |
| `defworker` | Work for each message of a queue or a topic | `:from` `:as` `:tries` |
| `defjob` | Work on a clock | `:as`, and `:at` with `:zone`, or `:every` |
| `defworkflow` | Work in steps, each remembered | `:as` `:arguments` |

`defn`, `def` and `defmacro` are the language's own.

## Models

```lisp
(defmodel orders "A table's order for one sitting."
  :one order
  :version 1
  :fields {:table (integer :minimum 1 :required true)
           :state (enum :values [open paid cancelled] :default open)
           :placedAt (dateTime :required true)
           :total (integer :minimum 0 :default 0 :description "In cents.")}
  :has {:lines (many :of lines :by order)})
```

- **Types:** `string`, `number`, `integer`, `boolean`, `date`, `dateTime`, `enum`, `reference`, `list`, `object`, `map`
  and `file`, with `:required`, `:default`, `:unique`, bounds (`:minimum`, `:maxLength`, `:maxItems`...) and
  `:description`. Every record also has `id`, `created` and `updated`.
- **A moment** is a number, milliseconds since 1970, in a program, live and over HTTP. In GraphQL it is an RFC 3339 text.
- **`:private true`** keeps a field from assistants, logs, telemetry and recorded calls.
- **`:has`** names the other end of a reference, so that a query may pull an order's lines.
- **A change of shape** raises `:version` and adds to `:migrations`:
  `{:from 1 :to 2 :steps [{:rename price :to cost}]}`. A `:convert` step with an `:inverse` can be read backwards, so a
  client with the older contract goes on.

## Queries

```lisp
(defquery tableOrder "The open order of the viewer's table, with its lines and each line's dish."
  :for [guest]
  :from orders
  :where {:table ~viewer.table :state open}
  :one true
  :pull [state total {:lines [count price note state {:dish [name price]}]}])
```

- **A shape** is the usual form: a model, conditions, an order and what to take. `~` puts in an argument, a name of the
  viewer, or any expression. A condition is a value, or a comparison: `{:in [waiting cooking ready]}`, `{">=" ~(today)}`.
  One whose argument wasn't given is left out.
- **`:sort`** lists fields; `{:field addedAt :descending true}` turns one round.
- **A body** in place of the shape computes the answer: `(defquery tonight "..." :for [owner] [] (takings-so-far))`.
- **Every query is live.** Whoever watches one is told when a write changes its answer.
- **The rules apply to what it finds**, record by record and field by field, in what it pulls too.
- With no `:limit`, a query gives 100 records.

## Commands

```lisp
(defcommand placeOrder "Adds dishes to the table's open order and sends them to the kitchen."
  :arguments {:lines {:type (list :required true :maxItems 40 :of order-line)
                      :description "The dishes, how many of each, and a note for the kitchen."}}
  :returns order
  :undo {:while (every? #(= (:state %) "waiting") it.lines)
         :note "While the kitchen hasn't started any of its lines."}
  [lines]
  (place-order lines))
```

- **A command is one transaction.** All it wrote is kept, or none of it, with the messages it left.
- **A caller gives each run a key.** The same key from the same viewer gets the first answer again, and nothing runs.
- **`:undo {}`** lets whoever ran it take it back; `:while` says until when, and `:note` says it in words. An undo puts
  the records back as they were, and asks no rule again. If somebody has changed them since, it is refused.

A program has these words besides the language's:

| Word | Does |
|---|---|
| `viewer.id`, `viewer.table` | Who is asking, and the names of their sign-in |
| `data.menu` | A query's answer |
| `(record "orders" id)` | One record, with the other ends of its references |
| `(insert "orders" :fields {...})` | Writes a new record, and gives it |
| `(update-record "orders" :id id :fields {...})` | Changes one, and gives it |
| `(delete "lines" :id id)` | Takes one out |
| `(publish orderPlaced {...})` | Says that something happened |
| `(enqueue tickets {...})` | Leaves work in a queue |
| `(start settleBill {...})` | Starts a workflow |
| `(now)` `(today :zone "Europe/Rome")` `(hour (now) :zone "Europe/Rome")` | The time the call began, its day and its hour |
| `(log :info "A payment arrived." {...})` | A line for whoever runs the server |
| `(run markPaid {...})` `(request "payments.charge" :with {...})` `(step-key)` | From work and routes only: runs a command, calls a connection, and the key that stays the same on every try |

## Rules

**Nothing is allowed until a rule says so.** A rule is of one of two kinds.

```lisp
(defrule ownTable "A guest sees and changes only the order of their own table."
  :who guest :may [read placeOrder cancelLine payBill] :on orders
  :when (= it.table viewer.table))

(defrule totalsAddUp "An order's total is the sum of its lines."
  :on orders :always (= it.total (sum-of-lines it)))

(defrule paidIsFinal "A paid order never changes."
  :on orders :never (= was.state "paid"))
```

- **Who may** (`:may`): these roles may read, or run these commands, on these models. `:when` narrows it to some records
  and `:fields` to some fields. `run` stands for every command, and `:on all` for every model. So no definition is named
  `read`, `run` or `propose` (which a grant's `:may` says): it is refused, as a name that is one of the server's words is.
- **What must hold** (`:always`, `:never`): asked of every record a command wrote, before anything is kept, whoever ran it.
  `was` is the record before, and `(deleted? it)` says that it went.
- **What a viewer may not read is answered as what isn't there:** `missing`, in the same words.
- **The small form** is made of comparisons of fields (`=`, `not=`, `<`, `<=`, `>`, `>=`, `nil?`) joined with `and`, `or`
  and `not`. The store can search by it, and a review can prove what a change to it lets through. Any other code works too,
  and a review then only tries it on samples.

**Roles** come from a sign-in or from a record, never from what a client says of itself: `:from code`, or
`:from staff :where {:person ~viewer.id :role owner}`.

**Middleware** runs before a call, in the order `defserver` lists it. It gives the call back, changed or not, or
`(refuse)`s it with its own sentence. It can't allow anything: what it lets through still meets the types and the rules.

### Cases

A case names a viewer, a call and the answer expected, `allowed`, `refused` or a kind such as `missing`. `:reason` names the
rule that gives it. `affrescoui evidence` plays them all.

```lisp
         {:name "a guest can't read another table's order"
          :given {:orders [{:id "order_8c2" :table 8 :placedAt "2027-01-15T19:00:00Z"}]}
          :read {:viewer {:role guest :table 7} :node "order_8c2"}
          :expect missing
          :reason ownTable
```

## A call's way

1. Who is asking, from the connection's sign-in. No message can say it.
2. The arguments, against their types and the limits.
3. The middleware.
4. The rules that say who may.
5. The body, in one transaction.
6. The rules that must hold.
7. The records, a note of the run and the messages it left are written together.
8. Whoever watches what changed is told.

A refusal is the same everywhere: a `kind`, a sentence, the place in the request (`at`), the `rule`, and what to do
`instead`, if the program says so.

| Kind | Why |
|---|---|
| `shape` | An argument is missing, or of the wrong type |
| `signIn` | Nobody is signed in |
| `rule` | A rule or a middleware refused it |
| `missing` | There is no such thing for this viewer |
| `limit` | Too large, too often or too slow |
| `behind` | The caller's contract is too old, and no migration covers the difference |
| `failed` | The server's own fault. Nothing was written, and a trace is given to quote |

## The ways in

`:serve {:live "/live" :http "/api" :graphql "/graphql" :mcp "/mcp"}` says which a server has. All of them go the same
way, so none has rules of its own.

| Way | What it is | Its details |
|---|---|---|
| Live | One WebSocket: reads, watches, runs, undo, questions in words, changes of the app, spaces. An AffrescoUI client uses this one | [`live`](modules/server/live/README.md) |
| HTTP | `GET /api/menu?course=main`, `POST /api/placeOrder` with an `Idempotency-Key`, event streams, and an OpenAPI 3.2 document for each role | [`api`](modules/server/api/README.md) |
| GraphQL | A schema for each role. Once other machines can reach the server, it answers registered operations only | [`graphql`](modules/server/graphql/README.md) |
| MCP | Commands and queries as tools, for assistants, with a bearer token | [`agents`](modules/server/agents/README.md) |
| Routes | Paths of the program's own: a page of data, or another system's call to this one | Below |

**The contract** is a server seen by one role: what it may read, ask, do and hear, and the rules by their sentences. It is
derived, and so are the OpenAPI document and the GraphQL schema: `affrescoui contract <app> --role guest`, with `--openapi`
or `--graphql`. A client names its contract when it connects, and `affrescoui check <app>` checks the client against it, and the server's program.

**A route** is for what a query or a command can't be.

```lisp
(defroute paymentHook "The payment provider tells us an order was paid at the counter."
  :post "/hooks/payments"
  :public true
  :as owner
  :verify (signature :header "X-Signature" :secret paymentsKey)
  :headers {:event {:name "X-Event-Id" :type (string :required true :maxLength 64)}}
  :body {:order (string :required true :maxLength 64)
         :amount (integer :minimum 0 :required true)}
  [request]
  (run markPaid {:order request.body.order :amount request.body.amount} :key request.headers.event)
  {:status 204})
```

It sees only what it declares. `:verify` checks an HMAC-SHA-256 of the body before anything is read, and `:as` is the role
it acts in.

## Signing in

| Way | Is for |
|---|---|
| `:code {:gives guest}` | A short secret that gives a role, and names of its own: `affrescoui grant <app> --code table-7 --name table=7` |
| `:token {:gives [kitchen owner]}` | A device or a person whose role the records say: `affrescoui grant <app> --token ada` |

Each is printed once. `grant --list` says who may enter, and `grant --take-back` ends one and its sessions. Signing in with an
account of an identity provider isn't built: `:account` is refused by its name.

**A grant is a part of what somebody may do,** handed on: some roles, some commands, some records, until a time, for a
number of runs. It only ever narrows, every link is asked again on every call, and taking one back ends all that came from
it ([`signin`](modules/server/signin/README.md)).

## Work

What takes long, or calls another system, isn't done in a command: the command leaves it, in its own transaction.

```lisp
(defworkflow settleBill "Takes the payment for a table's order, marks it paid and prints the receipt."
  :arguments {:order {:type (reference :to orders :required true) :description "The order to settle."}}
  :as owner
  [order]
  (step charge "Charges the card."
    (request "payments.charge" :with {:amount (owed order) :key (step-key)})
    :undo (request "payments.refund" :with {:charge it.id :key (step-key)}))
```

- **A worker** gets each message at least once. After five tries (5 s apart, then four times longer each time, an hour at
  most) a message is set aside, with why, until a person sends it again. `:tries` changes the number. A queue with
  `:orderBy` keeps the order of each key.
- **A workflow** remembers each step once it is done and goes on from there after a stop. When a step fails for good, the
  steps before it are taken back with their `:undo`. Everything it does is inside a step.
- **A job** runs once for each time it is due. One missed while the server was stopped runs once, late.
- **Work writes no record itself.** It runs commands, as the role its `:as` names, through the same rules.
- **A step may be done twice.** `(step-key)` is the same each time, so the other system can tell.
- **A connection** is the one place that knows another system's paths and headers. A secret is named there, and never read by
  a program.

## Asking in words

`:ask {:answers assistant :for [guest kitchen owner] :keep "30d"}` lets people of those roles ask in words. The model that
answers reads as the person who asked and runs nothing: it answers, hands back a command for the person to run, or sends a
proposal to change the app. `:perMinute` and `:tokensPerDay` bound it ([`ask`](modules/server/ask/README.md)). It needs a model
that the infrastructure gives by its address; without one the server says, as it starts, that nobody answers.

## Changing a server while it runs

An app, its server's program and its clients, is one document under [version control](VERSION_CONTROL.md#an-apps-server). Somebody
whom `:permissions` names proposes a change over the live binding, is shown what it would do, and signs it. The next call
runs on the new program, and watches are asked again. Clients with the older contract go on where a migration can be read
backwards, and the review names those the change breaks.

A client that is running is told, and asks for its role's new contract. If all that it uses still fits, it goes on with the
new one: nothing flickers, and no command is lost. If something doesn't, `connection.<name>.outdated` says what, in plain
sentences. That part goes on as before for as long as the server can answer it so, then it is left out, and the rest
goes on ([`SCREEN_FORMAT.md`](SCREEN_FORMAT.md#servers-a-client-of-one)). What such a client looks like doesn't change until it is opened again.

Assistants may propose what the permissions let them, and decide nothing. A grant that says `:may` lets its holder propose only
if it names `propose`.

An infrastructure isn't part of that document: its files are changed by hand, and `affrescoui infrastructure plan` says what
the change would make or take away.

`affrescoui evidence <app>` says how strong the case for a program is, or for a change to one (`--before`). Each piece is
`proven`, `bounded`, `sampled`, `broken` or `unknown`, and a failure is one line that runs it again
([`evidence`](modules/server/evidence/README.md)).

## Spaces

The people of a role, or one person, can have a small program of their own on the server, with records that nobody else
sees. It reads the server's queries and its work runs the server's commands, as its people and never as more: in a role's space everybody has that role alone. The owner sees
what it says and what it costs, not what it holds, and can switch it off or propose it for everyone
([`spaces`](modules/server/spaces/README.md)).

## Where it runs

The server names its resources; an infrastructure says what each one is there. Nothing in the program changes between them.

| Form | Says | Keys |
|---|---|---|
| `definfrastructure` | Where the app runs, as a whole | `:provider` `:regions` `:runtime` `:secrets` `:identity` `:clock` `:seed` `:faults` `:connections` `:graphql` `:changes` `:rollout` `:objectives` `:limits` `:permissions` |
| `defresource` | What one of the server's resources is here | `:is` `:existing` `:sample` `:keep` |
| `defprocess` | What runs together, and how many of it | `:runs` `:count` `:grow` |
| `defentry` | Where requests come in | `:listen` `:loopback` `:balancer` `:behind` `:host` `:tls` `:health` `:idle` `:cutAfter` `:drain` |
| `defoutput` | A value known once it is applied | Its value |
| `defrule` | What must hold during a rollout, or while the server runs | `:on` `:over` `:always` `:never` |

- **An app with none** runs as on a laptop: everything in one SQLite file beside the app, at `127.0.0.1:7420`.
- **Rights are derived** from what each process runs, and never written.
- **A PostgreSQL is named with its secrets, never its password:** `:is (postgres :url "postgres://app@db.internal/shop" :password
  storePassword :signing grantsKey)`. `:signing` names the secret, the same for every process, that signs who may enter.
- **On a laptop no outside system is called by accident.** A `defconnection` is refused until the document gives it an address, an
  answers file, or `:private true` for one on the local network.
- **An app's files don't open your computer.** Its infrastructure's secrets, records, files and written answers are in the
  app's folder, wherever links lead, and it listens to this machine. More is yours to allow as you start it: `--outside /data`
  for a folder, `--allow-remote` for other machines. Without them the server doesn't start, and says which option it
  needs. The files written for containers hold both, for the folders and the network of the container.
- **Telemetry kept beside the records has a size too,** not only `:keep`: 100,000 calls and 32 MiB of those that went well, as
  many that were refused and as many that failed, the oldest going first. Of more than 100 of these in
  one second it keeps one in 20, and counts them all.
- `affrescoui map` draws an infrastructure. `affrescoui infrastructure plan` says what a change to it would make or take
  away, and with `--write` writes the files that Docker Compose or Terraform applies.

| Infrastructure | State |
|---|---|
| Memory, a laptop, one container | Served |
| Several processes on a PostgreSQL | Served by a build with `-DAFFRESCOUI_POSTGRES=ON` ([`postgres`](modules/server/postgres/README.md)): `--process` says which `defprocess` this one is |
| AWS | Checked, planned and written as Terraform files. SQS and S3 can't be opened by this build, and neither can a database by the provider's own identity, so it isn't served there |
| Google Cloud, Azure | Refused by name |

## Limits

`:limits` in `defserver` changes these, for the whole server:

| Key | Is | Unless said |
|---|---|---|
| `:runMs` | The time of one run | 200 ms |
| `:operations` | The work of one run | 10,000,000 |
| `:memoryMb` | The memory of one run | 64 MiB |
| `:queryRows` | The most records a query gives | 1,000 (10,000 at most) |
| `:listRows` | What a query with no `:limit` gives | 100 |
| `:bodyKb` | One message | 64 KiB |
| `:runsPerMinute` | The runs of one viewer | 60 |
| `:watches` | The watches of one connection | 32 |

Those of each way in are in [SECURITY.md](SECURITY.md#limits).

## The commands

| Command | Does |
|---|---|
| `affrescoui serve <app>` | Runs the server, until it is told to stop |
| `affrescoui check <app>` | Checks the server's program, and each client against its contract |
| `affrescoui grant <app>` | Lets somebody in, lists who may, or takes it back |
| `affrescoui key <app>` | Says with which public key a person signs what they decide |
| `affrescoui trace <app> <record>` | Tells what wrote a record: each call, the rules it met and who was told |
| `affrescoui contract <app>` | Prints or writes what each role is offered |
| `affrescoui evidence <app>` | Says how strong the case for the program is |
| `affrescoui map`, `affrescoui infrastructure plan` | Draw an infrastructure, and say what it would make |
| `affrescoui conform <address>` | Plays the standard's recorded exchanges against a server |
| `affrescoui run <app> --client <name> --server <address>` | Opens a client on a server |
| `affrescoui run examples/console --server <address>` | Opens the [Console](examples/console): a server's records, runs, traces and proposals, for whoever keeps it |

`affrescoui_serve` is a program with no graphics that has the first four ([`apps/server`](apps/server/README.md#a-server-in-lisp)).

## Not there yet

- **On a store that several processes share,** the app isn't changed while it runs, people have no spaces, and calls aren't
  recorded. The server says so as it starts. A SQLite file has one process.
- **The server hands out no client.** `:serve {:clients "/"}` is said as not spoken when it starts.
- **Signing in with an account,** and keys held by a device.
- **Rollouts and costs.** A rollout's steps are checked and not followed, and a cost is "unknown". Objectives are judged every two
  seconds by each process, for the calls it answered: one that breaks is a line of the log, and an event of the topic
  `objectiveBroken` if the program has one.
- **HTTP, GraphQL and MCP don't carry spaces,** and no client of ours signs a decision yet.
- **The cases of a whole app,** played on its clients and its server together, aren't run by a command.
