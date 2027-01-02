# Rendering check

Plays scripted scenarios on the example screens and compares every picture they expect, pixel for pixel, with the
golden images in `golden/`. If a change to the library alters what any screen draws, this catches it.

The golden images are not in git: the first run records them from the code you have. Record them before you change
anything (a clean checkout, then `check.py`), and the runs after compare against that.

```sh
cmake --build build                          # also builds affrescoui_render_runner
python3 tests/render/check.py                # or: ctest --test-dir build
python3 tests/render/check.py --only kanban  # one scenario
python3 tests/render/check.py --update       # rewrite the golden images (only for an intended change)
python3 tests/render/parity.py               # each example's lisp/ folder draws its first frame as its json/ folder does
```

A frame that differs is saved to `build/render-check/` next to a `.diff.png`, with the changed pixels in red.

Captures are drawn the way the window draws its frames: from each panel's retained geometry, only where something
changed since the last capture. Each picture is also drawn from scratch, and the scenario fails on any pixel that
differs ("stale pixels", with the frame drawn from scratch saved as `<picture>.scratch.png` in the output folder),
whatever the golden image says. The `damage` scenario (`scenarios/damage.json`) moves, overlaps, hides, pushes and
scrolls panels through such partial frames.

The scenarios are the format's own (SCREEN_FORMAT.md, "Scenarios"), played by the automation module
(`modules/ui/automation`): `affrescoui_render_runner` plays the files and prints a line per picture (`same`, `golden` when
it recorded one, `FAILED`), then `N frames, M failed`; `check.py` gives it the files, the golden images and the output
folder. Frames don't depend on the machine or on what ran before. The window is hidden and only gets the events the
steps send, and its clock moves only when a step waits. Pictures are drawn offscreen at the scenario's `scale` (1 by
default; `kanban-retina` uses 2, the Retina path): 1 to 4 in quarters, so 1.25, 1.5 and 1.75 are displays set to 125%,
150% and 175%, as most Windows, Linux and web users have. A picture is the window's size times the scale, rounded
(a 640 by 400 window is 800 by 500 at 1.25), and text is rasterised at the same scale. Screens load without a state
file, and channels find no host.

The templates' own scenarios (`examples/<folder>/*.scenarios.json`, the folders of `examples/templates.lisp`) check
behaviour, not pictures: ctest `scenarios` plays them headless with the same runner.

## Scenarios

The scenarios are in `scenarios/`, one file per area: `kanban.json`, `code-editor.json`, `forge.json`, and so on.
`check.py` passes every `.json` there in the order of the file names, so a new file needs no other edit, and parallel
changes that add scenarios to different areas don't touch the same file. A scenario's name must be unique across the
files, because it is the prefix of its pictures' names.

Each file names a `screens` folder, relative to the file, and lists its scenarios: a name, a `screen` in that folder,
an optional `scale` and `note`, and the steps. A picture is an expectation, named after the scenario:

```json
{
	"format": "affrescoui-scenarios",
	"version": 2,
	"screens": "../../../examples/flow/lisp",
	"scenarios": [
		{ "name": "kanban", "screen": "index.screen.lisp", "steps": [{ "expect": { "image": "first-frame" } }] }
	]
}
```

The steps (click, type, key, drag, scroll, wait, revision, action, resize, expect) are in SCREEN_FORMAT.md,
"Scenarios". Screens made only for the check, for what no template shows, are in `screens/` here (e.g. `unicode`:
scripts, fallback fonts, editing by code point; `scripts`: shaping, with Arabic, Devanagari, Chinese, Japanese,
Korean, colour emoji, ligatures and a caret inside a code ligature); their scenarios are in a file whose `screens`
is `"../screens"`. The fonts only these screens use are small subsets of open fonts, in `fonts/` (its README
says where each comes from).

**Text at display scales:** `text-scales.json` draws one text screen (`screens/text-scales.screen.json`: body text
and small sizes, bold and italic, code, icons, Arabic, Devanagari and accented Latin, light on dark and dark on light,
a turned and a scaled label, an input) at 1, 1.25, 1.5, 1.75 and 2 (`text-scale-100` to `text-scale-200`), and with a
caret and a selection at 1.25 (`text-scale-125-selected`). Text below a scale of 2 is where blur shows first, so these
frames are the before and after of any change to how glyphs are drawn. `tools/media/sharpness.py` measures them:
the mean of the strongest steps of luminance between neighbouring pixels across columns (stems) and across rows
(horizontals), higher being sharper; `--crop` picks a rectangle, and `--enlarge 8 --out out/crops.png` writes the
crops enlarged side by side, with no smoothing, to look at:

```sh
python3 tools/media/sharpness.py tests/render/golden/text-scale-100-first-frame.png \
    tests/render/golden/text-scale-125-first-frame.png tests/render/golden/text-scale-150-first-frame.png
python3 tools/media/sharpness.py tests/render/golden/text-scale-125-first-frame.png --crop 20,12,385,30 \
    --enlarge 8 --out out/body-125.png
```

**Where a new scenario goes:** in the file of the area it shows (a template's file for a template, `shapes.json` for
shapes), or in a new `<area>.json` for a new area. Open the pictures its first run records and check that they show
what you expect. A `wait` moves the clock, so what it animates is at its end when the picture is drawn.

## Lisp parity

`parity.py` (`ctest -R lisp_parity`) draws the entry screen of each example's `json/` and `lisp/` folders offscreen with
`affrescoui render`, at the same size and with the same default settings, and compares the two pictures byte for byte: an app
written as a program (SCREEN_FORMAT.md, "Writing an app as a program") must look exactly as its JSON version does. An example in one
notation only (Calamaio) is skipped. `--only NAME` checks one; `--report` lists them all and fails only on one that can't be drawn.

The host's own windows (`examples/shared/host`) are programs too: `lisp/<name>.json` plays the scenario of
`scenarios/<name>.json` on the window's `.screen.lisp`, under the same scenario name, so its pictures are compared with the
same golden images (`ctest -R scenarios/host/lisp`).
