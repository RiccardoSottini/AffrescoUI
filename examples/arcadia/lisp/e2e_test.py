#!/usr/bin/env python3
"""End-to-end agent loop for the game launcher example.

Starts the host on the launcher screen, drives it the way an agent would through the MCP server (read the screen,
propose a change), approves the proposal as a `studio` peer, and checks the picture the agent gets back. Then it plays
the launcher's own scenarios headless.

Usage: e2e_test.py BUILD_DIR
"""

import base64
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
SCREEN = os.path.join(HERE, "index.screen.lisp")
SCENARIOS = [os.path.join(HERE, "index.scenarios.json"), os.path.join(HERE, "controls.scenarios.json")]

sys.path.insert(0, os.path.join(ROOT, "tests", "e2e"))
from mcp_harness import connect, fail, launch, receive  # noqa: E402  pylint: disable=wrong-import-position


def main():
    """Runs the loop; exits non-zero with a reason on the first failure."""
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    build = os.path.abspath(sys.argv[1])
    with launch("afr-gl-") as session:  # short: socket paths are limited to about 100 bytes
        session.start_host(build, SCREEN, "--grant", "assistant", "--grant", "files")
        studio, studio_stream = connect(os.path.join(session.sockets, "studio.sock"))
        mcp = session.mcp(os.path.join(build, "affrescoui"))

        # 1. The agent reads the screen
        text = mcp.tool("get_screen", {"at": "#details-title"})[0]["text"]
        if "details-title" not in text:
            fail(text)

        # 2. ... and proposes a change: agents need a reviewer's approval in this screen. The blurb is built by the
        # program's info-card view (parts/game.lisp), so the change is a new version of that definition
        with open(os.path.join(HERE, "parts", "game.lisp"), encoding="utf-8") as file:
            source = file.read()
        start = source.index("(defview info-card ")
        end = source.index("\n\n", start)
        view = source[start:end].replace("(label#details-blurb :text ~g.blurb :textColor @color.text",
                                         "(label#details-blurb :text ~g.blurb :textColor @color.muted")
        if "@color.muted :wrap" not in view:
            fail("the info-card view no longer has the blurb's colour where it was")
        text = mcp.tool("submit_revision", {"message": "Dim the blurb",
                                            "set": {"/program/parts~1game.lisp/info-card": view}})[0]["text"]
        if not text.startswith("proposed as proposal "):
            fail(text)
        proposal = int(text.split()[3])

        # The studio peer is told of it, with the head it will approve
        studio.settimeout(20)
        head = None
        while head is None:
            message = receive(studio_stream)
            for open_proposal in message.get("proposals", []) if message.get("type") == "review" else []:
                if open_proposal["id"] == proposal:
                    head = open_proposal["head"]

        # 3. The agent checks its work on the proposal before anyone reviews it
        picture = mcp.tool("render_screen", {"proposal": proposal})[0]
        png = base64.b64decode(picture["data"])
        if not (picture["type"] == "image" and png.startswith(b"\x89PNG")):
            fail(picture.get("type"))

        # 4. The person approves it, as a studio peer
        studio_stream.write((json.dumps({"type": "accept", "proposal": proposal,
                                         "head": head}) + "\n").encode())
        studio_stream.flush()
        reply = {}
        while reply.get("type") != "applied":
            reply = receive(studio_stream)
            if reply.get("type") == "rejected":
                fail(reply)
        if reply.get("proposal") != proposal:
            fail(reply)

        # 5. The change is on main now
        text = mcp.tool("get_screen", {"at": "#details-blurb"})[0]["text"]
        if "@color.muted" not in text:
            fail(text)
        studio.close()
        session.stop()

        # 6. The launcher's own scenarios and the scenarios of its controls, headless
        shots = os.path.join(session.work, "shots")
        run = subprocess.run([os.path.join(build, "affrescoui"), "test", *SCENARIOS, "--out", shots],
                             capture_output=True, text=True)
        if run.returncode != 0:
            sys.exit(run.stdout + run.stderr)
    print("game launcher: agent loop and scenarios passed")


if __name__ == "__main__":
    main()
