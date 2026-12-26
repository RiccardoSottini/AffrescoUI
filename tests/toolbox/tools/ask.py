"""Ask (Mod+A): offered only with an assistant (an action "assistant.point"); the person points at a part and
clicks, the part goes to the assistant as a pick, and the tool is Use again. Shift+click adds a part and keeps the
pointing on; the plain click after it sends them all."""

from common import Check, Verdict, choose_tool, leave, standard_checks

NAME = "Ask"
# Ask at most this many parts per app: each one opens the assistant the same way
MOST = 8


def offered(app):
    """Only with an assistant to ask."""
    return "assistant.point" in app.actions()


def scenarios(app):
    """For each of the first parts: point, click, then leave."""
    if not offered(app):
        return []
    found = []
    for target in app.targets[:MOST]:
        steps = choose_tool(NAME, app.opener) + [target.step("move"), {"wait": 16}, target.step("click"), {"wait": 64}]
        found.append({"name": f"point-{target.selector[1:]}-{target.nth}", "steps": steps + leave(),
                      "meta": {"target": target.selector, "depth": target.depth}})
    several = app.targets[:3]
    if len(several) == 3:
        steps = choose_tool(NAME, app.opener)
        for index, target in enumerate(several):
            more = {"mods": "shift"} if index < 2 else {}
            steps += [target.step("move"), {"wait": 16}, target.step("click", **more), {"wait": 64}]
        found.append({"name": "point-several", "steps": steps + leave(), "meta": {"several": True}})
    return found


def judge(app, meta, run, expected=None):
    """Whether the pick ran, ended with the click, and Ask went back to Use."""
    if run.unplayable():
        return Verdict("unplayable", run.unplayable())
    verdict = Verdict("asked" if run.ever("picking") else "nothing")
    standard_checks(run, NAME, verdict)
    verdict.checks.append(Check(run.ever("picking"), "Ask lets the person point (a pick runs)"))
    after = [entry for entry in run.timeline if entry.get("picking")]
    if after:
        ended = run.timeline.index(after[-1]) + 1 < len(run.timeline)
        verdict.checks.append(Check(ended, "the click ends the pointing"))
    if meta.get("several"):
        clicks = [entry for entry in run.timeline if "picking" in entry]
        kept = any(entry.get("picking") for entry in clicks[1:])
        verdict.checks.append(Check(kept, "Shift+click keeps the pointing on for another part"))
    verdict.checks.append(Check(not run.commits, "pointing for the assistant lands no revision by itself"))
    return verdict
