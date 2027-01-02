# Cookbook

32 small screens, one per common task. Each passes `affrescoui check`; the site's build checks every one, so they stay
true to the code. They are in `website/recipes/`: open one with
`./build/affrescoui run website/recipes/<name>.screen.lisp`, or copy the part you need.

## Layout

### Anchors

Nodes placed against the edges of their parent, so they follow its size. (`anchors-layout.screen.lisp`)

```clojure
--8<-- "recipes/anchors-layout.screen.lisp"
```

### A grid of cards

A `grid` repeated over a list of items. (`grid-cards.screen.lisp`)

```clojure
--8<-- "recipes/grid-cards.screen.lisp"
```

### Split panes

A `split` with dividers the user drags; the pane sizes are bound to state. (`split-panes.screen.lisp`)

```clojure
--8<-- "recipes/split-panes.screen.lisp"
```

### Tabs

A `tabs` control bound to the open tab, with `onClose`. (`tabs.screen.lisp`)

```clojure
--8<-- "recipes/tabs.screen.lisp"
```

### Screens and navigation

Several `screens` shown in an `outlet`, switched by `navigate`. (`screens-navigation.screen.lisp`)

```clojure
--8<-- "recipes/screens-navigation.screen.lisp"
```

## Data and text

### Counter

State shown in a label and changed by a click. (`counter.screen.lisp`)

```clojure
--8<-- "recipes/counter.screen.lisp"
```

### Bound text

A text area bound to state both ways, with a label that follows it. (`text-binding.screen.lisp`)

```clojure
--8<-- "recipes/text-binding.screen.lisp"
```

### To-do list

A list in state, `repeat`, and an action that adds the typed item. (`todo-list.screen.lisp`)

```clojure
--8<-- "recipes/todo-list.screen.lisp"
```

### A slider and a computed value

A slider bound to state, a `computed` value from it, and `stateTypes`. (`slider-computed.screen.lisp`)

```clojure
--8<-- "recipes/slider-computed.screen.lisp"
```

### Search as you type

A query filtering a list through a computed value, applied after a `debounce` pause in typing. (`debounced-search.screen.lisp`)

```clojure
--8<-- "recipes/debounced-search.screen.lisp"
```

### Form validation

A `check` rule on a field, and its message shown with `when`. (`form-validation.screen.lisp`)

```clojure
--8<-- "recipes/form-validation.screen.lisp"
```

### Rich text and links

Bold, larger and coloured runs in one label, and `onLink` for its links. (`rich-text.screen.lisp`)

```clojure
--8<-- "recipes/rich-text.screen.lisp"
```

### Watch a value

`watch` runs steps whenever a state value changes, with the previous value. (`watch-changes.screen.lisp`)

```clojure
--8<-- "recipes/watch-changes.screen.lisp"
```

### Remember state

`persist` keeps state across restarts; `onLoad` runs at start. (`persist-state.screen.lisp`)

```clojure
--8<-- "recipes/persist-state.screen.lisp"
```

### A timer

`every` ticks while a node is shown, started and stopped with `when`. (`timer.screen.lisp`)

```clojure
--8<-- "recipes/timer.screen.lisp"
```

## Lists and trees

### A list with a selection

A `list` with multiple selection, bound to the picked items. (`list-selection.screen.lisp`)

```clojure
--8<-- "recipes/list-selection.screen.lisp"
```

### A sortable table

A `table` whose `onSort` records the sort column and direction in state. (`sortable-table.screen.lisp`)

```clojure
--8<-- "recipes/sortable-table.screen.lisp"
```

### A tree

A `tree` with `onExpand` and `onOpen`. (`file-tree.screen.lisp`)

```clojure
--8<-- "recipes/file-tree.screen.lisp"
```

### Drag and drop

Cards dragged between two lanes, moved by `onDrop`. (`drag-and-drop.screen.lisp`)

```clojure
--8<-- "recipes/drag-and-drop.screen.lisp"
```

### Filter chips

A component with parameters, repeated, choosing its style. (`component-chips.screen.lisp`)

```clojure
--8<-- "recipes/component-chips.screen.lisp"
```

## Commands, menus and dialogs

### Commands and keys

`keys` binds shortcuts to actions, and the list shows them. (`commands-keys.screen.lisp`)

```clojure
--8<-- "recipes/commands-keys.screen.lisp"
```

### A menu bar

Actions with titles and `enablement`, `menus`, the native menu bar or a drawn one. (`menu-bar.screen.lisp`)

```clojure
--8<-- "recipes/menu-bar.screen.lisp"
```

### A context menu

`onContextMenu` opens a menu where the user clicked. (`context-menu.screen.lisp`)

```clojure
--8<-- "recipes/context-menu.screen.lisp"
```

### A confirmation dialog

A `dialog` component that asks before an action runs. (`confirm-dialog.screen.lisp`)

```clojure
--8<-- "recipes/confirm-dialog.screen.lisp"
```

### A toast

A message that hides itself, with `debounce`. (`toast.screen.lisp`)

```clojure
--8<-- "recipes/toast.screen.lisp"
```

### Settings

`settings` declared with types and defaults, changed by an action and a shortcut. (`settings-page.screen.lisp`)

```clojure
--8<-- "recipes/settings-page.screen.lisp"
```

## Look

### Light and dark themes

Tokens with a value per theme, and a toggle that switches them. (`light-dark-tokens.screen.lisp`)

```clojure
--8<-- "recipes/light-dark-tokens.screen.lisp"
```

### Included parts

Colours and styles shared through `include`. (`include-parts.screen.lisp`)

```clojure
--8<-- "recipes/include-parts.screen.lisp"
```

## Outside the screen

### Call a service

`invoke` a method of a local service the host grants, with loading and errors. (`service-invoke.screen.lisp`)

```clojure
--8<-- "recipes/service-invoke.screen.lisp"
```

### Call a server

`request` a declared operation, with a `mock` for previews and scenarios. (`connection-request.screen.lisp`)

```clojure
--8<-- "recipes/connection-request.screen.lisp"
```

### Permission rules

What the person's client and agents may change, what waits for review, what nobody may. (`permissions.screen.lisp`)

```clojure
--8<-- "recipes/permissions.screen.lisp"
```

### An installed feature

A feature adding a computed value and a view at a point of the screen. (`feature-installed.screen.lisp`)

```clojure
--8<-- "recipes/feature-installed.screen.lisp"
```
