# A first screen

A screen is a program in [AffrescoUI Lisp](../reference/lisp.md), which builds the document the app shows. This one
shows a counter and a button:

```clojure
--8<-- "recipes/counter.screen.lisp"
```

Read it from the top:

- `defstate` declares live data. A form after `~` is read again when what it uses changes, so the text shows the new
  count.
- `defn` defines a function. `(handler add)` runs it on a click, and `(increment "state.count")` is a step: it changes
  the state.
- `defscreen main` is the screen. Its `:window` gives the title and the size in window units (points on a HiDPI
  display), and its `:fonts` name TrueType or OpenType files, relative to the screen file. `default` is used by text
  without a `:font`.
- Under it is the tree of nodes. A node has a type (`node`, or `label` for text), a position and size, its look
  (`:color`, `:radius`, `:textColor`) and its behaviour (`:onClick`).
- `#count` names a node, so revisions, scenarios and the checker can find it.

## Check it, draw it, run it

Save the file as `counter.screen.lisp` (the recipes are in `website/recipes`, so their font paths start with
`../../`), then:

```sh
affrescoui check counter.screen.lisp          # the program, the format's rules and the checker
affrescoui render counter.screen.lisp -o counter.png
affrescoui run counter.screen.lisp            # a window; peers can change it while it runs
```

`check` reports each problem with its place and a hint, for example a misspelt state path:

```text
counter.screen.lisp: checker: root.children[0].text: 'state.cuont' doesn't exist (did you mean 'state.count'?)
```

`affrescoui fmt` lays out a file of Lisp data, and `affrescoui repl` evaluates forms as you type them.

## Layout

Positions can be fixed (`x`, `y`, `width`, `height`), anchored to the parent's edges (`anchors`), or left to a `row`,
`column` or `grid`:

```clojure
--8<-- "recipes/anchors-layout.screen.lisp"
```

Next: [state, expressions and actions](state-expressions-actions.md). Every key is in
[the screen format](../reference/screen-format.md).
