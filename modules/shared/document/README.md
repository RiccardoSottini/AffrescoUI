# document: a built document, with no window

`document` is what a screen document (`SCREEN_FORMAT.md`) is apart from being drawn. `Rules` tells version control what a
valid document is, who may change what and which changes are forbidden for everyone; the checker finds what a document
refers to but doesn't define; expressions (`{{...}}`) and their functions are parsed, lowered and evaluated; sections,
features, packages and apps' manifests are read and judged. `DocumentRuntime` runs one: its state and records, computed
values, commands and steps, Lisp program, timers, services and connections. A program that only holds or runs documents (a
server, a tool) links this module and runs with no renderer, no window library and no font engine.

Target: `affrescoui::document` (uses `core`, `data`, `lisp`, `notation`, `remote` and nlohmann/json). An application that shows
screens links `affrescoui::format`, which is this module and [`view`](../../ui/view/README.md). The namespace is
`affresco::format` in both, and `affresco/format/*.hpp` still gives each header below.

## Public headers (`include/affresco/document/`)

| Header | Offers |
|---|---|
| `DocumentRuntime.hpp` | `DocumentRuntime`, a document that runs, over a `VersionControl` and the `Loop` given to `start()` (`affresco/core/Loop.hpp`: a window is one, and `TaskLoop` one a program without a window turns): native actions and calls, `runAction`, `commandList` and `runCommandAs`, `dataValue` and `setDataStore`, `setServices`, `setNetwork`, `onError` and the other signals. `format::Runtime` (in `view`) derives from it and adds the interface |
| `Rules.hpp` | `Rules`, the format's `DocumentRules`: `validate`, `findNode` (`#id`), `permissions`, `checkChange`, `nameNodes` (ids for the nodes a revision adds), `pathHint` (hints for paths that find nothing), `reviewLines` (the service steps a change adds, which always need a reviewer) and `behaviourLines` (what a change does to behaviour, for review policies and evidence); `findings` (the checker's findings as text); `addNativeAction` |
| `NodeIds.hpp` | Node ids: `nodeTrees`, `forEachNode`, `findNodeWithId`, `nodeIds`, `duplicateIds`, `isNodePlace`, `placeOf`, and `NodeNamer`, which gives readable ids (`label-blocked`) to nodes that have none |
| `Shapes.hpp` | What a collection holds (SCREEN_FORMAT.md, "Shapes"): `Shape` (kind, fields, roles, group, identity, record, address), `ShapeField`, `ShapeGroup`, `Collection` (a shape, its items now, its panel), `LensChoice`; `shapeRoles`, `isShapeRole`, `shapeProblem` (the `shape` key's checks); `Shapes`, the role registry (`registerRole`, `roleNames`, `matcherOf`) |
| `Devices.hpp` | Which state places every device an app is open on shares (SCREEN_FORMAT.md, the `devices` section): `sharedPlaces`, and `devicePlacesProblem`, which the rules use |
| `Usage.hpp` | `Usage` (`Runtime::usage`): usage summaries, off by default: `setEnabled` with the person's `giveConsent`, `ran`, `visited`, `summary`, `clear`; only ids, counts and times, bounded |
| `Locale.hpp` | `systemLocale()`: the locale the computer's user chose, for `Runtime::setLocale` |
| `Features.hpp` | `Features` (RFC 0004): the publishers the host trusts (`trustPublisher`), its signed catalogues (`addCatalog`), what they offer (`catalog`), and the revisions that install and upgrade a feature (`installRevision`, `upgradeRevision`) |
| `Adapters.hpp` | Other formats (SCREEN_FORMAT.md): `detect`, `fromA2ui` (A2UI 0.8), `fromAdaptiveCard` (Adaptive Cards 1.6) and `convertForeign`, pure functions that give a screen document, its warnings and A2UI's later updates as revisions (`src/adapters/`) |
| `App.hpp`, `Package.hpp`, `PackageFiles.hpp`, `PackageInstall.hpp` | Apps' manifests (`app.lisp`) and the capabilities a screen uses; a shared version of an app in one file: its format, writing and installing one |
| `Evaluate.hpp` | `evaluateExpression`: a value of the format evaluated with some variables and nothing else |
| `Literals.hpp`, `Migrate.hpp` | The texts a document writes, for translations; a version 1 document brought to version 2 |

## What the interface gives (`src/InterfaceParts.hpp`)

Some words of the format need more than the document to do their work: a step that opens a window or picks a file, a
function that evaluates a tone curve or a mesh, a probe of a picture or a sound an agent attached. This module knows the
words, so its rules and its checker judge a document the same everywhere; `view` gives the work (`provideInterface()`),
once, before `main()` in a program that includes one of its headers. In a program that holds none of it, each is refused by
name, never skipped.

## The runtime and the interface (`src/runtime/Engine.hpp`)

`Engine` holds the parts of a running document: its values, program, steps, commands, data, calls, connections, watches and
timers. What only an interface knows, it asks through virtual functions that answer for a program with none: whether the
person is pressing (no), the size of the window (none), a question to the person (never answered with yes), what a step comes
from (`Sender`, with no panel). `view` derives `ViewEngine` from it and answers with its window, panels, fonts and events. Code
here never asks for the derived one.

## Folders

| Folder | Holds |
|---|---|
| `src/expression/` | the expression language: parser, lowering to typed nodes, the machine, its values, and expressions evaluated on their own |
| `src/functions/` | the expression functions, by family; those that need the interface name its work (InterfaceParts.hpp) |
| `src/locale/` | locale data (CLDR subset), number, date and plural formatting, and the strings tables |
| `src/rules/` | limits, node ids, behaviour lines, service rules and migrations |
| `src/checker/` | shapes, state types, and the node, value and type checks |
| `src/adapters/` | other UI formats (A2UI, Adaptive Cards) read into screens, and a feature's needs bound to an app |
| `src/app/` | apps' manifests (app.lisp) and the capabilities a screen uses |
| `src/assistant/` | what the person sends the app's agents ("ask"), their replies, and the records of drawings they carry |
| `src/audio/` | the "audio" section and the operations of its step |
| `src/calls/` | asynchronous and service calls |
| `src/commands/` | the app's commands as tools for peers: their catalogue, arguments, reach and runs, and undoing a run |
| `src/components/` | the lookup of the components and tokens a document uses without defining them, in the installed ComponentLibrary (core) |
| `src/composition/` | features merged into a screen and proven, contribution points and what they give a running app, versions, and the words of commands |
| `src/connections/` | connections (RFC 0003): their specs, signing in, and their life ([README](src/connections/README.md)) |
| `src/data/` | the data layer: models, queries, impact and review lines, the store that follows the "models", and the write steps |
| `src/events/` | shortcuts as documents write them, and their labels |
| `src/features/` | features (RFC 0004): manifests, catalogues, signatures, trusted publishers, those that hold Lisp, upgrades |
| `src/filter/` | what a collection's "filter" narrows its items to (ItemFilter.hpp) |
| `src/forms/` | the "forms" section (FormSection.hpp) and the `tile` form, written or derived (TileForm.hpp) |
| `src/languages/` | code languages declared in a document's "languages" section, and their tokenizer |
| `src/lenses/` | the nodes a lens shows a collection with |
| `src/morph/` | the morph key, the label Morph matches parts by across a change |
| `src/nodes/` | compiled nodes, bindings, node keys and the limits of a build |
| `src/packages/` | a shared version of an app in one file (Package.hpp): its format, writing one, and installing one |
| `src/programs/` | a document's live Lisp program: calling its functions, the checks by author (RFC 0005), and typed text |
| `src/runtime/` | the runtime: its engine, the values of a document, settings, the scheduler, other devices, and usage |
| `src/sculpt/` | the edits a person's Sculpt and Style gestures make, in a JSON document or a program |
| `src/sections/` | the section registry, the sections, the capability sections and the design tokens |
| `src/servers/` | a client of a server (RFC 0009): one live connection for the queries with `from: "x/query"`, the commands requested and the topics heard, all checked against its contract ([README](src/servers/README.md)) |
| `src/shapes/` | what a collection holds (Shapes.hpp): the roles registry, the check of the node key "shape", fields, groups, and the data record behind an item |
| `src/speech/` | where the words the person says are written |
| `src/steps/` | running steps: the registry, where each group of steps says what its steps are and runs them, and the words of the steps the interface runs (`InterfaceSteps.cpp`) |
| `src/styling/` | the rules of "backdrop", "elevation" and "drag" (StylingRules.hpp) |
| `src/updates/` | the places values read, who reads them, watches, and the records the models give |
| `src/windows/` | the "windows" section |

## Rules

- Nothing here includes or links `render`, `view` or another module of `modules/ui`. `tests/document` links this module
  alone, and its CMake file fails the configuration when a library it reaches draws, opens a window or shapes text.
- A word of a step, a function or an image operation that the interface does is added here as data, and its work there.
