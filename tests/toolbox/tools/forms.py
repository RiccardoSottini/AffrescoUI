"""Forms (Mod+F): offered only when the app has forms; it opens the form chooser at once (Auto, each form, Full),
and choosing one shows that form without a revision (the person's pin, beside the document)."""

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
    return found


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
    verdict.checks.append(Check(not run.commits, "choosing a form lands no revision", must=True))
    return verdict
