#!/usr/bin/env python3
"""End-to-end agent loop for Orrery, the planetarium example.

Starts Orrery's JSON version (lisp/e2e_test.py runs its Lisp program) in affrescoui_launcher on a private socket folder,
on a copy of the screen without its bodies strip, and drives it the way an agent would through the MCP server: it reads
the screen, proves that Sinopia's slide sorter fits Orrery through Orrery's adapter, and installs it, which is a
revision the agent may only propose. The agent gets a picture of the proposal and plays the strip's scenarios on it, a
`studio` peer approves it, and the strip is on main. Then it plays Orrery's own scenarios headless on the screen as
shipped, and opens Orrery on bodies whose id or parent isn't text.

Usage: e2e_test.py BUILD_DIR
"""

import base64
import json
import os
import shutil
import subprocess
import sys

os.environ.setdefault("AFFRESCOUI_HIDDEN", "1")  # its programs never show a window (CONTRIBUTING.md); =0 shows them

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
SCREEN = os.path.join(HERE, "index.screen.json")
ADAPTER = os.path.join(HERE, "orrery-sorter.adapter.json")
FEATURE = os.path.join(ROOT, "examples", "sinopia", "json", "features", "slide-sorter")
SCENARIOS = [os.path.join(HERE, name) for name in
             ("index.scenarios.json", "controls.scenarios.json", "tour-strip.scenarios.json")]

sys.path.insert(0, os.path.join(ROOT, "tests", "e2e"))
from mcp_harness import connect, fail, launch, receive  # noqa: E402  pylint: disable=wrong-import-position


def copy_without_strip(work):
    """Writes Orrery's screen without its installed part, as it was before the install, next to the parts it
    includes and a link to the examples' shared folder (fonts, the assistant add-on); returns its path."""
    with open(SCREEN, encoding="utf-8") as f:
        document = json.load(f)
    document.pop("features", None)
    folder = os.path.join(work, "orrery", "json")
    os.makedirs(folder)
    os.symlink(os.path.join(ROOT, "examples", "shared"), os.path.join(work, "shared"))
    screen = os.path.join(folder, "index.screen.json")
    with open(screen, "w", encoding="utf-8") as f:
        json.dump(document, f, indent="\t")
    for scenarios in SCENARIOS:
        shutil.copy(scenarios, folder)
    for part in document.get("include", []):
        if not part.startswith(".."):
            shutil.copy(os.path.join(os.path.dirname(SCREEN), part), folder)
    return screen


def starts_with_odd_bodies(build, work):
    """Opens Orrery for one frame on its screen with bodies whose id or parent isn't text (the screen takes them; a
    colour that isn't one the screen refuses itself), and exits non-zero with a reason if it doesn't start."""
    with open(SCREEN, encoding="utf-8") as f:
        document = json.load(f)
    bodies = document["state"]["bodies"]
    bodies[3]["parent"] = 3
    bodies[4]["id"] = 4
    screen = os.path.join(work, "orrery", "json", "odd.screen.json")
    with open(screen, "w", encoding="utf-8") as f:
        json.dump(document, f, indent="\t")
    shot = os.path.join(work, "odd.ppm")
    env = dict(os.environ, AFFRESCOUI_SOCKET_DIR=os.path.join(work, "s"), AFFRESCOUI_SCREENSHOT=shot)
    run = subprocess.run([os.path.join(build, "affrescoui_launcher"), screen, "--socket", os.path.join(work, "s"),
                          "--data", os.path.join(work, "data")], env=env, capture_output=True, text=True, timeout=60)
    if run.returncode != 0 or not os.path.exists(shot):
        sys.exit("orrery didn't start with odd bodies: " + run.stderr)


def main():
    """Runs the loop; exits non-zero with a reason on the first failure."""
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    build = os.path.abspath(sys.argv[1])
    with launch("afr-or-") as session:  # short: socket paths are limited to about 100 bytes
        work = session.work
        screen = copy_without_strip(work)
        strip = os.path.join(os.path.dirname(screen), os.path.basename(SCENARIOS[-1]))
        session.start_host(build, screen, "--grant", "assistant")
        studio, studio_stream = connect(os.path.join(session.sockets, "studio.sock"))
        mcp = session.mcp(os.path.join(build, "affrescoui"), work)

        # 1. The agent reads the screen: the dock the strip goes in, empty
        text = mcp.tool("get_screen", {"at": "#dock"})[0]["text"]
        if "bodies.dock" not in text:
            fail(text)
        text = mcp.tool("get_contributions", {"file": screen})[0]["text"]
        if not ("bodies.dock" in text and "sky.bodies" in text):
            fail(text)

        # 2. It proves Sinopia's slide sorter fits, through Orrery's adapter
        with open(ADAPTER, encoding="utf-8") as f:
            adapter = json.load(f)
        text = mcp.tool("check_composition", {"screen": screen, "feature": FEATURE, "adapter": adapter})[0]["text"]
        if not ("proven" in text and "not proven" not in text):
            fail(text)

        # 3. ... and installs it: agents need a reviewer's approval in this screen
        text = mcp.tool("install_feature", {"screen": screen, "feature": FEATURE, "adapter": adapter})[0]["text"]
        if "proposed as proposal " not in text:
            fail(text)
        proposal = int(text.split("proposed as proposal ")[1].split()[0].rstrip(".,:;"))

        # The studio peer is told of it, with the head it will approve
        studio.settimeout(20)
        head = None
        while head is None:
            message = receive(studio_stream)
            for open_proposal in message.get("proposals", []) if message.get("type") == "review" else []:
                if open_proposal["id"] == proposal:
                    head = open_proposal["head"]

        # 4. The agent checks its work on the proposal before anyone reviews it: a picture, and the strip's scenarios
        picture = mcp.tool("render_screen", {"proposal": proposal})[0]
        png = base64.b64decode(picture["data"])
        if not (picture["type"] == "image" and png.startswith(b"\x89PNG")):
            fail(picture.get("type"))
        text = mcp.tool("run_scenarios", {"file": strip, "proposal": proposal})[0]["text"]
        if not ("FAILED" not in text and " 0 failed" in text and " 0 passed" not in text):
            fail(text)

        # 5. The person approves it, as a studio peer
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

        # 6. The strip is on main now, with its proof
        text = mcp.tool("get_screen", {"at": "/features/slideSorter"})[0]["text"]
        if not ("app:sinopia" in text and "proof" in text):
            fail(text)
        text = mcp.tool("run_scenarios", {"file": strip})[0]["text"]
        if "FAILED" in text:
            fail(text)
        studio.close()
        session.stop()

        # 7. Orrery's own scenarios, headless, on the screen as shipped
        shots = os.path.join(work, "shots")
        run = subprocess.run([os.path.join(build, "affrescoui"), "test", *SCENARIOS, "--out", shots],
                             capture_output=True, text=True)
        if run.returncode != 0:
            sys.exit(run.stdout + run.stderr)

        # 8. Bodies whose id or parent isn't text still open: the file is the person's to write
        starts_with_odd_bodies(build, work)
    print("orrery: agent install, approval, picture and scenarios passed")


if __name__ == "__main__":
    main()
