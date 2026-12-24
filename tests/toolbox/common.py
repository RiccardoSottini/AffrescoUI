"""What every tool module of the Toolbox sweep shares: an app as the sweep sees it, the parts to point at, the
steps that choose a tool and leave it, and the reading of what a scenario did (the runner's line).

A tool module (tools/<tool>.py) has:

- ``NAME``: the tool's name as the strip shows it ("Sculpt");
- ``offered(app)``: whether the strip should offer it in that app (True, False, or None when the sweep can't tell);
- ``scenarios(app)``: the scenarios it plays there, each a dict ``{"name", "steps", "meta"}`` (meta is the module's
  own, given back to ``judge``);
- ``judge(app, meta, run)``: what the scenario showed, as a Verdict.

A check marked "must" is an invariant of the Toolbox: when it fails, the smoke entry fails. Anything else found is a
finding: reported, never asserted.
"""

import json
import re
from dataclasses import dataclass, field
from pathlib import Path

# The keys that choose each tool (with Mod), as the strip offers them after the Layers and Wire removal
KEYS = {"Use": "v", "Ask": "a", "Sculpt": "s", "Lens": "l", "Forms": "f", "Cut out": "c", "Draw": "d", "Style": "p"}
# The person's name in the history: the author of a gesture's revision
PERSON = "user"
# The most parts a tool points at in one app and notation: past it, the rest are named in the report as left out
MAX_TARGETS = 24


@dataclass
class Target:
    """A part to point at: a node with an id, as a scenario target names it."""

    selector: str  # "#id"
    type: str  # the node's type ("button", "column", ...), or "" when the node has none
    depth: int  # how deep it is in the tree, the root being 0
    kind: str  # why it was chosen: "node", "collection" or "repeat"
    nth: int = 0  # which of the nodes with that id (a repeat's first row is 0)
    siblings: list = field(default_factory=list)  # the ids of the nodes beside it, in order, for a move
    collection: str = ""  # the address (a JSON pointer) of the collection it is in, as `affrescoui shapes` gives it
    pointer: str = ""  # its own JSON pointer in the built document
    holds: bool = False  # whether a collection is inside it (or is it)

    def step(self, action, **more):
        """A step that acts on this part.

        :param action: "move", "click", ...
        :param more: more keys of the step.
        :return: the step.
        """
        step = {action: self.selector, **more}
        if self.nth:
            step["nth"] = self.nth
        return step


@dataclass
class App:
    """One app in one notation, as the sweep plays it."""

    name: str  # its folder in examples/
    notation: str  # "json" or "lisp"
    screen: Path  # its entry screen
    document: dict  # the tree it builds (`affrescoui run --print`)
    collections: list  # what `affrescoui shapes --json` lists
    targets: list  # the parts to point at
    left_out: int = 0  # parts not shown, or past MAX_TARGETS
    under_strip: int = 0  # parts shown under the strip where it opens: left out too
    load_errors: list = field(default_factory=list)  # errors logged as it loads, before any tool: not a tool's
    opener: str = "mod+t"  # the chord that opens the strip there ("mod+shift+t" where the app takes Mod+T)

    @property
    def label(self):
        """Its name and notation, as the report shows them: "flow/json"."""
        return f"{self.name}/{self.notation}"

    def actions(self):
        """The names of the document's actions."""
        actions = self.document.get("actions")
        return set(actions) if isinstance(actions, dict) else set()

    def window_size(self):
        """The window's size as the document asks for it (800 by 600 without)."""
        window = self.document.get("window") if isinstance(self.document.get("window"), dict) else {}
        return int(window.get("width", 800)), int(window.get("height", 600))


@dataclass
class Check:
    """One thing a scenario was checked for."""

    passed: bool
    text: str  # what was checked, and what was seen when it failed
    must: bool = False  # an invariant: a failure fails the smoke entry


@dataclass
class Verdict:
    """What a tool's scenario showed."""

    outcome: str  # "landed", "refused", "asked", "proposed", "nothing", "chooser", "not offered", "unplayable"
    reason: str = ""  # a refusal's reason, a chooser's options, why it couldn't be played
    checks: list = field(default_factory=list)  # Check, each


def choose_tool(tool, mods_open="mod+t"):
    """The steps that open the strip and choose a tool, as the person does.

    :param tool: its name (KEYS).
    :param mods_open: the chord that opens the strip.
    :return: the steps.
    """
    return [{"key": mods_open}, {"wait": 16}, {"key": "mod+" + KEYS[tool]}, {"wait": 16}]


def leave():
    """The steps that leave any tool and close the strip: Escape three times (a choice or a drag, the tool, the
    strip), each read."""
    return [{"key": "escape"}, {"wait": 16}, {"key": "escape"}, {"wait": 16}, {"key": "escape"}, {"wait": 16}]


class Run:
    """What one scenario did: the runner's line, read."""

    def __init__(self, line, load_errors=()):
        """:param line: the runner's line, as a dict, or None when the runner never wrote one (a hang or a crash).
        :param load_errors: the errors the app logs as it loads, left out of errors()."""
        self.load_errors = set(load_errors)
        self.line = line or {}
        self.missing = line is None
        self.timeline = self.line.get("timeline", [])
        self.commits = self.line.get("commits", [])
        self.failures = self.line.get("failures", [])
        self.log = self.line.get("log", [])

    def problem(self):
        """The first failure's problem, or ""."""
        return self.failures[0]["problem"] if self.failures else ""

    def unplayable(self):
        """Why a step couldn't be played because its part isn't there (not shown, not built), or "": the part is
        left out, not a finding."""
        problem = self.problem()
        if re.search(r"no (shown )?node|isn't shown|is not shown|not found|no such", problem):
            return problem
        return ""

    def errors(self):
        """The screen's errors and the log's errors: a failure that isn't a part missing, and the logged errors."""
        found = [f["problem"] for f in self.failures if not self.unplayable()]
        found += [line for line in self.log if line.startswith("error:") and line not in self.load_errors]
        return found

    def seen(self, key):
        """Every value the timeline had for a key, in order, without repeats in a row."""
        values = []
        for entry in self.timeline:
            if key in entry and (not values or values[-1] != entry[key]):
                values.append(entry[key])
        return values

    def ever(self, key):
        """Whether the timeline ever had a true value for a key."""
        return any(entry.get(key) for entry in self.timeline)

    def offered(self):
        """The tools the strip offered the first time it showed, or None if it never showed."""
        for entry in self.timeline:
            if entry.get("strip") and entry.get("offered"):
                return entry["offered"]
        return None

    def final(self):
        """The timeline's last entry."""
        return self.timeline[-1] if self.timeline else {}

    def choosers(self):
        """The options of every choice that opened, as lists of names, in order, without repeats in a row."""
        seen = []
        for entry in self.timeline:
            if "chooser" in entry:
                names = [e["name"] for e in entry["chooser"] if e.get("role") == "option"]
                if names and (not seen or seen[-1] != names):
                    seen.append(names)
        return seen

    def chooser_texts(self):
        """Every name a choice showed (options, chips and caption), joined."""
        texts = []
        for entry in self.timeline:
            for element in entry.get("chooser", []):
                if element.get("name") and element["name"] not in texts:
                    texts.append(element["name"])
        return texts

    def asked_assistant(self):
        """Whether the assistant's state changed once a tool was on: the gesture went to the assistant as a request."""
        on = False
        for entry in self.timeline:
            on = on or entry.get("tool") not in (None, "Use")
            if on and any("assistant" in key for key in entry.get("stateChanged", [])):
                return True
        return False

    def notes(self):
        """Every sculpting note shown, in order."""
        return self.seen("sculptNote")

    def landed_by_person(self):
        """The commits that landed, and whether every one is the person's."""
        return self.commits, all(commit.get("author") == PERSON for commit in self.commits)


def standard_checks(run, tool, verdict):
    """The invariants every tool's scenario holds, added to a verdict: it played to its end (no hang, no crash), no
    error came, a gesture is one revision in the person's name or none, undo restores the document, and Escape left
    every tool.

    :param run: the scenario's Run.
    :param tool: the tool's name.
    :param verdict: the Verdict, which gets the checks.
    """
    checks = verdict.checks
    if run.missing:
        checks.append(Check(False, "the runner wrote no line: it hung or crashed in this scenario", must=True))
        return
    errors = run.errors()
    checks.append(Check(not errors, "no error in the screen or the log" + (f": {errors[0]}" if errors else "")))
    commits, theirs = run.landed_by_person()
    checks.append(Check(theirs, "every revision is the person's: " + ", ".join(
        f"{c.get('author')}: {c.get('message')}" for c in commits), must=True))
    checks.append(Check(len(commits) <= 1, f"one gesture is at most one revision (saw {len(commits)})", must=True))
    undo = run.line.get("undo")
    if commits and undo:
        detail = "" if undo.get("restores") else f": {json.dumps(undo.get('difference'))[:300]}"
        checks.append(Check(bool(undo.get("restores")), "reverting the gesture restores the document" + detail,
                            must=True))
    final = run.final()
    left = final.get("tool") == "Use" and not any(final.get(k) for k in ("picking", "choosing", "sketching",
                                                                         "sculpting"))
    checks.append(Check(left, f"Escape leaves {tool}: at the end the tool is {final.get('tool')}"
                              f"{', a choice is open' if final.get('choosing') else ''}"
                              f"{', a pick runs' if final.get('picking') else ''}", must=True))
    if final.get("question"):
        checks.append(Check(False, f"a question is left open: {final['question']}"))


def classify(run):
    """The outcome of a gesture from what the scenario showed: a revision landed, a proposal waits, a note refused it,
    or nothing happened.

    :param run: the scenario's Run.
    :return: (outcome, reason).
    """
    if run.commits:
        return "landed", run.commits[-1].get("message", "")
    if run.line.get("proposals"):
        return "proposed", run.line["proposals"][-1].get("message", "")
    notes = [n for n in run.notes() if n]
    texts = run.chooser_texts()
    said = notes[-1] if notes else ""
    for text in texts:  # a note shown as a choice of its own (Style's "OK")
        if len(text) > 30:
            said = text
    if said and re.search(r"assistant|ask", said, re.IGNORECASE):
        return "asked", said
    if run.asked_assistant():
        return "asked", "the assistant's state changed: the gesture went to it"
    if said:
        return "refused", said
    return "nothing", ""
