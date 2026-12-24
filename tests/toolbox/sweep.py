#!/usr/bin/env python3
"""The Toolbox sweep: every tool of the Toolbox, chosen in every example app in both notations, pointed at the app's
parts, with the invariants each gesture must hold. Standard library only.

    python3 tests/toolbox/sweep.py --all            # every app in examples/ (those with a json/ or lisp/ folder)
    python3 tests/toolbox/sweep.py --smoke          # two apps, both notations, every tool, fewer parts (ctest)
    python3 tests/toolbox/sweep.py --app flow --tool sculpt

It writes one scenario file per app and notation (SCREEN_FORMAT.md, "Scenarios") into the output folder, plays them
headless with build/affrescoui_toolbox_runner (tests/toolbox/runner.cpp: the host's Toolbox on each window), judges
each scenario with its tool's module (tools/), and writes report.md (an app by tool matrix) and report.json. It checks
behaviour, never pixels. Exits with 1 when an invariant marked "must" fails, or when the sweep couldn't run.
"""

import argparse
import json
import os
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

from common import MAX_TARGETS, App, Check, Run, Target, Verdict, choose_tool, leave  # noqa: E402
from tools import MODULES  # noqa: E402

ROOT = HERE.parent.parent
# The apps of the smoke mode: one with an assistant, a drawing assistant and forms, and one with forms and portals
SMOKE_APPS = ["flow", "haven"]
# The parts a tool points at in smoke mode
SMOKE_TARGETS = 6
# How long a scenario may go without the runner writing its line before it counts as a hang, in seconds
HANG_SECONDS = 30
# What a program's file is named after (Windows adds .exe)
EXECUTABLE_SUFFIX = ".exe" if os.name == "nt" else ""


def entry_screen(folder, notation):
    """An app's entry screen in one notation: the one its app.json names, else its only `*.screen.<notation>`.

    :param folder: the notation's folder (examples/<app>/json).
    :param notation: "json" or "lisp".
    :return: the path, or None.
    """
    manifest = folder / "app.json"
    if notation == "json" and manifest.exists():
        entry = json.loads(manifest.read_text(encoding="utf-8")).get("entry")
        if entry and (folder / entry).exists():
            return folder / entry
    screens = sorted(folder.glob(f"*.screen.{notation}"))
    index = folder / f"index.screen.{notation}"
    return index if index in screens else (screens[0] if screens else None)


def program(build, name):
    """The path of one of the build's programs, with the platform's suffix.

    :param build: the build folder.
    :param name: the program's name (affrescoui).
    """
    return build / f"{name}{EXECUTABLE_SUFFIX}"


def cli(build, *args):
    """Runs the affrescoui tool.

    :return: its output, or None if it failed.
    """
    done = subprocess.run([str(program(build, "affrescoui")), *args], capture_output=True, text=True,
                          encoding="utf-8", errors="replace", timeout=120)
    return done.stdout if done.returncode == 0 else None


def walk(node, pointer, depth, found, parent=None):
    """Every node of a tree with its JSON pointer, depth and parent, in document order.

    :param node: a node (a dict).
    :param pointer: its JSON pointer.
    :param found: receives (node, pointer, depth, parent).
    """
    if not isinstance(node, dict):
        return
    found.append((node, pointer, depth, parent))
    for index, child in enumerate(node.get("children") or []):
        walk(child, f"{pointer}/children/{index}", depth + 1, found, node)


def root_of(document):
    """The document's root node and its pointer."""
    for key in ("root", "layout", "body"):
        if isinstance(document.get(key), dict):
            return document[key], "/" + key
    return document, ""


def node_at(document, pointer):
    """The value at a JSON pointer, or None."""
    value = document
    for part in [p.replace("~1", "/").replace("~0", "~") for p in pointer.split("/")[1:]]:
        if isinstance(value, list) and part.isdigit() and int(part) < len(value):
            value = value[int(part)]
        elif isinstance(value, dict) and part in value:
            value = value[part]
        else:
            return None
    return value


def choose_targets(document, collections, most):
    """The parts to point at: every collection `affrescoui shapes` lists (its node, or the nearest with an id), every
    repeat's first row, then one node with an id per type and depth.

    :return: (targets, how many were left out).
    """
    root, base = root_of(document)
    nodes = []
    walk(root, base, 0, nodes)
    by_pointer = {pointer: (node, depth, parent) for node, pointer, depth, parent in nodes}
    addresses = [c.get("address", "") for c in collections if c.get("address")]

    def inside(pointer):
        return next((a for a in addresses if pointer == a or pointer.startswith(a + "/")), "")

    def target(node, pointer, depth, parent, kind):
        siblings = [c["id"] for c in (parent or {}).get("children") or [] if isinstance(c, dict) and c.get("id")]
        own = node["id"]
        later = siblings[siblings.index(own) + 1:] if own in siblings else []
        earlier = siblings[:siblings.index(own)] if own in siblings else []
        moves = ["#" + s for s in (later or earlier[::-1]) if s != own][:1]
        holds = any(a == pointer or a.startswith(pointer + "/") for a in addresses)
        return Target("#" + own, str(node.get("type", "")), depth, kind, 0, moves, inside(pointer), pointer, holds)

    chosen, seen, kinds = [], set(), set()

    def add(node, pointer, depth, parent, kind):
        if not node.get("id") or not isinstance(node["id"], str) or node["id"] in seen:
            return
        seen.add(node["id"])
        chosen.append(target(node, pointer, depth, parent, kind))

    for address in addresses:  # a collection's node, or its nearest node with an id
        pointer = address
        while pointer and (pointer not in by_pointer or not by_pointer[pointer][0].get("id")):
            pointer = pointer.rsplit("/", 1)[0]
        if pointer in by_pointer:
            kind = "collection" if pointer == address else "around a collection"
            add(by_pointer[pointer][0], pointer, *by_pointer[pointer][1:], kind)
    for node, pointer, depth, parent in nodes:
        if "repeat" in node:
            add(node, pointer, depth, parent, "repeat")
    for node, pointer, depth, parent in nodes:
        key = (str(node.get("type", "")), depth)
        if key not in kinds and node.get("id"):
            kinds.add(key)
            add(node, pointer, depth, parent, "node")
    return chosen[:most], max(0, len(chosen) - most)


def discover(build, names, most):
    """The apps to sweep, each in the notations it has.

    :param names: the app folders to sweep, or None for every one.
    :param most: the most parts per app.
    :return: (apps, problems): an app that couldn't be read is a problem, not a crash.
    """
    apps, problems = [], []
    for folder in sorted(p for p in (ROOT / "examples").iterdir() if p.is_dir()):
        if names and folder.name not in names:
            continue
        for notation in ("json", "lisp"):
            screen = entry_screen(folder / notation, notation) if (folder / notation).is_dir() else None
            if not screen:
                continue
            printed = cli(build, "run", "--print", str(screen))
            if printed is None:
                problems.append(f"{folder.name}/{notation}: `affrescoui run --print` failed")
                continue
            document = json.loads(printed)
            shapes = cli(build, "shapes", str(screen), "--json")
            collections = json.loads(shapes) if shapes else []
            targets, _ = choose_targets(document, collections, 4 * most)
            apps.append(App(folder.name, notation, screen, document, collections, targets))
    return apps, problems


def probe(build, app, most, out):
    """Keeps an app's first parts the window shows: each candidate is pointed at once, and one not shown (a hidden
    branch, a tab not chosen) is left out, so the tools' scenarios spend their time on parts that are there. Each is
    pointed at with the strip open, and one under it is left out too: a click there is the strip's.

    :param most: the most parts to keep.
    """
    opener = play(build, app, [{"name": "probe-opener", "steps": [{"wait": 16}, {"key": "mod+t"}, {"wait": 16}]}],
                  out, "probe-opener")
    if not Run(opener.get("probe-opener")).ever("strip"):
        app.opener = "mod+shift+t"
    scenarios = [{"name": f"probe-{i}", "steps": [{"key": app.opener}, {"wait": 16}, t.step("move"), {"wait": 16}]}
                 for i, t in enumerate(app.targets)]  # with the strip open: a part under it is left out
    lines = play(build, app, scenarios, out, "probe")
    app.load_errors = sorted({entry for line in lines.values() if line for entry in line["log"]
                              if entry.startswith("error:")})
    shown = [t for i, t in enumerate(app.targets)
             if lines.get(f"probe-{i}") is not None and not lines[f"probe-{i}"]["failures"]]
    covered = [t for i, t in enumerate(app.targets)
               if t in shown and (Run(lines.get(f"probe-{i}")).timeline or [{}])[-1].get("overStrip")]
    shown = [t for t in shown if t not in covered]  # under the strip a click is the strip's: left out, and counted
    app.under_strip = len(covered)
    app.left_out = len(app.targets) - min(len(shown), most) - len(covered)
    app.targets = shown[:most]


def not_offered_scenario(module, app):
    """The chord of a tool the strip doesn't offer: it must turn nothing on."""
    steps = choose_tool(module.NAME, app.opener) + leave()
    return {"name": "chord-not-offered", "meta": {"not offered": True}, "steps": steps}


def judge_not_offered(module, run):
    """Whether a tool not offered stayed off."""
    verdict = Verdict("not offered")
    turned = module.NAME in run.seen("tool") or run.ever("picking") or run.ever("sketching")
    verdict.checks.append(Check(not turned, f"Mod+{module.NAME[0]} turns nothing on where {module.NAME} isn't "
                                            "offered", must=True))
    verdict.checks.append(Check(not run.commits, "a tool not offered lands nothing", must=True))
    return verdict


def plan(app, modules):
    """Every scenario for an app: each module's, named `<tool>-<name>`, with the module and meta to judge it."""
    planned = []
    for module in modules:
        if module.offered(app) is False and module.NAME != "Use":
            found = [not_offered_scenario(module, app)]
        else:
            found = module.scenarios(app)
        for scenario in found:
            name = f"{module.__name__.split('.')[-1]}-{scenario['name']}"
            planned.append({"name": name, "module": module, "meta": scenario["meta"], "steps": scenario["steps"]})
    return planned


def write_file(path, app, scenarios):
    """Writes a scenario file for the runner."""
    document = {"format": "affrescoui-scenarios", "version": 2, "screens": str(app.screen.parent),
                "note": f"The Toolbox sweep on {app.label} (tests/toolbox/sweep.py writes it)",
                "scenarios": [{"name": s["name"], "screen": app.screen.name, "steps": s["steps"]} for s in scenarios]}
    path.write_text(json.dumps(document, indent=1), encoding="utf-8")


def play(build, app, scenarios, out, kind="sweep"):
    """Plays an app's scenarios, starting the runner again after a scenario that hangs or crashes it.

    :return: {scenario name: the runner's line, or None for the one that hung or crashed}.
    """
    lines, left = {}, list(scenarios)
    attempt = 0
    while left:
        attempt += 1
        stem = f"{app.name}-{app.notation}-{kind}" + (f"-{attempt}" if attempt > 1 else "")
        file, results = out / "scenarios" / f"{stem}.json", out / "lines" / f"{stem}.jsonl"
        write_file(file, app, left)
        results.unlink(missing_ok=True)
        # Its errors go to a file beside its lines: a pipe nobody reads while it plays would fill and stop it
        with results.with_suffix(".stderr").open("w", encoding="utf-8") as errors:
            process = subprocess.Popen([str(program(build, "affrescoui_toolbox_runner")), "--out", str(results),
                                        str(file)], stdout=subprocess.DEVNULL, stderr=errors)
        count, since = 0, time.monotonic()
        while process.poll() is None:
            time.sleep(0.2)
            now = len(results.read_text(encoding="utf-8").splitlines()) if results.exists() else 0
            if now != count:
                count, since = now, time.monotonic()
            elif time.monotonic() - since > HANG_SECONDS:
                process.kill()
                process.wait()
        written = [json.loads(line) for line in results.read_text(encoding="utf-8").splitlines()] if results.exists() else []
        for line in written:
            lines[line["scenario"]] = line
        done = {line["scenario"] for line in written}
        rest = [s for s in left if s["name"] not in done]
        if rest and process.returncode == 0:  # it ended without playing them: a file it couldn't read
            for scenario in rest:
                lines[scenario["name"]] = None
            break
        if rest:
            lines[rest[0]["name"]] = None  # this one hung or crashed it
            rest = rest[1:]
        left = rest
    return lines


def pictures(build, apps, plans, entries, out, most=60):
    """Plays a failing scenario again in a hidden window, once per app, tool and check that failed (a must first),
    with a picture taken after the gesture, and adds its path to the entries.

    :param plans: each app's label and its planned scenarios.
    :param most: the most scenarios to picture.
    """
    failing, kinds = [], set()
    for entry in sorted(entries, key=lambda e: not any(c["must"] and not c["passed"] for c in e["checks"])):
        for check in entry["checks"]:
            kind = (entry["app"], entry["notation"], entry["tool"], check["text"][:40])
            if not check["passed"] and kind not in kinds and len(failing) < most:
                kinds.add(kind)
                failing.append(entry)
    for app in apps:
        folder = out / "pictures" / f"{app.name}-{app.notation}"
        folder.mkdir(parents=True, exist_ok=True)
        mine = {e["scenario"]: e for e in failing if f"{e['app']}/{e['notation']}" == app.label}
        chosen = [dict(s, steps=s["steps"][:-6] + [{"wait": 32}, {"capture": "failure"}] + s["steps"][-6:])
                  for s in plans[app.label] if s["name"] in mine]
        if not chosen:
            continue
        file, lines = out / "scenarios" / f"{app.name}-{app.notation}-pictures.json", folder / "lines.jsonl"
        write_file(file, app, chosen)
        try:
            subprocess.run([str(program(build, "affrescoui_toolbox_runner")), "--out", str(lines), "--pictures", str(folder),
                            str(file)], capture_output=True, timeout=HANG_SECONDS * len(chosen))
        except subprocess.TimeoutExpired:
            pass
        for name, entry in mine.items():
            picture = folder / f"{name}-failure.png"
            if picture.exists():
                entry["picture"] = str(picture.relative_to(out))


def expected_offers(app, modules):
    """Each tool's name and whether the strip should offer it."""
    return {module.NAME: module.offered(app) for module in modules}


def judge_app(app, planned, lines, modules):
    """Every scenario's verdict, as report entries."""
    expected = expected_offers(app, modules)
    entries = []
    for scenario in planned:
        run = Run(lines.get(scenario["name"]), app.load_errors)
        module = scenario["module"]
        if scenario["meta"].get("not offered"):
            verdict = judge_not_offered(module, run)
        else:
            verdict = module.judge(app, scenario["meta"], run, expected)
        if run.missing:
            verdict = Verdict("failed", "the runner hung or crashed here",
                              [Check(False, "the scenario plays to its end (no hang, no crash)", must=True)])
        entries.append({"app": app.name, "notation": app.notation, "tool": module.NAME, "scenario": scenario["name"],
                        "meta": scenario["meta"], "outcome": verdict.outcome, "reason": verdict.reason,
                        "checks": [{"passed": c.passed, "text": c.text, "must": c.must} for c in verdict.checks],
                        "log": run.log[:5], "steps": run.line.get("steps")})
    return entries


def matrix(entries, apps, modules):
    """The app by tool matrix: one row per app and notation and tool."""
    rows = []
    for app in apps:
        for module in modules:
            mine = [e for e in entries if e["app"] == app.name and e["notation"] == app.notation
                    and e["tool"] == module.NAME]
            count = {o: sum(1 for e in mine if e["outcome"] == o) for o in
                     ("landed", "refused", "asked", "proposed", "chooser", "nothing", "unplayable", "failed",
                      "not offered")}
            failed = [c for e in mine for c in e["checks"] if not c["passed"]]
            rows.append({"app": app.label, "tool": module.NAME, "offered": module.offered(app),
                         "tried": len(mine), **count,
                         "must failed": sum(1 for c in failed if c["must"]),
                         "findings": sum(1 for c in failed if not c["must"]),
                         "errors": sum(1 for e in mine for c in e["checks"]
                                       if not c["passed"] and c["text"].startswith("no error"))})
    return rows


def write_report(out, apps, entries, rows, problems, seconds):
    """Writes report.json and report.md."""
    loading = {a.label: a.load_errors for a in apps if a.load_errors}
    (out / "report.json").write_text(json.dumps({"apps": [a.label for a in apps], "problems": problems,
                                                 "load errors": loading,
                                                 "matrix": rows, "scenarios": entries}, indent=1))
    columns = ["app", "tool", "offered", "tried", "landed", "refused", "asked", "chooser", "nothing", "unplayable",
               "failed", "must failed", "findings", "errors"]
    text = ["# Toolbox sweep", "",
            f"{len(entries)} scenarios on {len(apps)} apps and notations in {seconds:.0f} s. "
            "Not checked here: text drawn outside its box; a portal opened by Cut out (no portals in the runner: "
            "Sculpt notes it can't cut out); pixels.", ""]
    text += [f"- {p}" for p in problems]
    text += ["", "| " + " | ".join(columns) + " |", "|" + "---|" * len(columns)]
    for row in rows:
        text.append("| " + " | ".join(str(row[c]) for c in columns) + " |")
    text += ["", "## Failed checks", ""]
    for entry in entries:
        for check in entry["checks"]:
            if not check["passed"]:
                level = "MUST" if check["must"] else "finding"
                shown = f" (picture: {entry['picture']})" if entry.get("picture") else ""
                text.append(f"- {level} {entry['app']}/{entry['notation']} `{entry['scenario']}`: {check['text']}"
                            f"{shown}")
    text += ["", "## Errors as an app loads (before any tool; left out of the tools' checks)", ""]
    text += [f"- {a.label}: {error}" for a in apps for error in a.load_errors]
    text += ["", "## Parts left out", ""]
    text += [f"- {a.label}: {a.left_out} parts left out (not shown, or past the first {len(a.targets)})"
             for a in apps if a.left_out]
    text += [f"- {a.label}: {a.under_strip} parts under the strip where it opens (a click there is the strip's)"
             for a in apps if a.under_strip]
    (out / "report.md").write_text("\n".join(text) + "\n", encoding="utf-8")


def main():
    """Runs the sweep from the command line."""
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--all", action="store_true", help="every app in examples/")
    parser.add_argument("--smoke", action="store_true", help=f"{' and '.join(SMOKE_APPS)}, fewer parts")
    parser.add_argument("--app", action="append", help="this app's folder (more than one may be given)")
    parser.add_argument("--tool", action="append", help="only this tool's module (use, ask, sculpt, ...)")
    parser.add_argument("--build", default=str(ROOT / "build"), help="the build folder")
    parser.add_argument("--pictures", action="store_true", help="a picture of each kind of failure (a hidden window)")
    parser.add_argument("--out", default=str(ROOT / "out" / "toolbox-sweep"), help="where the report goes")
    args = parser.parse_args()
    build, out = Path(args.build).resolve(), Path(args.out).resolve()
    if not program(build, "affrescoui_toolbox_runner").exists() or not program(build, "affrescoui").exists():
        print(f"sweep: build affrescoui and affrescoui_toolbox_runner in {build} first")
        return 1
    names = SMOKE_APPS if args.smoke else (args.app if args.app else None)
    if not (args.all or args.smoke or args.app):
        parser.error("give --all, --smoke or --app")
    modules = [m for m in MODULES if not args.tool or m.__name__.split(".")[-1] in args.tool]
    for folder in ("scenarios", "lines"):
        (out / folder).mkdir(parents=True, exist_ok=True)
    started = time.monotonic()
    most = SMOKE_TARGETS if args.smoke else MAX_TARGETS
    apps, problems = discover(build, names, most)
    entries, plans = [], {}
    for app in apps:
        probe(build, app, most, out)
        planned = plans[app.label] = plan(app, modules)
        lines = play(build, app, planned, out)
        entries += judge_app(app, planned, lines, modules)
        print(f"{app.label}: {len(planned)} scenarios", flush=True)
    if args.pictures:
        pictures(build, apps, plans, entries, out)
    rows = matrix(entries, apps, modules)
    write_report(out, apps, entries, rows, problems, time.monotonic() - started)
    musts = sum(row["must failed"] for row in rows)
    print(f"{len(entries)} scenarios, {sum(r['findings'] for r in rows)} findings, {musts} must checks failed; "
          f"report: {out / 'report.md'}")
    return 1 if musts or problems or not apps else 0


if __name__ == "__main__":
    sys.exit(main())
