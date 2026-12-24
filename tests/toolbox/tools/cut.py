"""Cut out (Mod+C): the sweep's runner can't offer it, as the automation module hands the window, not the
application that opens a portal's window. So the sweep checks only that its chord turns nothing on where it isn't
offered, and the report names Cut out as not covered."""

NAME = "Cut out"


def offered(app):
    """Never in the sweep's runner (no portals there)."""
    return False


def scenarios(app):
    """None of its own: the sweep's not-offered check plays its chord."""
    return []


def judge(app, meta, run, expected=None):
    """Not called: it has no scenarios of its own."""
    raise AssertionError("cut has no scenarios")
