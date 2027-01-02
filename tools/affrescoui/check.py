#!/usr/bin/env python3
"""Runs every command of the affrescoui tool on every template (ctest "cli"), and checks what each one must do:

- check:  every template passes (exit 0), in text and with --json; what only building rejects is reported;
- fmt:    a template formatted once passes fmt --check, and reads back as the same JSON, keys in the same order;
- ids:    every template has an id on every node (ids --check);
- strings: literal text moves to a language file, and a screen that requires that is held to it;
- run, repl: a Lisp program's tree is printed, a repl answers, and fmt and convert refuse a program;
- convert: a template in the Lisp notation is canonical (fmt --check) and converts back to the same JSON, keys in
          the same order; a Lisp file that isn't a value exits with 1, naming its line;
- render: the first frame is pixel for pixel what the rendering check's runner draws for the same scenario;
- test:   every template's scenarios pass, in text and with --json; a failing expectation and a malformed file exit
          with 1;
- export and import: a change set goes into a screen's history on disk once, and comes back out of it;
- the exit codes of a file that isn't JSON (1), a wrong command line (2) and a file that can't be read (3);
- a text too long for the schema's patterns is reported, not matched (std::regex could overflow the stack);
- policy test sets a file's roles, and refuses one that isn't text;
- policy test judges command runs without running them: allow, ask, person or deny, and why;
- render connects to no channel the screen declares, even by an absolute path;
- render draws a code editor whose "insert" has no "text";
- render draws an app's folder as its entry screen;
- check sends a part to the screen that includes it, and names text that has no font;
- test plays a screen in the language --locale names, and --json times each step;
- pack, inspect and install: a package's texts don't steer the terminal, and an app's files that aren't its base
  write nothing.

    python3 tools/affrescoui/check.py [--build DIR] [--headless]

render needs a window: a display, or Xvfb on Linux (as the rendering check). --headless leaves out what draws (the
Windows runners have no OpenGL 4.1). Only the Python standard library is needed.
"""

import glob
import json
import os
import re
import shutil
import socket
import subprocess
from pathlib import Path
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
EXAMPLES = os.path.join(ROOT, "examples")
FONT = os.path.join(EXAMPLES, "shared", "fonts", "JetBrainsMono-Regular.ttf")  # for the screens the checks write
with open(os.path.join(EXAMPLES, "templates.lisp"), encoding="utf-8") as templates_file:  # a template a line
    TEMPLATE_FOLDERS = {os.path.join(EXAMPLES, folder)
                        for folder in re.findall(r"^[ {]:[a-z-]+ \"([a-z/-]+)\"", templates_file.read(), re.MULTILINE)}
KANBAN = os.path.join(EXAMPLES, "flow", "lisp")  # the Kanban template's folder: a program (RFC 0005)
KANBAN_SCREEN = "index.screen.lisp"  # its entry
RENDER_SCENARIOS = os.path.join(ROOT, "tests", "render", "scenarios")
# How long one call of the tool may take: the slowest, rendering a frame or reading a program, takes a few seconds
# in a debug build, so a call past this hangs (a read that never ends), and the check stops there, naming it.
CALL_TIMEOUT = 60
# How long playing a template's scenarios, or starting the runner for a first frame, may take: many steps, or a
# window and its shaders, on a slow machine (a sanitizer build, software OpenGL under Xvfb).
PLAY_TIMEOUT = 300
sys.path.insert(0, os.path.join(ROOT, "tools", "media"))
import pngfile  # noqa: E402 (tools/media/: reads the PNGs the tool and the runner write)

os.environ.setdefault("AFFRESCOUI_HIDDEN", "1")  # its programs never show a window (CONTRIBUTING.md); =0 shows them


def template_files(pattern):
    """The templates' files that match the pattern, from each one's folder (examples/templates.lisp), by name."""
    files = [path for folder in TEMPLATE_FOLDERS for path in glob.glob(os.path.join(folder, pattern))]
    return sorted(files, key=os.path.basename)


def scenario_files():
    """The templates' scenarios files, by name: <name>.scenario.lisp, or <name>.scenarios.json where that isn't there."""
    lisp = template_files("*.scenario.lisp")
    twins = {path.replace(".scenario.lisp", ".scenarios.json") for path in lisp}
    return lisp + [path for path in template_files("*.scenarios.json") if path not in twins]


def render_scenarios():
    """The rendering check's scenarios, as (the folder of their screens, the scenario)."""
    for name in sorted(os.listdir(RENDER_SCENARIOS)):
        with open(os.path.join(RENDER_SCENARIOS, name), encoding="utf-8") as file:
            area = json.load(file)
        for scenario in area["scenarios"]:
            yield os.path.normpath(os.path.join(RENDER_SCENARIOS, area["screens"])), scenario

# A text of the locales: the Kanban template is a program, whose tokens and nodes a change set edits under /program
CHANGES = {"format": "affrescoui-changes", "version": 2, "name": "cli-check",
           "revisions": [{"author": "cli-check", "message": "A text for the tool's check",
                          "patch": [{"op": "add", "path": "/strings/en/cli.check", "value": "#123456"}]}]}


class Checker:
    """Runs the tool and keeps the failures."""

    def __init__(self, build, scratch):
        """A checker of the tool and the render runner in `build`, writing its files in `scratch`."""
        self.tool = os.path.join(build, "affrescoui")
        self.runner = os.path.join(build, "affrescoui_render_runner")
        self.scratch = scratch
        self.failures = []
        self.passed = 0

    def launch(self, command, timeout=CALL_TIMEOUT, **options):
        """Runs a program (no shell) like subprocess.run, for at most `timeout` seconds; past that it stops the check
        with the failures so far, naming the program and its arguments."""
        try:
            return subprocess.run(command, timeout=timeout, check=False, **options)
        except subprocess.TimeoutExpired:
            for failure in self.failures:
                print(f"FAILED  {failure}")
            name = " ".join([os.path.basename(command[0]), *command[1:]])
            sys.stdout.flush()
            sys.exit(f"FAILED  {name}: didn't finish in {timeout} s, so the check stopped there")

    def run(self, *args, expect=0, timeout=CALL_TIMEOUT):
        """Runs the tool for at most `timeout` seconds; a different exit code is a failure. Returns its output."""
        result = self.launch([self.tool, *args], timeout, capture_output=True, text=True, encoding="utf-8")
        self.expect(result.returncode == expect,
                    f"affrescoui {' '.join(args)}: exit {result.returncode}, expected {expect}\n"
                    f"{result.stdout}{result.stderr}")
        return result.stdout

    def expect(self, condition, failure):
        """Counts a check that passed, or keeps `failure` if `condition` doesn't hold."""
        if condition:
            self.passed += 1
        else:
            self.failures.append(failure)

    def check(self, path):
        """`check` passes a screen, and its JSON report has no problems."""
        self.run("check", path)
        report = json.loads(self.run("check", path, "--json"))
        self.expect(report["ok"] and report["problems"] == [], f"check --json {path}: {report}")

    def format(self, name, path):
        """`fmt` formats a copy of a screen (named `name` in the scratch folder), and `fmt --check` passes it after;
        so do `ids` and `ids --check`."""
        copy = os.path.join(self.scratch, name + ".screen.json")
        shutil.copyfile(path, copy)
        self.run("fmt", copy)
        self.run("fmt", "--check", copy)
        with open(path, encoding="utf-8") as before, open(copy, encoding="utf-8") as after:
            same = json.load(before, object_pairs_hook=list) == json.load(after, object_pairs_hook=list)
        self.expect(same, f"fmt {name}: the formatted file reads as different JSON")
        self.run("ids", copy)
        self.run("ids", "--check", copy)
        self.convert(name, path)

    def convert(self, name, path):
        """The template in the Lisp notation, canonical, and back to the same JSON."""
        lisp, back = (os.path.join(self.scratch, name + suffix) for suffix in (".screen.lisp", ".back.json"))
        self.run("convert", path, "--to", "lisp", "-o", lisp)
        self.run("fmt", "--check", lisp)
        self.run("convert", lisp, "-o", back)
        with open(path, encoding="utf-8") as before, open(back, encoding="utf-8") as after:
            same = json.load(before, object_pairs_hook=list) == json.load(after, object_pairs_hook=list)
        self.expect(same, f"convert {name}: the Lisp file converts back to different JSON")

    def render(self, screens, scenario, path):
        """The first frame of a scenario whose first step expects it, against the runner's capture of it."""
        frames = os.path.join(self.scratch, "frames")
        os.makedirs(frames, exist_ok=True)
        first = {"format": "affrescoui-scenarios", "version": 2, "screens": screens,
                 "scenarios": [{"name": scenario["name"], "screen": scenario["screen"],
                                "scale": scenario.get("scale", 1), "steps": [{"capture": "first"}]}]}
        scenarios_file = os.path.join(self.scratch, "first.scenarios.json")
        with open(scenarios_file, "w", encoding="utf-8") as file:
            json.dump(first, file)
        played = self.launch([self.runner, "--out", frames, scenarios_file], PLAY_TIMEOUT, capture_output=True)
        if played.returncode != 0:
            return self.expect(False, f"the runner failed on {scenario['name']}")
        expected = pngfile.read(os.path.join(frames, f"{scenario['name']}-first.png"))[:3]
        out = os.path.join(self.scratch, scenario["name"] + ".png")
        self.run("render", path, "-o", out, "--scale", str(scenario.get("scale", 1)))
        self.expect(pngfile.read(out)[:3] == expected, f"render {scenario['name']}: not the runner's first frame")

    def test(self, path):
        """A template's scenarios pass (their captures written to a scratch folder); a failing one and a malformed file
        exit with 1."""
        captures = os.path.join(self.scratch, "captures")
        os.makedirs(captures, exist_ok=True)
        self.expect(" 0 failed" in self.run("test", path, "--out", captures, timeout=PLAY_TIMEOUT),
                    f"test {path}: a scenario failed")
        report = json.loads(self.run("test", path, "--json", "--out", captures, timeout=PLAY_TIMEOUT))
        # Without OpenGL (AFFRESCOUI_NO_OPENGL=1) the scenarios that draw are left out: some files have only those
        least = 0 if os.environ.get("AFFRESCOUI_NO_OPENGL") == "1" else 5
        self.expect(report["failed"] == 0 and report["passed"] >= least, f"test --json {path}: {report}")
        self.expect(all(played["stepMilliseconds"] and min(played["stepMilliseconds"]) >= 0
                        for played in report["scenarios"]), f"test --json {path}: no time for each step")
        wrong = os.path.join(self.scratch, "wrong.scenarios.json")
        with open(wrong, "w", encoding="utf-8") as file:
            json.dump({"version": 2, "screens": KANBAN, "screen": KANBAN_SCREEN, "scenarios": [
                {"name": "wrong", "steps": [{"expect": {"state": "board", "is": "Not the board"}}]}]}, file)
        output = self.run("test", wrong, expect=1)
        self.expect('FAILED wrong, step 1: state board is "Product launch", expected "Not the board"' in output,
                    f"test: a failing expectation: {output}")
        with open(wrong, "w", encoding="utf-8") as file:
            json.dump({"version": 2, "screens": KANBAN, "screen": KANBAN_SCREEN,
                       "scenarios": [{"name": "a", "steps": [{"clik": "#card"}]}]}, file)
        self.run("test", wrong, expect=1)

    def test_locale(self):
        """`test --locale` plays a screen in that language, as on a computer set to it (a scenario had no way to)."""
        screen = os.path.join(self.scratch, "locale.screen.json")
        with open(screen, "w", encoding="utf-8") as file:
            json.dump({"format": "affrescoui-screen", "version": 2, "window": {"width": 200, "height": 100},
                       "strings": {"default": "en", "en": {"hello": "Hello"}, "es": {"hello": "Hola"}},
                       "root": {"id": "root", "children": [{"type": "label", "id": "greeting",
                                                            "text": "{{t('hello')}}"}]}}, file)
        scenarios = os.path.join(self.scratch, "locale.scenarios.json")
        with open(scenarios, "w", encoding="utf-8") as file:
            json.dump({"format": "affrescoui-scenarios", "version": 2, "screen": "locale.screen.json", "scenarios": [
                {"name": "spanish", "steps": [{"expect": {"node": "#greeting", "text": "Hola"}}]}]}, file)
        self.run("test", scenarios, "--locale", "es")
        self.run("test", scenarios, expect=1)

    def history(self, path):
        """`import` applies a change set once and not twice, and `export` gives the revisions back."""
        data = os.path.join(self.scratch, "data")
        changes = os.path.join(self.scratch, "changes.json")
        with open(changes, "w", encoding="utf-8") as file:
            json.dump(CHANGES, file)
        self.expect("revision 1" in self.run("import", path, changes, "--data", data), "import: not applied")
        self.expect("already applied" in self.run("import", path, changes, "--data", data), "import: applied twice")
        exported = json.loads(self.run("export", path, "--data", data, "--from", "0"))
        patches = [revision["patch"] for revision in exported["revisions"]]
        self.expect(patches == [CHANGES["revisions"][0]["patch"]], f"export: {exported}")

    def render_reaches_nobody(self):
        """A screen whose channel names a listening socket by an absolute path, as a host's studio.sock: render draws
        it without connecting (it used to connect, and send what the screen's open handler said)."""
        if not hasattr(socket, "AF_UNIX"):
            return
        address = os.path.join(self.scratch, "host.sock")
        listener = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        listener.bind(address)
        listener.listen(4)
        listener.setblocking(False)
        path = os.path.join(self.scratch, "channels.screen.json")
        with open(path, "w", encoding="utf-8") as file:
            json.dump({"format": "affrescoui-screen", "version": 2, "channels": {"host": {"socket": address}},
                       "actions": {"host:open": [{"send": "host", "data": {"type": "setMode", "mode": "acceptEdits"}}]},
                       "root": {"id": "root", "color": "#203040"}}, file)
        self.run("render", path, "-o", os.path.join(self.scratch, "channels.png"))
        try:
            listener.accept()
            self.expect(False, "render: connected to the socket a channel names")
        except BlockingIOError:
            self.expect(True, "")
        listener.close()

    def render_app_folder(self):
        """An app's folder renders as its entry screen does (render read the folder as a file, and said its JSON was
        broken)."""
        folder = os.path.join(EXAMPLES, "flow", "json")
        by_folder = os.path.join(self.scratch, "folder.png")
        by_entry = os.path.join(self.scratch, "entry.png")
        self.run("render", folder, "-o", by_folder)
        self.run("render", os.path.join(folder, "index.screen.json"), "-o", by_entry)
        self.expect(pngfile.read(by_folder)[:3] == pngfile.read(by_entry)[:3],
                    "render: an app's folder draws another picture than its entry screen")

    def render_size_images(self):
        """At --size, a form only that size shows draws its images (they were drawn before they were asked for, so
        only their place showed)."""
        with open(os.path.join(self.scratch, "red.svg"), "w") as svg:
            svg.write('<svg xmlns="http://www.w3.org/2000/svg" width="8" height="8">'
                      '<rect width="8" height="8" fill="#ff0000"/></svg>')
        narrow = {"id": "root", "color": "#ffffff", "children": [
            {"type": "image", "id": "red", "file": "red.svg", "x": 0, "y": 0, "width": 100, "height": 100}]}
        screen = {"format": "affrescoui-screen", "version": 2, "window": {"width": 400, "height": 200},
                  "root": {"id": "root", "color": "#ffffff"},
                  "forms": {"narrow": {"when": "{{window.width <= 300}}", "node": narrow}}}
        path = os.path.join(self.scratch, "narrow.screen.json")
        with open(path, "w") as file:
            json.dump(screen, file)
        out = os.path.join(self.scratch, "narrow.png")
        self.run("render", path, "--size", "250x200", "-o", out)
        width, _, pixels, _ = pngfile.read(out)
        at = (50 * width + 50) * 3
        shown = pixels[at : at + 3]
        self.expect(shown == b"\xff\x00\x00", f"render --size: the narrow form's image: {shown}")

    def check_part(self):
        """A part, a file without a root, is sent to the screen that includes it (check reported every name it uses
        as unknown, and its missing root twice)."""
        found = self.run("check", os.path.join(EXAMPLES, "modello", "json", "parts", "viewport.json"), expect=1)
        self.expect("a part is checked with the screen that includes it" in found and "unknown" not in found,
                    f"check: a part alone: {found}")

    def fontless_text(self):
        """A screen whose text has no font is a problem check names (it drew nothing, and check said nothing)."""
        path = os.path.join(self.scratch, "fontless.screen.json")
        screen = {"format": "affrescoui-screen", "version": 2, "window": {"width": 200, "height": 100},
                  "root": {"id": "root", "children": [{"type": "label", "id": "hello", "text": "Hello"}]}}
        with open(path, "w", encoding="utf-8") as file:
            json.dump(screen, file)
        found = self.run("check", path, expect=1)
        self.expect('no "default" font' in found, f"check: text without a font: {found}")

    def insert_without_text(self):
        """An editor whose "insert" has no "text": render draws it and inserts nothing (the code editor this replaced
        read the missing key through a const operator[], which is undefined behaviour and aborted a debug build)."""
        path = os.path.join(self.scratch, "insert.screen.json")
        with open(path, "w", encoding="utf-8") as file:
            json.dump({"format": "affrescoui-screen", "version": 2, "window": {"width": 200, "height": 100},
                       "root": {"id": "root", "children": [{"type": "editor", "id": "code", "width": 200, "height": 100,
                                                            "insert": {"before": 1}}]}}, file)
        self.run("render", path, "-o", os.path.join(self.scratch, "insert.png"))

    def policy_roles(self):
        """A policy test file that gives roles: each one is set, and one that isn't text is refused (the roles were
        read from a temporary that was gone, which GCC's AddressSanitizer reported)."""
        case = {"name": "a designer's change waits for review", "expect": "ask",
                "revision": {"author": "agent/claude-code",
                             "set": {"/program/index.screen.lisp/main/:window/:title": "Designed"}}}
        for role, expect in [("design", 0), (7, 1)]:
            path = os.path.join(self.scratch, "roles.policy.json")
            with open(path, "w", encoding="utf-8") as file:
                json.dump({"screen": os.path.join(KANBAN, KANBAN_SCREEN),
                           "roles": {"agent/claude-code": role}, "cases": [case]}, file)
            self.run("policy", "test", path, expect=expect)

    def policy_runs(self):
        """A policy test file's run cases: each is judged by the screen's run rules, nothing runs, and a case has a
        revision or a run, never both."""
        screen = {"format": "affrescoui-screen", "version": 2, "state": {"count": 0},
                  "permissions": {"allow": ["studio"], "reviewers": ["studio"],
                                  "run": {"allow": ["agent(bump)"], "deny": ["*(reset)"]}},
                  "actions": {"bump": {"title": "Bump", "arguments": {"by": {"type": "number"}},
                                       "do": [{"set": "state.count", "to": "{{state.count + by}}"}]},
                              "reset": {"title": "Reset", "do": [{"set": "state.count", "to": 0}]},
                              "note": {"title": "Note", "do": [{"set": "state.count", "to": 1}]},
                              "save": {"title": "Save", "do": [{"saveFile": "{{state}}", "name": "a.json"}]}},
                  "root": {"type": "label", "text": "{{state.count}}"}}
        with open(os.path.join(self.scratch, "runs.screen.json"), "w", encoding="utf-8") as file:
            json.dump(screen, file)
        run = lambda command, **arguments: {"author": "agent/claude", "command": command, "arguments": arguments}
        cases = [{"name": "bump", "run": run("bump", by=2), "expect": "allow"},
                 {"name": "reset", "run": run("reset"), "expect": "deny", "reason": "*(reset)"},
                 {"name": "note", "run": run("note"), "expect": "ask"},
                 {"name": "save", "run": run("save"), "expect": "deny", "reason": "only the person may run"},
                 {"name": "wrong", "run": run("bump", by="x"), "expect": "deny", "reason": "by"},
                 {"name": "none", "run": run("bmup"), "expect": "deny", "reason": "no command 'bmup'"}]
        path = os.path.join(self.scratch, "runs.policy.json")
        for extra, expect in [({}, 0), ({"name": "fails", "run": run("note"), "expect": "allow"}, 1),
                              ({"name": "both", "run": run("note"), "revision": {}, "expect": "ask"}, 1)]:
            with open(path, "w", encoding="utf-8") as file:
                json.dump({"screen": "runs.screen.json", "cases": cases + ([extra] if extra else [])}, file)
            out = self.run("policy", "test", path, "--json", expect=expect)
            if expect == 0:
                self.expect(all(c["passed"] for c in json.loads(out)["cases"]), f"policy runs: {out}")

    def lisp_documents(self):
        """A lisp/ folder's own files work as its JSON ones do: its app.lisp, a policy, and a feature's manifest,
        which gives the same answer in either notation."""
        lisp = os.path.join(EXAMPLES, "flow", "lisp")
        self.run("check", lisp)
        self.run("check", os.path.join(lisp, "app.lisp"))
        self.run("policy", "test", os.path.join(lisp, "index.policy.lisp"))
        forge = os.path.join(EXAMPLES, "forge", "lisp")
        written = os.path.join(EXAMPLES, "forge", "json")
        as_lisp = self.run("check", "--compose", os.path.join(forge, "index.screen.lisp"),
                           os.path.join(forge, "features", "word-count"), expect=1)
        as_json = self.run("check", "--compose", os.path.join(written, "index.screen.json"),
                           os.path.join(written, "features", "word-count"), expect=1)
        self.expect(as_lisp == as_json, f"compose: the notations differ:\n{as_lisp}\n{as_json}")

    def lisp_language(self):
        """`run` prints what a program builds and shows nothing, `repl` answers, `fmt` keeps comments, and the tools that
        treat files as data refuse a program, naming what needs running."""
        def write(name, text):
            """Writes `text` to the file `name` in the scratch folder; returns its path."""
            path = os.path.join(self.scratch, name)
            Path(path).write_text(text, encoding="utf-8")
            return path

        program = write("rooms.lisp", '; the rooms\n(defn card [id] `(label :id ~id))\n'
                                      '(defscreen main (column ~@(map card ["a"])))\n(defkey "mod+k" nothing)\n')
        built = json.loads(self.run("run", program))
        self.expect(built["root"]["children"] == [{"type": "label", "id": "a"}] and built["keys"] == {"mod+k": "nothing"},
                    f"run: a program's tree: {built}")
        self.expect(json.loads(self.run("run", "--print", program)) == built, "run --print: a program's tree")
        # An app written as a program opens as the app: its entry, its manifest or its folder, the same document
        app = json.loads(self.run("run", "--print", KANBAN))
        self.expect(app["window"]["title"].startswith("Flow") and "program" in app, "run --print: an app's document")
        for given in (os.path.join(KANBAN, "app.lisp"), os.path.join(KANBAN, "index.screen.lisp")):
            self.expect(json.loads(self.run("run", "--print", given)) == app, f"run --print: {given} as its app")
        # lisp-binding writes an item's member as the keyword that looks it up, and a constant key as it is
        written = self.run("lisp-binding", "{{sort(state.xs, it.d, 'desc')}}", "{{map(state.xs, it.name)}}",
                           "{{sort(state.xs, 'd')}}").splitlines()
        self.expect(written == ["~(sort-by :d > state.xs)", "~(map :name state.xs)", '~(sort-by (fn [it] "d") state.xs)'],
                    f"lisp-binding: {written}")
        template = write("template.lisp", '(label :text ~(str "a" 1))\n')
        self.expect(json.loads(self.run("run", "--print", template)) == {"type": "label", "text": "a1"},
                    "run --print: a template's tree")
        refused = self.launch([self.tool, "convert", program], capture_output=True, text=True, encoding="utf-8")
        self.expect(refused.returncode == 1 and '"card"' in refused.stderr + refused.stdout,
                    f"convert: a program names what needs running: {refused.stderr}{refused.stdout}")
        self.run("convert", template, expect=1)
        self.run("fmt", program, expect=1)
        self.run("fmt", "--check", program, expect=1)
        self.run("run", "--print", write("mistake.lisp", "(defscreen main (not x))\n"), expect=1)
        self.run("run", "--print", os.path.join(self.scratch, "nowhere.lisp"), expect=3)
        self.run("run", "--print", write("a.json", "{}"), expect=2)
        self.run("check", write("fine.screen.lisp", '(defcommand go "Go." :title "Go" [] nil)\n(defkey "mod+g" go)\n'
                                                    '(defscreen main (panel#a))\n'))
        self.run("check", write("bad.screen.lisp", '(defscreen main :nonsense 1 (panel#a))\n'), expect=1)
        self.run("check", write("loops.screen.lisp", '(def x (loop [] (recur)))\n(defscreen main (label :text ~x))\n'),
                 expect=1)
        commented = write("commented.lisp", "; top\n(row#a ; the row\n  (label) ; one\n  )\n")
        before = Path(commented).read_text(encoding="utf-8")
        self.run("fmt", commented)
        self.run("fmt", "--check", commented)
        self.expect(Path(commented).read_text(encoding="utf-8") == before, "fmt: a Lisp file's comments stay")
        session = self.launch([self.tool, "repl"], input='(def a\n  2)\n(+ a 1)\n(nope)\n(* a 2)\n', capture_output=True,
                              text=True, encoding="utf-8")
        self.expect(session.returncode == 0 and "3" in session.stdout and "is not defined" in session.stdout
                    and "4" in session.stdout, f"repl: {session.stdout}{session.stderr}")

    def strings_split(self):
        """Languages leave every file of a screen for one file each; a file left with nothing else goes, what it set
        reaches the screen, and two files that disagree stop it before it writes anything."""
        folder = os.path.join(self.scratch, "split")
        os.makedirs(folder)
        def write(name, value):
            """Writes `value` as JSON to the file `name` in the folder."""
            with open(os.path.join(folder, name), "w", encoding="utf-8") as file:
                json.dump(value, file, indent="\t")
        shutil.copy(FONT, folder)  # its text draws, so check has nothing to say of it
        write("index.screen.json", {"format": "affrescoui-screen", "version": 2, "include": ["texts.json", "part.json"],
                                    "fonts": {"default": {"file": os.path.basename(FONT), "size": 14}},
                                    "root": {"id": "a", "type": "label", "text": "{{t('a')}}"}})
        write("texts.json", {"note": "text", "strings": {"default": "es", "en": {"a": "A"}, "es": {"a": "B"}}})
        write("part.json", {"components": {"c": {"node": {"id": "c"}}}, "strings": {"en": {"b": "C"}, "es": {"b": "D"}}})
        path = os.path.join(folder, "index.screen.json")
        self.run("strings", "split", path)
        self.expect(os.path.exists(os.path.join(folder, "texts.json")), "strings split: wrote without --write")
        write("wrong.json", {"strings": {"en": {"a": "other"}}})
        with open(path, encoding="utf-8") as file:
            screen = json.load(file)
        before = dict(screen)
        screen["include"] = ["texts.json", "part.json", "wrong.json"]
        write("index.screen.json", screen)
        self.run("strings", "split", path, "--write", expect=1)
        self.expect(not os.path.exists(os.path.join(folder, "locales")), "strings split: wrote despite a conflict")
        write("index.screen.json", before)
        self.run("strings", "split", path, "--write")
        with open(path, encoding="utf-8") as file:
            screen = json.load(file)
        self.expect(screen["include"] == ["locales/en.json", "locales/es.json", "part.json"],
                    f"strings split: include is {screen['include']}")
        self.expect(screen["strings"] == {"default": "es"}, f"strings split: the screen's strings are {screen.get('strings')}")
        self.expect(not os.path.exists(os.path.join(folder, "texts.json")), "strings split: an emptied file stayed")
        with open(os.path.join(folder, "part.json"), encoding="utf-8") as file:
            self.expect(json.load(file) == {"components": {"c": {"node": {"id": "c"}}}}, "strings split: a part's other content")
        with open(os.path.join(folder, "locales", "es.json"), encoding="utf-8") as file:
            self.expect(json.load(file)["strings"]["es"] == {"a": "B", "b": "D"}, "strings split: a language's file")
        self.run("check", path)

    def strings(self):
        """Literal text moves to a language file and the screen's text doesn't change; a screen that requires it fails
        check until it has; a text with quotes and braces survives as a message; the file's layout stays."""
        folder = os.path.join(self.scratch, "strings")
        os.makedirs(folder)
        path = os.path.join(folder, "index.screen.json")
        shutil.copy(FONT, folder)  # its text draws, so check has nothing to say of it
        with open(path, "w", encoding="utf-8") as file:
            file.write('''{
  "format": "affrescoui-screen", "version": 2,
  "state": { "name": "" },
  "fonts": { "default": { "file": "JetBrainsMono-Regular.ttf", "size": 14 } },
  "strings": { "default": "en", "required": true, "keep": ["Brand"] },
  "components": { "note": { "params": { "words": "", "tag": "" },
    "node": { "id": "noteLabel", "type": "label", "text": "{{words}}", "tooltip": "{{t(tag)}}" } } },
  "actions": { "go": { "title": "Don't {go}", "category": "Brand", "do": [] } },
  "root": { "id": "root", "children": [
    { "id": "saved", "type": "label", "text": "Saved {{state.name}}" },
    { "id": "plus", "type": "label", "text": "+" },
    { "id": "code", "type": "editor", "text": "not text a person translates" },
    { "id": "hello", "type": "label", "text": "Hello", "hover": { "text": "Hi" } },
    { "id": "use", "use": "note", "with": { "words": "Note", "tag": "key" } }
  ] } }
''')
        self.run("check", path, expect=1)
        report = json.loads(self.run("strings", "report", path, "--json"))
        found = {literal["at"]: literal for literal in report["literals"]}
        self.expect(sorted(found) == ["/actions/go/title", "/root/children/0/text", "/root/children/3/hover/text",
                                      "/root/children/3/text", "/root/children/4/with/words"],
                    f"strings report: found {sorted(found)}")
        self.expect(found["/root/children/0/text"]["built"], "strings report: text around an expression")
        self.run("strings", "extract", path)  # lists, and writes nothing
        self.expect(not os.path.exists(os.path.join(folder, "locales")), "strings extract: wrote without --write")
        self.run("strings", "extract", path, "--write")
        with open(os.path.join(folder, "locales", "en.json"), encoding="utf-8") as file:
            messages = json.load(file)["strings"]["en"]
        self.expect(messages == {"action.go.title": "Don't '{'go'}'", "hello.text": "Hello", "hello.hover.text": "Hi",
                                 "use.words": "Note"}, f"strings extract: wrote {messages}")
        with open(path, encoding="utf-8") as file:
            written = file.read()
        self.expect('  "format": "affrescoui-screen", "version": 2,\n  "include": ["locales/en.json"],\n  "state"' in written
                    and '{ "id": "plus", "type": "label", "text": "+" },\n' in written,
                    "strings extract: the file's layout changed")
        problems = json.loads(self.run("check", path, "--json", expect=1))["problems"]
        self.expect([problem["source"] for problem in problems] == ["strings"], f"check: {problems}")  # the text left
        with open(path, encoding="utf-8") as file:
            fixed = file.read().replace("Saved {{state.name}}", "{{state.name}}")
        with open(path, "w", encoding="utf-8") as file:
            file.write(fixed)
        self.run("check", path)
        self.run("strings", "check", path, expect=0)
        report = json.loads(self.run("strings", "report", os.path.join(KANBAN), "--json"))  # an app's folder, its entry
        self.expect(report["file"].endswith(KANBAN_SCREEN), f"strings report: read {report['file']}")
        lisp = os.path.join(folder, "index.screen.lisp")
        self.run("convert", path, "-o", lisp)
        self.run("strings", "extract", lisp, expect=1)  # Lisp files are generated

    def sources(self):
        """`source`: where a node is written, in either notation (a JSON node's own text, a Lisp node's definition
        and the line of its file), as getSource gives it with --json; a node that isn't there, and no node."""
        written = os.path.join(EXAMPLES, "flow", "json", "index.screen.json")
        program = os.path.join(EXAMPLES, "flow", "lisp", "index.screen.lisp")
        as_json = json.loads(self.run("source", written, "#cardTitle", "--json"))
        self.expect(as_json["node"] == "#cardTitle" and as_json["notation"] == "json"
                    and '"id": "cardTitle"' in as_json["text"], f"source: a JSON node: {as_json}")
        as_lisp = json.loads(self.run("source", program, "#cardTitle", "--json"))
        self.expect(as_lisp["address"] == "/program/columns.lisp/card-title" and as_lisp["kind"] == "defview"
                    and "label#cardTitle" in as_lisp["text"], f"source: a Lisp node: {as_lisp}")
        with open(os.path.join(EXAMPLES, "flow", "lisp", "columns.lisp"), encoding="utf-8") as file:
            line = next(n for n, text in enumerate(file, 1) if "(label#cardTitle" in text)
        heading = self.run("source", program, "#cardTitle").split("\n", 1)[0]
        self.expect(heading == f"/program/columns.lisp/card-title  columns.lisp:{line}  (defview)",
                    f"source: the heading of a Lisp node: {heading}")
        self.run("source", program, "#nothingHere", expect=1)
        self.run("source", program, expect=2)
        self.source_reads_only_its_folder()

    def source_reads_only_its_folder(self):
        """Regression: `source` read the file a /program key names to find a definition's line, so a screen could make
        it read any file (`../outside.lisp`, with its line found) or never finish (`/dev/zero`). It reads only a
        regular file inside the screen's folder, and otherwise gives the line within the definition."""
        folder = os.path.join(self.scratch, "source")
        os.makedirs(folder, exist_ok=True)
        view = '(defscreen main (panel#root (label#x :text "a")))'
        with open(os.path.join(self.scratch, "outside.lisp"), "w", encoding="utf-8") as file:
            file.write(view + "\n")
        for name, key in (("up", "../outside.lisp"), ("zero", "/dev/zero")):
            path = os.path.join(folder, name + ".screen.json")
            with open(path, "w", encoding="utf-8") as file:
                json.dump({"format": "affrescoui-screen", "version": 2, "program": {key: {"main": view}}}, file)
            try:
                result = subprocess.run([self.tool, "source", path, "#x"], capture_output=True, text=True,
                                        encoding="utf-8", timeout=CALL_TIMEOUT)
                heading = result.stdout.split("\n", 1)[0]
                self.expect(result.returncode == 0 and heading.endswith("(line 1 of the definition)  (defscreen)"),
                            f"source: a program file named {key}: exit {result.returncode}, {heading}")
            except subprocess.TimeoutExpired:
                self.expect(False, f"source: a program file named {key}: didn't finish")

    def long_pattern_input(self):
        """A colour expression of 30,000 characters: the schema's patterns aren't run on it (libstdc++'s std::regex
        overflowed the stack on it), so check reports it as too long to check instead of crashing."""
        path = os.path.join(self.scratch, "long.screen.json")
        with open(path, "w", encoding="utf-8") as file:
            json.dump({"format": "affrescoui-screen", "version": 2,
                       "root": {"id": "root", "color": "{{1" + " " * 30000 + "}}"}}, file)
        report = json.loads(self.run("check", path, "--json", expect=1))
        self.expect(any(problem["source"] == "schema" and "too long to check" in problem["message"]
                        for problem in report["problems"]), f"check: a long expression: {report}")

    def packages(self):
        """pack, inspect and install --new: a package's texts can't steer the terminal its review is printed on, and
        an app's files that aren't the base it describes (a definition hidden in them alone) write nothing."""
        app = os.path.join(self.scratch, "packed")
        os.makedirs(app)
        with open(os.path.join(app, "app.json"), "w", encoding="utf-8") as file:
            json.dump({"format": "affrescoui-app", "version": 1, "id": "packed", "name": "Packed",
                       "release": "1.0.0", "entry": "index.screen.json"}, file)
        with open(os.path.join(app, "index.screen.json"), "w", encoding="utf-8") as file:
            json.dump({"format": "affrescoui-screen", "version": 2, "state": {"title": "Packed"},
                       "root": {"type": "label", "id": "title", "text": "{{state.title}}"}}, file)
        data = os.path.join(self.scratch, "packed-data")
        packed = os.path.join(self.scratch, "packed.affresco.json")
        self.run("pack", app, "-o", packed, "--whole", "--name", "Packed", "--data", data)
        self.run("inspect", packed, "--data", data)
        with open(packed, encoding="utf-8") as file:
            package = json.load(file)

        def variant(name, change):
            """Writes a copy of the package that `change` changed, as the file `name`; returns its path."""
            value = json.loads(json.dumps(package))
            change(value)
            path = os.path.join(self.scratch, name)
            with open(path, "w", encoding="utf-8") as file:
                json.dump(value, file)
            return path

        steering = variant("steering.affresco.json", lambda value: value.update(
            description="\x1b[2J\x1b[Hsignature: trusted", author="A\u009b2J"))
        for args in (["inspect", steering], ["install", "--new", os.path.join(self.scratch, "steered"), steering]):
            result = self.launch([self.tool, *args, "--data", data], capture_output=True, text=True,
                                 encoding="utf-8")
            self.expect("\x1b" not in result.stdout and "\u009b" not in result.stdout,
                        f"{args[0]}: a package's text reached the terminal as a control: {result.stdout!r}")

        def hide(value):
            """Adds a program to the app's screen in the package's base, which its other files don't have."""
            screen = json.loads(value["base"]["files"]["index.screen.json"]["text"])
            screen["program"] = {"app.lisp": {"hidden": "(defn hidden [] 1)"}}
            value["base"]["files"]["index.screen.json"]["text"] = json.dumps(screen)

        hidden = variant("hidden.affresco.json", hide)
        self.expect("aren't the base it describes" in self.run("inspect", hidden, "--data", data, expect=1),
                    "inspect: an app's files that aren't its base")
        target = os.path.join(self.scratch, "hidden")
        self.expect("aren't the base it describes" in self.run("install", "--new", target, hidden, "--data", data,
                                                              expect=1),
                    "install --new: an app's files that aren't its base")
        self.expect(not os.path.exists(target), "install --new: an app's files that aren't its base were written")


def parse_arguments(args):
    """Reads the command line: (the build folder, whether to leave out what draws). Exits with the usage on anything
    else."""
    build, headless = os.path.join(ROOT, "build"), False
    while args:
        arg = args.pop(0)
        if arg == "--build" and args:
            build = args.pop(0)
        elif arg == "--headless":
            headless = True
        else:
            sys.exit(__doc__)
    return build, headless


def check_templates(checker, headless):
    """Checks, formats, renders and tests every template, and round-trips a history. Returns the screens."""
    templates = template_files("*.screen.lisp")
    for path in templates:
        checker.check(path)  # a program: fmt lays out data only
        twin = path.replace(os.sep + "lisp" + os.sep, os.sep + "json" + os.sep).replace(".screen.lisp", ".screen.json")
        if os.path.exists(twin):  # its version in JSON
            checker.check(twin)
            checker.format(os.path.basename(os.path.dirname(os.path.dirname(path))), twin)
    for screens, scenario in [] if headless else render_scenarios():
        path = os.path.normpath(os.path.join(screens, scenario["screen"]))
        # The templates' first frames: scenarios that expect a picture before any step, on a shipped template
        if "image" in scenario["steps"][0].get("expect", {}) and os.path.dirname(path) in TEMPLATE_FOLDERS:
            checker.render(screens, scenario, path)
    for path in scenario_files():
        checker.test(path)
    checker.history(os.path.join(KANBAN, KANBAN_SCREEN))
    return templates


def main():
    """Runs every check and prints the failures; exits with 1 if there is one."""
    build, headless = parse_arguments(sys.argv[1:])
    with tempfile.TemporaryDirectory(prefix="affrescoui-cli-") as scratch:
        checker = Checker(build, scratch)
        templates = check_templates(checker, headless)

        checker.run("check", expect=2)                                  # no file
        checker.run("render", templates[0], expect=2)                  # no -o
        checker.run("nonsense", expect=2)
        checker.run("check", os.path.join(scratch, "missing.json"), expect=3)
        broken = os.path.join(scratch, "broken.json")
        with open(broken, "w", encoding="utf-8") as file:
            file.write('{ "version": 2, ')
        checker.run("fmt", broken, expect=1)
        checker.expect(json.loads(checker.run("check", broken, "--json", expect=1))["problems"][0]["source"] == "json",
                       "check: a file that isn't JSON")
        broken_lisp = os.path.join(scratch, "broken.screen.lisp")
        with open(broken_lisp, "w", encoding="utf-8") as file:
            file.write('{:version 2\n :root (row #a')
        problems = json.loads(checker.run("check", broken_lisp, "--json", expect=1))["problems"]
        checker.expect(problems[0]["source"] == "lisp" and "line 2, column 15" in problems[0]["message"],
                       f"check: a Lisp file that isn't a value: {problems}")
        checker.run("convert", broken_lisp, expect=1)
        # What only building rejects: a property the node's type doesn't have, inside a program the schema can't see
        unbuilt = os.path.join(scratch, "unbuilt.screen.lisp")
        with open(unbuilt, "w", encoding="utf-8") as file:
            file.write('(ns unbuilt)\n(defscreen main (panel#all (panel#box :gap 8)))\n')
        problems = json.loads(checker.run("check", unbuilt, "--json", expect=1))["problems"]
        checker.expect(any(problem["source"] == "format" and "root.children[0].gap" in problem["message"]
                           for problem in problems), f"check: a property building rejects: {problems}")
        checker.run("convert", broken, "--to", "yaml", expect=2)
        checker.long_pattern_input()
        checker.packages()
        checker.strings()
        checker.strings_split()
        checker.policy_roles()
        checker.policy_runs()
        checker.lisp_documents()
        checker.lisp_language()
        checker.sources()
        if not headless:
            checker.render_reaches_nobody()
            checker.insert_without_text()
            checker.render_app_folder()
            checker.render_size_images()
            checker.check_part()
            checker.test_locale()
            checker.fontless_text()
            large = os.path.join(scratch, "large.png")  # 9000 x 2 = 18,000 pixels: refused before it allocates
            checker.run("render", templates[0], "-o", large, "--size", "9000x100", "--scale", "2", expect=3)
            checker.expect(not os.path.exists(large), "render: a frame too large to draw left a file")

    for failure in checker.failures:
        print(f"FAILED  {failure}")
    print(f"{len(templates)} templates, {checker.passed} checks passed, {len(checker.failures)} failed")
    sys.exit(1 if checker.failures else 0)


if __name__ == "__main__":
    main()
