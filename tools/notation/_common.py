"""What the notation tools share: the repository's folders, the CLI they run by default, and how they run a program.

Every program is run without a shell and with a time limit, so that one that hangs stops the tool with a message
naming it rather than holding a check or a person forever.
"""

import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
EXAMPLES = os.path.join(ROOT, "examples")

# One call of the CLI (or git) on one file or app: the largest app builds and converts in a few seconds, so a minute
# means it hangs.
CLI_TIMEOUT = 60
# A run the size of a build: the render runner playing every scenario of an app, several times slower than one call.
BUILD_TIMEOUT = 300


def default_cli():
    """The affrescoui program a build in the repository's build/ folder makes; what --cli defaults to."""
    return os.path.join(ROOT, "build", "affrescoui")


def hidden_environment():
    """This process's environment with AFFRESCOUI_HIDDEN=1, so that what the CLI runs opens no window."""
    return dict(os.environ, AFFRESCOUI_HIDDEN="1")


def run_cli(args, timeout=CLI_TIMEOUT, **options):
    """Runs a program (no shell) like subprocess.run, for at most `timeout` seconds.

    Past that it stops the tool, naming the program and its arguments; `options` are subprocess.run's.
    """
    try:
        return subprocess.run(args, timeout=timeout, **options)
    except subprocess.TimeoutExpired:
        sys.stdout.flush()  # what the tool printed before, then why it stopped
        tool = os.path.splitext(os.path.basename(sys.argv[0]))[0]
        sys.exit(f"{tool}: {' '.join(str(arg) for arg in args)} took more than {timeout} s, and was stopped")
