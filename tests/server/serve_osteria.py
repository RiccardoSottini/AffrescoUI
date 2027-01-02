#!/usr/bin/env python3
"""Serves the Osteria example as anyone would, places an order at it and pays: the command, a real address and a real file.

    python3 tests/server/serve_osteria.py build/affrescoui_serve

It serves a copy of the example whose kitchen never closes, so the hour it runs at doesn't matter. Only the loopback
address is used. Exit code: 0 if everything answered as it should.
"""

from __future__ import annotations

import base64
import json
import os
import re
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PATIENCE = 30  # seconds: only a server that hangs takes this long
HOURS = '(<= 18 (hour (now) :zone "Europe/Rome") 22)'  # when the example's kitchen takes orders

GIVEN = """{:dishes [{:id "dish_carbonara" :name "Carbonara" :course main :price 1400 :left 5}
          {:id "dish_ossobuco" :name "Ossobuco" :course main :price 2200}]
 :staff [{:id "staff_ada" :person "ada" :name "Ada" :role kitchen}]}
"""


class Live:
    """A connection to the live binding: a WebSocket with one JSON object in each message."""

    def __init__(self, port: int) -> None:
        self.socket = socket.create_connection(("127.0.0.1", port), timeout=PATIENCE)
        key = base64.b64encode(os.urandom(16)).decode()
        self.socket.sendall(
            (f"GET /live HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nConnection: Upgrade\r\nUpgrade: websocket\r\n"
             f"Sec-WebSocket-Version: 13\r\nSec-WebSocket-Key: {key}\r\n\r\n").encode())
        self.read = self.socket.makefile("rb")
        status = self.read.readline()
        assert b" 101 " in status, status
        while self.read.readline() not in (b"\r\n", b""):
            pass

    def say(self, **message: object) -> None:
        """Sends a message."""
        payload = json.dumps(message).encode()
        mask = os.urandom(4)
        head = bytes([0x81])
        if len(payload) < 126:
            head += bytes([0x80 | len(payload)])
        else:
            head += bytes([0x80 | 126]) + len(payload).to_bytes(2, "big")
        self.socket.sendall(head + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(payload)))

    def hear(self) -> dict | None:
        """The next message, or None when the server closed."""
        while True:
            head = self.read.read(2)
            if len(head) < 2 or head[0] & 0x0F == 8:
                return None
            length = head[1] & 0x7F
            if length >= 126:
                length = int.from_bytes(self.read.read(2 if length == 126 else 8), "big")
            payload = self.read.read(length)
            if head[0] & 0x0F == 1:
                return json.loads(payload)

    def until(self, kind: str) -> dict:
        """The next message of a type. Fails on a refusal that wasn't asked for, or at the end."""
        while (message := self.hear()) is not None:
            if message["type"] == kind:
                return message
            assert message["type"] != "refused", message
        raise AssertionError(f"the server closed before a {kind}")


class Serving:
    """The server, running."""

    def __init__(self, program: str, app: Path, *more: str, listen: str = "127.0.0.1:0") -> None:
        self.process = subprocess.Popen([program, "serve", str(app), "--listen", listen, *more],
                                        stderr=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        self.port = 0
        self.said = ""
        for line in self.process.stderr:
            self.said += line
            if found := re.search(r" at http://[^:]+:(\d+)", line):
                self.port = int(found[1])
                return
        raise AssertionError("it didn't start: " + self.said)

    def get(self, path: str) -> tuple[int, str]:
        """Asks for a page."""
        with socket.create_connection(("127.0.0.1", self.port), timeout=PATIENCE) as connection:
            connection.sendall(f"GET {path} HTTP/1.1\r\nHost: 127.0.0.1:{self.port}\r\nConnection: close\r\n\r\n".encode())
            answer = connection.makefile("rb").read().decode()
        return int(answer.split(" ", 2)[1]), answer.partition("\r\n\r\n")[2]

    def stop(self) -> str:
        """Stops it as an infrastructure does. @return What it logged."""
        self.process.send_signal(signal.SIGTERM)
        out, _ = self.process.communicate(timeout=PATIENCE)
        assert self.process.returncode == 0, self.process.returncode
        return out


def agent(port: int, token: str) -> None:
    """An agent begins a session of the Model Context Protocol, and calls a tool as whoever gave it a token."""
    headers = {"Authorization": f"Bearer {token}", "Accept": "application/json, text/event-stream",
               "Content-Type": "application/json"}

    def say(number: int, method: str, params: dict) -> dict:
        body = {"jsonrpc": "2.0", "id": number, "method": method, "params": params}
        request = urllib.request.Request(f"http://127.0.0.1:{port}/mcp", json.dumps(body).encode(), headers)
        with urllib.request.urlopen(request, timeout=PATIENCE) as answer:
            headers.setdefault("Mcp-Session-Id", answer.headers["Mcp-Session-Id"] or "")
            return json.load(answer)["result"]

    say(1, "initialize", {"protocolVersion": "2025-11-25", "capabilities": {}, "clientInfo": {"name": "a", "version": "1"}})
    tools = {tool["name"] for tool in say(2, "tools/list", {})["tools"]}
    assert "propose" in tools and "decide" not in tools, tools
    found = say(3, "tools/call", {"name": "find", "arguments": {"words": "what the kitchen has to cook"}})
    assert found["structuredContent"]["data"], found


def command(program: str, *args: str) -> str:
    """Runs a command, and gives what it printed."""
    return subprocess.run([program, *args], check=True, capture_output=True, text=True, timeout=PATIENCE).stdout.strip()


def order(program: str, app: Path, folder: Path) -> None:
    """A guest orders and pays, the server restarts, and it knows where the guest was."""
    given = folder / "given.lisp"
    given.write_text(GIVEN, encoding="utf-8")
    cases = app / "infrastructure" / "cases"
    serving = Serving(program, app, "--given", str(given), "--answers", str(cases / "payments.answers.lisp"),
                      "--answers", str(cases / "printer.answers.lisp"),
                      "--answers", str(cases / "assistant.answers.lisp"))
    try:
        assert serving.get("/healthz")[0] == 200
        assert serving.get("/readyz")[0] == 200
        known = json.loads(serving.get("/.well-known/affrescoui")[1])
        assert known["name"] == "osteria" and known["bindings"]["live"], known
        code = command(program, "grant", str(app), "--code", "table-7", "--role", "guest", "--name", "table=7")
        token = command(program, "grant", str(app), "--token", "ada")

        guest = Live(serving.port)
        guest.say(type="hello", protocol=1, client="guest", code=code)
        welcome = guest.until("welcome")
        assert welcome["viewer"] == {"id": "table-7", "roles": ["guest"], "table": 7}, welcome
        guest.say(type="watch", id=1, query="tableOrder")
        assert guest.until("result")["value"] is None
        guest.say(type="run", id=2, command="placeOrder", key="k1", **{"with": {"lines": [
            {"dish": "dish_carbonara", "count": 2}]}})
        done = guest.until("done")
        asking = Live(serving.port)
        asking.say(type="hello", protocol=1, client="guest", code=code)
        asking.until("welcome")
        asking.say(type="ask", id=1, words="Is the carbonara ready?")
        assert asking.until("answer")["message"] == "It is cooking."
        agent(serving.port, command(program, "grant", str(app), "--token", "ada", "--agent", "assistant"))
        assert done["value"]["total"] == 2800, done
        change = guest.until("change")
        assert change["version"] == done["version"], change

        kitchen = Live(serving.port)
        kitchen.say(type="hello", protocol=1, client="kitchen", token=token)
        assert kitchen.until("welcome")["viewer"]["roles"] == ["kitchen"]
        line = change["patch"][0]["value"]["lines"][0]
        assert line["state"] == "waiting", line

        guest.say(type="ask", id=3, words="Can we split the bill?")
        refused = guest.hear()
        assert refused and refused["type"] == "refused" and refused["id"] == 3, refused
        at_once = command(program, "trace", str(app), done["value"]["id"])  # while the server runs, and hears more
        assert "placeOrder" in at_once, at_once
        guest.say(type="run", id=4, command="payBill", key="k2")
        guest.until("done")
        while change["patch"] != [{"op": "replace", "path": "", "value": None}]:  # until it is paid: none is open
            change = guest.until("change")
        session = welcome["session"]
        log = serving.stop()
        assert guest.until("moving"), "the guest is told to move"
        assert "The server stopped." in log, log
        assert "what people ask" not in log, log  # a model answers
    finally:
        serving.process.kill()

    again = Serving(program, app)
    try:
        guest = Live(again.port)
        guest.say(type="hello", protocol=1, client="guest", session=session)
        guest.until("welcome")
        guest.say(type="watch", id=1, query="tableOrder", since=change["version"])
        change = guest.until("change")
        assert change["patch"] == [], change  # nothing happened since
        log = again.stop()
        assert log.count("what people ask") == 1, log  # no model answers this time: that is said once
    finally:
        again.process.kill()
    said = command(program, "trace", str(app), done["value"]["id"])
    print(said)
    assert "placeOrder" in said, said


def open_kitchen(folder: Path) -> Path:
    """Copies the example into a folder, with a kitchen that never closes and a payment provider's key. @return It."""
    app = folder / "osteria"
    shutil.copytree(ROOT / "examples" / "osteria", app)
    hours = app / "server" / "orders" / "middleware.lisp"
    text = hours.read_text(encoding="utf-8")
    always = text.replace(HOURS, "(<= 0 (hour (now)) 23)")
    assert always != text, "the example's opening hours are written differently now"
    hours.write_text(always, encoding="utf-8")
    secrets = app / ".secrets.lisp"
    secrets.touch(mode=0o600)
    secrets.write_text('{:paymentsKey "a key"}\n', encoding="utf-8")
    return app


def whom(program: str, app: Path, *more: str) -> str:
    """What the server says, as it starts, of the systems it calls."""
    serving = Serving(program, app, *more)
    try:
        serving.stop()
    finally:
        serving.process.kill()
    return serving.said


def stays(program: str, app: Path) -> None:
    """The payment provider is its sandbox, as the laptop says; and a laptop that says nothing calls nobody outside."""
    said = whom(program, app)
    assert "payments is really called, at https://sandbox.payments.example.com" in said, said
    laptop = app / "infrastructure" / "laptop.infrastructure.lisp"
    text = laptop.read_text(encoding="utf-8")
    silent = text.replace('{:payments {:url "https://sandbox.payments.example.com"}', "{")
    assert silent != text, "the example's sandbox is written differently now"
    laptop.write_text(silent, encoding="utf-8")
    said = whom(program, app)
    assert "payments (payments.example.com) is outside this machine" in said and "really called, at https://pay" not in said, said
    assert "Add to laptop.infrastructure.lisp: :connections {:payments {:url" in said, said
    said = whom(program, app, "--connection", "payments=https://127.0.0.1:1")
    assert "payments is really called, at https://127.0.0.1:1" in said, said


def keeps_out(program: str, app: Path, folder: Path) -> None:
    """An infrastructure that leads outside the app's folder, or listens to others, runs only if a person says so."""
    said = refused(program, app, "--infrastructure", "container")
    assert "--outside /data --outside /run/secrets" in said, said
    elsewhere = (folder / "elsewhere").resolve()
    (elsewhere / "secrets").mkdir(parents=True)
    (elsewhere / "secrets" / "paymentsKey").write_text("a key\n", encoding="utf-8")
    container = app / "infrastructure" / "container.infrastructure.lisp"
    text = container.read_text(encoding="utf-8")
    container.write_text(text.replace("/run/secrets", f"{elsewhere}/secrets").replace('"/data/', f'"{elsewhere}/'),
                         encoding="utf-8")
    both = ("--infrastructure", "container", "--outside", str(elsewhere))
    said = refused(program, app, *both)
    assert "listens to other machines (0.0.0.0:7420)" in said and "--allow-remote" in said, said
    said = whom(program, app, *both)  # at an address of this machine's own
    assert f"secrets are read from {elsewhere}/secrets" in said, said
    assert (elsewhere / "osteria.sqlite").exists(), said


def refused(program: str, app: Path, *more: str) -> str:
    """Why a server doesn't start. @return What it says."""
    done = subprocess.run([program, "serve", str(app), *more], capture_output=True, text=True, timeout=30, check=False)
    assert done.returncode == 1, done.stderr
    return done.stderr


def main() -> int:
    """Serves a copy of the example, in a folder of its own."""
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    program = str(Path(sys.argv[1]).resolve())
    with tempfile.TemporaryDirectory() as made:
        folder = Path(made)
        app = open_kitchen(folder)
        order(program, app, folder)
        stays(program, app)
        keeps_out(program, app, folder)
    print("an order was placed, paid, kept and traced; and nobody outside was called unasked")
    return 0


if __name__ == "__main__":
    sys.exit(main())
