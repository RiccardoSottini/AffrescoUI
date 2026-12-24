"""Use, and the strip itself: Mod+T opens it, offering exactly the tools the app can use; Mod+V chooses Use; Escape
from Use closes it; a chord of a tool the strip doesn't offer turns nothing on."""

from common import KEYS, Check, Verdict, standard_checks

NAME = "Use"


def offered(app):
    """Use is always offered."""
    return True


def scenarios(app):
    """The strip opened, Use chosen, and closed with Escape; and the strip opened with Mod+Shift+T, which no text
    field takes."""
    return [
        {"name": "strip", "meta": {"opened": "mod+t"},
         "steps": [{"wait": 16}, {"key": "mod+t"}, {"wait": 16}, {"key": "mod+v"}, {"wait": 16},
                   {"key": "escape"}, {"wait": 16}]},
        {"name": "strip-shift", "meta": {"opened": "mod+shift+t"},
         "steps": [{"wait": 16}, {"key": "mod+shift+t"}, {"wait": 16}, {"key": "escape"}, {"wait": 16}]},
    ]


def judge(app, meta, run, expected=None):
    """Whether the strip opened, offered what it should, and closed.

    :param expected: each tool's name and whether it should be offered (None: the sweep can't tell).
    """
    verdict = Verdict("nothing")
    standard_checks(run, NAME, verdict)
    shown = run.offered()
    if shown is None:
        verdict.outcome = "not offered"
        verdict.reason = f"{meta['opened']} opened no strip"
        verdict.checks.append(Check(meta["opened"] != "mod+shift+t", "Mod+Shift+T opens the strip", must=True))
        verdict.checks.append(Check(False, f"{meta['opened']} opens the strip (a text field may have the keys)"))
        return verdict
    verdict.outcome = "chooser"
    verdict.reason = "offers " + ", ".join(shown)
    for tool, should in (expected or {}).items():
        if should is None or tool not in KEYS:
            continue
        has = tool in shown
        verdict.checks.append(Check(has == should, f"{tool} {'is' if should else 'is not'} offered"
                                                   f" (the strip {'offers' if has else 'leaves out'} it)"))
    verdict.checks.append(Check("Use" in shown, "Use is always offered", must=True))
    verdict.checks.append(Check(not run.final().get("strip"), "Escape from Use closes the strip", must=True))
    return verdict
