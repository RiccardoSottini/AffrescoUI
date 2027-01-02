"""`affrescoui mcp` as its tests see it: the program itself, started on a socket folder of the test's own, with the test
as the running app at the other end of the socket. Its answers are read as an agent's client reads them.

    server = Server()                       # affrescoui mcp, started by its first use
    server.host = FakeHost(reply)           # request(message) gives the app's answer, or send(message) takes it
    text, failed = server.call_tool("get_screen", {"outline": True})

The functions after it (outline, locate, find_nodes, picks_of, ...) each ask one question of the program through one of its
tools, so a test reads as if it called the function. Only the standard library; the program is $AFFRESCOUI_PROGRAM, else
the build's. The token counts (tests/perf/tokens.py) and the agent benchmark (benchmarks/agents/run.py) use it too.
"""

import atexit
import copy
import itertools
import json
import os
import queue
import shutil
import socket
import subprocess
import sys
import tempfile
import threading

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TIMEOUT = 60  # seconds a test waits for the program: far more than it needs, on a busy machine too

# What the program promises, which the tests hold it to
OUTLINE_MAP = 2400  # characters: the outline map's usual size
GUIDE_TOPIC = 6000  # characters: the most a topic of the format guide gives
COLLECTIONS = 64  # the most collections an outline reads
MAX_EVENTS = 1000  # news kept for get_events
OLDER_HOST = "this host is older and has no commands"
OUTSIDE = "error: {}: must be inside the repository, the working folder or a --root folder"


def program():
    """The affrescoui program under test."""
    return os.environ.get("AFFRESCOUI_PROGRAM") or os.path.join(ROOT, "build", "affrescoui")


def compact(value):
    """JSON as the program writes it to an agent: no spaces, every character as it is."""
    return json.dumps(value, separators=(",", ":"), ensure_ascii=False)


class UnknownTool(Exception):
    """A call that names no tool: a JSON-RPC error, not a tool's failure."""


OPEN = []  # the programs a test started, which close_all() ends


def close_all():
    """Ends every program started since the last time, those the questions below share aside."""
    for server in [server for server in OPEN if server not in SERVERS.values()]:
        server.close()


class Server:
    """`affrescoui mcp` and the app it is connected to. The app is `host`: an object with request(message), which gives
    the answer to a message (its id left out), or send(message), which answers by itself or not at all."""

    def __init__(self, launch=None, roots=(), options=(), folder=None):
        """A program to start on `folder`, or on a folder of its own where this test listens as the app; `launch`,
        `roots` and `options` are its command line's."""
        self.host, self.client, self.ready = None, "agent", False
        self.command = [program(), "mcp"]
        self.listens = folder is None
        self.folder = folder or tempfile.mkdtemp(prefix="afr-m-", dir=None if os.name == "nt" else "/tmp")
        self.command += ["--socket", self.folder]
        for word in launch or []:
            self.command += ["--launch" if word is launch[0] else "--launch-arg", word]
        for root in roots:
            self.command += ["--root", root]
        self.command += options
        self.process = self.listener = self.peer = None
        self.ids, self.answers = itertools.count(1), {}
        self.refused = queue.Queue()  # answers without an id of ours: those to a message as the test wrote it
        self.pushed, self.accepted, self.barriers = queue.Queue(), 0, 0
        self.connected, self.lock = threading.Event(), threading.Lock()
        OPEN.append(self)

    # The client's side

    def start(self, introduce=True):
        """Starts the program unless it runs, and says hello as `client`."""
        if self.process:
            return
        if self.listens:
            self.listen()
        self.log = open(os.path.join(tempfile.mkdtemp(prefix="afr-l-"), "log"), "w+b")
        self.process = subprocess.Popen(self.command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self.log)
        atexit.register(self.close)
        threading.Thread(target=self.read, daemon=True).start()
        if introduce:
            info = {} if self.client == "agent" else {"clientInfo": {"name": self.client, "version": "1"}}
            self.hello = self.ask("initialize", {"protocolVersion": "2025-11-25", "capabilities": {}, **info})["result"]
            if self.ready:
                self.write({"jsonrpc": "2.0", "method": "notifications/initialized"})
                if self.listens:
                    self.connected.wait(TIMEOUT)

    def close(self):
        """Ends the program, and forgets its folders."""
        atexit.unregister(self.close)
        OPEN.remove(self)
        if self.process:
            self.process.stdin.close()
            try:
                self.process.wait(TIMEOUT)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait()
            self.process.stdout.close()
            self.log.close()
            shutil.rmtree(os.path.dirname(self.log.name), ignore_errors=True)
        if self.listener:
            self.listener.close()
        if self.listens:
            shutil.rmtree(self.folder, ignore_errors=True)

    def logged(self):
        """What the program wrote to its log so far."""
        self.log.flush()
        with open(self.log.name, encoding="utf-8") as file:
            return file.read()

    def write(self, message):
        """Sends one line to the program: a message, or a text as it is."""
        line = message if isinstance(message, str) else json.dumps(message)
        self.process.stdin.write((line + "\n").encode("utf-8"))
        self.process.stdin.flush()

    def read(self):
        """Takes what the program says: each answer to whom asked, each notification kept."""
        for line in self.process.stdout:
            message = json.loads(line)
            if "method" in message:
                self.pushed.put(message)
                continue
            waiter = self.answers.pop(message["id"], None) if isinstance(message["id"], str) else None
            (waiter or self.refused).put(message)

    def ask(self, method, params, wait=True):
        """The program's answer to one request, a result or an error; with `wait` false, the queue it comes in."""
        rid, answer = f"t{next(self.ids)}", queue.Queue()
        self.answers[rid] = answer
        self.write({"jsonrpc": "2.0", "id": rid, "method": method, "params": params})
        return answer.get(timeout=TIMEOUT) if wait else answer

    def call_tool(self, name, arguments):
        """One tool's answer, as (its text, or its blocks when it gives more than one, whether it failed)."""
        self.start()
        answer = self.ask("tools/call", {"name": name, "arguments": arguments})
        if "error" in answer:
            raise UnknownTool(answer["error"]["message"])
        content, failed = answer["result"]["content"], bool(answer["result"].get("isError"))
        self.barrier()
        return (content[0]["text"] if len(content) == 1 and content[0]["type"] == "text" else content), failed

    def exchange(self, *messages):
        """The answers to messages as the test writes them, up to the first that has one after them all."""
        for message in messages:
            self.write(message)
        self.ask("ping", {})
        return [self.refused.get_nowait() for _ in range(self.refused.qsize())]

    def tools(self):
        """The list of the program's tools."""
        self.start()
        return self.ask("tools/list", {})["result"]["tools"]

    def notifications(self):
        """What the program has told the client since the last time, as the parameters of each."""
        return [self.pushed.get_nowait()["params"] for _ in range(self.pushed.qsize())]

    # The app's side

    def listen(self):
        """Opens the app's socket."""
        os.chmod(self.folder, 0o700)
        self.listener = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.listener.bind(os.path.join(self.folder, "agent.sock"))
        self.listener.listen(16)
        threading.Thread(target=self.accept, daemon=True).start()

    def accept(self):
        """Takes the program's connections, one at a time."""
        while True:
            try:
                peer, _ = self.listener.accept()
            except OSError:  # closed: the test is over
                return
            self.accepted += 1
            self.peer = peer
            self.connected.set()
            threading.Thread(target=self.serve, args=(peer,), daemon=True).start()

    def serve(self, peer):
        """Answers the program's messages with the test's host."""
        with peer.makefile("rb") as stream:
            for line in stream:
                message = json.loads(line)
                if self.barriers and message["type"] == "getCatalog" and "host" not in message:
                    self.barriers -= 1
                    self.say({"type": "catalog", "catalog": {}, "id": message["id"]})
                elif hasattr(self.host, "send"):
                    self.host.server = self
                    self.host.send(message)
                elif self.host is not None and "id" in message:
                    rid = message.pop("id")
                    reply = self.host.request(message)
                    self.say({**reply, "id": rid})

    def say(self, message):
        """Sends the program one message from the app: an object, or bytes as they are."""
        line = message if isinstance(message, bytes) else (json.dumps(message) + "\n").encode("utf-8")
        with self.lock:
            self.peer.sendall(line)

    def barrier(self):
        """Returns once the program has taken all the app said, and the app all the program said of it."""
        if not self.connected.is_set() or not self.listens:
            return
        for _ in range(2):  # the second's question comes after what the program said of the first's news
            self.barriers += 1
            self.ask("tools/call", {"name": "get_catalog", "arguments": {}})

    def reply(self, arguments):
        """The answer of the reply tool."""
        return self.call_tool("reply", arguments)

    def on_request(self, message, settled=True):
        """A person's request (or any other news), told by the app; with `settled`, taken by the program."""
        self.start()
        if not self.connected.is_set():
            self.barriers += 1
            self.ask("tools/call", {"name": "get_catalog", "arguments": {}})
        self.say(message)
        if settled:
            self.barrier()

    def wait_for_request(self, timeout=1):
        """The next request the agent hasn't had, as the program gives it; None when none comes."""
        text, _ = self.call_tool("wait_for_request", {"timeout_seconds": timeout})
        given = json.loads(text)
        return given if given.get("request_id") else None

    def take_events(self):
        """The news since the last call."""
        self.start()
        if not self.connected.is_set() and self.listens:
            self.barriers += 1
            self.ask("tools/call", {"name": "get_catalog", "arguments": {}})
        self.barrier()
        return json.loads(self.call_tool("get_events", {})[0])


def instructions():
    """What the program tells an agent of itself."""
    server = shared()
    server.start()
    return server.hello["instructions"]


def serve_prompt():
    """The prompt that has an agent serve the app."""
    server = shared()
    server.start()
    (prompt,) = server.ask("prompts/list", {})["result"]["prompts"]
    return server.ask("prompts/get", {"name": prompt["name"]})["result"]["messages"][0]["content"]["text"]


def tools():
    """The list of the program's tools."""
    return shared().tools()


class DocumentHost:
    """An app that shows one document, whatever it is asked."""

    def __init__(self, document, collections=None, form=None, **more):
        """An app showing `document`, with the collections and the form it says, and any more of its answer."""
        self.asked = []
        self.reply = {"type": "document", "document": document, "state": document.get("state"), "revision": 1, **more}
        if collections is not None:
            self.reply["collections"] = collections
        if form is not None:
            self.reply["form"] = form

    def request(self, message):
        """Gives the document."""
        self.asked.append(message)
        return self.reply


SERVERS = {}  # one program for each command line, for the questions below, which leave nothing behind


def shared(*options, ready=False):
    """The program these questions share, started with `options`."""
    key = (options, ready)
    if key not in SERVERS:
        SERVERS[key] = Server(options=options)
        SERVERS[key].ready = ready
    return SERVERS[key]


def ask(host, name, arguments, *options):
    """One tool's text for an app; a failure is a ValueError with its reason."""
    server = shared(*options)
    server.host = host
    text, failed = server.call_tool(name, {key: value for key, value in arguments.items() if value is not None})
    if failed:
        raise ValueError(text.removeprefix("error: "))
    return text


def outline(document, at=None, depth=None, collections=None, form=None):
    """get_screen's outline of a document."""
    host = DocumentHost(document, collections, form)
    return ask(host, "get_screen", {"outline": True, "at": at, "depth": depth}).split("\n", 1)[1]


def outline_map(document, most=OUTLINE_MAP, collections=None, form=None):
    """get_screen's first outline when large screens get a map of at most `most` characters."""
    host = DocumentHost(document, collections, form)
    return ask(host, "get_screen", {"outline": True}, "--outline-map", str(most)).split("\n", 1)[1]


def first_outline(document):
    """The outline an agent reads first."""
    return outline(document)


def summary(node, address):
    """What the outline says of a node after its address."""
    return outline({"root": node}).removeprefix(address + " ")


POINTERS = {}  # pointers()'s last document and answer


def pointers(document):
    """The JSON Pointer of every id in a document, as "#id": the first place that has it, in the root, the screens, the
    templates, the overlays, then the components. For the tests' own use, which asks for thousands of them."""
    if POINTERS.get("document") is document:
        return POINTERS["found"]
    found = {}

    def walk(node, pointer):
        if not isinstance(node, dict):
            return
        if isinstance(node.get("id"), str):
            found.setdefault("#" + node["id"], pointer)
        children = node.get("children")
        for index, child in enumerate(children if isinstance(children, list) else []):
            walk(child, f"{pointer}/children/{index}")

    walk(document.get("root"), "/root")
    for section in ("screens", "templates", "overlays"):
        for name, node in (document.get(section) or {}).items():
            walk(node, f"/{section}/{name}")
    for name, component in (document.get("components") or {}).items():
        walk((component or {}).get("node"), f"/components/{name}/node")
    POINTERS.update(document=document, found=found)
    return found


def find_node(document, node_id):
    """The JSON Pointer of a node by its id, and the node; None if none has it."""
    pointer = pointers(document).get("#" + node_id)
    if pointer is None:
        return None
    node = document
    for part in pointer.split("/")[1:]:
        node = node[int(part)] if isinstance(node, list) else node[part.replace("~1", "/").replace("~0", "~")]
    return pointer, node


def node_type(node, styles=None):
    """A node's type as a pick says it: its own, else its style's (a style may name one), else "panel"; a use's
    component."""
    if "use" in node:
        return f"use {node['use']}"
    for _ in range(16):  # as deep as the engine follows styles
        if isinstance(node.get("type"), str):
            return node["type"]
        style = (styles or {}).get(node.get("style")) if isinstance(node.get("style"), str) else None
        if not isinstance(style, dict):
            break
        node = style
    return "panel"


def locate(document, address):
    """The JSON Pointer an address names, and what is there."""
    text = ask(DocumentHost(document), "get_screen", {"at": address})
    found = json.loads(text)
    return found["at"], found["node"]


def node_at(document, address, depth=None):
    """What is at an address, its deeper children by their addresses."""
    return json.loads(ask(DocumentHost(document), "get_screen", {"at": address, "depth": depth}))["node"]


def pruned(node, address, depth):
    """A node to a depth, its deeper children by their addresses; `address` is its own "#id"."""
    return node_at({"root": node}, address, depth)


def definitions(document):
    """A program's definitions as the outline lists them: (address, form, text) each."""
    lines = [line.rsplit(" ", 1) for line in outline(document).split("\n") if line.startswith("/program/")]
    return [(address, form, locate(document, address)[1]) for address, form in lines]


def find_nodes(document, kind=None, text=None, prop=None, value=None, limit=None):
    """find_nodes's answer for a document."""
    return ask(DocumentHost(document), "find_nodes",
               {"type": kind, "text": text, "property": prop, "value": value, "limit": limit})


def changes_since(before, after):
    """What a second read of the document says changed."""
    server = Server()
    try:
        for document in (before, after):
            server.host = DocumentHost(document)
            text = server.call_tool("get_screen", {})[0]
        return json.loads(text).get("changes", [])
    finally:
        server.close()


def screen_info(reply):
    """What get_screen says of the screen before its document, for the app's answer `reply`."""
    head = reply.get("head") or {}
    return {"revision": reply.get("revision"), "head": head.get("short"), "you": reply.get("you"),
            "canReview": reply.get("canReview"), "mode": reply.get("mode"), "grants": [], "proposals": []}


GUIDE = {}  # the program started on the last guide asked of, and that guide


def format_guide(guide, topic=None):
    """get_format_guide's answer with another guide than the program's own; None when it has no such topic."""
    if GUIDE.get("text") != guide or GUIDE["server"] not in OPEN:
        folder = tempfile.mkdtemp(prefix="afr-g-")
        atexit.register(shutil.rmtree, folder, ignore_errors=True)
        with open(os.path.join(folder, "guide.md"), "w", encoding="utf-8", newline="") as file:
            file.write(guide)
        GUIDE.update(text=guide, server=Server(options=["--guide", os.path.join(folder, "guide.md")]))
    text, failed = GUIDE["server"].call_tool("get_format_guide", {} if topic is None else {"topic": topic})
    return None if failed else text


def guide_sections(guide):
    """What get_format_guide gives for each heading of a guide, and for each page a long one continues on."""
    titles = [line.lstrip("#").strip().replace("`", "") for line in guide.split("\n") if line.startswith("##")]
    sections = []
    while titles:
        title = titles.pop(0)
        text = format_guide(guide, title)
        sections.append((title, text or ""))
        follow = (text or "").rpartition('Continued in the topic "')[2]
        if text and 'Continued in the topic "' in text and follow.endswith('".'):
            titles.insert(0, follow[:-2])
    return sections


def own_guide(topic=None):
    """get_format_guide's answer with the guide built into the program."""
    return ask(None, "get_format_guide", {"topic": topic})


def source_reply(source, document=None, depth=None):
    """get_source's answer for what the app says of a node, `document` being the app's if it gives one."""
    return ask(SourceHost(source, document), "get_source", {"at": source["node"]},
               *([] if depth is None else ["--source-depth", str(depth)]))


class SourceHost:
    """An app that says where one node is written, and its document if it has one to give."""

    def __init__(self, source, document):
        """An app with that answer and that document."""
        self.source, self.document, self.asked = source, document, []

    def request(self, message):
        """Gives one or the other."""
        self.asked.append(message["type"])
        if message["type"] == "getSource":
            return {"type": "source", "source": self.source}
        return {"type": "document", "document": self.document} if self.document else {"type": "rejected", "error": "no"}


def needs_document(source, depth):
    """Whether get_source reads the document too, to write a node to a depth."""
    host = SourceHost(source, None)
    ask(host, "get_source", {"at": source["node"]}, *([] if depth is None else ["--source-depth", str(depth)]))
    return "getDocument" in host.asked


def told(**request):
    """A person's request from inside the app: (what wait_for_request gives, what the client was told)."""
    server = Server()
    server.ready = True
    try:
        server.on_request({"type": "request", "id": "ask-1", "from": "user", "text": "a", "source": "screen", **request})
        return server.wait_for_request(1), server.notifications()[0]
    finally:
        server.close()


def picks_of(records):
    """The picks a request keeps of what came with it, its drawing aside."""
    return [pick for pick in told(picks=records)[0].get("picks", []) if pick.get("kind") != "sketch"]


def sketches_of(records):
    """The drawing a request keeps of what came with it."""
    return [pick for pick in told(picks=records)[0].get("picks", []) if pick.get("kind") == "sketch"]


def pick_lines(records):
    """What the client is told of what a person pointed at and drew, a line each."""
    return told(picks=records)[1]["content"].split("\n")[2:]


def command_list(answer):
    """list_commands's text for the app's answer."""
    return ask(DocumentHost({}, **answer), "list_commands", {})


def run_command(host, arguments):
    """run_command's answer from an app, as (text, whether it failed)."""
    server = shared()
    server.host = host
    return server.call_tool("run_command", arguments)


def command_line(command, everything=False):
    """list_commands's line for one command."""
    return ask(DocumentHost({}, type="commands", commands=[command]), "list_commands",
               {"all": True} if everything else {}).split("\n")[1]


def argument_text(name, schema, described):
    """What list_commands says of one argument."""
    line = command_line({"name": "c", "run": "allow", "enabled": True, "arguments": {name: schema}}, described)
    return line.rstrip()[len("c("):-1]
