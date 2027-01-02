# Console

The client every server has without anybody writing one: for whoever keeps a server, what it knows of itself.

| Page | Shows |
|---|---|
| Records | Each model's records, latest first, as the rules let you read them |
| Runs | Who ran what, and whether it wrote |
| Traces | What each call did. Choose one to read it in sentences |
| Measurements | How often each definition was called this hour, how long it took, how much was refused |
| Logs | What the server and its program wrote down |
| Proposals, Decisions | The changes that wait, each with its evidence, and those that were decided |
| Clients | Who uses the server, and which queries, commands and fields |
| Asked for | What people asked in words, and what the app couldn't do |
| Commands, Rules | What the contract offers you, in sentences |

It knows nothing of any one server. Its contract ([`console.contract.lisp`](console.contract.lisp)) holds the queries
that every server answers whoever keeps it, and the models and rules on screen come with one of them, `contract`.

## Try it

With a server on this computer (here the restaurant of [`osteria`](../osteria)), make a token for the person who keeps
it, and write it at the Console's door:

```sh
affrescoui serve examples/osteria --given examples/osteria/evening.given.lisp
affrescoui grant examples/osteria --token rosa
affrescoui run examples/console --server http://127.0.0.1:7420
```

It only reads: it has no forms for the server's commands, and a change is decided by a person with a key of their own.
