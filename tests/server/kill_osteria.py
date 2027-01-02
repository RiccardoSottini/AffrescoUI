#!/usr/bin/env python3
"""Kills servers of the Osteria example at every step of their work, and looks for what was lost.

    python3 tests/server/kill_osteria.py build/affrescoui_serve

Real processes, killed with SIGKILL: as an order's ticket is being printed, as a card is being charged, right after
either was answered, as an order is being sent, and then at random while many order and pay. What stands in for the
payment provider and the printer is here, and keeps what it was asked under each idempotency key, as a real provider
does. In the end every order is there once and is paid, every card was charged under one key, and every ticket and every
receipt was printed: at least once, and under one key.

The records are in a SQLite file, which one process serves and another takes up when it was killed; or, where
AFFRESCOUI_TEST_POSTGRES names a server (postgresql://user:password@127.0.0.1:5432/database) and the build can use it,
in a schema of their own there, which stays, and which two processes serve at once. Only the loopback address is used.
Exit code: 0 if nothing was lost and nothing was done twice.
"""

from __future__ import annotations

import collections
import http.server
import json
import os
import random
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import urllib.request
from pathlib import Path

from serve_osteria import HOURS, PATIENCE, ROOT, Live, command

PRICE = 1400
GIVEN = """{:dishes [{:id "dish_carbonara" :name "Carbonara" :course main :price 1400}]
 :staff [{:id "staff_leo" :person "leo" :name "Leo" :role owner}]}
"""
LEASE = 2  # seconds: a server that is gone is taken for dead after them
CROWD = 24  # orders while servers are killed at random
KILLS = 12  # how often
SETTLED = 90  # seconds: the longest what was killed may take to be done after all


class Server:
    """One of the example's servers, which is started again whenever it is killed."""

    def __init__(self, program: str, app: Path, given: Path, elsewhere: Elsewhere) -> None:
        self.said = ""
        self.port = 0
        self.kills = 0
        self.over = False
        self.lock = threading.Lock()
        doors = [elsewhere.door(what, self) for what in ("charge", "print")]
        self.line = [program, "serve", str(app), "--listen", "127.0.0.1:0", "--lease", str(LEASE), "--no-record",
                     "--private-host", "127.0.0.1", "--given", str(given),
                     "--connection", f"payments=http://127.0.0.1:{doors[0]}",
                     "--connection", f"printer=http://127.0.0.1:{doors[1]}"]
        self.start()

    def start(self) -> None:
        """Starts it, and waits until it serves."""
        self.process = subprocess.Popen(self.line, stderr=subprocess.PIPE, stdout=subprocess.DEVNULL, text=True)
        said = ""
        for line in self.process.stderr:
            said += line
            if found := re.search(r" at http://[^:]+:(\d+)\n", line.partition("serving ")[2]):
                self.port = int(found[1])
                threading.Thread(target=self.process.stderr.read, daemon=True).start()  # nobody waits for a reader
                return
        raise AssertionError("it didn't start: " + said)

    def kill(self) -> None:
        """Kills it, as a machine that stops does, and starts another in its place."""
        with self.lock:
            if self.over:
                return
            self.process.kill()
            self.process.wait()
            self.kills += 1
            self.start()

    def stop(self) -> None:
        """Stops it as an infrastructure does."""
        with self.lock:
            self.over = True
            self.process.terminate()
            assert self.process.wait(timeout=PATIENCE) == 0, self.process.returncode


class Elsewhere:
    """The payment provider and the printer: what they were asked, by operation and key; and when to kill who asks."""

    def __init__(self) -> None:
        self.lock = threading.Lock()
        self.asked: dict[str, dict[str, list[dict]]] = {"charge": {}, "print": {}}
        self.plans: dict[tuple, str] = {}  # what to do as something is asked for the first time

    def planned(self, what: str, body: dict) -> str:
        """When whoever asks this is killed: "before" it was heard, once it is "kept", once "answered", or never."""
        named = (what, body["amount"]) if what == "charge" else (
            body.get("kind", "ticket"), body["table"])
        return self.plans.pop(named, "")

    def door(self, what: str, server: Server) -> int:
        """Opens a port for one server's calls. @return It."""
        elsewhere = self

        class Door(http.server.BaseHTTPRequestHandler):
            """One call."""

            protocol_version = "HTTP/1.1"

            def do_POST(self) -> None:
                """Keeps the call, and answers as it did the first time."""
                body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
                key = self.headers["Idempotency-Key"]
                with elsewhere.lock:
                    plan = elsewhere.planned(what, body)
                    if plan != "before":
                        elsewhere.asked[what].setdefault(key, []).append(body)
                if plan in ("before", "kept"):
                    self.close_connection = True
                    return server.kill()
                answer = json.dumps({"id": "charge_" + key, "state": "paid"}).encode()
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(answer)))
                self.end_headers()
                self.wfile.write(answer)
                self.wfile.flush()
                if plan == "answered":
                    server.kill()

            def log_message(self, *_: object) -> None:
                """Says nothing."""

        listening = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Door)
        listening.daemon_threads = True
        listening.handle_error = lambda *_: None  # who asked is dead: that is the point
        threading.Thread(target=listening.serve_forever, daemon=True).start()
        return listening.server_address[1]


class Guest:
    """Someone at a table, who tries again until an answer comes."""

    def __init__(self, servers: list[Server], table: int, code: str) -> None:
        self.servers, self.table = servers, table
        self.hello = {"code": code}
        self.live: Live | None = None

    def connect(self) -> Live:
        """A connection to one of the servers, whichever answers."""
        server = random.choice(self.servers)
        live = Live(server.port)
        live.say(type="hello", protocol=1, client="guest", **self.hello)
        if session := live.until("welcome").get("session"):  # given once: it goes on with it from then
            self.hello = {"session": session}
        return live

    def insist(self, name: str, key: str, more: dict, after_sending=None) -> dict:
        """Runs a command until it is answered, always under the same key. @return What it answered."""
        end = time.monotonic() + SETTLED
        while True:
            try:
                if self.live is None:
                    self.live = self.connect()
                self.live.say(type="run", id=1, command=name, key=key, **{"with": more})
                if after_sending:
                    after_sending, doing = None, after_sending
                    doing()
                return self.live.until("done")
            except (OSError, AssertionError, ValueError) as why:
                self.live = None
                if time.monotonic() > end:
                    raise AssertionError(f"table {self.table}: {name} was never answered: {why}") from why
                time.sleep(0.05)


def sit(guest: Guest, count: int, when: dict | None = None) -> str:
    """A table orders and pays, and sends both again as a device that wasn't sure does. @return The order's id."""
    when = when or {}
    lines = {"lines": [{"dish": "dish_carbonara", "count": count}]}
    order = guest.insist("placeOrder", f"place-{guest.table}", lines, when.get("place"))["value"]
    again = guest.insist("placeOrder", f"place-{guest.table}", lines)["value"]
    assert again == order, (order, again)
    assert order["total"] == count * PRICE, order
    guest.insist("payBill", f"pay-{guest.table}", {}, when.get("pay"))
    return order["id"]


def waits(why, so) -> None:
    """Waits until something is so. Fails with what why() says then."""
    end = time.monotonic() + SETTLED
    while not so():
        assert time.monotonic() < end, why()
        time.sleep(0.05)


def every_step(servers: list[Server], elsewhere: Elsewhere, guest) -> list[tuple[str, int]]:
    """One order for each moment of its work a server can die at. @return The orders, and what each is."""
    orders = []
    moments = [(what, when) for what in ("ticket", "charge", "receipt") for when in ("before", "kept", "answered")]
    for number, (what, when) in enumerate(moments, start=1):
        elsewhere.plans[what, number * PRICE if what == "charge" else number] = when
        orders.append((sit(guest(number), number), number * PRICE))
    for number, moment in enumerate(("place", "pay"), start=len(moments) + 1):
        someone = guest(number)

        def die(who: Guest = someone) -> None:
            port = who.live.socket.getpeername()[1]
            next(server for server in servers if server.port == port).kill()

        orders.append((sit(someone, number, {moment: die}), number * PRICE))
    return orders


def at_random(servers: list[Server], guest, first: int) -> list[tuple[str, int]]:
    """Many order and pay while servers are killed at any moment. @return The orders, and what each is."""
    orders: list[tuple[str, int]] = []
    failed: list[BaseException] = []

    def table(number: int) -> None:
        try:
            count = number % 20 + 1
            orders.append((sit(guest(number), count), count * PRICE))
        except BaseException as why:  # said by whoever waits for it
            failed.append(why)

    def some(numbers: range) -> None:
        for number in numbers:
            table(number)

    sitting = [threading.Thread(target=some, args=(range(first + i, first + CROWD, 4),)) for i in range(4)]
    for thread in sitting:
        thread.start()
    for _ in range(KILLS):
        time.sleep(random.uniform(0.02, 0.4))
        random.choice(servers).kill()
    for thread in sitting:
        thread.join()
    assert not failed, failed
    assert len(orders) == CROWD
    return orders


def look(server: Server, elsewhere: Elsewhere, token: str, orders: list[tuple[str, int]], tables: int) -> None:
    """Looks for what was lost, and for what was done twice."""
    assert len({order for order, _ in orders}) == len(orders), "an order was placed twice, or lost"

    def state(order: str) -> str:
        asked = urllib.request.Request(f"http://127.0.0.1:{server.port}/api/nodes/{order}",
                                       headers={"Authorization": "Bearer " + token})
        with urllib.request.urlopen(asked, timeout=PATIENCE) as answer:
            read = json.loads(answer.read())
        found = re.search(r'"state": ?"(\w+)"', json.dumps(read))
        return found[1] if found else str(read)

    def printed() -> collections.Counter:
        with elsewhere.lock:
            return collections.Counter((bodies[0]["table"], bodies[0].get("kind", "ticket"))
                                       for bodies in elsewhere.asked["print"].values())

    everything = {(table, kind): 1 for table in range(1, tables + 1) for kind in ("ticket", "receipt")}
    waits(lambda: f"tickets were never printed: {everything.keys() - printed().keys()}",
          lambda: everything.keys() <= printed().keys())
    assert printed() == everything, f"printed under two keys: {printed() - collections.Counter(everything)}"
    for order, _ in orders:  # the receipt is the last step: its order is paid
        assert state(order) == "paid", f"{order} is {state(order)}"
    with elsewhere.lock:
        charges = elsewhere.asked["charge"]
        assert collections.Counter(bodies[0]["amount"] for bodies in charges.values()) == collections.Counter(
            amount for _, amount in orders), "a card was charged twice, or never"
        for asked in elsewhere.asked.values():
            for key, bodies in asked.items():
                assert all(body == bodies[0] for body in bodies), f"{key} was asked for with two bodies: {bodies}"


def copied(folder: Path) -> Path:
    """A copy of the example whose kitchen never closes, with its records where the environment says. @return It."""
    app = folder / "osteria"
    shutil.copytree(ROOT / "examples" / "osteria", app)
    secrets = {"paymentsKey": "a key"}
    changes = {app / "server" / "orders" / "middleware.lisp": (HOURS, "(<= 0 (hour (now)) 23)")}
    if address := os.environ.get("AFFRESCOUI_TEST_POSTGRES"):
        who, _, where = address.removeprefix("postgresql://").partition("@")
        name, _, secrets["storePassword"] = who.partition(":")
        secrets["grantsKey"] = os.urandom(32).hex()
        changes[app / "infrastructure" / "laptop.infrastructure.lisp"] = (
            '(sqlite "osteria.sqlite")', f'(postgres :url "postgresql://{name}@{where}" :password storePassword '
            f':signing grantsKey :schema affrescoui_kill_{os.urandom(6).hex()})')
    for file, (was, now) in changes.items():
        text = file.read_text(encoding="utf-8")
        assert was in text, f"the example says it differently now: {file}"
        file.write_text(text.replace(was, now), encoding="utf-8")
    kept = app / ".secrets.lisp"
    kept.touch(mode=0o600)
    kept.write_text("{" + " ".join(f":{name} {json.dumps(value)}" for name, value in secrets.items()) + "}\n",
                    encoding="utf-8")
    return app


def main() -> int:
    """Serves, orders, pays and kills."""
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    program = str(Path(sys.argv[1]).resolve())
    seed = int(os.environ.get("AFFRESCOUI_TEST_SEED", random.randrange(1 << 32)))
    random.seed(seed)
    print(f"AFFRESCOUI_TEST_SEED={seed}", flush=True)
    shared = bool(os.environ.get("AFFRESCOUI_TEST_POSTGRES"))
    with tempfile.TemporaryDirectory() as made:
        folder = Path(made)
        app = copied(folder)
        given = folder / "given.lisp"
        given.write_text(GIVEN, encoding="utf-8")
        elsewhere = Elsewhere()
        servers: list[Server] = []
        try:
            for _ in range(2 if shared else 1):
                servers.append(Server(program, app, given, elsewhere))
            token = command(program, "grant", str(app), "--token", "leo")

            def guest(table: int) -> Guest:
                return Guest(servers, table, command(program, "grant", str(app), "--code", f"table-{table}", "--role",
                                                     "guest", "--name", f"table={table}"))

            began = time.monotonic()
            orders = every_step(servers, elsewhere, guest)
            look(servers[0], elsewhere, token, orders, len(orders))
            assert not elsewhere.plans, f"nobody was killed at {elsewhere.plans}"
            orders += at_random(servers, guest, len(orders) + 1)
            look(servers[0], elsewhere, token, orders, len(orders))
            for server in servers:
                server.stop()
        finally:
            for server in servers:
                server.over = True
                server.process.kill()
    twice = sum(len(bodies) - 1 for asked in elsewhere.asked.values() for bodies in asked.values())
    print(f"{len(orders)} orders, {sum(server.kills for server in servers)} kills of {len(servers)} servers on "
          f"{'a PostgreSQL' if shared else 'a SQLite file'}, {time.monotonic() - began:.1f} s: every order is paid once "
          f"and every ticket printed; {twice} calls were made again, under the same key")
    return 0


if __name__ == "__main__":
    sys.exit(main())
