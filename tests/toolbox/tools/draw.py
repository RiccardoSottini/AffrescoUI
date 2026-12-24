"""Draw (Mod+D): offered only when the app's assistant takes a drawing (an action "assistant.draw"); the person
draws a box, an arrow, a cross or a tick, Enter ends the drawing, it goes to the assistant, and the tool is Use again."""

from common import Check, Verdict, choose_tool, leave, standard_checks

NAME = "Draw"


def offered(app):
    """Only when the assistant takes a drawing."""
    return "assistant.draw" in app.actions()


def shapes(width, height):
    """A box, an arrow, a cross and a tick over the window's middle, in window units."""
    x, y, w, h = width * 0.3, height * 0.3, width * 0.4, height * 0.3
    box = [[x, y], [x + w, y], [x + w, y + h], [x, y + h], [x, y]]
    arrow = [[x, y + h], [x + w * 0.5, y + h * 0.5], [x + w, y]]
    down = [[x + w * 0.4, y + h * 0.4], [x + w * 0.6, y + h * 0.6]]
    up = [[x + w * 0.6, y + h * 0.4], [x + w * 0.4, y + h * 0.6]]
    tick = [[x + w * 0.35, y + h * 0.5], [x + w * 0.45, y + h * 0.65], [x + w * 0.7, y + h * 0.2]]
    return {"box": [box], "arrow": [arrow], "cross": [down, up], "tick": [tick]}


def scenarios(app):
    """Each mark drawn, then Enter; and a drawing cancelled with Escape."""
    if not offered(app):
        return []
    found = []
    for mark, strokes in shapes(*app.window_size()).items():
        steps = choose_tool(NAME, app.opener) + [{"wait": 250}]
        for stroke in strokes:
            steps += [{"stroke": [[round(a, 1), round(b, 1)] for a, b in stroke]}, {"wait": 50}]
        found.append({"name": mark, "meta": {"ends": "enter", "mark": mark},
                      "steps": steps + [{"key": "enter"}, {"wait": 250}] + leave()})
    found.append({"name": "cancelled", "meta": {"ends": "escape"},
                  "steps": choose_tool(NAME, app.opener) + [{"wait": 250}] + leave()})
    return found


def judge(app, meta, run, expected=None):
    """Whether the drawing ran and ended, a cross or a tick named what it strikes, and Draw went back to Use."""
    verdict = Verdict("asked" if run.ever("sketching") else "nothing")
    standard_checks(run, NAME, verdict)
    verdict.checks.append(Check(run.ever("sketching"), "Draw starts a drawing"))
    shown = " ".join(run.seen("sketchShown"))
    words = {"cross": "Not this: ", "tick": "Keep this: "}.get(meta.get("mark"))
    if words:
        verdict.checks.append(Check(words in shown, f"the {meta['mark']} names the part it strikes ({words}...)"))
    verdict.checks.append(Check(not run.commits, "a drawing lands no revision by itself"))
    return verdict
