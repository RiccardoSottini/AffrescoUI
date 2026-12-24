"""Style (Mod+P): the person points at a part and clicks; the style chooser opens by it with its chips (Translucent,
Elevation, Momentum for a part that can be dragged, Corners, Opacity, and the theme's padding, gap, text size and text
colour where they apply) and Reset; turning the first chip and Apply lands one revision in the
person's name, written where the part is written, or goes to the assistant, or says why not."""

from common import Check, Verdict, choose_tool, classify, leave, standard_checks

NAME = "Style"
# Style at most this many parts per app
MOST = 12


def offered(app):
    """Style is offered in every app."""
    return True


def scenarios(app):
    """For each of the first parts: point, click, turn the first chip (Tab, Space), back to Apply and Enter."""
    found = []
    for target in app.targets[:MOST]:
        steps = choose_tool(NAME, app.opener) + [target.step("move"), {"wait": 16}, target.step("click"), {"wait": 96},
                                     {"key": "tab"}, {"key": "space"}, {"key": "shift+tab"}, {"key": "enter"},
                                     {"wait": 64}] + leave()
        found.append({"name": f"apply-{target.selector[1:]}-{target.nth}", "steps": steps,
                      "meta": {"target": target.selector, "depth": target.depth}})
    return found


def judge(app, meta, run, expected=None):
    """Whether the chooser opened with its chips, and what Apply did."""
    if run.unplayable():
        return Verdict("unplayable", run.unplayable())
    outcome, reason = classify(run)
    texts = run.chooser_texts()
    verdict = Verdict(outcome, reason)
    standard_checks(run, NAME, verdict)
    opened = bool(run.choosers())
    verdict.checks.append(Check(opened, "a click opens the style chooser by the part"))
    if opened:
        chips = [chip for chip in ("Translucent", "Elevation") if any(chip in text for text in texts)]
        verdict.checks.append(Check(len(chips) == 2, f"the chooser has Translucent and Elevation (it shows "
                                                     f"{', '.join(texts[:8])})"))
        tokens = [chip for chip in ("Corners", "Opacity") if any(chip in text for text in texts)]
        verdict.checks.append(Check(len(tokens) == 2, "the chooser has Corners and Opacity from the theme"))
        verdict.checks.append(Check(any(text == "Reset" for text in texts), "the chooser offers Reset"))
        if outcome == "nothing":
            verdict.checks.append(Check(False, "Apply lands, asks or says why not: it did none"))
    return verdict
