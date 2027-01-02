#!/usr/bin/env python3
"""The assistant add-on end to end: the stock host, the MCP server as the agent, and a page where a timer asks in
the person's place (e2e.screen.lisp).

The page asks before any agent is connected and is told no one is there (offline). Then the agent, through the MCP
server, waits for the person's request, proposes a change and replies; a reviewer accepts it, the
proposal's card says so and the change is on main. The agent's second proposal is rejected, and main stays as it was.
The card's own buttons, which only a person's press may use, are played by tests/render/scenarios/assistant-lisp.json.

Usage: e2e_test.py BUILD_DIR
"""

import json
import os
import sys
import time

os.environ.setdefault("AFFRESCOUI_HIDDEN", "1")  # its programs never show a window (CONTRIBUTING.md); =0 shows them

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(HERE))))
SCREEN = os.path.join(HERE, "e2e.screen.lisp")
PROGRAM = "/program/e2e.screen.lisp/"  # where the page's definitions are, which the agent changes
RENAMED = {PROGRAM + "page-title": '(defn page-title "The page\'s title." [] "Board")'}
RED = {PROGRAM + "title-colour": '(defn title-colour "The title\'s colour." [] "#cf222e")'}

sys.path.insert(0, os.path.join(ROOT, "tests", "e2e"))
from mcp_harness import StudioPeer, fail, launch  # noqa: E402  pylint: disable=wrong-import-position


def text(mcp, name, arguments):
    """Calls a tool and returns its first text; fails the test on a tool error."""
    return mcp.tool(name, arguments)[0]["text"]


def screen(mcp):
    """The running document, with its live state."""
    return json.loads(text(mcp, "get_screen", {"full": True}))["document"]


def until(mcp, what, test, timeout=20.0):
    """Reads the screen until `test(document)` holds; fails with `what` after the timeout."""
    deadline = time.monotonic() + timeout
    while True:
        document = screen(mcp)
        if test(document):
            return document
        if time.monotonic() > deadline:
            fail(f"timed out waiting for {what}: {json.dumps(document.get('state'))[:2000]}")
        time.sleep(0.2)


def written(document, name):
    """A definition of the page, as it is written."""
    return document["program"]["e2e.screen.lisp"][name]


def request_and_propose(mcp, asked, change, message):
    """Waits for the person's request `asked`, proposes `change` for it and replies; returns the proposal's id."""
    request = json.loads(text(mcp, "wait_for_request", {"timeout_seconds": 30}))
    if request.get("text") != asked:
        fail(request)
    if request.get("origin") != "app":
        fail(request)
    if "picks" in request:  # nothing pointed at: the request is as it was
        fail(request)
    proposed = text(mcp, "submit_revision", {"message": message, "set": change})
    if not proposed.startswith("proposed as proposal "):
        fail(proposed)
    proposal = int(proposed.split()[3])
    reply = text(mcp, "reply", {"request_id": request["request_id"], "text": "Here it is."})
    if reply != "sent to the app":
        fail(reply)
    return proposal


def decide(reviewer, decision, proposal):
    """Accepts or rejects a proposal as the reviewer, at the version of it they read."""
    review = reviewer.ask({"type": "getDocument"})
    head = next((p["head"] for p in review.get("proposals", []) if p["id"] == proposal), None)
    answer = reviewer.ask({"type": decision, "proposal": proposal, "head": head})
    if answer.get("type") in ("error", "rejected"):
        fail(answer)


def cards(document):
    """The proposal cards in the conversation."""
    return [m for m in document["state"]["assistant"]["messages"] if m.get("kind") == "card"]


def main():
    """Runs the loop; exits non-zero with a reason on the first failure."""
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    build = os.path.abspath(sys.argv[1])
    with launch("afr-as-") as session:  # short: socket paths are limited to about 100 bytes
        # The page asks the agents, so the host would ask the person first: they said no before (apps/ui/launcher's
        # grants.json), so the host attaches no agent of its own, and this one, over MCP, needs no grant
        os.makedirs(os.path.join(session.data, "apps", "e2e"))
        with open(os.path.join(session.data, "apps", "e2e", "grants.json"), "w", encoding="utf-8") as grants:
            json.dump({"format": "affrescoui-grants", "version": 1, "decisions": {"assistant": False}}, grants)
        host = session.start_host(build, SCREEN)
        deadline = time.monotonic() + 20
        while not os.path.exists(os.path.join(session.sockets, "agent.sock")):
            if time.monotonic() > deadline or host.poll() is not None:
                fail("the host never opened agent.sock")
            time.sleep(0.1)
        mcp = session.mcp(os.path.join(build, "affrescoui"))

        # 1. Asked with no agent connected, the add-on says so
        document = until(mcp, "the offline answer", lambda d: len(d["state"]["assistant"]["messages"]) >= 2)
        offline = document["state"]["assistant"]["messages"][:2]
        if not (offline[0]["mine"] and offline[0]["text"] == "Is anyone there?"):
            fail(offline)
        if not (offline[1]["error"] and not offline[1]["mine"]):
            fail(offline)

        # 2. The person asks; the agent proposes and replies; the reviewer accepts
        reviewer = StudioPeer(os.path.join(session.sockets, "studio.sock"))
        renamed = request_and_propose(mcp, "Rename the page to Board", RENAMED, "Rename the page")
        decide(reviewer, "accept", renamed)
        document = until(mcp, "the accepted change", lambda d: "Board" in written(d, "page-title"))
        card = next(c for c in cards(document) if c["id"] == renamed)
        if not (card["title"] == "Rename the page" and card["lines"]):
            fail(card)
        if "merged" not in text(mcp, "get_events", {}):
            fail("the agent wasn't told of the merge")

        # 3. The second proposal is rejected on its card, and main stays as it was
        recoloured = request_and_propose(mcp, "Make the title red", RED, "Red title")
        decide(reviewer, "reject", recoloured)
        document = until(mcp, "the card of the rejected change", lambda d: any(c["id"] == recoloured for c in cards(d)))
        if "#1f2328" not in written(document, "title-colour"):
            fail(written(document, "title-colour"))
        if json.loads(text(mcp, "get_screen", {"full": True})).get("proposals"):
            fail("a proposal is still open")
    print("assistant e2e: offline, accepted and rejected")


if __name__ == "__main__":
    main()
