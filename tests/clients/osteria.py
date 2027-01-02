#!/usr/bin/env python3
"""Serves the Osteria example and plays an evening on its two clients, a guest's phone and the kitchen's tablet, in
hidden windows (osteria.cpp).

    python3 tests/clients/osteria.py build/affrescoui_serve build/affrescoui_osteria_clients [folder for pictures]

It serves a copy of the example whose kitchen never closes, on the loopback address only, and stops the server in the
middle to see that the clients come back. Exit code: 0 if everything was as it should be.
"""

from __future__ import annotations

import os
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "server"))
from serve_osteria import GIVEN, Serving, command, open_kitchen  # noqa: E402  pylint: disable=wrong-import-position

HOURS = 600  # seconds: only an evening that hangs takes this long


def evening(program: str, clients: str, folder: Path, pictures: str) -> int:
    """Serves the example, and plays the evening on it. @return The clients' exit code."""
    app = open_kitchen(folder)
    given = folder / "given.lisp"
    given.write_text(GIVEN, encoding="utf-8")
    cases = app / "infrastructure" / "cases"
    answers = ["--answers", str(cases / "payments.answers.lisp"), "--answers", str(cases / "printer.answers.lisp")]
    serving = Serving(program, app, "--given", str(given), *answers)
    playing = None
    try:
        code = command(program, "grant", str(app), "--code", "table-7", "--role", "guest", "--name", "table=7")
        token = command(program, "grant", str(app), "--token", "ada")
        port = serving.port
        playing = subprocess.Popen([clients, f"http://127.0.0.1:{port}", code, token, *([pictures] if pictures else [])],
                                   stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, encoding="utf-8",
                                   env=dict(os.environ, AFFRESCOUI_HIDDEN="1", LANG="en_GB.UTF-8"))
        for line in playing.stdout:
            if line.strip() == "stop":
                serving.stop()
            elif line.strip() == "start":
                serving = Serving(program, app, *answers, listen=f"127.0.0.1:{port}")
            else:
                continue
            playing.stdin.write("done\n")
            playing.stdin.flush()
        return playing.wait(timeout=HOURS)
    finally:
        for process in (playing, serving.process):
            if process and process.poll() is None:
                process.kill()


def main() -> int:
    """Plays it in a folder of its own."""
    if len(sys.argv) not in (3, 4):
        print(__doc__)
        return 2
    program, clients = (str(Path(one).resolve()) for one in sys.argv[1:3])
    with tempfile.TemporaryDirectory() as made:
        code = evening(program, clients, Path(made), sys.argv[3] if len(sys.argv) == 4 else "")
    if code == 0:
        print("a table ordered, was called when its dish was ready, was refused, was cut off, came back and paid")
    return code


if __name__ == "__main__":
    sys.exit(main())
