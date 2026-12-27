# html: a window as the elements of a web page

`html` shows what a window shows as the elements of a page: headings, buttons, fields, lists, tables, with the browser's
own text, selection, find, zoom, scrolling and screen readers. The app runs in the engine as it always does: this module
reads the laid-out panels, says what changed since the last time, and gives the window what the person does. Target:
`affrescoui::html` (uses `affrescoui::render`).

It has three uses: a page of the browser build without a canvas (`?view=html`, `web/README.md`), a server that sends the
page and then its changes (RFC 0008), and a file of its own (`affrescoui render --html`).

## Public headers (`include/affresco/html/`)

| Header | Offers |
|---|---|
| `Page.hpp` | `Element`, `Page`, `Patch`: a page as data; `difference()` and `apply()`; `encode()` for the applier; `isWebAddress()` |
| `PageReader.hpp` | `PageReader`: reads a window, giving each part the same id each time; `report()`: how a panel is shown, and what is lost |
| `View.hpp` | `View`: a page kept up to date (`changes()`) and its input (`Input`, `input()`); `decodeInput()` reads one that came as JSON |
| `Document.hpp` | `document()`: a page as one file, without a script; `markup()`: its elements alone, for a first answer |
| `Assets.hpp` | `fontSubset()`, `pictureFile()`: its fonts and pictures as files |
| `PageView.hpp` | `PageView`, `applicationOptions()`: the browser build's page without a canvas |

The page's side is `web/view.js` (applies the changes, sends the input) and `web/view.css`.

## Invariants

- **Data, never markup.** A page is tags, attributes and styles from this module's own lists, and texts. What an app or
  a device wrote is only ever a text or the value of an attribute that holds plain text (`aria-label`, `placeholder`):
  `web/view.js` sets those with `textContent` and `setAttribute`, and only names on its own list. Styles are written
  here from numbers and colours, never from a string of the app's; none has a `url()`. The file is written with every
  text escaped, and a policy in it that allows no script and no address.
- **No address in a live page.** A link is an element with the number of its run: pressing it reaches the app, which
  asks before it opens anything, as in a window. A file has real links, for `http` and `https` only (`isWebAddress()`,
  the same rule as the `openUrl` step).
- **Input is the person's.** It goes through the window's own routes (`routeMouseButton()`, `routeKey()`,
  `routePaste()`, `performAccessibleAction()`): handlers, rules, questions and history are the ones a window has.
  Nothing in an input names a value of the app: it names an element and what was done to it. It is read strictly, and
  each place is kept inside its element.
- **Secrets stay.** A secret field gives the page as many stars as it has characters.
- **The same id for the same part**, while its panel lives: a list's rows by their item, so a row taken out is one
  change whatever follows it. After `apply()`, a page equals the one that was read.
- **The page isn't told what it knows.** What the person typed, ticked or scrolled is noted as shown, so it comes back
  only if the app made something else of it.
- **A key the app answers comes first.** The browser waits for nobody, so what is typed right after a key that was given
  to the app (Enter in a list, say) goes to the app too, for half a second: letters never land in the field it is about
  to change.

## How each part is shown

| Part | As |
|---|---|
| Labels, headings, rich text | text; runs as `span`; icons as text of the icon font, hidden from screen readers |
| Buttons, inputs, editors without line numbers | `button`, `input`, `textarea` |
| Checkboxes, switches, sliders | `input`, drawn by the style sheet in the app's colours |
| Rows, columns, grids, scrolling areas | `div` (or the tag of their role); the browser scrolls |
| Lists, trees and tables that draw their own rows | `ul`, `table`: the rows in view and 200 on each side, in an area as long as all of them |
| Pictures, vector paths | `canvas`, `svg` |
| Menus, dialogs, everything drawn over the window | elements at the end of the page, dialogs as `dialog` |
| Tab strips | their drawing, with a `button` over each tab |
| Code editors (with line numbers), canvases, timelines, node graphs, calendars, colour pickers, comparisons, terminals, any other part that draws itself | their drawing as shapes (`svg`), pressed and typed in through the engine |
| 3D views and other pictures of the graphics card | a box with the part's name |
| Small pictures of another part (`snapshot`) | empty: the graphics card makes them |

`affrescoui check --html <app>` lists the parts of an app that lose something, each with its address.

## Decision: positions or boxes

Both were tried on the examples. **Rows and columns are flex boxes; everything else is placed.**

- Everything at the engine's own positions is exact, but the browser measures text a little differently (its own
  hinting and rounding, a fallback font, the person's own font size). A label a pixel wider than its box is cut or
  wraps, and what follows it doesn't move.
- Letting the browser lay everything out would mean writing the engine's layout again in CSS: percentages of the
  window, grow and shrink, minimum sizes, edges, wrapping, right to left. Each difference would move something, and a
  press would land elsewhere than the engine thinks.
- So the engine lays out, and a row or a column whose children follow each other is a flex box with the engine's
  distances as margins, whose children never shrink. A text sets a least width and height, and may grow and push what
  follows it. A wrapped text has two pixels to spare. Grids, wrapped rows, rows from right to left, turned panels and
  panels placed by hand are `position: absolute` in their parent.

What it costs: when a row's children change size, their margins change too, so such a change is a few patches rather than
none. A page doesn't reflow by itself when it gets narrower: the engine is told the new size and answers with changes.

## What it costs

Measured on an Apple M4 Pro busy with other work: the page read again, the change found and encoded, without the network:

| Change | Patches | Size | Time |
|---|---|---|---|
| One label's text, in a small page | 1 | 58 bytes or less | 0.1 ms |
| A day ticked in the habit tracker | 19 | 909 bytes | 1 to 3 ms |
| One row removed from a thousand rows of elements | 2 | 54 bytes | 2 to 4 ms |
| A list of a thousand rows that draws its own, scrolled by 5,000 pixels | 652 | 79 KB | 2 to 5 ms |
| Nothing changed, three thousand elements read again | 0 | 0 | 2 to 6 ms |

## What a page can't do

- The browser's find sees the rows of a self-drawn list that are in view and near it, not all of them.
- It keeps its own chords (find, address, tabs, zoom), so an app doesn't get them.
- Dragging from one part to another works with a mouse, not with a finger, which scrolls.
- An input method composes in fields, not in parts that are only drawn.

## Threads

Main thread, as the panels it reads.

## Errors

`apply()` throws `std::invalid_argument` for a change that doesn't fit its page. `decodeInput()` returns nothing for a
text that isn't an input. Nothing else throws but `std::bad_alloc`.

## Extension points

- **Another part as elements:** `report()` says how a type is shown (`Fidelity.cpp`), and `Builder::panel()` fills it.
- **Another tag, attribute or style:** its enum in `Page.hpp`, its name in `Names.cpp`, and the applier's own list in
  `web/view.js`.

## Files

```
src/
  PageReader.cpp      reads a window, and what an id stands for
  Builder.*           an element for each panel: ids, look, meaning, the place of its children
  Texts.cpp           labels, fields and editors
  Widgets.cpp         switches, sliders, pictures, paths, tabs, and what is only drawn
  Rows.cpp            lists, trees and tables
  DrawingPainter.*    a Painter whose drawing is shapes
  Fidelity.cpp        how each type of panel is shown
  Css.*               numbers, colours, gradients and shadows as CSS
  Page.cpp, Names.cpp the difference of two pages, and the names of tags, attributes and styles
  View.cpp, Keys.*    input
  Document.cpp        the file
  Assets.*            fonts cut down with HarfBuzz, pictures as PNG
  web/PageView.*      the browser build
```

Tests: `tests/unit/html_page.cpp`, `tests/unit/html_view.cpp`; fuzzing: `tests/fuzz/html_view.cpp`.
