# themes: kits and themes

`themes` is the middle of the three layers (apps, themes, engine; `ARCHITECTURE.md`): the components a document may
`use` without defining them (the kits: menus, toolbars, docks, dialogs, the chat components) and the design tokens its
colours may name without defining them (the themes: `@kit.surface` and the others, in a dark and a light variant).
They are Lisp files, which the build makes into one document in the library; the only C++ is what builds them and the
loader that offers them as one `ComponentLibrary` (`affresco/core/ComponentLibrary.hpp`). Target: `affrescoui::themes` (uses `core` and
`lisp`).

The engine never knows these by name. `format` looks a name up in whichever library is installed and never links this
module; `affresco::Screen` (the composition root) installs it before it checks a document, and so does each other
entry point: the `affrescoui` command-line tool, the document server, the unit tests, the benchmarks and the fuzz
targets. A document's own components and tokens always win over the library's.

## Public header (`include/affresco/themes/`)

| Header | Offers |
|---|---|
| `Themes.hpp` | `library()`, the shipped kits and themes as a `ComponentLibrary`; `install()`, which makes them the library every document falls back on |

## Files

```
components/core.lisp      menu, submenu, contextMenu, menuBar, dialog, toast, hoverCard, settingsPage, quickPick
components/form.lisp      comboBox and passwordMeter
components/bars.lisp      the desktop kit's toolbar and statusBar
components/overlays.lisp  popover and toasts
components/controls.lisp  segmentedControl, searchField, breadcrumbs and tabStrip
components/dock.lisp      dock
components/panels.lisp    inspector and ribbon
components/chat.lisp      chatBubble, typingIndicator, proposalCard, chatComposer and chatLauncher
tokens/kit.lisp           the kit's tokens: kit.background, kit.surface, ..., kit.radius, kit.borderWidth, the type
                          scale (kit.fontCaption ... kit.fontDisplay) and kit.iconSize
src/Kits.cpp              builds the files into one document
tool/kits.cpp             affrescoui_kits, the build's own tool: does so while the library compiles
src/Embed.cmake           writes that document into a generated Embedded.cpp, as bytes
src/Themes.cpp            the loader
```

A components file is a program (`LISP.md`): a `defcomponent` for each component, with its parameters, its node, and
`:runsActions` when it runs the actions its parameters name. A tokens file is a `deftokens`, a token a colour
`{:dark :light :about}` or a size `{:value :about}`. The files are built together, as one program. The JSON beside them
says the same, and isn't built in. A document that defines any name in a token's namespace
(`kit.`) gets both variants and follows its theme; one that doesn't gets the dark values.

**Cross-compiling.** A build for another machine can't run the tool it compiles, so each program builds the kits as it
starts (some 15 ms of a desktop's). Give it a native build's tool to avoid that: build the target `affrescoui_kits` for
this machine, then configure with `-DAFFRESCOUI_KITS_TOOL=<its path>`. The kits are the same either way.

## Lenses

A lens shows a collection another way: the same items as a table, a board, a calendar or a gallery. Each is a
component named `lens.<name>` in `lenses/`, drawn with the ordinary node types and the kit's tokens, so it follows the
app's theme, and every one takes the same parameters:

| Parameter | Meaning |
|---|---|
| `items` | The records, each an object with its fields, plus `__identity` (the record's key: what `onSet` names), `__group` (the outer row it belongs to) when they are known, `__writable` (true when `onSet` may change it: not for values the app computes, items written out in the document or a list node's own `items`) and `__row` (the app's own row drawn as a picture, when asked). |
| `map` | Role to field name: `{"title": "name", "date": "due", "person": "owner"}`, the roles of `shape` (`SCREEN_FORMAT.md`, Every type: behaviour). The title, date and image roles left out fall back to the field of their own name. |
| `group` | `{field, labels, values}` or null: the field the items are grouped by, the groups' titles in order and, when known, their values (an enum's, or the outer rows'). |
| `onSet` | The action that changes a record, run with `{item, field, value}`: `item` is its `__identity`. A lens changes nothing else: it never `set`s or `update`s an app's data. |
| `name` | Where the lens keeps its own view state, `state[name]` (the filter, the sort, the month shown, the columns hidden), as the kits do. By default each lens's own name (`lensTable`, `lensBoard`, ...). |
| `labels` | Its texts, `{en, es, fr}`, chosen by `locale`'s language (English when it has none). |

Each record a lens draws as a node is repeated with `__identity` as its key, so a change of lens can follow a record
from one picture to the next (a table's rows aren't nodes: its items' ids are the identities). A lens
calls no service, connection or native, and declares `onSet` in `runsActions`, so the control scan holds its uses to it.
Each one draws `lensHeader` (`lenses/header.lisp`) above its items: a text field that keeps only the items with a
field holding the text (ignoring case), "N of M" while it hides some, and a chip that sorts them by any field, an arrow
turning the order (the table sorts by its column headers instead). Texts sort ignoring case, numbers before texts,
and the items missing the field come last whichever way the order turns. A lens whose room is written under 120 pixels
high (the node holding it says `height`, a strip of tabs or tiles) is told `short` and leaves the header out, filtering
nothing: its items need the room.

```
lenses/header.lisp    lensHeader: the filter field, "N of M", the sort chip and its direction; `sortable`, `fields`
lenses/table.lisp     lens.table: a column per mapped role, then the other scalar fields; sorts by a header on the
                      items' own values; a Columns chip hides and shows columns; the selected row's fields can be
                      edited below the table, each Enter running onSet (a number typed for a number, yes or no for
                      a yes-or-no, nothing for an empty field) where `__writable` is true, else it says the app
                      writes it; at most `most` rows (100,000)
lenses/board.lisp     lens.board: a column per value of the group field (group.values, the labels, or each value the
                      items have); dragging a card to a column runs onSet; at most `most` cards (2,000), shared by the columns, then
                      "+N more"
lenses/calendar.lisp  lens.calendar: six weeks from the locale's first day; each item on its date (a range on its
                      start); `most` a day (3), then "+N more"; Previous, Today, Next, `today` marked (over an app, the
                      screen's `state.today` where it keeps one, else the local date); dragging to a day runs onSet,
                      keeping a date and time's time; the items with no date under the month
lenses/gallery.lisp   lens.gallery: the image role's covers, filling their tiles, with the title under each; no edits
```

They group with the expression functions `groupBy(list, key)` and `distinct(list, key?)`. Their pictures are the
render check's `lens-kit` scenarios (`tests/render/scenarios/lens-kit.json`).

## Invariants

- **Only what a document may write.** The components use no service, connection or native call: they are reviewed as
  a document's own would be, and a component that runs actions its parameters name says which (`runsActions`), so the
  control scan holds its uses to that (`modules/shared/document/src/rules/RulesControl.cpp`).
- **One name, one definition.** Two files defining one component or token is an error when the library is first read
  (the unit tests read it).
- **Pictures.** The components' pictures are in the render check's golden images, so a change to one is a visual
  change.
- **Threads.** `library()` is read once, on first use from any thread, and never changes; `install()` publishes it
  with release ordering, and the format reads it with acquire ordering.

## Recipes

**Add a component to a kit.** Add it to the kit's file under `components/` (or a new file, listed in
`CMakeLists.txt`), give it `:runsActions` if it runs actions its parameters name, rebuild, and add a scenario to the
render check. `affrescoui schema` is not needed: components aren't part of the schema.

**Add a theme's tokens.** Add a file under `tokens/`, listed in `CMakeLists.txt`, its names in a namespace of their
own (`brand.accent`), and run `affrescoui schema --doc SCREEN_FORMAT.md`: its tokens table lists them.

Tests: `tests/unit/themes.cpp` (the library, the lookup, and the kits built from their files as embedded), `themes_kit.cpp`, `themes_dock.cpp`,
`themes_panels.cpp`, `themes_chat.cpp`, `overlays.cpp`, `quickpick.cpp`, `form_inputs.cpp`.
