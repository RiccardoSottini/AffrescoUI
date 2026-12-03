#!/usr/bin/env python3
"""End-to-end: add Sinopia's slide sorter to Tempera.

Starts Tempera, in its Lisp program with no code of its own (json/sorter/e2e_test.py runs its JSON version), in affrescoui_launcher, connects as a `studio` peer (the person's client) and asks an agent to install the sorter in a
request. A scripted fake agent (fake_agent.py) reads the contributions through the MCP server, writes the adapter,
checks the composition and submits the install; the `studio` peer accepts the proposal. Then the live document plays
the sorter docked and reordering Tempera's layers, the install shows in history and blame, and undoing it removes it.

Usage: e2e_test.py BUILD_DIR
"""

import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
TEMPERA = os.path.dirname(HERE)
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(TEMPERA)))

sys.path.insert(0, os.path.join(ROOT, "tests", "e2e"))
from mcp_harness import connect, fail, launch, receive  # noqa: E402  pylint: disable=wrong-import-position

LIVE_SCENARIOS = {"format": "affrescoui-scenarios", "version": 2, "screens": TEMPERA, "screen": "index.screen.lisp",
                  "scenarios": [{"name": "tempera-sorter-live", "steps": [
                      {"expect": {"node": "#slideSorter-view", "exists": True}},
                      {"expect": {"node": "#slideSorter-title", "text": "Pages (3)"}},
                      {"drag": "#slideSorter-page-7", "to": "#slideSorter-page-5"},
                      {"expect": {"state": "doc.layers[1].name", "is": "Hills"}}]}]}


class StudioPeer:
    """A `studio` peer's connection to the host: one JSON object per line."""

    def __init__(self, path):
        """Connects to the host's studio socket, waiting for the host to open it; reads wait two minutes at most."""
        self.socket, self.stream = connect(path, read_timeout=120)
        self.next_id = 0

    def send(self, message):
        """Sends one message."""
        self.stream.write((json.dumps(message) + "\n").encode())
        self.stream.flush()

    def until(self, wanted):
        """Reads messages until one that wanted() accepts, and returns it."""
        while True:
            message = receive(self.stream)
            if wanted(message):
                return message

    def ask(self, message):
        """Sends a message with an id and returns the host's answer to it."""
        self.next_id += 1
        self.send({**message, "id": f"s{self.next_id}"})
        return self.until(lambda answer: answer.get("id") == f"s{self.next_id}")


def install(build, sockets, studio):
    """The `studio` peer asks, the fake agent installs, the `studio` peer accepts. Returns the agent's reply."""
    env = dict(os.environ, AFFRESCOUI_SOCKET_DIR=sockets, AFFRESCOUI_CLI=os.path.join(build, "affrescoui"))
    agent = subprocess.Popen([sys.executable, os.path.join(HERE, "fake_agent.py"), sockets], env=env,
                             stdout=subprocess.PIPE, text=True)
    if json.loads(agent.stdout.readline() or "{}").get("ready") is not True:
        sys.exit("the fake agent didn't start")
    studio.send({"type": "request", "id": "install-1",
                 "text": "Install slideSorter from app:sinopia into the panels dock: draft the adapter"})
    proposal = json.loads(agent.stdout.readline() or "{}").get("proposal")
    if agent.wait(timeout=300) != 0 or proposal is None:
        sys.exit("the fake agent failed")
    reply = studio.until(lambda message: message.get("type") == "reply")
    head = None
    while head is None:
        review = studio.ask({"type": "getDocument"})
        head = next((p["head"] for p in review.get("proposals", []) if p["id"] == proposal), None)
    applied = studio.ask({"type": "accept", "proposal": proposal, "head": head})
    if applied.get("type") not in ("applied", "done"):
        fail(applied)
    return reply


def check_live(build, work, studio):
    """The live document plays the sorter, history and blame show the install, and undo removes it."""
    live = studio.ask({"type": "getDocument"})
    if "slideSorter" not in live["document"].get("features", {}):
        fail("not installed")
    document, scenarios = os.path.join(work, "live.json"), os.path.join(work, "live.scenarios.json")
    with open(document, "w", encoding="utf-8") as file:
        json.dump(live["document"], file)  # its state as declared: the live one holds the feature's own
    with open(scenarios, "w", encoding="utf-8") as file:
        json.dump(LIVE_SCENARIOS, file)
    run = subprocess.run([os.path.join(build, "affrescoui"), "test", scenarios, "--document", document],
                         capture_output=True, text=True)
    if run.returncode != 0:
        sys.exit(run.stdout + run.stderr)
    history = studio.ask({"type": "getHistory"})["entries"]
    if not any("Install slideSorter from app:sinopia" in entry.get("message", "") for entry in history):
        fail(history)
    blame = studio.ask({"type": "blame", "target": "/features/slideSorter"})
    if blame.get("commit", {}).get("author") not in ("agent", "studio"):
        fail(blame)
    undone = studio.ask({"type": "undo"})
    if undone.get("type") not in ("applied", "done"):
        fail(undone)
    if "slideSorter" in studio.ask({"type": "getDocument"})["document"].get("features", {}):
        fail("not undone")


def main():
    """Runs the demo; exits non-zero with a reason on the first failure."""
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    build = os.path.abspath(sys.argv[1])
    with launch("afr-ts-") as session:  # short: socket paths are limited to about 100 bytes
        session.start_host(build, os.path.join(TEMPERA, "index.screen.lisp"),
                           "--grant", "files", "--grant", "assistant")  # what Tempera's app.json asks, unasked
        studio = StudioPeer(os.path.join(session.sockets, "studio.sock"))
        reply = install(build, session.sockets, studio)
        if "slide sorter" not in reply.get("text", ""):
            fail(reply)
        check_live(build, session.work, studio)
        studio.socket.close()
    print("tempera: the slide sorter installed into Tempera by an agent, reviewed, docked, reordering and undone")


if __name__ == "__main__":
    main()
