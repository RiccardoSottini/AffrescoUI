"""Lens (Mod+L): the person points at a part and clicks; the lens chooser opens over the collection there, with
Original and the lenses that collection can take, never over a part that shows no list (the root, a hidden or
off-screen repeat). A lens chosen is the person's view, beside the document: it never lands a revision."""

from common import Check, Verdict, choose_tool, leave, standard_checks

NAME = "Lens"


def offered(app):
    """Lens is offered in every app (the host has a chooser for every window)."""
    return True


def scenarios(app):
    """For each part: point, click, and if the chooser opened, choose the next lens with Right and Enter."""
    found = []
    for target in app.targets:
        steps = choose_tool(NAME, app.opener) + [target.step("move"), {"wait": 16}, target.step("click"), {"wait": 32},
                                     {"key": "right"}, {"key": "enter"}, {"wait": 64}] + leave()
        keys = sum(step.get("wait", 0) for step in steps[:steps.index({"key": "right"})])
        found.append({"name": f"point-{target.selector[1:]}-{target.nth}", "steps": steps,
                      "meta": {"target": target.selector, "depth": target.depth, "kind": target.kind,
                               "inside": target.collection or target.holds, "type": target.type, "keys": keys}})
    return found


def judge(app, meta, run, expected=None):
    """Whether the chooser opened where it should, with sensible options, and no revision landed. Only a chooser
    the click opened counts: one that opens with the keys after it is the keyboard's pointing."""
    if run.unplayable():
        return Verdict("unplayable", run.unplayable())
    choosers = run.choosers()
    opened = next((entry.get("ms", 0) for entry in run.timeline if entry.get("choosing")), None)
    if choosers and opened is not None and opened >= meta.get("keys", float("inf")):
        # The click offered nothing ("No list here") and the pick stayed: Right and Enter were the keyboard's, which
        # points at the first list on screen
        choosers = []
    verdict = Verdict("chooser" if choosers else "nothing", " / ".join(", ".join(c) for c in choosers))
    standard_checks(run, NAME, verdict)
    verdict.checks.append(Check(not run.commits, "a lens chosen lands no revision", must=True))
    if not choosers:
        if meta["kind"] in ("collection", "repeat"):
            verdict.checks.append(Check(False, f"no lens is offered on {meta['target']}, a list"))
        return verdict
    options = choosers[0]
    verdict.checks.append(Check(bool(options) and options[0] == "Original", "the chooser starts with Original"))
    verdict.checks.append(Check(len(options) > 1, "the chooser offers a lens besides Original"))
    if not meta["inside"]:
        verdict.checks.append(Check(False, f"a lens opened over {meta['target']}, which neither is in nor "
                                           "holds a collection `affrescoui shapes` lists"))
    return verdict
