# format: the screen format

`format` gives a screen document (`SCREEN_FORMAT.md`) its meaning. `Rules` tells version control what a valid
document is, where a node is, who may change what, and which changes are forbidden for everyone; `Checker` finds what
a document refers to but doesn't define, without running it; `Runtime` builds the document into `render` panels,
keeps them in line with every new version and state, and runs events, actions and steps. Expressions (`{{...}}`) are
parsed into JSON operator trees (what the checker reads), lowered once into typed nodes, and run by a small machine
on `Value`s, which read the state in place: JSON appears only at the edges. The format is general: it describes any
application's UI, and what one application needs that the format can't express comes in through an extension point,
not a feature. It holds mechanisms only: the components and design tokens a document uses without defining them (a
kit's toolbar, a theme's `@kit.surface`) come from the installed `ComponentLibrary` (core), which a program fills from
`modules/ui/themes`; the format never links that module (`src/components/README.md`).
Target: `affrescoui::format` (uses `core`, `render` and nlohmann/json).

## Public headers (`include/affresco/format/`)

| Header | Offers |
|---|---|
| `Rules.hpp` | `Rules`, the format's `DocumentRules`: `validate`, `findNode` (`#id`), `permissions`, `checkChange`, `nameNodes` (ids for the nodes a revision adds), `pathHint` (hints for paths that find nothing), `reviewLines` (the service steps a change adds, which always need a reviewer) and `behaviourLines` (what a change does to behaviour, for review policies and evidence); `findings` (the checker's findings as text); `addNativeAction` |
| `NodeIds.hpp` | Node ids: `nodeTrees`, `forEachNode`, `findNodeWithId`, `nodeIds`, `duplicateIds`, `isNodePlace`, `placeOf`, and `NodeNamer`, which gives readable ids (`label-blocked`) to nodes that have none |
| `Runtime.hpp` | `Runtime`: `registerType`, `createWindow` and `build`, `instantiate`, `onAction`, `onCall`, `onAsyncCall`, `setExecutor`, `setServices`, `setNetwork`, `setIdentity`, `setModel`, `runAction`, `setHandlersSuspended`, `catalog`, `find`, `color`, `resolveColor`, `font`; images: `setImage`, `allowImageDirectory`, `waitForImages`; audio: `setAudio`, `audio`, `setAudioSource`, `allowAudioDirectory`; `setSpeech` (what recognises speech for `listen`); the signals `onEvent`, `onError`, `onSend`, `onConnect`, `onUpdated`; for the inspector, `inspect` (a panel's node, bindings as written and handlers, never a value) and `lastUpdate` (`UpdateStatistics`); for pointing at a node, `picks` (the records the person made with `pick` and hasn't sent), `keepPick` (a record of a part the host chose), `sketch` and `sketchFor` (a drawing's record, with its ink, by its id or for a proposal that answers it), `source` (where a node is written: a program's definition, or a JSON node) and `setFileOf` (the file holding a JSON entry, a `FileOf`); for an editor connected to the app, `console` (a `ProgramConsole`, below); for lenses, `collections`, `collectionAt` (the collection a panel shows or holds) and `shapeOf` (by address), computed when asked, `shapes` (the roles, for an application's own), and the person's lenses: `setLens`, `lenses`, `lensesJson`, `restoreLenses`, the signal `onLensesChanged`, and `setLensesDrawn` (left out while a picture for agents is drawn) |
| `Shapes.hpp` | What a collection holds (SCREEN_FORMAT.md, "Shapes"): `Shape` (kind, fields, roles, group, identity, record, address), `ShapeField`, `ShapeGroup`, `Collection` (a shape, its items now, its panel), `LensChoice`; `shapeRoles`, `isShapeRole`, `shapeProblem` (the `shape` key's checks); `Shapes`, the role registry (`registerRole`, `roleNames`, `matcherOf`) |
| `Portals.hpp` | A part cut out into a window of its own, live (SCREEN_FORMAT.md, "Portals"): `PortalSpec` (the part's `address`, the `item` identity of its row, its `frame` size), `PortalInfo` (`id`, `spec`, `gone`) and `PortalId`, and `PortalPart` (the part a cut at a panel takes), as `Runtime::openPortal`, `closePortal`, `portals`, `portalPartAt` and the signals `onPortalRequested` and `onPortalCloseRequested` take and give them |
| `Devices.hpp` | Which state places every device an app is open on shares (SCREEN_FORMAT.md, the `devices` section): `sharedPlaces`, and `devicePlacesProblem`, which the rules use |
| `Usage.hpp` | `Usage` (`Runtime::usage`): usage summaries, off by default: `setEnabled` with the person's `giveConsent`, `ran`, `visited`, `summary`, `clear`; only ids, counts and times, bounded |
| `Locale.hpp` | `systemLocale()`: the locale the computer's user chose, for `Runtime::setLocale` |
| `Features.hpp` | `Features` (RFC 0004): the publishers the host trusts (`trustPublisher`), its signed catalogues (`addCatalog`), what they offer (`catalog`), and the revisions that install and upgrade a feature (`installRevision`, `upgradeRevision`) |
| `Adapters.hpp` | Other formats (SCREEN_FORMAT.md): `detect`, `fromA2ui` (A2UI 0.8), `fromAdaptiveCard` (Adaptive Cards 1.6) and `convertForeign`, pure functions that give a screen document, its warnings and A2UI's later updates as revisions (`src/adapters/`) |
| `SyntaxHighlighter.hpp` | `SyntaxHighlighter`: a `TextEditor`'s `EditorHighlighter` on the services' syntax engine: follows the model's edits incrementally, colours a block of lines at a time through a palette (style name to colour, a dotted style falling back to its parent), and gives the editor folds and bracket pairs. The `editor` type's `grammar` key installs one, coloured by `@syntax.*` tokens |

Private headers that tests and benchmarks may include: `src/expression/Expression.hpp` (compile and evaluate),
`src/expression/Value.hpp` (the values expressions compute with), `src/functions/ExpressionFunctions.hpp` (the
function registry), `src/checker/Checker.hpp` (`check`, `introduced`, `Finding`), and the registries
(`src/types/TypeRegistry.hpp`, `src/steps/StepRegistry.hpp`, `src/sections/SectionRegistry.hpp`). Each source
folder is on the target's include path, so a source includes another folder's header by its name alone.

## The runtime's parts

`Runtime::Impl` is `Engine` (`src/runtime/Engine.hpp`), a composition root that owns the registries and eight
subsystems.
Each subsystem's header says its role, its invariants and its callers:

| Subsystem | Does |
|---|---|
| `DocumentContext` | colours, fonts (from a bounded `FontCache`), images (an `ImageCache`: files of the allowed folders, the host's named images), the theme, the globals of expressions, the `computed` cache, the screen an outlet shows |
| `Builder` | compiles each node once per version of the document; a node's children after `use`, `repeat`, `with`, `let`, `check`, styles and `when` |
| `Reconciler` | the record of every panel built; keeps the panels in line with the document; batched updates |
| `Properties` | a compiled node's values on its panel, by slot; the property sets node types registered |
| `Events` | pointer, keys (one walk resolves bindings and chords, `resolve`), focus (tab order, focus scopes, arrows, mnemonics), drag and drop, bubbling, overlays closed by a click outside, widgets' values |
| `Steps` | handlers and actions; each step runs in the group of the step registry that recognises it |
| `Scheduler` | `every`, `after`, `debounce`, `animate`, transitions and deferred tasks, on the window's clock |
| `DataLayer` | the records (`modules/shared/data`): the store following the `models` as versions land (a preview writes a copy), the `data` variable (collections and `queries`), who write steps write as, one undo step per event |
| catalog | `Catalog.cpp`: what the format offers, built from the registries |

| Registry | Registers | From |
|---|---|---|
| `TypeRegistry` | a node type: its factory; its properties (name, kind of value, whether states and `transition` may set them); its apply function; a widget's value hooks, its own events (`WidgetEvents`: signals run as handlers, such as `onClose`) and its part in drag and drop (`DragHooks`) | `Types.cpp` (the core types), `LayoutProperties.cpp` (the sets of rows, columns, stacks and grids), `EditorType.cpp`, `ToggleType.cpp`, `SliderType.cpp`, `ImageType.cpp`, `SplitType.cpp`, `TabsType.cpp`, `ListType.cpp`, `PathType.cpp`, `ColorPickerType.cpp`, `GradientType.cpp`, `CurvesType.cpp`; properties other types take (`addProperties`): `IconProperty.cpp`, `RunsProperty.cpp`; the application's `registerType` |
| `Programs` | a document's live Lisp program (`programs/`; the loop in `ProgramEvaluate.cpp`, hooks and advice in `ProgramExtensions.cpp`): one interpreter per version of its `program` section; its primitives, each a step or a read; the checks by author. An app with no program has only an empty pointer of it, a check on each step run and each timer | `programs/Programs.cpp`, `programs/ProgramSteps.cpp`, RFC 0005 |
| `StepRegistry` | a group of steps: each step's name, keys, and whether it is a control step; the group's runner | `steps/`: `StateSteps.cpp`, `FlowSteps.cpp`, `OutsideSteps.cpp`, `ServiceSteps.cpp`, `ReviewSteps.cpp`, `RunSteps.cpp`, `NavigationSteps.cpp`, `TimeSteps.cpp`, `OtherSteps.cpp`; `AuthSteps.cpp` |
| `SectionRegistry` | a top-level section: its validation, whether it is required, and whether it is a capability | `Sections.cpp`, `CapabilitySections.cpp` |

The type registry belongs to each runtime, since applications add to it; the built-in steps and sections never
change, so one read-only registry of each is shared.

## Compiled nodes

Each node of a version of the document is compiled once (`CompiledNode.hpp`, 7.6) and shared by every update and
every panel built from it:
- **Resolved:** its component instantiated and its static styles merged. A node with a dynamic `style` is compiled
  once for each style it chooses.
- **Slots:** each property is a `Slot` (`color`, `Layout`, `Font`, a handler, a state block, ...), so applying it
  dispatches on the slot instead of comparing text.
- **Bindings:** each value is a `Binding` (`Binding.hpp`): templates split and operators lowered once. A value that
  can't change is used as written; the others are evaluated by each update into the record's `values`. `with`,
  `let`, `when`, `repeat` and a dynamic `style` are bindings too.
- **Children** are not copied: they stay in the document, or in the component instance the compiled node keeps.

The `Builder` keeps the compiled nodes of the current version and drops them when the document changes. An update
evaluates each node's dynamic values; when they, the compiled node, the theme and the colours (`DocumentContext::
appearance()`) are what was applied last, `Properties` only shows the widget's value again. A node whose application
reads more than its values (an overlay's `open` written as a state path, a computed `bind` or `caret`, a computed
`every` period) is applied on every update. A node that failed to apply is applied again at the next update, so its
error comes again. A consequence for applications: a change code makes to a built panel directly stays until its
node is applied again (its values, the theme, the colours, the fonts or the document changed); before, every update
put the document's values back. `Runtime::registerType` counts as a change of appearance, so panels of a type
registered again apply its new function.

## Typed state

`stateTypes` (`StateTypes.hpp`, 4.4b) declares a JSON Schema per state key; the subset the library reads is checked by
the section's validator. `Rules::validate` refuses a document whose own `state` doesn't match; `checkChange` refuses a
revision that brings a mismatch into the live state (mismatches already there don't block it); `findings` warns of a
state kept on disk that no longer matches. The checker (`CheckerTypes.cpp`) learns the declared keys and properties
as readable, and reports writes, `bind`s and enum comparisons that don't fit. Nothing stops a step at run time: the
types are a contract for revisions and a description for agents (the MCP outline shows them). The schema code is
general: a settings page can describe its settings with it.

## Design tokens

`tokens` (`DesignTokens.hpp`) generalises `colors`: numbers (spacing, radii, type sizes) and colours, aliases
(`"@other"`, of a token or of `colors`) and per-theme values. `readTokens` resolves them once per version of the
document, merges the colour tokens into the colour table (so `@name` works the same for both) and keeps the number
tokens apart. `Properties::applyVisual` replaces a property value written as `"@name"` with its number through
`DocumentContext::resolveToken`; a font's `size` reads the token's base value. Since the theme and the colours are
part of `appearance()`, a theme switch or an edit to `tokens` applies every panel again. Limits: 4,096 tokens, 32
themes, aliases 16 deep (deeper, or circular, is an error). A token is a number in every theme or a colour in every
theme, and a name can't be both a colour and a token.

## Backdrop, elevation and momentum

A node's `backdrop` and `elevation`, and its drag's `momentum` and `spring` (SCREEN_FORMAT.md, "Backdrop, elevation and
momentum"), are read by `src/styling` and handed to the renderer as plain, bounded values. `format::resolveBackdrop()`
turns `backdrop` into a `render::Backdrop`, clamped, or none for `null` or one that changes nothing;
`format::elevationShadow()` turns `elevation` into a shadow, set only when the node has no `shadow` of its own; both are
part of a node's look, so states and bindings set them like `color` (`Properties::applyStyling()`).
`format::momentumOf()` reads `drag`, which is never computed, into a `render::Momentum` on one of the springs
`format::namedSprings()` lists. The checker (`CheckerStyling.cpp`) reports values out of range, unknown keys and
springs, and text under 4.5:1 on a translucent part with a backdrop. `window.reducedTransparency` reads the platform's
setting. A document that uses none of them costs nothing: nothing is set and nothing is allocated.

## A mirror of an app on another device

`format::Mirror` (`src/runtime/Mirror.hpp`, off by default) makes a runtime the mirror of an app whose home is elsewhere
(`modules/ui/screen/README.md`, "One app on several devices"). It answers one question, `person()`: does what runs now
follow from this device's person? Work kept for later (`after`, `debounce`, `animate`, a call's callbacks) keeps the
answer it had when it was scheduled (`KeptAuthority::person`). Its host is told which shared places each event wrote and
who caused it, before an update reads the state. The app's own record writes, requests and revisions are skipped, as the
home makes them, and a step that reaches the computer is refused with `notAllowed`. `sharedPlaces()`
(`format/Devices.hpp`) says which state places are shared.

At the home, `format::DeviceWrites` (`src/runtime/DeviceWrites.hpp`) runs a device's write so that whatever follows from
it, now or later, has the authority of code the person didn't write.

`format::DeviceMarks` (`src/runtime/DeviceMarks.hpp`) keeps which places of the state and the records hold what a device
wrote. While any is marked, each step traces what its values read (`MarkedReads`), variables and events carry the marks
of what they were given (`Scope::marks`), and what a step writes is marked when it came from a marked place; what comes
from none takes the mark off. A step asks for a value that decides with `Running::deciding()`, or
`Running::decidingTarget()` for a place, which refuse a marked one: **every new step that runs something by name, or
reaches something, does so.** A service's method says which of its arguments are names (`MethodSpec::names`; all of them
by default). What only chooses (a condition, a key, the earlier operands of `&&`, `||` and `??`) marks nothing, except
the member a key makes: its name is the device's (`DeviceMarks::placed()`, which `Running::target()` and
`DocumentContext::writtenPlace()` call: every write of the state gets its place from one of them). An event's fields
count as what the panel shows unless `EventMarks.cpp` names them as the person's gesture. Until the first mark nothing
is traced.

## Morph keys and causes

The format tells the window's `Morph` (`modules/ui/render`, `Morph.hpp`) two things; the animation itself is the
renderer's.

- **A morph key on every panel built** (`Panel::setMorphKey`), apart from the reconciler's matching, which it never
  changes. The first rule that applies: the author's id outside any repeat or component; a repeat row's `key`, with the
  template's source address; a row whose item is an object with a scalar `id` (else a scalar `ref`: the item's
  identity), with the same address; a node inside a row or a component, from the row's or component's key and its path
  inside it; else the parent's key, the type and the place among same-type siblings without a key of their own. The
  address is where the template is in the document (for a program, in the tree it builds), so every column that repeats
  one card template gives a card the same key. The hash is stable (FNV-1a) and `modules/ui/format/src/morph/MorphKeys.hpp`
  holds the rules. Keys may repeat: the controller never matches a key found twice.
- **When to capture** (`Morph::capture(cause)`), before the tree changes: `Revision` when the document changes,
  `Appearance` when the theme or the locale does, `State` for the app's own state steps and `Navigation` for
  `navigate`. A panel's `morph` key (`MorphPolicy`, read by `CommonProperties`, inherited) says which causes move
  it. No capture is taken while handlers are suspended, while pictures are drawn for a tool, or in verify mode's full
  pass. `DocumentContext::morphTiming()` reads `kit.morphMs`, bounded to 0 to 2,000 ms.

## Shapes

`src/shapes/` works out what each collection holds, for lenses and `affrescoui shapes`, only when asked: nothing runs
while the screen updates, and nothing is cached, since the runtime counts no generations (callers that need a shape
twice a frame keep it). `Collections.cpp` walks the built panels in document order and reads their records: each repeat
whose items are objects or numbers, and the `items` of each `list`, `table` and `tree`, addressed by the JSON pointer of
its outermost node in the rendered document. It groups the instances one template makes and applies the node's `shape`
key last, role by role (an expression is evaluated per item with `it` bound, and its value kept in the item under the
expression's text, so a role always names a key of the items). `Infer.cpp` gives the kind and each field's type: the
data model's type, then `stateTypes`, then at most 200 items' values. `Roles.cpp` gives the roles: a matcher per role,
by type and then by name, ties to a declared type, the plainer name, the earlier field. `Groups.cpp` groups an inner
repeat by its outer one, one level deep. `Records.cpp` finds the identity (`id`, `ref`, the repeat's key) and the data
collection the items are records of, by id (`data::Store::get`), never by a scan.

## Lenses

`src/lenses/` shows a collection through a kit lens for the person, never in the document (SCREEN_FORMAT.md,
"Lenses"). `LensLayer` keeps `address → {lens, mapping}`; with none chosen it is inactive and nothing of it runs.
`ComposedVersions::document()` gives the document with each lensed collection's node replaced by a `use` of its lens
(`LensNodes.cpp`: the node's id and placement keys kept, a `lensOf` mark added), and `unlensed()` gives it as written:
sources, picks, history, diffs and pictures for peers read only that one. `LensItems.cpp` gives `lensItems`, the
collection's items evaluated in place without building them (each with `__identity` and `__group`), reading what the
app's own lists read, so an update's dependencies are the same. `lensSet` writes one field: a stored record through the
ordinary `update` step under every data rule, a state list's item by `set`, anything else refused with a reason. Every
item root, as written and in the lens, gets a Morph item key from its address and identity, which `MorphPlan` matches
for `MorphCause::Lens` only. The checker and the rules refuse `lensItems`, `lensSet`, `lensOf` and `lensItem` in a
document, a revision and what a program builds; at run time `lensItems` answers only its own root's `with`, and
`lensSet` only a press inside a root the layer built at that address (`isLensRootOf`). A collection inside another's
rows is no lens target (`lensTarget`): a lens shows the outer one, grouped.

## Forms

`src/forms/` shows another form of the app in place of `root` (SCREEN_FORMAT.md, "Forms"). `FormSection.cpp` checks
the section (identifiers of at most 64 bytes, at most 16, `full` and `auto` reserved, only `node`, `when` and
`note`); the checker walks each form's node and reads its `when` like `root`'s, and `NodeIds` keeps ids unique per form
only. `FormLayer` chooses in each update, after `UpdateFrame::begin()`: the pin, else the first form whose `when`
holds, else `full`, evaluated again only when what the `when`s read last time changed, the document changed, or a pin
asked for it. A switch keeps the focused node's id and the scroll positions of the form shown, captures the window
for `MorphCause::Form`, and puts the form on the runtime's document through `ComposedVersions::setForm()`, so sources,
history, diffs and pictures for peers keep `root` as written; the update then builds everything again, the state as it
was. `FormSteps.cpp` registers the `form` step (group `view`), and `RuntimeForms.cpp` the Runtime API (`forms`,
`form`, `pinnedForm`, `setForm`, `onFormChanged`). Without `forms` and without a pin, the layer reads one key of the
document and returns.

## Portal roots

`src/portals/` builds a part of the screen live in another window, for the person (SCREEN_FORMAT.md, "Portals"). A
portal is a second root of the same runtime, never a copy: `Runtime::openPortal(spec, window)` builds the node at
`spec.address` (a `#id`, or a program's definition) into a window the host made, with the scope of the part's record,
and adopts its panels into the same reconciler, tracker and events, so a reader patches them like any other and a
handler runs as in the main window. A part inside a repeat's row is the row whose item has the identity `spec.item`
(`id`, else `ref`, as Morph matches items). After an update the portal checks the part it follows (the same panel,
record and item) and searches again only when that misses; when the search finds nothing, `PortalInfo::gone` is true
and the portal shows the part's last picture, dimmed, until an undo brings it back. A part with no `#id`, a row whose
items have no identity, the app's own window or a ninth portal opens nothing, and `portalError()` says why. Focus,
hover, keys, Tab and dismissal in a portal resolve against the window its panel is in (`Events::connectPortal`);
`window.*` still reads the app's main window. `openPortal` puts the window on `Engine::portalWindows` and `closePortal`
takes it off, which is all `personPressing()`, `personRouting()` and `personStarted()` need to count its presses as
the person's; nothing else widens them. `Runtime::portalPartAt(panel)` answers the other way, for a host's Cut out:
the part a cut at a panel takes, and whether a press there is the app's. `PortalSteps.cpp` registers the `portal`
step, a control step that asks the host through `onPortalRequested` or `onPortalCloseRequested` and runs only from the
person's press. With no portal open nothing of this runs: the list of portals is empty, and nothing is allocated.

## Sculpt, tucked and filter

What the Toolbox's gestures write (SCREEN_FORMAT.md, "The Toolbox"), with nothing running until a person makes one.
`src/sculpt/` plans a gesture as one revision: `SculptEdits.cpp` finds each part where it is written (an id, a JSON
Pointer or a definition's address) and gives compact RFC 6902 operations on a JSON document, or a request for the app's
assistant when a `repeat`, a `map` or a view call builds the part; `SculptProgram.cpp` gives a program's half, through
the Lisp source edits, checked to read back to the same tree but for the change. A plan is an edit, a refusal with a
sentence for the person, or a request with the parts as pick records. `src/updates/Drawers.cpp` gives each container
with tucked children its render `Drawer` after the children reconcile; the runtime opens every drawer while the tool is
Sculpt. `src/filter/ItemFilter.cpp` narrows a collection's items to those whose title, description or tags hold the
`filter` text, ignoring case; with no `filter`, or an empty one, nothing of it runs.

## Invariants

- **A revision can't widen a capability.** `checkChange` refuses a revision that changes `permissions`, `channels` or
  `persist`, or adds, changes or moves a control step (`call`, `send`, `connect`, `patch`, `accept`, `reject`,
  `preview`, `endPreview`, `restore`, `revert`, `undo`), or a way to run one.
- **An editor evaluates as the person, never more** (`Runtime::console()`, `src/programs/ProgramConsole.*`). The
  console is the host's: the editor server calls it for a connection the person paired, and nothing a document, a
  step, a peer or a primitive runs reaches it. `evaluate` lands definitions through `Programs::evaluateConfirmed()`
  (or `evaluateFile()` for a whole file), as the person's own input in one revision ("Evaluate name (origin)"), so
  deny rules, protected sections and "a text keeps its first author" hold as for anything they type. It refuses
  what the step `evaluate` refuses (no program, a proposal previewed, an agent's reply being decided), a text over
  4 MiB, and a definition named like a control or a review step (only the app's file defines one). A new definition
  goes in the file that holds its name, else the editor's file, else its namespace's (`<ns>.lisp`), each if the
  program has it, else `evaluated.lisp`. A whole file lands only the definitions whose text changed; one the file no
  longer has stays in the program (removing is a revision of its own). Other forms run for their value, with no
  revision. An error's place is given in the editor's buffer. `names`, `describe` and `files` read and change
  nothing; a definition's `line` is given only while the file on disk still holds its text.
- **A revision can't bring new findings.** What it refers to must exist (`introduced(before, after)` is empty);
  findings that were there before don't block it.
- **Documents stay declarative:** no scripts. Expressions are pure: they read the state and never change it. Native
  work runs through `onCall` and `onAction`, which only the application registers.
- **The panels follow the document.** When a version lands, the runtime reconciles the panels in place, so focus,
  typing, scroll and drags survive. If a version can't be built, the runtime refuses it and version control rolls
  it back.
- **State changes during one event become one update,** run once the event has been delivered.
- **Cost follows the change** (`src/updates/`). An update costs what it touches: the readers of the places that
  changed, the rows a list gained or lost, and the panels the layout moves.
  - *Readers and places.* Each record's values, its list of children and the items its variables copy are readers
    (`Reader`, `src/updates/Tracker.hpp`), each with what it read (`ReadSet`, `src/updates/Reads.hpp`): JSON Pointers
    into the state, `~*` for any key once a set holds more than 32 places (`maxReadPaths`), and `~#` for a repeat that
    reads only a list's shape. What isn't the state has a place of its own, which no JSON Pointer can name: the host's
    variables `/~v`, the globals `/~g` (the theme, the window, `history`, `proposals`...), `computed.<name>` at
    `/~c/<name>`, the variables of a scope at `/~s/<layer>/<name>`, records at `/~d/<name>`, model rows at
    `/~m/<name>/<row>`. Reads may say more than a value reads, never less.
  - *The index.* `PlaceIndex` (`src/updates/PlaceIndex.hpp`, a trie of keys) holds the readers by the place they read.
    A step records the places it wrote (`StateChanges`); the update looks them up without walking the panels and runs
    each reader they meet once, in the order of the panels (`Tracker::update()`); places a reader marks while it runs
    join the same update. A write of the value already there marks nothing and runs no update (`StateSteps.cpp`).
  - *Lists by key.* A repeat over a place of the state gives each item that place (`Scope::origin`), so a row's
    bindings read `/items/5/title`, not the list; the index keeps a row's reads relative to its row (`~r`), so an
    insert or a removal numbers the later rows again in place (`PlaceIndex::shift()`). A `push`, an insert or a
    removal records a `ListChange`, and a repeat with a `key` builds or destroys only those rows
    (`ChildList::partial()`, `Panel::insertChild`, `takeChild`); a reorder keeps every panel (`reorderChildren`). A
    list written whole is matched by key, row by row.
  - *Computed values, and where they stop.* `computed.<name>` (`src/runtime/ComputedValues.hpp`), a query
    (`src/data/DataLayer.hpp`) and a `watch` (`src/updates/Watches.hpp`) are readers too: a change of what they read
    makes them stale, they are evaluated again when next read, and their own place is marked only when the new value
    differs. A change that leaves a computed value as it was stops there.
  - *Records.* A write to a collection marks `/~d/<collection>`, and a query's place only when its results differ.
  - *Component parameters, `with` and `let`.* Each scope's variables are a layer (`ScopeLayers`,
    `src/updates/ScopeLayers.hpp`), a reader that evaluates them again in place and marks only those whose value
    changed, so a parameter's change reaches only what reads it.
  - *Around the panels.* The screen, the window, the theme, the locale, the title, the menu bar and `onUpdated` run
    only when what they read changed (`UpdateFrame`, `src/updates/UpdateFrame.hpp`).
  - *Revisions.* `Engine::documentChangedWith()` (`src/runtime/EngineVersions.cpp`) keeps compiled what a revision
    didn't change (`CompiledCache::carryOver()`), marks the state places it changed, and runs only the lists and
    places of the nodes it touched. A revision of a section any binding may read by name (`computed`, `actions`,
    `styles`, `components`, `tokens`, `strings`, `commands`...) takes a full pass, named in `revisionPasses`. A
    program's changed definition is built again alone (`modules/shared/lisp/README.md`).
  - *The fallback.* Some reads no change announces, so their readers run on every update (`ReadSet::always`, with
    its `AlwaysReason`): a panel's geometry (`nodes.<id>`), the clock (`now()`, `today()`), a variable the host builds
    without announcing it, a behaviour that reads more than its values, and a reader past the index's 4,000,000
    entries (`Tracker::maxEntries`). An update does everything when there is no place to look up: a revision of the
    sections above, a resize, a new appearance or screen, the first update, more than 64 places changed at once
    (`maxChangedPaths`), or a reconcile requested. `UpdateStatistics::fullReason` says which.
  - *Verify mode.* `Runtime::setVerifyUpdates(true)`, or `AFFRESCOUI_VERIFY_UPDATES=1` when the runtime is made,
    runs a full pass after every partial update, with handlers suspended, and reports the first node and property
    that differ (`src/updates/Verify.hpp`). The tests that hold all this: `tests/unit/updates.cpp`,
    `update_index.cpp`, `update_lists.cpp`, `update_derived.cpp`, `update_scopes.cpp`, `update_frame.cpp`,
    `update_verify.cpp` and the property test `update_property.cpp`, with the fuzz target `affrescoui_fuzz_updates`.
  - *The counters.* `Runtime::lastUpdate()` gives the last update's `UpdateStatistics`: its time, the panels applied,
    created and visited, the nodes and computed values evaluated, the lists and rows expanded, the variables built,
    the readers that read always (`alwaysReaders`), and whether it was full and why. `Runtime::lastChanges()` gives
    the places it changed, for the host only.
- **Data models.** `setModel(name, model)` registers rows the application owns (`DataModel`), which
  `"repeat": {"in": "models.<name>"}` goes over (`src/updates/Models.*`). Their rows lie at `/~m/<name>/<row>` among the
  places values read (`~m` is no JSON Pointer key, so it is never one of the state), and an item's bindings read its
  row there, live. A changed row marks its own place, so an update applies again only what reads it; an insertion, a
  removal, a reset or many rows at once mark the whole model, so the repeats over it build again. The catalog's
  `models` gives agents each model's count, the shape of a row and one sample row, never every row; the checker
  accepts any `models.<name>` (models exist only while the application runs), and building fails, naming the models
  there are, when the name is none of them (`tests/unit/models.cpp`).
- **Records** (`src/data/`, SCREEN_FORMAT.md, "Data: models and records"). The `models` and `queries` sections are
  checked by `DataRules.cpp` (and `data::parseModels`); `Rules::checkChange` refuses a transforming model change
  without its migration, a rewritten migration, and a change whose records don't fit (a dry run on a copy of the
  store set with `Rules::setData`); `reviewLines` asks review for a migration, a destructive model change and a new
  write step; `impact` gives the layers a change touches (`DocumentRules::impact`, carried by proposals and diffs).
  `DataLayer` makes the store follow each version (`Engine::documentChanged`, first: records that don't fit refuse
  the version); `data.<name>` reads in place, at the place `/~d/<name>`: a write marks its collection's place, and a
  query's place only when its results differ, so only their readers are evaluated again after a write. The write steps (`DataSteps.cpp`) are no control steps; an author other than "app"
  (`Runtime::setDataAuthor`) writes only where `permissions.data` lets it (`/data/<collection>`). The checker reads
  `data` as lists of records with their model's fields (`CheckerData.cpp`). `computed.<name>` is read in place
  (`Context::computedValues`): a large computed list is never copied by a value that reads one item of it.
- **Async calls.** `onAsyncCall(name, call)` registers a slow native function: a `call` step runs it on a
  worker pool (2 to 4 threads, started on first use), so no frame waits for it (`src/calls/AsyncCalls.*`). The step's
  `loading` place is true while it runs, `progress` goes from 0 to 1, partial results stream into `into`, `timeout`
  (ms) ends it with the error `timeout`, `then` runs with `result` and `onError` with `error`; `{"cancel": name}`
  stops its calls. A plain `onCall` function runs `then` with `result` too, right after it returns. Reports are
  coalesced: at most one delivery per call waits on the `Executor` (the Application, or `setExecutor`), and it
  carries the latest values. At most 64 calls run at once. A call ended (cancelled, timed
  out, or its runtime destroyed) changes nothing more; destroying the runtime waits for the functions running, so
  they should check `cancelled()`. Without an executor the call runs at once (`tests/unit/async.cpp`).
- **Services** (8.5a, RFC 0002). `setServices` gives the runtime a `services::Services` (the `services` module's
  `ServiceRegistry`, through `Screen::services()`), which loads the `services` section once the window is built.
  `{"invoke": "svc.method", "with": ..., "into": "state.x"}` calls a method: `loading`, `progress`, `timeout` (ms),
  `id` (so `{"cancel": id}` stops it), `onDone` with `result`, `onError` with `error` (`{code, message, data}`);
  a method that streams appends each event to `into` (`append`, `keep` at most 10,000) and runs `onEvent` with
  `event`. `{"subscribe": "svc.stream", "do": [...]}` runs `do` with each `event` until cancelled. A request a service
  sends runs the action `<service>:<method>` with its params and `request`, whose `respond` step answers it (within
  30 s; at most 256 wait). The `services` variable is each service's status. At most
  1,024 calls run and 256 subscriptions are open per screen; results come back through the `Executor`, and a call
  ended changes nothing more (`src/calls/ServiceCalls.*`, `tests/unit/services.cpp`). A revision can't change the
  section, may use only the declared services' revisable methods (`checkServiceUses`), and a step it adds that writes
  or runs something is always reviewed (`reviewLines`, `src/rules/ServiceRules.*`).
- **Connections** (8.6b, RFC 0003). `setNetwork` gives the runtime a `network::Network` (the `net` module's
  `Client`, through `Screen::network()`). The `connections` section declares servers and their operations (method,
  `path` with `{name}` segments, `query`, `body`, `headers`, `effect`, `stream`, `result`, `timeout`, `mock`), or a
  WebSocket's `messages`. `{"request": "api.getItem", "with": {...}, "into": "state.item"}` takes the keys of
  `invoke`; its `error` is `{code, message, status, body}`. `subscribe` reaches a connection when one has the name,
  else a service. A WebSocket runs the actions `<name>:open`, `<name>:<type>`, `<name>:error` and `<name>:closed`;
  the `connections` variable is each one's `{online, pending, state, error}`. At most 64 connections, 256
  operations each, 50 requests a second each. The section is a capability: a revision uses declared operations
  only (`checkServiceUses`), and one that writes is reviewed. While a proposal is previewed, only a read without a
  `mock` reaches the server (`src/connections/ConnectionSpec.*`, `src/connections/Connections.*`,
  `tests/unit/connections.cpp`). A connection's `auth` declares an OAuth provider (or names another connection's):
  `setIdentity` gives the runtime an `identity::Identity` (the `net` module's `SignIn`, through `Screen`), which adds
  the bearer header to each request; without one, a request fails with `signedOut`. The `signIn` and `signOut` steps
  are control steps, and the `auth` variable is each provider's `{state, account, expires, ...}`, never a token
  (`src/connections/ConnectionAuth.*`, `src/connections/AuthSteps.cpp`, `tests/unit/auth.cpp`).
- **Image files come only from allowed folders:** the screen's own (its base directory) and those the host allows
  (`allowImageDirectory`). An `image` node's `file` elsewhere is a `DocumentError` naming its place, so a revision
  naming one is refused. A screen loaded from a string without a base directory allows none.
- **`cache` is only a hint:** a node with `"cache": true` is drawn from a texture of its own (`Panel::setCached`).
  It looks the same and grants nothing, so `checkChange` has nothing to check; the renderer keeps its textures within
  a budget and draws a subtree directly beyond it.
- **Limits** (untrusted documents): expression nesting 100; `while` 10,000 iterations; `forEach` lists, `range` and
  `pad` 10,000; nested actions 48; nested components 32; computed values reading computed values 32; panels built
  inside each other 256 (`maxNodeDepth`); styles using styles 16; `include` inside `include` 8; a state write at most
  10,000 positions past a list's end (`maxListGap`); a text an expression builds (a template, `join`, `+`, `t`, a
  message) 64 MiB (`textLimit`); 250,000 panels per screen (`maxPanels`); a timer's delay about 24.8 days, as in web
  browsers, and 10,000 `after` steps waiting at once. The checker gives hints to the first 50 findings of a pass,
  each compared with at most 1,000 names. It gives up on a document that makes it visit more than 1,000,000 nodes,
  steps and values, or copy more than 4,000,000 shape nodes (a step that writes the state into the state doubles
  what it may hold): `checkChange` then compares only the node ids before and after. `checkChange` expands
  components looking for a way to run a control step until it has expanded as many bytes as a document may hold;
  past that, it refuses the revision.
- **State writes go through `statePlace()`** (`src/expression/Expression.hpp`), never `state[pointer]`: it throws
  `DocumentError` where nlohmann would throw a `json::exception`, which no event handler catches, and bounds how far a
  list grows.
- **Every event and every update has a work budget** (1.8c, `WorkBudget` in `Expression.hpp`, started by
  `DocumentContext::BudgetScope` in `Steps::handle` and `Reconciler::reconcile`, and in `Events` where a drag's
  data, a caret's place, a `bind` target or an overlay's dismissal is evaluated): 100,000 steps
  (`Steps::runStep`), 10,000,000 expression operations (`Machine::run`) and 64 MiB written into the state (`set`,
  `push`). Nested handlers share the outermost one's. Past one, what runs stops with an error that names its place.
- **Sizes** (`Limits.hpp`, in `Rules`): a revision of at most 100,000 operations and 16 MiB (`checkRevision`, called
  by version control before applying it), a document of 32 MiB without its state, a state of 32 MiB.

## Threads and ownership

Main thread only, except the workers named here. The runtime reads and writes the `VersionControl` it was given, and its
deferred work, timers and animations run through the window (`Window::defer`, `setTimer`) and read its clock. When it is
destroyed it cancels its timers, its deferred tasks check that it is still alive, and it disconnects every signal it
connected (the window's and its panels'), so a window can outlive its screen. Image files are decoded on the
`ImageCache`'s worker thread; from `createWindow(app)` on, the decoded images come back through the `Application` (an
`Executor`), and before it (`build` on a window of the caller's) they are decoded when asked for. `createWindow(app)` waits
for the images the first screen asks for (at most 400 ms), so its first frame shows them; `waitForImages` waits
for the worker and shows what it decoded. `onAsyncCall` functions run on a pool of 2 to 4 threads
(`src/calls/AsyncCalls.*`), which share only a call's cancellation and its latest report with the main thread; every
result comes back through the `Executor`, and destroying the runtime joins them.

`Runtime` owns its `Engine`, which owns the registries and the subsystems, declared in the order they are built in
(and destroyed in the reverse order: the async calls first, so no worker outlives what it reports to). The panels
belong to the window's panel tree (`render`); the `Reconciler` keeps one `Record` per panel it built, and drops a
subtree's records before the subtree is destroyed. A compiled node belongs to the `Builder` for one version of the
document, and its bindings point into that version (or into the component instance the compiled node keeps), which
outlives them. The checker reads the document where it is and copies only shapes, within its budget. Callers own the
`VersionControl` and the executor they give the runtime, which outlive it, and the services, network and identity,
which outlive it or are replaced first.

## Errors

- A malformed document or a refused change throws `DocumentError`, whose message names the place:
  `root.children[1].anchors: unknown edge 'lefft'`.
- An error while an event runs (a step that fails, a deferred change that is refused) doesn't throw out of the event
  loop: it is reported through `onError` and the log. A step's `onError` steps can handle it.
- A native `Call` that throws `std::exception` runs the step's `onError` steps, with `error`.

## Extension points

- **Application types:** `registerType(name, factory, properties, apply)`, through the type registry. The type has
  the properties of the built-in widget its panel derives from, plus its own, applied by `apply` whenever they change.
  A name the format already has replaces that type. `resolveColor` and
  `font` read colours and fonts as the document writes them. `tests/unit/registries.cpp` registers one this way.
- **Native actions and functions:** `onAction(name, action)` for `"onClick": "name"`, and `onCall(name, call)` for
  `{"call": name, "with": ..., "into": "state.x"}` steps. Tell `Rules::addNativeAction` about the actions, so the
  checker accepts them.
- **Events out:** `onEvent` (`emit` steps), `onSend` (`send` steps to a channel), `onConnect`, `onUpdated`.
- **Showing a document for a moment:** `setHandlersSuspended(true)` keeps the panels in line without running
  `onShow`, `onHide` or `watch`, taking focus or animating colours (pictures of proposals use it).
- **Item icons:** a list, tree or table item may carry `icon` (a glyph name) and `iconColor`; an application's
  model gives them through `ListItem`, so file icon themes stay in the application (`examples/forge`).
- **Roles:** `Runtime::shapes().registerRole(name, matcher)` adds a role, or replaces a format role's matcher; the
  matcher reads a field's name, type and values. The `shape` key takes only the format's roles (`shapeRoles`).
- **Expression functions:** a new function is a new row of the table in its group's file
  (`src/functions/ExpressionFunctions<Group>.cpp`): its name, arguments, one line of documentation, arity and
  implementation.
  The parser, the catalog's `operators` and SCREEN_FORMAT.md's function list (a unit test checks it against
  `functionGuide()`) come from the registry. A new group is a new file whose table `functions()` lists.

## Files

```
include/affresco/format/   Rules.hpp, NodeIds.hpp, Migrate.hpp, Runtime.hpp, Features.hpp, Usage.hpp, Locale.hpp,
                           Adapters.hpp, SyntaxHighlighter.hpp
src/
  runtime/                 the runtime and what it is made of
    Runtime.cpp            the public API, forwarding to the engine
    Engine.hpp / .cpp      the composition root: registries and subsystems
    DocumentContext.*      colours, fonts, theme, globals, computed values, the screen shown
    Scheduler.*            timers, animations, debounces, transitions, deferred tasks (instant when
                           window.reducedMotion)
    Settings.*             the settings section: defaults, checked writes to settings.x, the settings and
                           settingsList variables
    Usage.cpp              usage summaries (Usage.hpp): counts per node id and action and per screen, the controls
                           never used, bounded, over 30 days, in a file beside the "persist" state
  expression/              the expression language
    Expression.hpp / .cpp  the API, and the caches of compiled expressions and split templates
    ExpressionParser.*     the parser: an expression's text into its JSON operator tree
    ExpressionLower.cpp    lowering an operator tree once into typed nodes
    ExpressionMachine.*    the typed nodes and the machine that runs them: calls, paths, variables, templates
    Value.hpp / .cpp       the values expressions compute with: inline short texts, shared lists and objects
  functions/               ExpressionFunctions.*: the function registry; ExpressionFunctions<Group>.cpp hold its
                           tables (Color: curve() and gradientColor(); Locale: formatNumber, formatPercent,
                           formatCurrency, formatDate, formatTime, formatRelative, formatList, compareText, sortText)
  locale/                  translations and the CLDR subset
    Strings.*              the "strings" section (6.9): translations per locale, the fallback chain (fr-CA, fr,
                           the default), t() and its checks (unknown keys, missing and extra parameters)
    StringsMessage.cpp     ICU MessageFormat's subset: {name}, plural (=0, #), select, number, date and time
    Locale.hpp, Locale*.cpp  the compact CLDR subset (LocaleData.cpp, generated by tools/i18n/): plural rules,
                           numbers, currencies, dates, relative times, lists, sorting; LocaleSystem.cpp the OS's locale
  nodes/                   a version's nodes, compiled
    Builder.*              use, repeat, with, let, check, styles, when; the compiled nodes of a version
    CompiledNode.*         a node compiled: slots, bindings, scoping keys
    Binding.*              a value compiled once: templates split, operators lowered
    Record.hpp, NodeKeys.hpp  what the runtime keeps per panel, and what a node's keys mean
  updates/                 building panels, and updating only what reads a change
    Reconciler.*           records, building and reconciling panels; updates of only what reads a change
    Reads.*                what values read and what changed in the state, and when they meet
    PlaceIndex.*           the readers of the state by the place they read
    ListItems.*            a list's and a tree's items, read within limits, without recursion
    Models.*               the application's data models, their rows' places and their outline for agents
  events/                  Events.*: input (EventsFocus.cpp, EventsKeys.cpp, EventsPointer.cpp); Shortcuts.* names
                           keys, chords and shortcuts
  steps/                   Steps.*: handlers and actions; StepRegistry.* and the *Steps.cpp groups (AuthSteps.cpp,
                           the signIn and signOut steps, is in connections/)
  speech/                  the person's voice as text (SCREEN_FORMAT.md, "Speaking into a field"): Listening (one
                           listening at a time, its words at the caret, what ends it), SpeechSteps (`listen`)
  pick/                    pointing at a node (SCREEN_FORMAT.md, "Pointing at a node")
    Picks.*                the records the person made, kept until removed or sent; describePick() makes one from
                           the panels and the document as written, never from a value
    NodeSource.cpp         where a node is written: sourceOf() (Runtime::source()), a record's `source`
    PickSteps.cpp          the pick and unpick steps; `"pick": "sketch"` lets the person draw (Window::sketch())
  draw/                    what a drawing says, in the document's terms
    Sketches.*             the sketch record: marks, places and parts, the ink kept apart, at most 8 KiB;
                           the captions and outlines of places while the person draws; the landed check (`drawn` on
                           `ask:reply`); Runtime::keepPick(), sketch() and sketchFor()
    Places.*               where a region lands in the tree (placesFor()), and the parts under it (partsUnder())
  shapes/                  what a collection holds (Shapes.hpp; "Shapes" above)
    Collections.*          the walk, the instances of one template, the `shape` key
    Infer.cpp              the kind and the types; Roles.cpp the roles; Groups.cpp groups; Records.cpp identity and
                           records; Shapes.cpp the registry; ShapeInference.hpp what they share
  lenses/                  a person's own view of a collection ("Lenses" above)
    LensLayer.*            the choices, the fit, lensSet; LensItems.cpp lensItems; LensNodes.* the node in place;
                           LensWalk.hpp what reading and placing share; RuntimeLenses.cpp the Runtime API
  forms/                   other roots of the same screen ("Forms" above)
    FormSection.*          the section's rules; FormLayer.* the choice, the pin and the switch; FormSteps.cpp the
                           form step; RuntimeForms.cpp the Runtime API
  portals/                 a part built live in another window ("Portal roots" above)
    Portals.cpp            openPortal, closePortal, portals and portalError; PortalRoots.* building and
                           following; PortalParts.cpp portalPartAt; PortalSteps.cpp the portal step
  commands/                main's commands as tools for peers (core/Commands.hpp)
    CommandCatalog.*       the actions that describe themselves: list, find, reach, checkArguments
    CommandArguments.*     a run's typed arguments, checked, defaults filled in
    CommandReach.*         what a command can reach: control steps, service uses, record writes
    CommandRuns.*          running a command as its runner (programs/StepAuthority.hpp), rolling a refused run back,
                           and undoing a run (RunUndo.*, what the newest runs changed). What a run changed is the
                           state before and after it returns, so what it schedules for later isn't in it; the copy
                           of the state it diffs costs time in proportion to the state
    RuntimeCommands.cpp    Runtime's commands: setRunControl, commandList, runCommandAs, undoCommandRun...
  calls/                   calls outside the document
    AsyncCalls.*           slow native calls on a worker pool: loading, progress, partial results, timeouts, cancel
    ServiceCalls.*         invoke, subscribe and respond: calls to the services, their results and events in the state
  checker/                 the static checker
    Checker.hpp / .cpp     its passes, findings and hints ("did you mean ...")
    CheckerImpl.hpp        its private parts; CheckerShapes.hpp what it knows about values, and its limits
    CheckerNodes.cpp       its walk of nodes: components, styles, repeat, variables, references
    CheckerValues.cpp      its reading of values: expressions, operators, paths
    StateTypes.*           typed state: the stateTypes subset of JSON Schema, matching values, describing types
    CheckerTypes.cpp       the typed-state checks
  rules/                   the format as rules for version control
    Rules.cpp              validation, findNode, permissions, checkChange (capability sections, controls added)
    RulesControl.*         the control scan: control steps, and the actions and components that may run them
    BehaviourLines.cpp     behaviourLines: the actions, handlers, steps and bindings a change adds, removes or changes
    RulesNodes.cpp         Rules for revisions' nodes and paths: ids for the nodes they add, hints for paths
    NodeIds.cpp            where nodes are, their ids, duplicates, and readable ids for nodes without one
    Limits.*               how large a revision, a document and a state may get, and how a value's size is measured
    Migrate.cpp            version 1 documents migrated to version 2 (Migrate.hpp)
    ServiceRules.*         what revisions may do with services: declared ones only, and reviewed when they write or run
  adapters/                other formats converted to screens (Adapters.hpp): A2UI 0.8 (A2ui.*, A2uiComponents.cpp)
                           and Adaptive Cards 1.6 (AdaptiveCards.*, AdaptiveCardActions.cpp); Layout.* what they share;
                           AdapterMapping.* how a feature from another app gets what it needs from its host
  features/                features (RFC 0004)
    Features.cpp           features (RFC 0004): trusted publishers, catalogues, the install and upgrade revisions
    FeatureManifest.*      a feature's manifest: releases and ranges, its shape, features, exports and imports
    FeatureCatalog.*       catalogue v0: a signed index and its releases' manifests, with every check
    FeatureSignatures.*    Ed25519 signatures over canonical JSON (RFC 8785), base64url, SHA-512 digests
  composition/             the enabled features merged into what the runtime builds
    Composition.*          the enabled features merged into the screen the runtime builds, with RFC 0004's checks;
                           CompositionProof.* the proof that a feature from another app fits a host
    ComposedVersions.*     the document's version control as the runtime sees it, with the enabled features merged in
    ContributionPoints.*   the "points" section: where another app's views may go, and the contracts of exports
    Contributions.*        commands, keybindings and menus: what is one, enablement, the context, the commands,
                           keybindings and menus variables (built when read, DocumentContext::addVariable), and
                           the window's native menu bar (window.menuBar, shown after each update when it changed)
                           (Reconciler.cpp shows window.focusRing the same way; role, label and description are
                           properties, in Properties.cpp)
  connections/             the "connections" section and sign-in
    ConnectionSpec.*       the "connections" section, read and checked: connections, operations, messages
    Connections.*          request and subscribe on connections: requests built from declarations, WebSockets, previews
    ConnectionAuth.*       a connection's "auth": its provider, and the bearer header the host adds
    AuthSteps.cpp          the signIn and signOut steps
  sections/                top-level sections
    SectionRegistry.hpp    sections; Sections.cpp, CapabilitySections.cpp register them
    DesignTokens.*         the "tokens" section: aliases, per-theme values, colour and number tables
  components/              the components and tokens a document uses without defining them
    Library.*              the installed ComponentLibrary's (core; modules/ui/themes in a stock program), for the
                           builder, the checker, the design tokens, the reference and the control scan
  properties/              node properties
    Properties.*           a node's values on its panel; CommonProperties.cpp those every panel has and the core
                           types'; PropertyValues.* reads lengths, anchors, radii;
                           AccessibilityProperties.cpp isOpen, selected and live; TextFieldProperties.cpp secret,
                           maxLength and accept; TransformProperties.cpp rotate, scale, skew, translate, transformOrigin
    LayoutProperties.*     the flex and grid keys: those every node has (maxWidth, aspectRatio, shrink, basis,
                           alignSelf, justifySelf, cell, applied from layoutProperty()), the property sets of rows,
                           columns, stacks and grids (justify, alignItems, the gaps, rows, justifyItems), grid tracks
  reference/               what the format offers, from the registries
    Catalog.*              the catalog, from the registries
    Reference*.*           the JSON Schema and SCREEN_FORMAT.md's tables, from the registries and each key's entry
                           (ReferenceNodes.cpp, ReferenceNodeTypes.cpp, ReferenceNodeEvents.cpp, ReferenceSections.cpp,
                           ReferenceTables.cpp); `affrescoui schema` writes them
  types/, controls/,       node types: types/ the registry and the core types, controls/ calendar, carousel, codeInput,
  creative/                slider and toggle, creative/ canvas, colorPicker, curves, gradient, graph, path, timeline
    TypeRegistry.*         node types; Types.cpp registers them, each in its <Name>Type.cpp: editor, toggle, slider,
                           image, split, tabs, list (list and tree), path ("path": d, viewBox, fill and stroke, the
                           data parsed only when it changes), calendar, carousel, codeInput, diff, surface (a GPU
                           surface the host registered), and the creative controls colorPicker, gradient and curves
                           (CreativeValues.* reads and writes their values); canvas (its items within limits, levels
                           of detail, and its view bound both ways); graph (nodes, ports and links read within
                           limits, the edits as events for its handlers); timeline (tracks, keyframes, clips and
                           markers read within limits, scrubs and edits as events for its handlers); IconProperty.cpp
                           the labels' "icon", and RunsProperty.cpp their "runs", "selectable" and "selectionColor"
                           (within limits: 256 runs, 64 Ki characters)
    SyntaxHighlighter.cpp  a text editor's text kept parsed by the syntax engine, coloured a block of lines at a time
CMakeLists.txt             the affrescoui_format target and its sources
```

## Recipes

**Add a widget type.** A new file that registers it, like `ToggleType.cpp`: a `PropertySet` with its properties
(`PropertySpec`), an apply function that sets each from the values it is given (defaults for the missing ones), and,
if it has a value, its `ValueHooks`; then `registry.add({name, about, factory, set, false})`, called from
`registerBuiltInTypes` in `Types.cpp`. The catalog, the schema and `SCREEN_FORMAT.md`'s tables list it from the
registry: give its properties their entries in `ReferenceNodes.cpp` and a table (see below), run `affrescoui schema
-o schema/affrescoui-screen.schema.json --doc SCREEN_FORMAT.md`, and add a scenario that shows it.

**Add a property to every node.**
1. give it a `Slot` (`CompiledNode.hpp`, and its name in `namedSlots` in `CompiledNode.cpp`), and apply it in
   `CommonProperties.cpp` (`commonProperty`, or a group such as `shapeProperty`), with a reset in `reset`; a layout key
   goes in `LayoutProperties.cpp` instead (`layoutItemProperty`, reset in `resetLayoutItem`, listed in
   `layoutItemProperties`);
2. list it in the panel's set in `Types.cpp` (the catalog reads it), with `transition` if it can animate;
3. give it an entry in `ReferenceNodes.cpp` (its schema and its row in SCREEN_FORMAT.md's tables), then regenerate
   both with `affrescoui schema -o schema/affrescoui-screen.schema.json --doc SCREEN_FORMAT.md` (ctest
   `cli-reference` fails while they are out of date, and the `reference` unit tests while a key has no entry);
4. if states (`hover`, `pressed`, ...) or `transition` may set it, say so in its entry;
5. add a rendering-check scenario (`tests/render/scenarios/<area>.json`) that shows it.

**Add a step.** Add it to a group (a `*Steps.cpp` file: its `StepType` and the code in the group's runner), or a
new group in a new file registered from `registerBuiltInSteps` (the order there is the order groups are tried). The
catalog lists it from the registry. Add the key to the checker's `stepNames` (`CheckerNodes.cpp`), give it and the
keys it reads entries in `ReferenceSections.cpp`, and regenerate the schema and `SCREEN_FORMAT.md`'s tables with
`affrescoui schema` (as above). If the step reaches outside the document (a program, a file, the network, history), it is a
control step: mark it `control`, add it to `controlSteps` in `RulesControl.cpp` so a revision can't add it, and test that
refusal in `tests/unit/rules.cpp`. Every step is also a function of a document's program, and one not named in `freeSteps`
(`Programs.cpp`) needs the person's or the file's authority there: add it only if any author may run it. A step a
capability already gates, whose revision rules judge it by what it uses (`invoke`, `request`, `subscribe`, `image` short
of a dialog), is judged so in a program too when the code names it written out (`judgedByUse`, `collectProgramUses`).

**Add a document section.** A `SectionType` with its validator, added in `registerBuiltInSections` (`Sections.cpp`);
a section that grants a capability goes in `CapabilitySections.cpp` with `capability = true`, which `checkChange`
then guards.

**Add a node type for one application.** Don't add it here: register it from the application with
`Screen::registerType` (or `Runtime::registerType`), as `tests/unit/registries.cpp` does.
