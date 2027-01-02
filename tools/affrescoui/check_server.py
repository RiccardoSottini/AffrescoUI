#!/usr/bin/env python3
"""Checks `affrescoui check` on apps with a server: one that is only a server, one with a client, and each with something
wrong in the server's program.

    python3 check_server.py <affrescoui>

It opens no window and reaches no network.
"""

import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ONLY_A_SERVER = """{:format affrescoui-app
 :version 1
 :id shopping
 :name "Shopping"
 :server "server/index.server.lisp"}
"""


def checked(program: str, path: Path) -> list[dict]:
    """Checks an app. @return Its problems; the exit code is checked with them."""
    done = subprocess.run([program, "check", str(path), "--json"], capture_output=True, text=True, timeout=120)
    assert done.returncode in (0, 1), done.stdout + done.stderr
    report = json.loads(done.stdout)
    assert report["ok"] == (not report["problems"]) == (done.returncode == 0), report
    return report["problems"]


def main() -> None:
    """Checks them all."""
    program = sys.argv[1]
    assert checked(program, ROOT / "examples" / "osteria") == [], "the example has nothing wrong with it"
    with tempfile.TemporaryDirectory() as scratch:
        app = Path(scratch) / "shopping"
        shutil.copytree(ROOT / "website" / "tutorial" / "shopping", app)
        shutil.copy(ROOT / "examples" / "shared" / "fonts" / "Roboto-Regular.ttf", app / "clients" / "list")
        whole = (app / "app.lisp").read_text(encoding="utf-8")
        entry = app / "server" / "index.server.lisp"
        for manifest in (ONLY_A_SERVER, whole):
            (app / "app.lisp").write_text(manifest, encoding="utf-8")
            problems = checked(program, app)
            assert problems == [], problems

            rules = next(path for path in sorted((app / "server").rglob("*.lisp")) if "defrule" in path.read_text())
            text = rules.read_text(encoding="utf-8")
            rules.write_text(text + '\n(defrule nobodys "Nobody has this role." :who nobody :may [read] :on items)\n', encoding="utf-8")
            for path in (app, app / "app.lisp", entry):
                problems = checked(program, path)
                assert [one["source"] for one in problems] == ["server"], problems
                assert rules.name in problems[0]["place"] and "line" in problems[0]["place"], problems
                assert "nobody" in problems[0]["message"], problems
            rules.write_text(text, encoding="utf-8")
        entry.unlink()
        problems = checked(program, app)
        assert problems and problems[0]["source"] == "server", problems
    print("a server's program is checked, alone and with its clients")


if __name__ == "__main__":
    main()
