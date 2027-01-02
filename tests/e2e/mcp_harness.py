"""What the end-to-end tests of the examples share: `affrescoui mcp` over stdio, as an agent's client runs it, a
connection to a host's socket, and a work folder whose host and servers are always stopped.

    sys.path.insert(0, os.path.join(ROOT, "tests", "e2e"))
    from mcp_harness import connect, fail, launch

    with launch("afr-xx-") as session:          # a short folder: socket paths are limited to about 100 bytes
        session.start_host(build, screen, "--grant", "assistant")
        studio, stream = connect(os.path.join(session.sockets, "studio.sock"))
        mcp = session.mcp(os.path.join(build, "affrescoui"))
        text = mcp.tool("get_screen", {"at": "#title"})[0]["text"]
        if "title" not in text:
            fail(text)

On leaving the block, even by a failure, the MCP servers it started are closed, the host is stopped (terminated, then
killed if it hasn't exited in CLOSE_TIMEOUT seconds) and the work folder is removed. Only the standard library.
"""

import contextlib
import json
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# How long a host has to open its socket: it starts in well under a second, but a sanitizer build on a busy CI
# machine is many times slower
CONNECT_TIMEOUT = 20.0
# How long a stopped server or host has to exit before it is killed, so that a test never ends with one left running
CLOSE_TIMEOUT = 10


def fail(message):
    """Ends the test with a reason (exit status 1, whatever the reason is: None too): a check that `python -O`, unlike
    an assert, can't take out."""
    sys.exit(str(message))


def receive(stream):
    """Reads one JSON message, a line, from a host's socket; ends the test if the host has closed the connection."""
    line = stream.readline()
    if not line:
        fail("the server closed the connection")
    return json.loads(line)


def connect(path, timeout=CONNECT_TIMEOUT, read_timeout=None):
    """Connects to a host's socket, retrying while the host starts, and reads its hello.

    `read_timeout` (seconds, or None to wait as long as it takes) bounds every read after. Returns the socket and a
    line reader/writer on it.
    """
    deadline = time.monotonic() + timeout
    while True:
        peer = socket.socket(socket.AF_UNIX)
        try:
            peer.connect(path)
            break
        except OSError:
            peer.close()
            if time.monotonic() > deadline:
                fail(f"the host never opened {os.path.basename(path)}")
            time.sleep(0.1)
    peer.settimeout(read_timeout)
    stream = peer.makefile("rwb")
    stream.readline()  # hello
    return peer, stream


def texts(content):
    """A tool's content list as its text blocks, joined by new lines."""
    return "\n".join(block.get("text", "") for block in content)


def asks_microphone(screen):
    """Whether the host would ask for the microphone before it opens a screen: its folder's manifest, in either
    notation, declares it, or it has none (a copy in a work folder) and includes the assistant, which uses it."""
    folder = screen if os.path.isdir(screen) else os.path.dirname(screen)
    manifests = [path for path in (os.path.join(folder, name) for name in ("app.json", "app.lisp"))
                 if os.path.exists(path)]
    with open(manifests[0] if manifests else screen, encoding="utf-8") as file:
        text = file.read()
    return "microphone" in text if manifests else "assistant.json" in text or "assistant.lisp" in text


class Mcp:
    """`affrescoui mcp` over stdio, as an agent's client runs it."""

    def __init__(self, socket_dir, cli=None, root=None, client="e2e"):
        """Starts it on `socket_dir` and says hello as `client`.

        `cli` is the affrescoui program (the build's under test, not one on the PATH; None: $AFFRESCOUI_CLI, else the
        one in build/), and `root` a folder within its reach besides the repository, as the folder of a screen outside it
        must be.
        """
        cli = cli or os.environ.get("AFFRESCOUI_CLI") or os.path.join(ROOT, "build", "affrescoui")
        command = [cli, "mcp", "--socket", socket_dir] + (["--root", root] if root else [])
        environment = dict(os.environ, AFFRESCOUI_CLI=cli)
        self.proc = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                                     text=True, encoding="utf-8", env=environment)
        self.next_id = 0
        self.call("initialize", {"protocolVersion": "2025-06-18", "capabilities": {},
                                 "clientInfo": {"name": client, "version": "1"}})

    def call(self, method, params):
        """Sends one JSON-RPC request and returns its result; ends the test on an error or a closed server."""
        self.next_id += 1
        self.proc.stdin.write(json.dumps({"jsonrpc": "2.0", "id": self.next_id, "method": method,
                                          "params": params}) + "\n")
        self.proc.stdin.flush()
        while True:
            line = self.proc.stdout.readline()
            if not line:
                fail(f"{method}: the server closed the connection")
            message = json.loads(line)
            if message.get("id") == self.next_id:
                if "error" in message:
                    fail(f"{method}: {message['error']}")
                return message["result"]

    def tool(self, name, arguments, failing=False):
        """Calls a tool and returns its content list; ends the test unless it failed exactly when `failing`."""
        result = self.call("tools/call", {"name": name, "arguments": arguments})
        if bool(result.get("isError")) != failing:
            fail(f"{name}: {texts(result['content']) or result['content']}")
        return result["content"]

    def close(self):
        """Stops the server: closes its input, and kills it if it hasn't exited in CLOSE_TIMEOUT seconds."""
        if self.proc.stdin and not self.proc.stdin.closed:
            self.proc.stdin.close()
        stop(self.proc)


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


def stop(process, terminate=False):
    """Waits CLOSE_TIMEOUT seconds for a process to exit, terminating it first if `terminate`; then kills it."""
    if process.poll() is not None:
        return
    if terminate:
        process.terminate()
    try:
        process.wait(timeout=CLOSE_TIMEOUT)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait()


class Session:
    """A test's work folder, with its sockets' folder `sockets` and data folder `data` inside, and the host and MCP
    servers started in it."""

    def __init__(self, work):
        """A session in the folder `work`."""
        self.work = work
        self.sockets = os.path.join(work, "s")
        self.data = os.path.join(work, "data")
        self.hosts = []
        self.servers = []

    def start_host(self, build, screen, *args):
        """Starts the build's affrescoui_launcher on `screen` with this session's sockets and data (and the channels
        inside screens on the same sockets), and `args`; returns its process.

        An app that asks for the microphone, as each with the assistant does, is granted it here, so that the host doesn't
        wait for a person's answer: only the person's own press turns it on, and no test makes one."""
        if asks_microphone(screen):
            args += ("--grant", "microphone")
        host = subprocess.Popen([os.path.join(build, "affrescoui_launcher"), screen, "--socket", self.sockets,
                                 "--data", self.data, *args],
                                env=dict(os.environ, AFFRESCOUI_SOCKET_DIR=self.sockets),
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.hosts.append(host)
        return host

    def mcp(self, cli=None, root=None, client="e2e"):
        """Starts an MCP server on this session's sockets (Mcp's arguments); it is closed with the session."""
        server = Mcp(self.sockets, cli, root, client)
        self.servers.append(server)
        return server

    def stop(self):
        """Closes the MCP servers, then stops the hosts: what a test does before it plays scenarios on its own."""
        for server in self.servers:
            server.close()
        for host in self.hosts:
            stop(host, terminate=True)
        self.servers, self.hosts = [], []


@contextlib.contextmanager
def launch(prefix):
    """A session in a new work folder named `prefix` and a few letters (keep it short: socket paths are limited to
    about 100 bytes); on leaving, even by a failure, it is stopped and its folder removed."""
    session = Session(tempfile.mkdtemp(prefix=prefix))
    try:
        yield session
    finally:
        session.stop()
        shutil.rmtree(session.work, ignore_errors=True)
