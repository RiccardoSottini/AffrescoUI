#!/usr/bin/env python3
"""Follows the website's server tutorial as a reader would: writes every file the page shows, runs every command it gives,
and compares what comes back with what the page says.

    python3 tests/server/tutorial.py build/affrescoui

The page is website/pages/tutorials/first-server.md, and its files are website/tutorial/shopping. Three things differ from
a reader's computer: the build is done already, the server listens on a free port, and the client's `run` prints what it
builds (`--print`) where it would open a window. tests/server/tutorial.cpp runs that client against a server, with no
window. Then the code SERVER.md quotes must be the example's own. Exit code: 0 if both pages are true.
"""

from __future__ import annotations

import json
import os
import re
import signal
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PAGE = ROOT / "website" / "pages" / "tutorials" / "first-server.md"
PATIENCE = 60  # seconds: only a command that hangs takes this long
BLOCK = re.compile(r'^```(\w+)(?: title="([^"]+)")?\n(.*?)^```$', re.M | re.S)
INCLUDE = re.compile(r'^--8<-- "([^"]+)"\n', re.M)
ADDRESS = "127.0.0.1:7420"


def free_port() -> int:
    """A port nobody listens on."""
    with socket.socket() as one:
        one.bind(("127.0.0.1", 0))
        return one.getsockname()[1]


class Reader:
    """Someone who follows the page, in a folder of their own."""

    def __init__(self, program: Path, folder: Path) -> None:
        self.folder = folder
        self.address = f"127.0.0.1:{free_port()}"
        self.serving: subprocess.Popen[str] | None = None
        self.said = ""      # what the last commands printed
        self.values = ""    # the shell's own variables, kept from one block to the next
        (folder / "examples").symlink_to(ROOT / "examples")
        self.environment = dict(os.environ, AFFRESCOUI_HIDDEN="1", AFFRESCOUI_DATA_DIR=str(folder / "data"),
                                PATH=f"{program.parent}{os.pathsep}{os.environ['PATH']}")

    def write(self, title: str, text: str) -> None:
        """Writes a file the page shows, or adds to one."""
        name, _, where = title.partition(" (")
        file = self.folder / name
        text = text.replace(ADDRESS, self.address)
        if where:
            text = file.read_text(encoding="utf-8") + "\n" + text
        file.write_text(text, encoding="utf-8")

    def serve(self) -> None:
        """Serves the app, as the page's own terminal for it does."""
        log = self.folder / "serve.log"
        with log.open("w", encoding="utf-8") as out:
            self.serving = subprocess.Popen(["affrescoui", "serve", "shopping", "--listen", self.address], cwd=self.folder,
                                            env=self.environment, stdout=out, stderr=out, text=True)
        until = time.monotonic() + PATIENCE
        while f"serving shopping at http://{self.address}" not in log.read_text(encoding="utf-8"):
            if self.serving.poll() is not None or time.monotonic() > until:
                raise AssertionError("it isn't served: " + log.read_text(encoding="utf-8"))
            time.sleep(0.05)

    def stop(self) -> None:
        """Presses Ctrl+C in the server's terminal."""
        if self.serving:
            self.serving.send_signal(signal.SIGINT)
            assert self.serving.wait(PATIENCE) == 0, "the server didn't stop as it should"
            self.serving = None

    def run(self, text: str) -> str:
        """Runs a block of the page. @return What it printed."""
        if text.strip() == "affrescoui serve shopping":
            self.serve()
            return ""
        kept = self.folder / "values.sh"
        text = re.sub(r"^cmake .*\n|^export PATH=.*\n", "", text, flags=re.M)  # built, and on the path already
        text = re.sub(r"^(affrescoui run .*)$", r"\1 --print", text, flags=re.M)
        text = text.replace(ADDRESS, self.address)
        script = f"set -eu\n{self.values}{text}\ndeclare -p CODE SESSION 2>/dev/null > '{kept}' || true\n"
        done = subprocess.run(["bash", "-c", script], cwd=self.folder, env=self.environment, capture_output=True, text=True,
                              timeout=PATIENCE, check=False)
        assert done.returncode == 0, f"{text}\nexit code {done.returncode}\n{done.stdout}{done.stderr}"
        self.values = kept.read_text(encoding="utf-8")
        return done.stdout


def without_ids(text: str) -> object:
    """A JSON answer as the page can promise it: an id and a time differ on every computer."""
    def same(value: object) -> object:
        if isinstance(value, dict):
            return {key: "" if key in ("id", "addedAt") else same(part) for key, part in value.items()}
        return [same(part) for part in value] if isinstance(value, list) else value
    return same(json.loads(text))


def follow(reader: Reader) -> None:
    """Follows the page from its first block to its last."""
    commands = 0
    for kind, title, body in BLOCK.findall(PAGE.read_text(encoding="utf-8")):
        text = INCLUDE.sub(lambda found: (ROOT / found[1]).read_text(encoding="utf-8"), body)
        if title:
            reader.write(title, text)
        elif kind == "sh":
            if "affrescoui trace" in text:  # the page has the server stopped and served again, and traces wait up to 2 s
                reader.stop()
                reader.serve()
            reader.said = reader.run(text)
            commands += 1
        elif kind == "text":
            for line in text.splitlines():
                assert line in reader.said, f"the page shows a line that wasn't printed: {line}\n{reader.said}"
        elif kind == "json":
            last = reader.said.strip().replace("}{", "}\n{").splitlines()[-1]  # curl ends no line
            assert without_ids(last) == without_ids(text), last
        else:  # the contract, which the server's program makes
            written = (reader.folder / "shopping" / "contract" / "member.contract.lisp").read_text(encoding="utf-8")
            assert written == text, "the page's contract isn't what the program makes now:\n" + written
    assert "addItem: Puts something on the list." in reader.said, reader.said
    assert commands > 8, "the page's commands aren't found"
    bought = reader.run(f'curl -s http://{ADDRESS}/api/bought -H "Authorization: Bearer $SESSION"')
    assert json.loads(bought)["value"] == [], bought
    print(f"followed: {commands} blocks of commands")


def check_quotes() -> None:
    """The Lisp that SERVER.md and LISP.md's part on servers show is in a file that runs."""
    files = [*(ROOT / "examples" / "osteria").rglob("*.lisp"), *(ROOT / "website" / "tutorial").rglob("*.lisp")]
    sources = [file.read_text(encoding="utf-8") for file in files]
    language = re.search(r"^## Servers$.*?(?=^## )", (ROOT / "LISP.md").read_text(encoding="utf-8"), re.M | re.S)
    assert language, "LISP.md has no part on servers"
    blocks = BLOCK.findall((ROOT / "SERVER.md").read_text(encoding="utf-8")) + BLOCK.findall(language[0])
    quoted = [form for kind, _, body in blocks if kind == "lisp" for form in body.strip("\n").split("\n\n")]
    assert quoted, "no code is found in SERVER.md"
    for form in quoted:
        assert any(form in source for source in sources), f"no file of the examples holds this:\n{form}"
    print(f"quoted as it runs: {len(quoted)} definitions")


def main() -> int:
    """Follows the page in a folder that is gone afterwards, then checks what the reference quotes."""
    check_quotes()
    with tempfile.TemporaryDirectory() as folder:
        reader = Reader(Path(sys.argv[1]).resolve(), Path(folder))
        try:
            follow(reader)
            reader.stop()
        finally:
            if reader.serving:
                reader.serving.kill()
    return 0


if __name__ == "__main__":
    sys.exit(main())
