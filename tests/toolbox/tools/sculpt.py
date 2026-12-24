"""Sculpt (Mod+S): every part is pointed at, then moved by a drag to its next sibling, moved one place with
Alt+Right, and tucked with Delete. Each gesture lands as one revision in the person's name (undone exactly), or is
refused with a note that says why, or goes to the assistant; the app's top part is never moved or tucked."""

import re

from common import Check, Verdict, choose_tool, classify, leave, standard_checks

NAME = "Sculpt"


def root_id(app):
    """The id of the app's top part, or ""."""
    for key in ("root", "layout", "body"):
        if isinstance(app.document.get(key), dict):
            return app.document[key].get("id", "")
    return ""


def offered(app):
    """Sculpt is offered in every app."""
    return True


def scenarios(app):
    """Three gestures per part: a drag onto its next sibling, Alt+Right, and Delete."""
    found = []
    for target in app.targets:
        start = choose_tool(NAME, app.opener) + [target.step("move"), {"wait": 16}]
        gestures = {"key-tuck": [{"key": "delete"}, {"wait": 32}],
                    "key-move": [{"key": "alt+right"}, {"wait": 32}]}
        if target.siblings:
            to = {"to": target.siblings[0], "ms": 200, "moves": 6}
            gestures["drag"] = [target.step("drag", **to), {"wait": 32}]
        for gesture, steps in gestures.items():
            found.append({"name": f"{gesture}-{target.selector[1:]}-{target.nth}",
                          "meta": {"gesture": gesture, "target": target.selector, "depth": target.depth,
                                   "kind": target.kind, "type": target.type},
                          "steps": start + steps + leave()})
    return found


def judge(app, meta, run, expected=None):
    """What the gesture did, and the invariants."""
    outcome, reason = classify(run)
    verdict = Verdict(outcome, reason)
    if run.unplayable():
        return Verdict("unplayable", run.unplayable())
    standard_checks(run, NAME, verdict)
    verdict.checks.append(Check("Sculpt" in run.seen("tool"), "Mod+T, Mod+S turns Sculpt on"))
    top = "#" + str(root_id(app))
    if outcome == "landed" and re.search(rf"\b{re.escape(top[1:])}\b", reason):
        verdict.checks.append(Check(False, f"the app's top part is neither moved nor tucked ({reason})", must=True))
    if outcome == "nothing":
        verdict.checks.append(Check(False, "a gesture lands or is refused with a reason the window shows: neither"))
    return verdict
