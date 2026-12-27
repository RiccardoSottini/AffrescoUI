# Modello: a 3D modeller in Lisp

Modello is a 3D modeller written only as screen documents and a program: no C++ of its own. The stock host runs it:

```
./build/affrescoui_launcher examples/modello/lisp/index.screen.lisp [--socket DIR]
```

**Its `lisp/` is a real Lisp program** (RFC 0005; SCREEN_FORMAT.md, "The Lisp language"): Undo and Redo, deleting, hiding and
showing objects, putting the selection on the 3D cursor and clearing a transform are functions and commands in
`lisp/modello.lisp`, where one function changes the selected nodes that a list of steps had to change one path at a time.
The tools that follow the pointer, the editors and what reaches outside (opening, saving, exporting) stay actions in the
parts. `json/` beside it is the same app written in JSON, also by hand: the Launcher's Settings choose which one opens, the same scenarios check both, and `tools/notation/lisp_examples.py` leaves both alone.

Its layout and keys follow the conventions of desktop 3D modellers, so a daily user of such a modeller finds what they expect where they
expect it: the top bar with its menus and its own five workspaces (Stage, Shape, Surface, Motion and Shot, each a preset
of the areas), the 3D viewport with its header, toolbar, navigation gizmo
and sidebar, the outliner, the properties editor, the timeline and the status bar. `PARITY.md` lists what is there and
what isn't yet.

The viewport is the library's `scene` node (Z up, a 3D cursor, a pivot, a gizmo and typed transforms); everything else
is the format's own nodes and the built-in kit. Every change, by a person or an agent, is a revision, so undo, history
and review cover the scene and the workspace alike.

| File | What it holds |
|---|---|
| `lisp/index.screen.lisp` | The window, fonts, colours (dark and light), the state and the areas |
| `lisp/state.lisp`, `lisp/scene.lisp` | What it keeps while it runs, and what it works out from its scene |
| `lisp/modello.lisp`, `lisp/transform.lisp`, `lisp/animation.lisp`, `lisp/collections.lisp`, `lisp/relations.lisp`, `lisp/materials.lisp`, `lisp/files.lisp`, `lisp/navigation.lisp` | The program: undo and redo, the edits of the selected objects, transforms, keyframes, collections, parenting, materials, files and the view |
| `lisp/keys.lisp`, `lisp/menus.lisp` | The keys and the menus |
| `lisp/viewport.lisp`, `lisp/sidebar.lisp` | The 3D viewport, its header, toolbar, navigation gizmo and sidebar |
| `lisp/bars.lisp`, `lisp/outliner.lisp`, `lisp/properties.lisp`, `lisp/timeline.lisp`, `lisp/dialogs.lisp`, `lisp/widgets.lisp` | The top bar, outliner, properties editor, timeline, status bar, dialogs and the widgets they share |
| `lisp/shader.lisp` | The shader editor's nodes and materials |
| `lisp/scenes.lisp` (`json/parts/scenes.json`) | Several scenes: the top bar's picker switches, adds and deletes them |
| `lisp/editmode.lisp` (`json/parts/editmode.json`) | Edit Mode on editable meshes (vertices, edges, faces; extrude, inset, loop cut, delete, proportional editing) and the modifier stack (mirror, array, subdivision) |
| `lisp/look.lisp` | The colours, dark and light |
| `lisp/compact.lisp` (`json/parts/compact.json`) | The compact form, for a phone or a window of 900 pixels or less: see below |
| `lisp/index.scenarios.json` | The scenarios, run headless (they stay JSON) |

## On a phone

The scene has the window, over a strip with the tools, Select More (a touch adds to the selection, as Shift does) and,
in Edit Mode, what a touch picks and what changes the mesh. The objects, the properties, the material's graph, the
timeline and what is displayed open in a panel in reach of a thumb, beside the scene when the phone is held sideways:
they are the areas of the wide form, drawn larger. The menus, and those that pop up under a long press, are sheets. One
finger over nothing turns the view, two pinch and pan it, and a tool's gizmo moves, turns or scales. The window narrows
to 360 pixels, and changing form keeps the scene, the selection, the mode, the tool and the tab.

What needs a keyboard or a mouse stays with them: `g`, `r` and `s` following the pointer with their typed amounts, the
pie menus, the box selection (Select More instead), and arranging the four areas and the workspaces' sizes.

## Keys

| Keys | What they do |
|---|---|
| `g`, `r`, `s`, then `x`/`y`/`z` (Shift: a plane), digits, Enter or Escape | Move, rotate, scale |
| `shift+a`, `x` or Delete, `shift+d`, `h`, `shift+h`, `alt+h` | Add, delete, duplicate, hide, reveal |
| `a`, `alt+a`, `mod+i` | Select all, none, the inverse |
| Numpad 1, 3, 7 (Ctrl: the opposite side), 5, 0, period; Home | Views, projection, camera, frame |
| Middle drag, Shift+middle drag, wheel; Shift+right click | Orbit, pan, zoom; place the 3D cursor |
| `mod+z`, `mod+shift+z`, `n`, `t`, `i`, Space | Undo, redo, sidebar, toolbar, keyframe, play |
| `mod+n`, `mod+o`, `mod+s` | A new scene, open one, save it (JSON, in a file you pick) |
| `ctrl+p`, `alt+p` | Parent the selection to the active object, clear the parent (each keeps its place, turned and scaled as it was) |
| Tab; then `1`, `2`, `3` | Edit Mode on the active mesh; pick vertices, edges or faces (a click selects, Shift adds) |
| In Edit Mode: `e`, `i`, `ctrl+r`, `ctrl+b`, `x`, `g`, `r`, `s`, `o` | Extrude, inset, loop cut, bevel, delete, move, turn, scale; proportional editing on or off |

## Samples

For glTF import, from the Khronos glTF Sample Assets, each with its licence and README in its folder, and listed in
`cmake/dependencies.json` (892 KiB in all):

| Sample | Licence |
|---|---|
| `AnimatedCube` | CC0 1.0, © 2017 UX3D |
| `BoxAnimated` | CC BY 4.0, © 2017 Cesium |
| `MetalRoughSpheresNoTextures` | CC0 1.0 |

## Tests

- `index.scenarios.json`: what the keys do, played headless (`./build/affrescoui test
  examples/modello/lisp/index.scenarios.json`, and in ctest's `scenarios`).
- `tests/render/scenarios/modello.json`: its frames in the rendering check.
- `tests/unit/scene3d*.cpp`: the scene module's maths, scene JSON, glTF loading and limits, picking, gizmos.
- `tests/perf/modello.cpp` (`affrescoui_perf_modello`, built with `AFFRESCOUI_BUILD_BENCHMARKS`): a 200,000-triangle
  scene orbited, within 16.7 ms a frame, and picking, within 8 ms; with `AFFRESCOUI_PERF_BUDGETS` set, a miss fails.
- `tests/fuzz/gltf.cpp`: the glTF loader, fuzzed.
