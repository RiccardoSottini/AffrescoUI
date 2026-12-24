"""Forms (Mod+F): offered only when the app has forms; it opens the form chooser at once (Auto, each form, Full),
and choosing one shows that form without a revision (the person's pin, beside the document). Mod+Alt with an arrow
steps the marked option (a live look), and Escape puts the pin back."""

import re

from common import Check, Verdict, choose_tool, leave, standard_checks

NAME = "Forms"


def offered(app):
    """Only when the document has forms."""
    forms = app.document.get("forms")
    return bool(forms)


def scenarios(app):
    """The chooser opened and closed; then each option chosen in turn (Right, then Enter)."""
    if not offered(app):
        return []
    count = len(app.document.get("forms")) + 2  # Auto, the forms, Full
    found = [{"name": "open", "meta": {"option": None}, "steps": choose_tool(NAME, app.opener) + [{"wait": 16}] + leave()}]
    for option in range(1, min(count, 6)):
        steps = choose_tool(NAME, app.opener) + [{"key": "right"}] * option + [{"key": "enter"}, {"wait": 64}] + leave()
        found.append({"name": f"choose-{option}", "meta": {"option": option}, "steps": steps})
    stepped = [{"key": "mod+alt+right"}, {"wait": 64}] * 2 + [{"key": "escape"}, {"wait": 64}]
    found.append({"name": "stepped", "meta": {"option": None, "stepped": True},
                  "steps": choose_tool(NAME, app.opener) + [{"wait": 16}] + stepped + leave()})
    return found


def marked(run):
    """The options marked as the chooser was shown, in order, without repeats in a row."""
    seen = []
    for entry in run.timeline:
        names = [e["name"] for e in entry.get("chooser", []) if e.get("role") == "option" and e.get("selected")]
        if names and (not seen or seen[-1] != names[0]):
            seen.append(names[0])
    return seen


def judge(app, meta, run, expected=None):
    """Whether the chooser opened with Auto and Full, and choosing landed no revision."""
    choosers = run.choosers()
    verdict = Verdict("chooser" if choosers else "nothing", ", ".join(choosers[0]) if choosers else "")
    standard_checks(run, NAME, verdict)
    verdict.checks.append(Check(bool(choosers), "Mod+F opens the form chooser"))
    if choosers:
        options = choosers[0]
        verdict.checks.append(Check(options[:1] == ["Auto"] and options[-1:] == ["Full"],
                                    f"the chooser offers Auto, the forms, Full (it offers {', '.join(options)})"))
    first = next(iter((app.document.get("forms") or {}).values()), {})
    sized = re.fullmatch(r"\{\{[\s()]*window\.(width|height)\s*[<>]=?\s*\d+[\s()]*\}\}", str(first.get("when", "")))
    if sized and choosers:
        verdict.checks.append(Check(any(" wide" in name or " tall" in name for name in choosers[0]),
                                    "the first form, shown at a window size, is named with it"))
    if meta.get("stepped") and choosers:
        verdict.checks.append(Check(len(marked(run)) >= 2,
                                    f"Mod+Alt+Right steps the marked option (marked: {', '.join(marked(run))})"))
    verdict.checks.append(Check(not run.commits, "choosing a form lands no revision", must=True))
    return verdict
