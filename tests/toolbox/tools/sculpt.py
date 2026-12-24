"""Sculpt (Mod+S): every part is pointed at, then moved by a drag to its next sibling and into another container, moved
one place with Alt+Right and into the next container of its kind with Alt+Shift+Right, put away with Shift+Delete,
removed with Delete, and resized by its right or bottom handle where its size is written in the document. The first
parts are also cut out with Mod+Enter (the runner has no portals, so a note says it can't be) and reached with Tab.
Each gesture lands as one revision in the person's name (undone exactly), or is refused with a note that says why, or
goes to the assistant; the app's top part is never moved, removed or put away."""

import re

from common import Check, Verdict, choose_tool, classify, leave, standard_checks

NAME = "Sculpt"
# The container types a part can be dragged into
HOLDERS = {"panel", "row", "column", "stack", "grid", ""}
# How many of the first parts are also cut out and reached with Tab
FIRST = 3


def root_id(app):
    """The id of the app's top part, or ""."""
    for key in ("root", "layout", "body"):
        if isinstance(app.document.get(key), dict):
            return app.document[key].get("id", "")
    return ""


def node_at(document, pointer):
    """The node at a JSON pointer of the built document, or None."""
    node = document
    for segment in pointer.split("/")[1:]:
        segment = segment.replace("~1", "/").replace("~0", "~")
        if isinstance(node, list) and segment.isdigit() and int(segment) < len(node):
            node = node[int(segment)]
        elif isinstance(node, dict) and segment in node:
            node = node[segment]
        else:
            return None
    return node


def written(value):
    """Whether a width or height is the document's to write: a number of units, or a percentage."""
    return isinstance(value, (int, float)) and not isinstance(value, bool) or (
        isinstance(value, str) and re.fullmatch(r"\d+(\.\d+)?(px|%)?", value.strip()) is not None)


def container_for(app, target):
    """A part elsewhere in the tree a drag can drop the target into: a container that is neither inside it, around it,
    nor its own parent; or None."""
    parent = target.pointer.rsplit("/children/", 1)[0]
    for other in app.targets:
        if other.type not in HOLDERS or other.kind == "repeat" or not other.pointer:
            continue
        if other.pointer.startswith(target.pointer) or target.pointer.startswith(other.pointer) or \
                other.pointer == parent:
            continue
        node = node_at(app.document, other.pointer)
        if isinstance(node, dict) and "repeat" not in node:
            return other
    return None


def offered(app):
    """Sculpt is offered in every app."""
    return True


def scenarios(app):
    """The gestures per part, as the module's brief says."""
    found = []
    width, height = app.window_size()
    for index, target in enumerate(app.targets):
        start = choose_tool(NAME, app.opener) + [target.step("move"), {"wait": 16}]
        gestures = {"key-tuck": [{"key": "shift+delete"}, {"wait": 32}],
                    "key-remove": [{"key": "delete"}, {"wait": 32}],
                    "key-move": [{"key": "alt+right"}, {"wait": 32}],
                    "key-hop": [{"key": "alt+shift+right"}, {"wait": 32}]}
        if index < FIRST:
            gestures["key-cut"] = [{"key": "mod+enter"}, {"wait": 32}]
            gestures["tab-tuck"] = [{"key": "tab"}, {"wait": 16}, {"key": "shift+delete"}, {"wait": 32}]
        if target.siblings:
            to = {"to": target.siblings[0], "ms": 200, "moves": 6}
            gestures["drag"] = [target.step("drag", **to), {"wait": 32}]
        into = container_for(app, target)
        if into:
            to = {"to": into.selector, "ms": 200, "moves": 6, **({"toNth": into.nth} if into.nth else {})}
            gestures["drag-into"] = [target.step("drag", **to), {"wait": 32}]
        node = node_at(app.document, target.pointer) if target.pointer else None
        edge = ""
        if isinstance(node, dict) and written(node.get("width")):
            edge = "right edge"
        elif isinstance(node, dict) and written(node.get("height")):
            edge = "bottom edge"
        if edge:
            handle = {"role": "separator", "name": f"Resize from the {edge}"}
            to = [width * 0.5, height * 0.5]
            gestures["resize"] = [{"drag": handle, "to": to, "ms": 200, "moves": 6}, {"wait": 32}]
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
    on = "Sculpt" in run.seen("tool")
    verdict.checks.append(Check(on, "Mod+T, Mod+S turns Sculpt on"))
    top = str(root_id(app))
    # The part the gesture acted on: the word after the verb ("moved X into Y": X, never Y)
    acted = re.match(r"Sculpt: (?:moved|removed|tucked|put away|resized) ([\w-]+)", reason)
    if outcome == "landed" and top and acted and acted.group(1) == top:
        verdict.checks.append(Check(False, f"the app's top part is neither moved, removed nor put away ({reason})",
                                    must=True))
    if meta.get("gesture") == "key-cut":
        verdict.checks.append(Check(outcome != "landed", "a cut out is a portal, never a revision", must=True))
    if outcome == "nothing" and on:  # with Sculpt never on (an editor has the keys), the check above says so
        verdict.checks.append(Check(False, "a gesture lands or is refused with a reason the window shows: neither"))
    return verdict
