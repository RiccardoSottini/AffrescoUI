# themes: kits and themes

`themes` is the middle of the three layers (apps, themes, engine; `ARCHITECTURE.md`): the components a document may
`use` without defining them (the kits: menus, toolbars, docks, dialogs, the chat components) and the design tokens its
colours may name without defining them (the themes: `@kit.surface` and the others, in a dark and a light variant).
They are JSON files, built into the library when it is compiled; the only C++ is the loader that reads them into one
`ComponentLibrary` (`affresco/core/ComponentLibrary.hpp`). Target: `affrescoui::themes` (uses `core` and
nlohmann/json).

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
components/core.json      menu, submenu, contextMenu, menuBar, dialog, toast, hoverCard, settingsPage, quickPick
components/form.json      comboBox and passwordMeter
components/bars.json      the desktop kit's toolbar and statusBar
components/overlays.json  popover and toasts
components/controls.json  segmentedControl, searchField, breadcrumbs and tabStrip
components/dock.json      dock
components/panels.json    inspector and ribbon
components/chat.json      chatBubble, typingIndicator, proposalCard, chatComposer and chatLauncher
tokens/kit.json           the kit's tokens: kit.background, kit.surface, ..., kit.radius, kit.borderWidth, the type
                          scale (kit.fontCaption ... kit.fontDisplay) and kit.iconSize
src/Themes.cpp            the loader
src/Embed.cmake           writes the files into a generated Embedded.cpp, as bytes
```

A components file is `{"note": "...", "components": {name: definition}}`, each definition what a document's
`components` section holds (`SCREEN_FORMAT.md`, Components): `params`, `node`, and `runsActions` when the component
runs the actions its parameters name. A tokens file is `{"note": "...", "tokens": {name: token}}`, a token a colour
`{"dark", "light", "about"}` or a size `{"value", "about"}`. A document that defines any name in a token's namespace
(`kit.`) gets both variants and follows its theme; one that doesn't gets the dark values.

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
Each one draws `lensHeader` (`lenses/header.json`) above its items: a text field that keeps only the items with a
field holding the text (ignoring case), "N of M" while it hides some, and a chip that sorts them by any field, an arrow
turning the order (the table sorts by its column headers instead). Texts sort ignoring case, numbers before texts,
and the items missing the field come last whichever way the order turns. A lens whose room is written under 120 pixels
high (the node holding it says `height`, a strip of tabs or tiles) is told `short` and leaves the header out, filtering
nothing: its items need the room.

```
lenses/header.json    lensHeader: the filter field, "N of M", the sort chip and its direction; `sortable`, `fields`
lenses/table.json     lens.table: a column per mapped role, then the other scalar fields; sorts by a header on the
                      items' own values; a Columns chip hides and shows columns; the selected row's fields can be
                      edited below the table, each Enter running onSet (a number typed for a number, yes or no for
                      a yes-or-no, nothing for an empty field) where `__writable` is true, else it says the app
                      writes it; at most `most` rows (100,000)
lenses/board.json     lens.board: a column per value of the group field (group.values, the labels, or each value the
                      items have); dragging a card to a column runs onSet; at most `most` cards (2,000), shared by the columns, then
                      "+N more"
lenses/calendar.json  lens.calendar: six weeks from the locale's first day; each item on its date (a range on its
                      start); `most` a day (3), then "+N more"; Previous, Today, Next, `today` marked (over an app, the
                      screen's `state.today` where it keeps one, else the local date); dragging to a day runs onSet,
                      keeping a date and time's time; the items with no date under the month
lenses/gallery.json   lens.gallery: the image role's covers, filling their tiles, with the title under each; no edits
```

They group with the expression functions `groupBy(list, key)` and `distinct(list, key?)`. Their pictures are the
render check's `lens-kit` scenarios (`tests/render/scenarios/lens-kit.json`).

## Invariants

- **Only what a document may write.** The components use no service, connection or native call: they are reviewed as
  a document's own would be, and a component that runs actions its parameters name says which (`runsActions`), so the
  control scan holds its uses to that (`modules/ui/format/src/rules/RulesControl.cpp`).
- **One name, one definition.** Two files defining one component or token is an error when the library is first read
  (the unit tests read it).
- **Pictures.** The components' pictures are in the render check's golden images, so a change to one is a visual
  change.
- **Threads.** `library()` is read once, on first use from any thread, and never changes; `install()` publishes it
  with release ordering, and the format reads it with acquire ordering.

## Recipes

**Add a component to a kit.** Add it to the kit's file under `components/` (or a new file, listed in
`CMakeLists.txt`), give it `runsActions` if it runs actions its parameters name, rebuild, and add a scenario to the
render check. `affrescoui schema` is not needed: components aren't part of the schema.

**Add a theme's tokens.** Add a file under `tokens/`, listed in `CMakeLists.txt`, its names in a namespace of their
own (`brand.accent`), and run `affrescoui schema --doc SCREEN_FORMAT.md`: its tokens table lists them.

Tests: `tests/unit/themes.cpp` (the library and the lookup), `themes_kit.cpp`, `themes_dock.cpp`,
`themes_panels.cpp`, `themes_chat.cpp`, `overlays.cpp`, `quickpick.cpp`, `form_inputs.cpp`.
