# Sinopia, slides and vector documents

Sinopia makes slide decks, presents them and exports them. It is a folder of Lisp that the stock
`affrescoui_launcher` runs, with nothing compiled for it: [`index.screen.lisp`](lisp/index.screen.lisp), its parts in
[`parts/`](lisp/parts) and its program, [`sinopia.lisp`](lisp/sinopia.lisp). People and agents change it live like any other screen. Its permissions apply a `studio` peer's
changes (the person's client) and send an agent's to review, which only a `studio` peer can give.

**Its `lisp/` is a real Lisp program** (RFC 0005; SCREEN_FORMAT.md, "The Lisp language"), because its edits have behaviour: Undo
and Redo, adding, copying, removing and moving slides, and the selection's order, alignment, spacing and case are
functions in `lisp/sinopia.lisp`, where a `let` holds what an action had to pass to a second action. The edits that are
one step, and those that reach outside (open, save, export, the show), stay actions in the parts. `json/` beside it is the same app written in JSON, also by hand: the Launcher's Settings choose which one opens, the same scenarios check both, and `tools/notation/lisp_examples.py` leaves both alone. Its slide sorter, which Orrery
and Tempera install, is [`lisp/features/slide-sorter`](lisp/features/slide-sorter).

```sh
./build/affrescoui_launcher examples/sinopia/lisp/index.screen.lisp --socket out/s   # the workspace, with the sample deck
./build/affrescoui test examples/sinopia/lisp/index.scenarios.json                   # the scenarios (ctest: scenarios)
```

## The workspace

| Part | What it does |
|---|---|
| Title bar | The deck's name, the tabs (Alt pressed alone shows a key under each, and under each quick command; a tab shows a collapsed ribbon over the slide), a search (Alt+Q) that lists the commands, and every item of the ribbon's menus, whose names hold what is typed and runs one, undo, redo, save, present |
| Ribbon | File (a new deck from any theme, the decks last opened or saved, open, save, export PDF, this slide as a PNG, or every slide as numbered PNGs), Home (paste and copy menus, Copy Style, slides, layouts and sections; font, size, case, colour and highlight grids; bullets, numbering, list levels, line spacing, columns, text direction and anchor; shapes, quick styles, fill and outline grids, effects; Arrange: order, align, group and ungroup, rotate and flip, distribute; Find, Replace, Select and the Selection Pane), Insert (tables from a size grid, with a style in each accent; column, bar, line and pie charts from a table of data; pictures from PNG and JPEG files; text box, shapes, icons, styled text, symbols, a link to a slide, footer and slide numbers), Design (themes, variants, another theme's colours, the fonts of titles and text, Save Theme for a theme of one's own, Format Background), Transitions (a glide that moves the objects two slides share; a fade through black or smoothly) and Motion (entrance and exit builds, fly and wipe sides, pulse, spin and teeter emphasis, motion paths, preset or drawn by hand, a delay and repeats, and the Animation Pane; Preview plays the slide in the window), Present, Ink (pen, highlighter, colours, widths, eraser, Clear Ink, Ink to Shape, Ink Replay), Record (Rehearse Timings, Use Timings, Clear Timings), Check (accessibility, comments), View (views, Notes Page with Export Notes Pages, Reading View, panes, dark mode), Help (shortcuts, about). A command that isn't there yet is shown disabled, and its tooltip says so; [`PARITY.md`](PARITY.md) lists them, with what each needs |
| Slide list | Each slide's picture (a snapshot of its page), its number and its section, a star when it has a transition or builds, dimmed when hidden; the arrows move through it, and a right click (or Shift+F10) opens the slide menu; a section's title folds its slides away and back |
| Canvas | The slide on a `canvas`: select, move, resize, with the zoom and fit of the status bar. A double click or F2 edits a text box's or shape's text in place (Tab and Shift+Tab change the list level; Escape or a click elsewhere ends it); a right click opens the shape's menu, or the slide's on an empty part. View shows the rulers, gridlines over the slide, and guides (the slide's centre, or dragged out of a ruler) that objects snap to |
| Format pane | With objects selected: fill and line from the theme's slots, gradient fills, dashed lines, line width, size, place and rotation with a proportion lock, the text box's margins, wrap and autofit (shrink the text, or resize the shape to it), and lock. With none: the slide's background and the theme colours, each a hex code to type over as the deck's own |
| Shape Format | A tab shown while an object is selected: the shapes gallery, a quick styles gallery, fill, outline and effects (a blurred shadow or glow, soft edges), forward and backward, the arrange menu, and the size with the proportion lock |
| Side pane | In place of the format pane: the slide's objects by name (a click selects one, the eye hides it), its builds in order (reordered and removed), its comments (written, resolved, deleted), the accessibility findings (each one goes to its slide and object), the keyboard shortcuts, or about |
| Notes | The slide's speaker notes, under the slide; the status bar hides and shows them, and the comments pane |
| Outline and sorter | The deck's text slide by slide, or every slide in a grid, dragged to reorder |
| Slide show | Full screen, or in a window of its own beside a presenter view: the slide, the next one, the notes (larger or smaller), a timer, the controls and See All Slides (a click on one goes there), a pen whose strokes stay on each slide until Erase All, and a laser pointer the audience sees. Rehearsing, a bar counts each slide's seconds, which are kept as the slide's timing; with Use Timings on, the show moves on by itself |

Keys while editing: `mod+f` find, `mod+h` replace, `mod+s` save, `mod+o` open, `mod+z` and `mod+y` undo and redo, `mod+m` new slide, `mod+d`
duplicate, `mod+c`, `mod+x` and `mod+v`, `mod+a` select all, `mod+b`, `mod+i` and `mod+u`, `mod+l`, `mod+e`, `mod+r`
and `mod+j` align the text (while it is edited, the caret's paragraph), `mod+g` and `mod+shift+g` group and ungroup,
a double click edits a text, a table's cell or a chart's data (Tab and Shift+Tab go to the next and the previous cell), the arrow keys nudge (Shift: 10), Delete removes (a locked object stays), F5 presents from the start and Shift+F5 from this slide.
While presenting: a click on linked text goes to its slide; Right, Down, Space, Enter and N go on, Left, Up and P go back, Home and End jump, B and W blank the
screen black or white, a slide's number and Enter go to it, Ctrl+P picks the pen, L the laser pointer, E erases the pen,
and Escape puts the pen down, then ends.

## On a phone

The slide has the window. Under it are the other slides, side by side (a touch shows one, a touch on the one shown opens
its menu, one held moves), and a strip of tools: what to add while nothing is selected, what to change once something
is, or the pens while one is chosen. The deck (as pictures or as text), the ribbon, the format pane, the notes and the
review panes open in a panel in reach of a thumb, beside the slide when the phone is held sideways: they are the wide
form's own, drawn larger, the ribbon's tabs a strip of icons and its groups in lines. The drop-downs, the menus, the
colours, the table's sizes and the find box are sheets. While a text is edited the canvas shows it as wide as the
screen. The show has buttons for a finger: end, the pen, back and on; a phone has one window, so it shows the audience's
view and no presenter view. The window narrows to 360 pixels, and changing form keeps the slide shown, the selection,
the tab and the text being edited.

What needs a keyboard or a mouse stays with them: the shortcuts and the key hints, and folding the sections by their
titles.

## The deck

The deck is the state `deck` (the sample is [`parts/sample-deck.lisp`](lisp/parts/sample-deck.lisp)): a title, a size,
a theme and variant, sections and slides. A slide has a layout, notes, a background, a transition (`fade`, `push`,
`wipe`, `cover`, `glide` and more, with a duration and a direction), builds (`appear`, `fade`, `wipe`, `fly` or `zoom`
as an entrance or an exit, `pulse`, `spin` or `teeter` as an emphasis, or a motion path; on a click, with or after the
one before, with a `delay` and a `repeat` count) and objects, back to front: text, shapes from
[`parts/geometry.lisp`](lisp/parts/geometry.lisp)'s presets, lines, tables (`cells`: rows of texts, the first the
header, in a `tint`), charts (`chart`: `column`, `bar`, `line` or `pie`, drawn from `cells` like a table's: the
series across the first row, the categories down the first column) and pictures (`src`: the PNG or JPEG as a data URI, so the saved deck carries it; `crop`: the fractions cut off
its left, top, right and bottom). Objects with
the same `group` are selected and moved as one. Saved, it is that JSON; opened, it is checked to
be a deck before it replaces the one on screen, as a change undo takes back.

## The parts

| Part | What |
|---|---|
| [`themes.lisp`](lisp/parts/themes.lisp) | The themes, their colour slots and variants, the layouts and their placeholders |
| [`geometry.lisp`](lisp/parts/geometry.lisp), [`slide.lisp`](lisp/parts/slide.lisp) | Shapes as paths, and a slide as nodes: its background and objects |
| [`sinopia.lisp`](lisp/sinopia.lisp) | The program: Undo and Redo, the slides, and the selection's order, alignment, spacing and case |
| [`edit.lisp`](lisp/parts/edit.lisp) | The other edits, each one undoable: objects, text, themes, transitions and builds |
| [`arrange.lisp`](lisp/parts/arrange.lisp) | Groups (selected as one), and rotating and flipping the selection |
| [`content.lisp`](lisp/parts/content.lisp) | Tables (the size grid, the banded cells, the cell editor and its Tab) and pictures |
| [`clipboard.lisp`](lisp/parts/clipboard.lisp) | Cut, copy and paste with other apps: the objects' text to the system clipboard, another app's text back as a text box |
| [`picture.lisp`](lisp/parts/picture.lisp) | Cropping a picture to a square, 4:3 or 16:9 around its middle, and back to the whole picture |
| [`chart.lisp`](lisp/parts/chart.lisp) | Charts: columns, bars, a line or a pie drawn from a table of data, the legend and the value axis |
| [`ribbon.lisp`](lisp/parts/ribbon.lisp), [`tabs.lisp`](lisp/parts/tabs.lisp) | The ribbon's buttons, galleries and groups, and its tabs |
| [`show.lisp`](lisp/parts/show.lisp) | The slide show: the `audience` window, transitions and builds through `animate`, the presenter view |
| [`views.lisp`](lisp/parts/views.lisp) | The outline, the sorter, the format pane, and the deck as a file (`saveFile`, `openFile`, `export`) |
| [`menus.lisp`](lisp/parts/menus.lisp) | The ribbon's drop-down menus and colour grids, Copy Style, and the find box (find, replace, rename a section) |
| [`motion.lisp`](lisp/parts/motion.lisp) | Glide and smooth fades, emphasis, motion paths, the builds' delay and repeats, and the presenter's pen and laser pointer |
| [`ink.lisp`](lisp/parts/ink.lisp), [`notes-page.lisp`](lisp/parts/notes-page.lisp) | Ink Replay and Ink to Shape; the notes page view and Export Notes Pages |
| [`review.lisp`](lisp/parts/review.lisp) | The Ink, Record, Check and Help tabs: ink on the slide, timings, comments, the accessibility check, the side pane |
| [`format.lisp`](lisp/parts/format.lisp), [`shape-format.lisp`](lisp/parts/shape-format.lisp) | The format pane's gradients, dashes, proportion lock and text box; the contextual Shape Format tab |
| [`canvas.lisp`](lisp/parts/canvas.lisp), [`file.lisp`](lisp/parts/file.lisp), [`design.lisp`](lisp/parts/design.lisp) | The gridlines and guides; new and recent decks; theme colours of the deck's own |
| [`search.lisp`](lisp/parts/search.lisp) | What the search box runs: the named commands and every menu item |
| [`ribbon-extras.lisp`](lisp/parts/ribbon-extras.lisp), [`key-hints.lisp`](lisp/parts/key-hints.lisp) | The collapsed ribbon over the slide and the galleries' whole lists; the key hints |
| [`compact.lisp`](lisp/parts/compact.lisp) | The compact form, for a phone or a window under 960 pixels wide or 600 high, in the frame of [`phone.lisp`](../shared/addons/phone/phone.lisp) |
| [`own-themes.lisp`](lisp/parts/own-themes.lisp), [`motion-draw.lisp`](lisp/parts/motion-draw.lisp) | Themes of one's own; motion paths drawn by hand |
| [`themes/sinopia.lisp`](lisp/themes/sinopia.lisp) | The app's own look: the window's colour tokens, light and dark |

The slide sorter as a part other apps install comes in two forms. [`lisp/features/slide-sorter`](lisp/features/slide-sorter)
(release 2.0.0) is written as a program: `feature.lisp` is its manifest, and `:program ["sorter.lisp"]` names the file
that holds its state, commands, functions and views. An app written as a program installs it: Orrery's bodies strip
and Tempera's layers strip, both Lisp. [`json/features/slide-sorter`](json/features/slide-sorter/feature.json)
(release 1.0.0) writes the same parts out in JSON; a static app installs that one, as the JSON Orrery and Tempera do.
The two build the same views.
