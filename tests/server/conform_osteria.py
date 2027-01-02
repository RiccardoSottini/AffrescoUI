#!/usr/bin/env python3
"""Serves the Osteria example as anyone would, and plays every conformance file against its address.

    python3 tests/server/conform_osteria.py build/affrescoui

Some files need another server than the rest: one whose kitchen is closed, one that wasn't given a secret. So the
example is served three times, from copies whose opening hours don't depend on when this runs. Every file must be kept by
one of them, except those that no address can be asked for. Only the loopback address is used.
"""

from __future__ import annotations

import json
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.request
from pathlib import Path

from serve_osteria import HOURS, PATIENCE, ROOT, Serving, command

EXCHANGES = ROOT / "tests" / "exchanges"
# another program, swapped in while the file is played: tests/server/conform.cpp plays it in memory
# somebody's own key signs, which no command holds: it plays that one over a socket
UNREACHABLE = {"refused-behind.jsonl", "decide.jsonl"}

GIVEN_SECRET = "a server that was given the secret paymentsKey"


def lisp(value: object) -> str:
    """A record's value, as the notation writes it."""
    if isinstance(value, dict):
        return "{" + " ".join(f":{key} {lisp(part)}" for key, part in value.items()) + "}"
    if isinstance(value, list):
        return "[" + " ".join(lisp(part) for part in value) + "]"
    return json.dumps(value)


def session(port: int, code: str) -> str:
    """Signs a table in as a device. @return Its session."""
    request = urllib.request.Request(f"http://127.0.0.1:{port}/sign-in", method="POST",
                                     data=json.dumps({"code": code, "device": True}).encode(),
                                     headers={"Content-Type": "application/json"})
    with urllib.request.urlopen(request, timeout=PATIENCE) as answer:
        return json.load(answer)["session"]


def play(program: str, folder: Path, name: str, hours: str, has: list[str], secret: bool) -> dict[str, tuple[str, str]]:
    """Serves a copy, and plays every file. @return What became of each, and why."""
    app = folder / name / "osteria"
    shutil.copytree(ROOT / "examples" / "osteria", app)
    middleware = app / "server" / "orders" / "middleware.lisp"
    text = middleware.read_text(encoding="utf-8")
    assert HOURS in text, "the example's opening hours are written differently now"
    middleware.write_text(text.replace(HOURS, hours), encoding="utf-8")
    if secret:
        secrets = app / ".secrets.lisp"
        secrets.touch(mode=0o600)
        secrets.write_text('{:paymentsKey "a key"}\n', encoding="utf-8")
    given = folder / name / "given.lisp"
    records = json.loads((EXCHANGES / "records.json").read_text(encoding="utf-8"))
    records["staff"] = [{"id": "staff_ada", "person": "ada", "name": "Ada", "role": "kitchen"},
                        {"id": "staff_leo", "person": "leo", "name": "Leo", "role": "owner"}]
    given.write_text(lisp(records), encoding="utf-8")
    answers = ROOT / "examples" / "osteria" / "infrastructure" / "cases"
    serving = Serving(program, app, "--given", str(given), "--answers", str(answers / "payments.answers.lisp"),
                      "--answers", str(answers / "printer.answers.lisp"))
    try:
        code = command(program, "grant", str(app), "--code", "table-7", "--role", "guest", "--name", "table=7")
        tokens = folder / name / "tokens.json"
        tokens.write_text(json.dumps({"guest": session(serving.port, code),
                                      "kitchen": command(program, "grant", str(app), "--token", "ada"),
                                      "owner": command(program, "grant", str(app), "--token", "leo"),
                                      "assistant": command(program, "grant", str(app), "--token", "leo", "--agent",
                                                           "assistant")}),
                          encoding="utf-8")
        done = subprocess.run([program, "conform", f"http://127.0.0.1:{serving.port}", str(EXCHANGES),
                               "--tokens", str(tokens), "--has", "; ".join(["the records", *has])],
                              capture_output=True, text=True, timeout=PATIENCE * 4, check=False)
        serving.stop()
    finally:
        serving.process.kill()
    print(f"{name}:\n{done.stdout}{done.stderr}")
    found = re.findall(r"^(kept|broken|skipped) +(\S+?)(?:: (.*))?$", done.stdout, re.MULTILINE)
    return {file.removeprefix(str(EXCHANGES) + "/"): (how, why) for how, file, why in found}


def main() -> int:
    """Plays them. @return 0 if every file that can be kept was."""
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    program = str(Path(sys.argv[1]).resolve())
    with tempfile.TemporaryDirectory() as made:
        folder = Path(made)
        played = [
            play(program, folder, "open", "(<= 0 (hour (now)) 23)", ["an hour when the kitchen takes orders", GIVEN_SECRET], True),
            play(program, folder, "closed", "(<= 24 (hour (now)) 25)", ["an hour when the kitchen takes no orders", GIVEN_SECRET], True),
            play(program, folder, "without-a-secret", "(<= 24 (hour (now)) 25)",
                 ["a server that wasn't given the secret paymentsKey"], False),
        ]
    files = {str(file.relative_to(EXCHANGES)) for file in EXCHANGES.rglob("*.jsonl")}
    broken = {file for one in played for file, (how, _) in one.items() if how == "broken"}
    kept = {file for one in played for file, (how, _) in one.items() if how == "kept"}
    left = {file for file in files - kept if Path(file).name not in UNREACHABLE}
    print(f"{len(kept)} of {len(files)} files are kept by a served Osteria; broken: {sorted(broken) or 'none'}; "
          f"never played: {sorted(files - kept)}")
    return 1 if broken or left else 0


if __name__ == "__main__":
    sys.exit(main())
