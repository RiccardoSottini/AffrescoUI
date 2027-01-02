# Examples

One folder per application, holding the same app twice: `json/` and `lisp/`, each with its `app.json`, screens and
scenarios; `assets/`, the pictures and sounds both read, if it has any; and a short README. What more than one of them uses is in `shared/`. None of this is part of the library; each uses only its public API.

```
examples/
├── templates.lisp      the shipped templates: each one's name and folder (read by the tests, the tools, the web
│                       build and the release archive)
├── shared/             addons/, components/, fonts/, host/ (the host's own screens), languages/
│
├── launcher/           template "launcher": the apps, your own, creating one (what the host opens without a file)
├── player/             the first screen on a phone or a tablet: the apps, joining a running one (apps/ui/player)
├── flow/               template "kanban": a Kanban board
├── haven/              template "smart-home": a smart-home dashboard
├── tempo/              template "music-player": a music player
├── streak/             template "habit-tracker": a habit tracker
├── sign-in/            template "sign-in": sign in, create an account, signed in
├── code-editor/        template "code-editor": Quaderno, a code editor
├── calamaio/           template "calamaio": Calamaio, a text editor configured by its document
│
├── arcadia/            a game launcher built only from the public docs and tools, its end-to-end test
├── forge/              a demo IDE run by the host: its features, a signed catalogue, its scenarios
├── tempera/            an image editor on modules/ui/imaging, run by the host
├── sinopia/            slides and vector documents, run by the host
├── modello/            a 3D modeller and scene editor on modules/ui/scene3d, run by the host
└── orrery/             a planetarium, run by the host
```

The stock host is in `apps/ui/launcher` and the document server in `apps/server`; a screen inside a program's own OpenGL
scene is `modules/ui/capi/example`.

**JSON or Lisp.** Every example ships in both notations, but Calamaio, which is Lisp only. Both folders are written by
hand for every app: `json/` as the JSON app, and `lisp/` as a program (RFC 0005) that does the same with its logic in
functions, written in the dialect's style ([modules/shared/lisp/reference/style.md](../modules/shared/lisp/reference/style.md)); the
same scenarios check each, and the Launcher opens Calamaio whichever notation is chosen. A change to an app is made in
both. The generator, `python3 tools/notation/lisp_examples.py`, writes only the language tables the apps share,
`shared/languages/`, from their JSON (the test `cli_lisp_examples` fails if you forget it). To check a change to an
app's `lisp/`: `python3 tools/notation/lisp_tree.py --save DIR` before it and `--compare DIR` after (the tree it builds
is the same, but for bindings' and definitions' text), `python3 tools/notation/lisp_idioms.py --check` (no old spelling;
a place kept is marked `; style: keep, <reason>` and counted in `tools/notation/idioms/<app>.json`),
`ctest -R "lisp_parity|scenarios"`, and `python3 tests/render/check.py`. In `lisp/`, every document an app loads is a `.lisp`
file: its screens, what they include, its themes, models and seed data. Its
scenarios are `<name>.scenario.lisp`, with today's `.scenarios.json` beside them. Forge's signed catalogue stays JSON:
its index pins its files' bytes. There is one copy of the assets, in `<app>/assets/`, named `../assets/...`
in both notations. `shared/` keeps a `.lisp` file beside each JSON one it serves. Both versions load as the same
document (`tests/unit/lisp_examples.cpp`), and each keeps its own data, permissions and history. The Launcher's
**Settings → Example apps** chooses which one opens; `./build/affrescoui_launcher examples/flow/lisp` opens one directly.

**Commands as tools.** Flow, Streak and Tempo give an agent typed commands, so it can use the app as well as change
it: move a card, assign it or set its priority; mark a habit done on a day; play, queue, like or pause a song. The MCP
server lists them (`list_commands`) and runs them (`run_command`, `undo_run`) under each app's `permissions.run`: what
only reads or changes the app's own data runs at once, adding or renaming asks, and a run never changes the screen
document. Each app's scenarios and policy cases check them, in both notations, and the `use-` tasks of the agent
benchmark (`benchmarks/agents/`) measure how well an agent uses them.

A template is a screen document with no C++ of its own: any of them runs in the host.

```sh
./build/affrescoui_launcher examples/haven/lisp/index.screen.lisp
./build/affrescoui test examples/haven/lisp
```

A screen's relative paths (its `include`s, fonts, images) are read from its own folder, so the templates name their
fonts `../shared/fonts/...`. A new template gets a folder and a line in `templates.lisp`, which the scenarios test,
the tools, the web build and the release archive read (CI's scenarios step names the folders too).

The programs find this folder through `apps/ui/shared/Assets.hpp`: in a build, `examples/` in the source tree; in a release
(`tools/release`), `assets/` next to the program, which has the template folders and `shared/` laid out the same way,
without the scripts.

## Gallery

Every application, its first frame and one scene, drawn offscreen by `python3 tools/media/capture.py` from the list in
[`tools/media/gallery.json`](../tools/media/gallery.json) (CI opens and draws each one: `tests/smoke/first_frames.py`).
Run each from the repository's root after building. Every application includes the assistant add-on
([`shared/addons/assistant`](shared/addons/assistant/README.md)): the round button in its bottom right corner opens a
chat with the connected agents.

| Application | Pictures | Run | What it shows |
|---|---|---|---|
| [Launcher](launcher/README.md), the apps' home | <img src="../.github/media/launcher.png" width="200" alt="launcher"> <img src="../.github/media/launcher-scene.png" width="200" alt="launcher, my apps"> | `./build/affrescoui_launcher` | the examples as cards with search and categories, your apps (open, duplicate, delete), creating one blank or from an example with a first request for its assistant; `fs` services on granted folders and the host's app-programs grant, no C++ |
| [Flow](flow/README.md), a Kanban board | <img src="../.github/media/kanban.png" width="200" alt="kanban"> <img src="../.github/media/kanban-scene.png" width="200" alt="kanban, a scene"> | `./build/affrescoui_launcher examples/flow/lisp/index.screen.lisp` | `include`d parts, drag and drop with a keyboard alternative, a virtualised table, the timeline, the command palette, settings, three languages |
| [Haven](haven/README.md), a smart-home dashboard | <img src="../.github/media/smart-home.png" width="200" alt="smart-home"> <img src="../.github/media/smart-home-scene.png" width="200" alt="smart-home, a scene"> | `./build/affrescoui_launcher examples/haven/lisp/index.screen.lisp` | a canvas floor plan, the graph node editor, the timeline, charts, the colour picker, an `every` timer simulating the devices |
| [Tempo](tempo/README.md), a music player | <img src="../.github/media/music-player.png" width="200" alt="music-player"> <img src="../.github/media/music-player-scene.png" width="200" alt="music-player, a scene"> | `./build/affrescoui_launcher examples/tempo/lisp/index.screen.lisp` | a 3,000-song virtualised table, grids, a GPU surface visualiser, the `curves` equaliser, a mini player |
| [Streak](streak/README.md), a habit tracker | <img src="../.github/media/habit-tracker.png" width="200" alt="habit-tracker"> <img src="../.github/media/habit-tracker-scene.png" width="200" alt="habit-tracker, a scene"> | `./build/affrescoui_launcher examples/streak/lisp/index.screen.lisp` | `persist`, schedules and goals, a year heatmap and charts, reminders as toasts, a document-server connection |
| [Sign in](sign-in/README.md) | <img src="../.github/media/sign-in.png" width="200" alt="sign-in"> <img src="../.github/media/sign-in-scene.png" width="200" alt="sign-in, a scene"> | `./build/affrescoui_launcher examples/sign-in/json/index.screen.json` | `secret` fields, `codeInput`, `check` rules, `screens` and `navigate`, a made-up OAuth provider, ICU plurals |
| [Quaderno](code-editor/README.md), a code editor | <img src="../.github/media/code-editor.png" width="200" alt="code-editor"> <img src="../.github/media/code-editor-scene.png" width="200" alt="code-editor, a scene"> | `./build/affrescoui_launcher examples/code-editor/lisp/index.screen.lisp` | a menu bar, an explorer tree, editor tabs with the host's `code` type, quick open, problems, a terminal |
| [Calamaio](calamaio/README.md), a text editor | <img src="../.github/media/calamaio.png" width="200" alt="calamaio"> <img src="../.github/media/calamaio-scene.png" width="200" alt="calamaio, a scene"> | `./build/affrescoui_launcher examples/calamaio/lisp/index.screen.lisp` | an editor whose commands, keys, modes and hooks are Lisp definitions the person changes while it runs; Lisp only |
| [Arcadia](arcadia/README.md), a game launcher | <img src="../.github/media/arcadia.png" width="200" alt="arcadia"> <img src="../.github/media/arcadia-scene.png" width="200" alt="arcadia, a scene"> | `./build/affrescoui_launcher examples/arcadia/lisp/index.screen.lisp` | a `carousel`, `quickPick` with two providers, key chords, declared settings; built only from the public docs |
| [Forge](forge/README.md), a demo IDE | <img src="../.github/media/forge.png" width="200" alt="forge"> <img src="../.github/media/forge-scene.png" width="200" alt="forge, a scene"> | `./build/affrescoui_launcher examples/forge/json/app.json [--folder DIR]` | no C++: files, search, source control, a terminal, language servers and a debugger on the library's services, a workbench of panels |
| [Tempera](tempera/README.md), an image editor | <img src="../.github/media/tempera.png" width="200" alt="tempera"> <img src="../.github/media/tempera-scene.png" width="200" alt="tempera, a scene"> | `./build/affrescoui_launcher examples/tempera/lisp/index.screen.lisp` | a `surface` canvas the host composites, layers, masks and filters with a live preview, agents limited to proposals |
| [Sinopia](sinopia/README.md), a presentation editor | <img src="../.github/media/sinopia.png" width="200" alt="sinopia"> <img src="../.github/media/sinopia-scene.png" width="200" alt="sinopia, the sample deck"> | `./build/affrescoui_launcher examples/sinopia/lisp/index.screen.lisp` | a ribbon of tabs and galleries, slide thumbnails in sections, a `canvas` editor, speaker notes, a slide show with a presenter view and an audience window, saving, opening and PDF export |
| [Modello](modello/README.md), a 3D modeller | <img src="../.github/media/modello.png" width="200" alt="modello"> <img src="../.github/media/modello-scene.png" width="200" alt="modello, the assistant open"> | `./build/affrescoui_launcher examples/modello/lisp/index.screen.lisp` | a PBR viewport (`scene3d`), gizmos, glTF import and export, every scene edit a revision |
| [Orrery](orrery/README.md), a planetarium | <img src="../.github/media/orrery.png" width="200" alt="orrery"> <img src="../.github/media/orrery-scene.png" width="200" alt="orrery, a scene"> | `./build/affrescoui_launcher examples/orrery/lisp/index.screen.lisp` | a `scene` node bound to computed values, a sky chart on a `canvas`, a `graph`, a `timeline`, Sinopia's slide sorter installed through an adapter; built only from the public docs |

[Osteria](osteria/README.md), a small restaurant, is a server and its clients: a guest's phone and the kitchen's board on
the same records, each following the other. It needs its server running, so it isn't in the gallery: its page says how
to try it.

The technical demos:

- [host](../apps/ui/launcher/README.md): `affrescoui_launcher`, the stock host that runs any screen, with its sockets for the person's client and agents.
- [server](../apps/server/README.md): `affrescoui_server`, the document server: history on disk, tokens, live sharing.
- [embed](../modules/ui/capi/example/README.md): `affrescoui_embed`, a screen inside a host's own OpenGL scene, through the C API.
- [surfaces](../tests/render/surfaces/README.md): `affrescoui_surfaces`, the host's own OpenGL in `surface` nodes.
- [shared](shared/README.md): what more than one example uses (add-ons, components, fonts, languages, the host's own windows).
