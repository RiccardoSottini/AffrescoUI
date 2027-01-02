#!/usr/bin/env python3
"""Serves the Osteria example, which records what is asked of it, and tries a change to the example on those calls.

    python3 tests/server/evidence_osteria.py build/affrescoui

The program answers its own recorded calls as it did; one whose bills are twice as high doesn't, and the line that says
so runs that failure again. Nothing private is in the file, and --no-record leaves no file. Only the loopback address is
used, and a copy of the example whose kitchen never closes.
"""

from __future__ import annotations

import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from serve_osteria import GIVEN, HOURS, PATIENCE, ROOT, Live, Serving, command

PRIVATE = "Ada Lovelace"  # what the staff's :private name holds
LINE_SUM = "(* (:count %) (:price %))"
CALLS = 6  # what evening() asks


def copy(folder: Path, name: str) -> Path:
    """A copy of the example whose kitchen never closes. @return Its folder."""
    app = folder / name / "osteria"
    shutil.copytree(ROOT / "examples" / "osteria", app)
    rewrite(app / "server" / "orders" / "middleware.lisp", HOURS, "(<= 0 (hour (now)) 23)")
    return app


def rewrite(file: Path, old: str, new: str) -> None:
    """Writes a part of a file anew."""
    text = file.read_text(encoding="utf-8")
    assert old in text, f"{file.name} is written differently now"
    file.write_text(text.replace(old, new), encoding="utf-8")


def evening(program: str, app: Path, folder: Path, *more: str) -> None:
    """A table reads the menu and orders, and the kitchen begins."""
    given = folder / "given.lisp"
    given.write_text(GIVEN.replace('"Ada"', f'"{PRIVATE}"'), encoding="utf-8")
    answers = app / "infrastructure" / "cases" / "printer.answers.lisp"
    serving = Serving(program, app, "--given", str(given), "--answers", str(answers), *more)
    try:
        code = command(program, "grant", str(app), "--code", "table-7", "--role", "guest", "--name", "table=7")
        token = command(program, "grant", str(app), "--token", "ada")
        guest = Live(serving.port)
        guest.say(type="hello", protocol=1, client="guest", code=code)
        guest.until("welcome")
        guest.say(type="read", id=1, query="menu")
        guest.until("result")
        guest.say(type="run", id=2, command="placeOrder", key="k1",
                  **{"with": {"lines": [{"dish": "dish_carbonara", "count": 2}]}})
        assert guest.until("done")["value"]["total"] == 2800
        kitchen = Live(serving.port)
        kitchen.say(type="hello", protocol=1, client="kitchen", token=token)
        kitchen.until("welcome")
        kitchen.say(type="read", id=1, query="kitchenBoard")
        line = kitchen.until("result")["value"][0]["id"]
        kitchen.say(type="run", id=2, command="moveLine", key="k2", **{"with": {"line": line}})
        kitchen.until("done")
        guest.say(type="run", id=3, command="cancelLine", key="k3", **{"with": {"line": line}})
        refused = guest.hear()
        assert refused and refused.get("rule") == "cookedIsCooked", refused
        guest.say(type="read", id=4, query="tableOrder")
        assert guest.until("result")["value"]["total"] == 2800
        serving.stop()
    finally:
        serving.process.kill()


def evidence(program: str, app: Path, *more: str) -> tuple[int, str]:
    """What `affrescoui evidence` says. @return Its exit code, and its text."""
    done = subprocess.run([program, "evidence", str(app), *more], capture_output=True, text=True, timeout=PATIENCE,
                          check=False)
    assert done.returncode in (0, 1), done.stderr
    return done.returncode, done.stdout


def main() -> int:
    """Serves, and tries a change."""
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    program = str(Path(sys.argv[1]).resolve())
    with tempfile.TemporaryDirectory() as made:
        folder = Path(made)
        app = copy(folder, "now")
        evening(program, app, folder)
        calls = app / "osteria.calls.sqlite"
        kept = b"".join(file.read_bytes() for file in app.glob("osteria.calls.sqlite*"))
        assert b"placeOrder" in kept and PRIVATE.encode() not in kept, "what is recorded"
        records = b"".join(file.read_bytes() for file in app.glob("osteria.sqlite*") if file.is_file())
        assert PRIVATE.encode() in records, "the example keeps no private name now"

        code, said = evidence(program, app, "--runs", str(calls), "--only", "replay")
        assert code == 0 and f"{CALLS} recorded calls asked again: {CALLS} answered as before" in said, said

        dearer = copy(folder, "dearer")
        rewrite(dearer / "server" / "orders" / "service.lisp", LINE_SUM, "(* 2 (:count %) (:price %))")
        change = ("--before", str(app), "--runs", str(calls))
        code, said = evidence(program, dearer, *change, "--only", "replay")
        assert code == 1 and "broken" in said and "5600" in said, said
        print(said)
        line = re.search(r"again: (replay \{.*\})", said)
        assert line, said
        code, once = evidence(program, dearer, *change, "--again", line[1])
        assert code == 1 and "5600" in once, once
        code, once = evidence(program, app, "--runs", str(calls), "--again", line[1])
        assert code == 0, once

        silent = copy(folder, "silent")
        evening(program, silent, folder, "--no-record")
        assert not list(silent.glob("*.calls.*")), "--no-record leaves no file"
    print("what was asked of the example was recorded, and tried on a change")
    return 0


if __name__ == "__main__":
    sys.exit(main())
