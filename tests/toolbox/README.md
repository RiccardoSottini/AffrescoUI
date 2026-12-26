# The Toolbox sweep

Automation that chooses every tool of the Toolbox (Mod+T, then Mod+letter) in every example app, in both notations,
points it at the app's parts and checks what each gesture did. It checks behaviour, never pixels.

```sh
cmake --build build --target affrescoui_cli affrescoui_toolbox_runner
python3 tests/toolbox/sweep.py --all                  # every app in examples/
python3 tests/toolbox/sweep.py --smoke                # two apps, every tool, fewer parts (ctest: toolbox_sweep)
python3 tests/toolbox/sweep.py --app flow --tool sculpt
```

It writes `out/toolbox-sweep/report.md` (an app by tool matrix, then every failed check) and `report.json` (every
scenario with its outcome and checks). The scenario files it played are in `scenarios/`, and the runner's line for
each scenario (what the window showed over time, the revisions, the log) is in `lines/`. To replay one by hand, run
`build/affrescoui_toolbox_runner --out one.jsonl out/toolbox-sweep/scenarios/<app>-<notation>-sweep.json`.

## How it works

- `sweep.py` finds the apps: every folder in `examples/` with a `json/` or `lisp/` folder, starting from the screen
  `app.json` names (else `index.screen.*`). It reads the built tree (`affrescoui run --print`) and the collections
  (`affrescoui shapes --json`), and chooses the parts to point at: every collection, every repeat's first row, and
  one node with an id per type and depth. A first pass points at each one and keeps those the window shows.
- Each tool module writes its scenarios (SCREEN_FORMAT.md, "Scenarios"). `runner.cpp` plays them headless, with the
  host's Toolbox and tools on each window, and writes one line per scenario: what the window showed each time it
  changed (the tool on, the strip and what it offers, a pick, a choice and its options, a drawing, the sculpting
  note, the state keys that changed), the revisions that landed, the warnings and errors logged, and whether
  reverting the revisions gives back the document as loaded.
- The module judges each line. A check marked "must" is an invariant (the person's name on every revision, at
  most one revision per gesture, undo restores the document, Escape leaves every tool, no hang or crash, a tool the
  strip doesn't offer turns nothing on): one failing fails the sweep. Every other check is a finding: reported, never
  asserted.

## Adding a tool's checks

Add `tools/<tool>.py` with `NAME` (as the strip shows it), `offered(app)`, `scenarios(app)` and
`judge(app, meta, run, expected)` (`common.py` says what each one gets and returns), put the tool's key in
`common.KEYS`, and list the module in `tools/__init__.py`. `common.choose_tool()` and `common.leave()` choose the tool
and leave it; `common.standard_checks()` adds the invariants every tool holds.

Not checked: text drawn outside its box, and the portal Sculpt's Cut out opens (the runner has the window, not the
application a portal needs, so Sculpt notes that it can't cut out there).
