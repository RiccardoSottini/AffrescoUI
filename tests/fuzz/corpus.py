#!/usr/bin/env python3
"""Writes the seed corpora and dictionaries of the fuzz targets (README.md), from the sources they stand for.

- json:       the documents the engine holds (documents()), the JSON examples in the docs, nesting at the limit, settings
              and colour theme files with comments and trailing commas;
- expression: every {{...}} and every "$" operator in the templates and in SCREEN_FORMAT.md;
- revision:   the revisions in the docs, and edits of every kind to the JSON template's nodes and state;
- delta:      the JSON template and changed copies of it (keys reordered, a node added), with deltas to apply;
- undo:       a few revisions on the JSON template and on a program, later ones changing again what earlier ones did,
              and the undo of one of them with each kind of choice (drop, keep, then);
- sculpt:     each gesture on each kind of part of Sculpt's own screen (tests/fuzz/sculpt.cpp), and a few on a
              program of the input's own;
- merge:      the JSON template as base, and two changed copies of it (a node added, a key added in the middle, a
              definition changed on both sides);
- session:    every message a peer may send (the table in SCREEN_FORMAT.md, "Peers and the live protocol"), alone
              and in short conversations between the agent and the reviewer (lines starting with '>');
- device_sync: each message a device sends an app's home, alone, one after the other, and between the home's own changes;
- commands:   each command message from each peer, and short conversations with runs that wait;
- text:       every text of the templates and of the rendering check's screens;
- cli:        the templates and the rendering check's screens as written, and nodes without ids;
- actions:    every action and handler of the templates, and steps that spend a whole work budget.
- updates:    the screens and steps kept in seeds/updates/ (nested repeats, components, a program, a set past a
              list's end).
- morph:      scripts over the target's own small screen: revisions that move, add, remove and change text and
              colour, actions, "morph" keys, waits of 0 to 300 ms, captures mid-morph, holding and scrubbing.
- lenses:     scripts over the target's own small app (a data model, a grouped repeat, a placed state list, a
              computed list): data changes, revisions, lens switches with mappings, edits through a lens by drag
              and click, "shape" keys, revisions naming the lens layer, waits; then every lens cleared.
- portals:    scripts over the target's own small app, and the templates' screens: portals opened and closed on
              parts, rows (by `id` and by `ref`) and a component's use, under list changes and revisions that move,
              wrap, delete and restore their parts.
- forms:      scripts over the target's own small app (three forms sharing their parts' ids): widths across each
              form's bound, forms added, changed and removed by revisions (reserved, long and odd names, nodes that
              aren't roots), pins of forms, of "auto" and of none, actions that pin, waits mid-morph; and a Tempo-like
              screen with forms of its own.
- style:      scripts over the target's own small screen (blurred parts nested, turned, cached, translucent and in
              a snapshot; cards with momentum in a column that scrolls): backdrop, elevation and drag values good and
              broken, backdrops and springs set on parts, carries, flicks, drags and scrolls, and a screen of its own.
- lookups:    the GSUB and GPOS tables of the examples' fonts and the rendering check's (binary seeds);
- image:      the rendering check's PNG, JPEG and SVG files (binary seeds);
- data_uri:   the same PNG and JPEG files as data: URIs;
- path:       every path data of the templates, the rendering check's screens and the charts, with drawing bytes;
- scenarios:  the rendering check's scenarios files;
- png:        small PNG files of every kind the golden-image reader takes (RGB, RGBA, each row filter, stored data);
- frames:     Content-Length frames and lines, as a service process writes them;
- device_link: a phone's requests, openings with nothing and with a byte changed, records, page addresses and frames.
- html_view: what a page of elements sends to its app, a line each.
- http_request: requests to the listener, one after another, with bodies by length and in chunks.
- web_request: what a browser tells an app's pages of itself, its languages, and its page's messages.
- peer_handshake: a remote peer's upgrade requests, well formed and not, and first "auth" messages.
- bencode, nrepl: an editor's first nREPL messages, then (bencode) the files kept in seeds/bencode/.
- server: calls to the target's small server, by name and by shape, and a server's document.
- feature_manifest, catalog_index, signature: Forge's feature manifests and its catalogue (examples/forge).
- app_manifest: every app's app.lisp, and the documents as screens whose capabilities are read.
- package:    packages made here, of each kind (a version's changes, a whole app), with state and an asset.
- composition: Sinopia's slide sorter with Tempera's adapters, good and broken, and Tempera's points and exports.
- url:        an allowlist entry, a line feed, then a URL: remote peers', sign-in's and a document server's;
- oauth:      token and device-code responses, an ID token, base64url (the first byte picks which);
- token_file: a document server's token file, with comments and blank lines;
- git_policy: a git run's arguments, separated by zero bytes, and a repository's own config (the same input read twice);
- git_output: `git status --porcelain=v2 -z --branch`, `git for-each-ref` and two texts to diff (the first byte picks);
- history:    refs.json (even first byte) or a commit object (odd first byte) of a history on disk.
- gltf:       a small .gltf (a triangle, its material, a clip) with its buffer as data:, a .glb of it, broken copies;
- scene:      a scene node's scene, animations and time, with primitives, lights, clips and that model placed in it.
- images:     the "images" sections of the docs and the rendering check's screens, with the "image" steps they run.
- audio:      small WAV files made here (8-bit, 16-bit, float, stereo, cut short), each after a mode byte for every
              way they arrive (bytes in memory or a stream, the chunk size, the encoding hinted).
- key_press:  key chords, as the "keys" of a screen and the "press" step write them.
- strings_message: the examples' translations (locales/), with parameters for their messages, and messages of
                 every construct: plurals, selects, nesting, "#", quotes, and the formats' patterns and units.
- notation:   the templates as JSON (written in the Lisp notation by the target), and Lisp texts of every kind.
- lisp:       the examples' Lisp files, and programs of every construct of the language: closures, macros, tail calls,
              conditions, templates, the forms that define, and what runs out each limit.

Every other target CMakeLists.txt declares (icc, path_tree, provider_answer, ...) starts from the files kept in
seeds/<target>/, if any, and its regressions, without a dictionary.

Generated rather than checked in, so the seeds follow the templates and the docs as they change; the inputs that found
a bug are checked in, in regressions/<target>/, and added as they are. A regressions folder whose target is gone is
named on the standard error. The same sources give the same files, whatever the run.
Usage: tests/fuzz/corpus.py [--out build/fuzz-corpus]  ->  <out>/<target>/ and <out>/<target>.dict
"""

import argparse
import base64
import hashlib
import json
import re
import shutil
import struct
import subprocess
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
EXAMPLES = ROOT / "examples"
DOCS = [ROOT / "SCREEN_FORMAT.md", ROOT / "VERSION_CONTROL.md"]
TEMPLATE = ROOT / "tests" / "fuzz" / "template.screen.json"  # a whole app's screen, as the engine holds one
MAX_NESTING = 256  # maxNesting in modules/shared/core/include/affresco/core/Json.hpp

# Values for the fields the protocol table names, and the fields of the messages it lists without them
FIELD_VALUES = {"revision": "HEAD~1", "proposal": 1, "head": "", "dontAskAgain": True, "from": 0, "to": "HEAD",
                "name": "plugin", "limit": 5, "text": "Make the status bar dark", "request": "r1", "mode": "plan",
                "rule": "agent(/actions)", "reason": "Not now", "at": "#title",
                "patch": [{"op": "replace", "path": "#statusText/text", "value": "Saved"}]}
MORE_FIELDS = {"revert": ["revision"], "reject": ["proposal", "reason"], "preview": ["proposal"], "setMode": ["mode"],
               "revoke": ["rule"]}


def templates():
    """The shipped templates' folders (examples/templates.lisp), by name."""
    listed = (EXAMPLES / "templates.lisp").read_text(encoding="utf-8")
    return [EXAMPLES / folder for folder in sorted(set(re.findall(r':[\w-]+ "([\w./-]+)"', listed)))]


def documents():
    """Screens as the engine holds them, (name, document): the fuzz template, the rendering check's, then each
    shipped template as its program builds it, without the program (the build's CLI, left out without one)."""
    if not BUILT:
        paths = [TEMPLATE] + sorted((ROOT / "tests" / "render" / "screens").glob("*.json"))
        read = ((path.name, json.loads(path.read_text(encoding="utf-8"))) for path in paths)
        BUILT.extend((name, value) for name, value in read
                     if isinstance(value, dict) and value.get("format") == "affrescoui-screen")
        for folder in templates() if CLI else []:
            run = subprocess.run([str(CLI), "run", "--print", str(folder / "index.screen.lisp")], capture_output=True,
                                 text=True)
            if run.returncode == 0:
                document = json.loads(run.stdout)
                document.pop("program", None)
                BUILT.append((folder.parent.name, document))
    return BUILT


def compact(value):
    """The value as one line of JSON, as peers send it."""
    return json.dumps(value, separators=(",", ":"), ensure_ascii=False)


def doc_blocks():
    """The JSON examples in the docs that parse."""
    blocks = []
    for doc in DOCS:
        for text in re.findall(r"```json\n(.*?)```", doc.read_text(encoding="utf-8"), re.S):
            try:
                blocks.append(json.loads(text))
            except json.JSONDecodeError:
                pass  # an example with "..." in it
    return blocks


def walk(value):
    """Every value inside a JSON value, itself included."""
    yield value
    children = value.values() if isinstance(value, dict) else value if isinstance(value, list) else []
    for child in children:
        yield from walk(child)


def json_seeds():
    """The json target's seeds."""
    seeds = [json.dumps(document, indent=1, ensure_ascii=False) for _, document in documents()]
    seeds += [json.dumps(block, indent=1) for block in doc_blocks()]
    seeds.append("[" * MAX_NESTING + "]" * MAX_NESTING)  # the deepest accepted
    seeds.append("[" * (MAX_NESTING + 1) + "]" * (MAX_NESTING + 1))  # one too deep
    seeds.append('{"a": /* comment */ [1, 2.5e3, -0, "\\u00e9\\ud83d\\ude00", true, null]} // end')
    return seeds


def diff_seeds():
    """The diff_functions target's seeds: an options byte, then an original and a modified text cut at a zero byte."""
    pairs = [("a\nb\nc\n", "a\nB\nc\nd\n"), ("", "one\n"), ("  x\n", "x  \n"),
             ('{"a": [1, 2], "b": {"c": 3}}', '[{"op": "add", "path": "/a/-", "value": 4}, {"op": "copy", '
              '"from": "/b", "path": "/d"}, {"op": "move", "from": "/a/0", "path": "/e"}]'),
             ('{"a~b": {"c/d": 1}}', '[{"op": "test", "path": "/a~0b/c~1d", "value": 1}, {"op": "remove", '
              '"path": "/a~0b"}]')]
    return [bytes([options]) + original.encode() + b"\0" + modified.encode()
            for options in (0, 1, 6, 255) for original, modified in pairs]


def expression_seeds():
    """The expression target's seeds: insides of {{ }} as they are, operators as JSON."""
    texts = [json.dumps(document, ensure_ascii=False) for _, document in documents()]
    texts.append(DOCS[0].read_text(encoding="utf-8"))
    seeds = {inner.strip() for text in texts for inner in re.findall(r"\{\{(.*?)\}\}", text, re.S)}
    seeds = {seed.replace('\\"', '"') for seed in seeds if seed}
    for _, document in documents():
        for value in walk(document):
            if isinstance(value, dict) and len(value) == 1 and next(iter(value)).startswith("$"):
                seeds.add(compact(value))
    return sorted(seeds)


def template_ids():
    """The ids of the JSON template's nodes, in document order."""
    ids = []
    for value in walk(json.loads(TEMPLATE.read_text(encoding="utf-8")).get("root", {})):
        if isinstance(value, dict) and isinstance(value.get("id"), str) and value["id"] not in ids:
            ids.append(value["id"])
    return ids


def program_revisions():
    """Revisions on a document that holds a program (the fixture in tests/fuzz/revision.cpp): each kind of definition
    replaced, added, taken away; a keyword edit; and what must be refused."""
    at = "/program/app.lisp/"
    return [
        {"author": "agent", "set": {at + "helper": '(defn helper "New." [n] (+ n 2))'}},
        {"author": "agent", "set": {at + "save": '(defn save "Mine." [] (call "y"))'}},
        {"author": "agent", "set": {at + "go/:title": "Run"}},
        {"author": "studio", "set": {at + "main/:state/:n": 5}},
        {"author": "agent", "set": {at + "defkey mod+x": '(defkey "mod+x" save)'}},
        {"author": "agent", "set": {at + "rooms": '(def rooms "Loops." (loop [] (recur)))'}},
        {"author": "agent", "set": {at + "twice": '(defmacro twice "Runs." [x] (call "y") x)'}},
        {"author": "agent", "patch": [{"op": "remove", "path": at + "helper"}]},
        {"author": "agent", "patch": [{"op": "move", "from": at + "helper", "path": at + "other"}]},
        {"author": "agent", "patch": [{"op": "copy", "from": at + "save", "path": at + "main"}]},
        {"author": "studio", "set": {"/state/n": 9, at + "main/:state/:n": 2}},
        {"author": "agent", "set": {at + "add-hook after-go save": "(add-hook after-go save)"}},
        {"author": "agent", "set": {at + "advice save around go": "(advice save :around go)"}},
        {"author": "agent", "set": {at + "advice call before go": "(advice call :before go)"}},
        {"author": "agent", "set": {at + "add-hook after-go call": "(add-hook after-go call)"}},
        {"author": "agent", "patch": [{"op": "remove", "path": at + "advice helper before go"}]},
        {"author": "agent", "set": {at + "remove-hook after-go helper": "(remove-hook after-go helper)"}},
        {"author": "agent", "set": {at + "call": '(defn call "Takes save\'s step over." [x] nil)'}},
        {"author": "agent", "set": {at + "accept": '(defn accept "Named like a review step." [] nil)'}},
    ]


def feature_revisions():
    """Revisions on the fixture's feature that holds a program (tests/fuzz/revision.cpp): one installed, its definition
    changed and added to, switched off and on, and removed; and what must be refused."""
    at = "/features/tally/provides/program/feature.lisp/"
    program = {"feature.lisp": {"state.mark": '(defstate mark {:on false} "Its state.")',
                                "mark-flip": '(defn mark-flip "Flips." [] (toggle "state.mark.on"))'}}
    record = {"release": "1.0.0", "source": "revision", "enabled": True, "order": 1, "provides": {"program": program}}
    return [
        {"author": "agent", "set": {"/features/mark": record}},
        {"author": "agent", "set": {at + "tally-bump": '(defn tally-bump "Counts twice." [] (set "state.tally.n" 2))'}},
        {"author": "agent", "set": {at + "tally-reach": '(defn tally-reach "Reaches." [] (set "state.n" 0) (call "x"))'}},
        {"author": "agent", "set": {at + "advice go around tally-bump": "(advice go :around tally-bump)"}},
        {"author": "agent", "set": {at + "accept": '(defn accept "Named like a review step." [] nil)'}},
        {"author": "agent", "set": {"/features/tally/enabled": False}},
        {"author": "studio", "set": {"/features/tally/order": 3}},
        {"author": "agent", "set": {at + "add-hook after-go tally-bump": "(add-hook after-go tally-bump)"}},
        {"author": "agent", "patch": [{"op": "remove", "path": at + "tally.go"}]},
        {"author": "agent", "patch": [{"op": "remove", "path": "/features/tally"}]},
        {"author": "agent", "remove": ["/features/tally/provides/program"]},
    ]


def revisions():
    """Revisions for the JSON template: from the docs, and edits of every kind to its nodes and state."""
    found = [block for block in doc_blocks() if isinstance(block, dict) and
             any(key in block for key in ("set", "add", "remove", "move", "patch"))]
    found = [{key: value for key, value in block.items() if key != "type"} for block in found]
    ids = template_ids()
    state = json.loads(TEMPLATE.read_text(encoding="utf-8"))["state"]
    for index, node in enumerate(ids):
        author = ("studio", "agent")[index % 2]
        found.append({"author": author, "message": "Recolour", "set": {f"#{node}/color": "#1e293b"}})
        found.append({"author": author, "add": {f"#{node}/children/-": {"id": f"new{index}", "type": "label",
                                                                        "text": "{{state.board}}"}}})
        found.append({"author": author, "remove": [f"#{node}"]})
        found.append({"author": author, "move": {f"#{node}": f"#{ids[0]}/children/0"}})
    for key, value in state.items():
        found.append({"author": "agent", "set": {f"/state/{key}": value}, "parent": 0})
    found.append({"author": "agent", "message": "An action", "set": {"/actions/fuzz": [{"set": "state.filter",
                                                                                         "value": "bug"}]}})
    found.append({"author": "studio", "patch": [
        {"op": "add", "path": "/state/extra", "value": [1, 2]}, {"op": "copy", "from": "/state/extra", "path": "/state/copy"},
        {"op": "move", "from": "/state/copy", "path": "/state/moved"}, {"op": "test", "path": "/state/moved/0", "value": 1},
        {"op": "replace", "path": "#statusText/text", "value": "Saved"}, {"op": "remove", "path": "/state/extra"}]})
    found.append({"author": "agent", "proposal": 1, "set": {"#boardName/text": "Again"}})
    found += program_revisions() + feature_revisions()
    return [compact(revision) for revision in found]


def protocol_messages():
    """Every message type a peer may send, from the protocol table, with its fields: (reviewer only, message)."""
    text = DOCS[0].read_text(encoding="utf-8")
    messages = []
    for sender, cell in re.findall(r"^\| (peer|reviewer) → \| (.*) \|$", text, re.M):
        for name, fields in re.findall(r"`(\w+)`(?:\s*\(([^)]*)\))?", cell):
            names = re.findall(r"`(\w+)`", fields) + MORE_FIELDS.get(name, [])
            message = {"type": name, "id": len(messages) + 1}
            message.update({field: FIELD_VALUES.get(field, "x") for field in names})
            if name == "revision":
                message["set"] = {"#boardName/text": "Q4"}
                del message["proposal"]  # its own proposal: there is none yet
            if name == "request":
                message["id"] = "r1"
            messages.append((sender == "reviewer", message))
    return messages


def session_seeds():
    """The session target's seeds: each message alone, then short conversations."""
    line = lambda reviewer, message: (">" if reviewer else "") + compact(message)
    seeds = [line(reviewer, message) for reviewer, message in protocol_messages()]
    asks = {"type": "revision", "id": 1, "message": "An action", "set": {"/actions/fuzz": [{"log": "hi"}]}}
    seeds.append("\n".join([compact(asks), ">" + compact({"type": "preview", "proposal": 1}), ">{\"type\":\"endPreview\"}",
                            ">" + compact({"type": "accept", "proposal": 1, "dontAskAgain": True}), compact(asks),
                            ">" + compact({"type": "revoke", "rule": "agent(/actions)"}),
                            compact({"type": "revert", "revision": "HEAD"}), compact({"type": "getHistory", "limit": 3}),
                            compact({"type": "diff", "from": 0, "to": "HEAD"}),
                            compact({"type": "exportChanges", "from": 0, "name": "plugin"})]))
    seeds.append("\n".join([compact(asks), compact({"type": "revision", "proposal": 1, "set": {"#boardName/text": "B"}}),
                            ">" + compact({"type": "setMode", "mode": "acceptEdits"}), compact(asks),
                            ">" + compact({"type": "reject", "proposal": 1, "reason": "No"}), compact({"type": "undo"}),
                            compact({"type": "request", "id": "r1", "text": "hi"}), ">{\"type\":\"reply\",\"request\":\"r1\"}"]))
    # getSource's other kinds of node: a JSON Pointer and a definition's address
    seeds.append(compact({"type": "render", "id": 1, "sketch": "pick-1", "scale": 2}))  # a drawing's ink over it
    seeds.append("\n".join(compact({"type": "getSource", "id": i, "at": at})
                           for i, at in enumerate(["/root", "/program/app.lisp/main"], start=1)))
    # Over the agent's limits (session.cpp): more changes than its burst, then a message larger than 4 KiB
    renames = [compact({"type": "revision", "id": i, "set": {"#boardName/text": f"B{i}"}}) for i in range(8)]
    seeds.append("\n".join(renames + [compact({"type": "getHistory", "id": 9, "padding": "x" * 5000})]))
    return seeds


DEVICE_MESSAGES = [
    {"type": "hello", "protocol": 1, "mirror": "m", "known": {"home": "h", "head": "0", "seq": 2, "part": True},
     "can": ["continue", "show"]},
    {"type": "got", "count": 3}, {"type": "again"}, {"type": "file", "sha256": "0" * 64, "offset": 0},
    {"type": "write", "n": 1, "base": 2, "state": [["/count", 4], ["/items/1/b", 2], ["/settings/size"]]},
    {"type": "write", "n": 2, "base": 2, "records": [{"collection": "notes", "id": "x-1", "fields": {"title": "a"}},
                                                     {"collection": "notes", "id": "n1"}]},
    {"type": "write", "n": 3, "base": 2, "state": [["/private", 1]]},
    {"type": "change", "n": 1, "head": "0", "revision": {"message": "m", "patch": [
        {"op": "replace", "path": "/root/children/0/text", "value": "b"}]}},
    {"type": "ask", "id": "a1", "text": "Make it blue", "options": {}, "picks": []}, {"type": "cancel", "request": "a1"},
    {"type": "part", "last": False, "text": "{\"type\":"}, {"type": "part", "last": True, "text": "\"got\",\"count\":1}"},
    {"type": "continue", "state": [["/private", "theirs"], ["/password", "x"], ["/gone", 1]],
     "focus": {"id": "#loose", "text": "half a", "caret": [0, 3]}, "scroll": [["#list", 0, 400]]},
    {"type": "continue", "state": [], "focus": {"id": "#note", "item": "n1", "text": "one more"},
     "scroll": [["#list", 0, -1e300, "n1"]]},
    {"type": "continue", "state": [], "focus": {"id": "#password", "text": "x"}, "scroll": []}, {"type": "left"}]


def device_sync_seeds():
    """The device target's seeds: each message a device sends, alone and one after the other, with the home's own changes."""
    lines = [compact(message) for message in DEVICE_MESSAGES]
    said = lines[1:]
    return said + ["!" + lines[0], "\n".join(said), "\n".join(line + "\n~" for line in said),
                   "?\n" + "\n".join(said) + "\n?", "\n".join(line + "\n+\n@" for line in said),
                   "\n".join(line + "\n-" for line in said), "@\n!" + lines[0] + "\n+\n@"]


def commands_seeds():
    """The commands target's seeds: each command message alone, from each peer, then short conversations."""
    messages = [{"type": "getCommands", "id": 1, "filter": "sh", "all": True},
                {"type": "runCommand", "id": 2, "command": "shown", "arguments": {"text": "a"}, "evidence": "picture",
                 "scale": 2},
                {"type": "undoRun", "id": 3, "run": 1}, {"type": "allowRun", "id": 4, "run": 1, "always": True, "for": "8h"},
                {"type": "denyRun", "id": 5, "run": 1, "reason": "not now"},
                {"type": "revokeRun", "id": 6, "rule": "agent:shown"}, {"type": "withdrawRun", "id": 7, "run": 1}]
    seeds = [prefix + compact(message) for message in messages for prefix in ("", ">", "?")]
    run = compact(messages[1])
    seeds.append("\n".join([run, ">" + compact(messages[3]), "!", compact(messages[2]), "?" + run, "!"]))
    seeds.append("\n".join([run, "~", "!", run, "~", run, "!", "?" + compact(messages[0])]))
    seeds.append("\n".join([run, compact(messages[6]), ">" + compact(messages[6]), "!", compact(messages[6])]))
    # Over the limits (commands.cpp): arguments past 512 bytes, then more runs than the burst
    seeds.append("\n".join([compact({"type": "runCommand", "command": "shown", "arguments": {"t": "x" * 600}})] +
                           [run] * 10))
    return seeds


def delta_seeds():
    """The delta target's seeds: the JSON template and changed copies of it, and deltas that may or may not apply."""
    template = json.loads(TEMPLATE.read_text(encoding="utf-8"))
    renamed = json.loads(json.dumps(template))
    renamed["state"]["board"] = "Renamed"
    reordered = dict(reversed(list(template.items())))  # the same fields in another order
    added = json.loads(json.dumps(template))
    added["root"]["children"].insert(0, {"type": "label", "id": "first", "text": "First"})
    deltas = [[{"op": "replace", "path": "/state/board", "value": "x"}], [{"op": "remove", "path": "/root/children/0"}],
              [{"op": "add", "path": "/root/children/0/x", "value": 1}], [{"op": "move", "from": "/a", "path": "/a/b"}],
              [{"op": "add", "path": "/window/width/x", "value": 1}], [{"op": "copy", "from": "", "path": "/c"}], {}]
    seeds = [compact({"from": template, "to": to, "delta": delta})
             for to, delta in zip([renamed, reordered, added, {}, [template], 1, template], deltas)]
    seeds += [compact({"from": [1, 2, 3], "to": [3, 1.0, -0.0], "delta": [{"op": "add", "path": "/0/x", "value": 1}]}),
              compact({"from": {"a/b": {"~": 1}, "c": [1]}, "to": {"c": [], "a/b": None}, "delta": []})]
    return seeds


def sculpt_seeds():
    """The sculpt target's seeds (tests/fuzz/sculpt.cpp): each gesture on each kind of part of its screen, the root,
    a repeat's part, a view's, a tucked one, one a handler names, one in a hidden dialog and the only child included,
    then a few on a program the input writes, with a comment and strings holding parentheses."""
    parts = ["#body", "#toolbar", "#open", "#save", "#more", "#keep", "#sidebar", "#main", "#board", "#note", "#pin",
             "#list", "#item", "#go", "#dialog", "#only", "/root", "/root/children/0", "#nowhere", ""]
    intos = ["", "#toolbar", "#sidebar", "#main", "#board", "#dialog", "#list", "#open"]
    box = [5, 7, 33, 21, 200, 100]
    seeds = []
    for part in parts:
        for kind in ["remove", "tuck", "untuck"]:
            seeds.append(compact({"gestures": [{"kind": kind, "addresses": [part]}]}))
        for into in intos:
            seeds.append(compact({"gestures": [{"kind": "move", "address": part, "to": 1, "into": into}]}))
        seeds.append(compact({"gestures": [{"kind": "place", "address": part, "box": box}]}))
        seeds.append(compact({"gestures": [{"kind": "resize", "address": part, "box": box, "width": True,
                                            "height": True}]}))
    seeds.append(compact({"gestures": [{"kind": "move", "address": "#save", "to": 0},
                                       {"kind": "move", "address": "#save", "to": 2},
                                       {"kind": "remove", "addresses": ["#save", "#toolbar", "#save"]}]}))
    program = ('(defscreen app\n  (row#top ; a comment (with parentheses)\n    (label#a :text "a ) (")\n'
               '    (label#b :text "b" :width 10)) (column#c))\n')
    for gesture in [{"kind": "move", "address": "#a", "to": 1}, {"kind": "move", "address": "#b", "into": "#c"},
                    {"kind": "remove", "addresses": ["#a"]}, {"kind": "tuck", "addresses": ["#b"]},
                    {"kind": "resize", "address": "#b", "box": box}]:
        seeds.append(compact({"program": program, "gestures": [gesture]}))
    return seeds


def undo_seeds():
    """The undo target's seeds (tests/fuzz/undo.cpp): revisions where later ones build on an earlier one, then the
    undo of that one with no choice, with drop and keep (all, or the conflict's path) and with a node rebuilt."""
    ids = template_ids()[:6]
    first, second = ids[0], ids[1 % len(ids)]
    added = {"type": "label", "id": "fuzzAdded", "text": "Added"}
    template = [
        [{"set": {f"#{first}/text": "One"}}, {"set": {f"#{second}/text": "Two"}}],
        [{"set": {f"#{first}/text": "One"}}, {"set": {f"#{first}/text": "Again"}}],
        [{"add": {f"#{first}/children/-": added}}, {"set": {"#fuzzAdded/text": "Renamed"}}],
        [{"add": {f"#{first}/children/-": added}}, {"remove": ["#fuzzAdded"]}],
        [{"set": {"/state/notice": "Hi"}}, {"set": {"/state/notice": "Bye"}}, {"set": {f"#{second}/text": "T"}}],
        [{"set": {"/actions/fuzz": [{"log": "one"}]}}, {"set": {"/actions/fuzz": [{"log": "two"}]}}],
    ]
    at = "/program/app.lisp/"
    program = [
        [{"set": {at + "greeting": '(def greeting "A value." "Hi")'}},
         {"set": {at + "greeting": '(def greeting "A value." "Hey")'}}],
        [{"set": {at + "go/:title": "Run"}}, {"set": {at + "helper": '(defn helper "New." [n] (+ n 2))'}}],
        [{"set": {at + "shout": '(defn shout "Loud." [s] (str s "!"))'}},
         {"set": {at + "welcome": '(defn welcome "Uses it." [] (shout "Hi"))'}}],
        [{"patch": [{"op": "remove", "path": at + "uses"}]}, {"set": {at + "greeting": '(def greeting "V." "X")'}}],
    ]
    rebuild = [{"op": "add", "path": f"#{first}/children/-", "value": {"type": "label", "id": "rebuilt"}}]
    choices = [{}, {"drop": "all"}, {"keep": "all"}, {"drop": "all", "then": rebuild}, {"target": 2},
               {"target": "HEAD"}, {"target": 0}, {"drop": ["#fuzzAdded"]}, {"keep": [f"#{first}"]},
               {"drop": [at + "greeting"]}, {"then": [{"op": "remove", "path": "/nothing"}]}]
    seeds = []
    for revisions in template + program:
        for choice in choices:
            seeds.append(compact({"revisions": revisions, "target": 1, **choice}))
    return seeds


def merge_seeds():
    """The merge target's seeds: the JSON template as base, and two changed copies of it that merge or conflict."""
    template = json.loads(TEMPLATE.read_text(encoding="utf-8"))

    def copy():
        """A deep copy of the template, to change."""
        return json.loads(json.dumps(template))

    renamed, added, reordered = copy(), copy(), dict(reversed(list(template.items())))
    renamed["state"]["board"] = "Renamed"
    added["root"]["children"].insert(0, {"type": "label", "id": "first", "text": "First"})
    program = {"program": {"main.lisp": {"first": "(defn first [] 1)", "last": "(defn last [] 3)"}}}
    middle = {"program": {"main.lisp": {"first": "(defn first [] 1)", "middle": "(defn middle [] 2)",
                                        "last": "(defn last [] 3)"}}}
    changed = {"program": {"main.lisp": {"first": "(defn first [] 10)", "last": "(defn last [] 3)"}}}
    other = {"program": {"main.lisp": {"first": "(defn first []\n  1)", "last": "(defn last [] 3)"}}}
    sides = [(template, renamed, added), (template, added, renamed), (template, reordered, renamed),
             (template, renamed, {}), (program, changed, middle), (program, changed, other), (program, {}, middle),
             ([1, 2], [1, 2, 3], [0, 1, 2]), ({"a": 1}, [1], "x")]
    return [compact({"base": base, "main": main, "proposal": proposal}) for base, main, proposal in sides]


def policy_seeds():
    """Budgets and data rules with a revision by an agent: the policy target's input (tests/fuzz/policy.cpp)."""
    rules = {"allow": ["agent"], "budgets": [{"author": "agent", "added": 1, "removed": 1, "changed": 2}],
             "data": [{"author": "agent", "read": ["/state/board", "/state/cards"], "write": ["/state/cards"],
                       "never": ["/state/filter"]}]}
    asked = {"allow": ["agent"], "budgets": [{"author": "role:design", "added": 0, "over": "ask"}],
             "data": [{"author": "*", "never": ["/state"]}]}
    return [compact({"permissions": permissions, "revision": revision})
            for permissions in (rules, asked) for revision in revisions()[:40]]


def text_seeds():
    """Every text of the templates and of the rendering check's screens: scripts, emoji, marks, ligatures."""
    seeds = []
    for _, document in documents():
        seeds += [value for value in walk(document) if isinstance(value, str)]
    return list(dict.fromkeys(seed for seed in seeds if seed.strip() and "{{" not in seed))


def richtext_seeds():
    """Runs as the richtext target reads them: a width byte, then runs cut at U+001F, each led by its style byte."""
    seeds = ["\x40" + "\x1f".join(chr(style) + text for style, text in enumerate(words))
             for words in (["Plain ", "bold", " and ", "big", " italic ", "both", " ", "linked words"],
                           ["one", "\n", "two three four five six", "", "\u0627\u0644 \U0001F600"])]
    seeds += ["\x00" + "\x1f" * 300, "\x10" + "\x01" + "word " * 200, "\xff" + "\x02\n\n\n"]
    return seeds


def morph_seeds():
    """Scripts for the morph target, over its built-in screen (tests/fuzz/morph.cpp): each kind of change, waited on
    partly or fully, interrupted by another, captured mid-morph, held and scrubbed."""
    move = {"revision": {"author": "user", "set": {"#left/width": 120}}}
    tint = {"action": "tint", "event": {"v": "#ef4444"}}
    scripts = [
        [move, {"wait": 48}, {"wait": 300}],
        [{"action": "move"}, {"wait": 48}, {"action": "move"}, {"wait": 16}, {"wait": 300}],
        [{"action": "add", "event": {"v": "Four"}}, {"wait": 96}, {"action": "drop"}, {"wait": 0}],
        [{"action": "rename", "event": {"v": "Renamed"}}, {"wait": 96}, tint, {"wait": 300}],
        [{"morph": ["root", "all"]}, {"action": "move"}, {"wait": 32}, {"morph": ["left", "off"]}, {"wait": 300}],
        [move, {"capture": 2}, {"wait": 16}, {"capture": 0}, tint, {"wait": 64}],
        [move, {"hold": True}, {"progress": 0.5}, {"progress": 0.0}, {"wait": 300}, {"progress": 1.0},
         {"release": True}],
        [{"revision": {"author": "user", "patch": [{"op": "remove", "path": "/root/children/0"}]}}, {"wait": 48}],
        [{"revision": {"author": "user", "set": {"/state/left": [{"id": 3, "title": "Three"},
                                                                   {"id": 1, "title": "One"}]}}}, {"wait": 128}],
        [{"revision": {"author": "user", "set": {"/theme": "dark"}}}, {"wait": 96}, {"hold": True}, move],
    ]
    return [compact({"steps": steps}).encode() for steps in scripts]


def lenses_seeds():
    """Scripts for the lenses target, over its built-in app (tests/fuzz/lenses.cpp): each lens on each collection,
    with and without a mapping, edits through it, changes under it, `shape` keys, and the lens layer named by a
    revision."""
    board = {"lens": ["/root/children/0/children/0/children/1", "lens.board"]}
    calendar = {"lens": [0, "lens.calendar", {"date": "due"}]}
    notes = {"lens": ["/root/children/1/children/0", "lens.calendar", {"date": "day", "title": "title"}]}
    table = {"lens": [2, "lens.table"]}
    drag = {"drag": [90, 60, 400, 120]}
    scripts = [
        [calendar, {"wait": 64}, drag, {"wait": 300}, {"lens": [0, ""]}, {"wait": 300}],
        [board, {"wait": 16}, {"drag": [40, 40, 300, 40]}, {"action": "setStatus", "event": {"id": "t1", "v": "done"}},
         {"wait": 160}],
        [table, {"wait": 96}, {"action": "add", "event": {"v": "New"}}, {"click": [30, 300]}, {"clear": True}],
        [notes, {"wait": 48}, {"drag": [20, 200, 300, 260]},
         {"action": "note", "event": {"id": "n9", "v": "Late"}}, {"wait": 300}],
        [{"lens": [1, "lens.gallery", {"title": "who"}]}, {"lens": [1, "lens.table"]}, {"wait": 8}, {"clear": 1}],
        [calendar, {"action": "setDue", "event": {"id": "t2", "v": "not a date"}}, drag,
         {"action": "drop", "event": {"id": "t3"}}, {"wait": 300}],
        [{"shape": ["task", {"title": "title", "date": "due", "status": "status"}]}, calendar, {"wait": 64},
         {"shape": ["task", False]}, {"wait": 300}],
        [{"shape": ["noteLabel", {"date": "{{note.day}}"}]}, notes, {"shape": ["noteLabel", {"date": 7}]}],
        [calendar, {"smuggle": 0}, {"smuggle": 1}, {"smuggle": 2}, {"wait": 16}],
        [calendar, {"smuggle": 3}, {"smuggle": 4}, {"smuggle": 5}, {"wait": 16}],
        [board, {"revision": {"author": "user", "set": {"/state/lanes": [{"key": "done", "name": "Done"}]}}},
         {"wait": 96}, {"revision": {"author": "user", "patch": [{"op": "remove", "path": "/root/children/0"}]}},
         {"wait": 300}],
        [{"lens": [0, "lens.calendar", {"date": "title", "nonsense": "due"}]}, {"lens": [7, "lens.none"]},
         {"lens": ["/nowhere", "lens.table"]}, drag],
        [calendar, {"wait": 32}, table, {"wait": 32}, board, {"wait": 32}, {"lens": [0, ""]}, {"wait": 32}],
    ]
    return [compact({"steps": steps}).encode() for steps in scripts]

def portals_seeds():
    """Scripts for the portals target (tests/fuzz/portals.cpp): over its built-in app, portals of a plain part, of
    rows known by `id` and by `ref`, of a component's use and of a list with no identity, under list changes (sort,
    insert, remove, move between lists) and revisions that move, wrap, delete and restore their parts; and the
    templates' screens, with portals on their first ids; and the person's Sculpt gestures among them."""
    card = {"open": ["#counter"]}
    row = {"open": ["#task", "b", [140, 22]]}
    ticket = {"open": ["#ticket", "T-2", [140, 22]]}
    chip = {"open": ["#chip"]}
    scripts = [
        [card, row, ticket, chip, {"action": "bump"}, {"wait": 16}, {"close": 1}, {"close": 0}],
        [row, {"action": "sort", "event": {"desc": True}}, {"action": "sort", "event": {"desc": False}},
         {"action": "insert", "event": {"id": "e", "title": "Echo"}}, {"action": "remove", "event": {"at": 0}}],
        [row, {"action": "finish", "event": {"id": "b"}}, {"wait": 16}, {"action": "reopen", "event": {"id": "b"}},
         {"action": "retitle", "event": {"id": "b", "title": "Bravo"}}],
        [card, {"delete": "counter"}, {"wait": 16}, {"undo": True}, {"wrap": "counter"}, {"restore": 0}],
        [{"open": ["#todo"]}, {"move": ["todo", "header", 0]}, {"wrap": "todo"}, {"delete": "lists"}, {"undo": 1},
         {"close": 0}],
        [ticket, {"action": "ticket", "event": {"ref": "T-3", "title": "Three"}}, {"open": ["#tag", "red"]},
         {"open": ["#tag"]}, {"open": ["#nowhere"]}, {"open": ["#task"]}],
        [card, row, chip, ticket, {"open": ["#done"]}, {"open": ["#header"]}, {"open": ["#lists"]}, {"open": ["#root"]},
         {"action": "bump"}, {"close": 3}, {"close": 9}],
        [{"open": [0, 0]}, {"open": [3, 1]}, {"open": [5, 4, [16, 640]]}, {"delete": 3}, {"move": [5, 2]},
         {"restore": 1}, {"wait": 300}],
        [{"close": 0}, row, {"revision": {"author": "user", "set": {"/state/todo": []}}}, {"wait": 16},
         {"revision": {"author": "user", "set": {"/state/todo": [{"id": "b", "title": "Back", "n": 9}]}}}],
        # The person's Sculpt gestures beside portals: moves among siblings and into another container, removals
        # (some refused), tucks, a free placement and a resize, some undone at once
        [card, {"sculpt": [0, "#counter"], "to": 1}, {"sculpt": [0, "#done"], "into": "header", "to": 0, "then": 1},
         {"sculpt": [3, "#tags"]}, {"sculpt": [3, "#root"]}, {"sculpt": [1, "#counter"]}, {"sculpt": [2, "#counter"]},
         {"sculpt": [5, "#done"], "box": [0, 0, 200, 40], "then": 1}, {"sculpt": [4, "#tags"], "box": [10, 10, 60, 20]},
         {"undo": 1}, {"close": 0}],
        [row, ticket, {"sculpt": [0, "#task"], "to": 2}, {"sculpt": [3, "#ticket"], "then": 1},
         {"sculpt": [0, "#tickets"], "into": "lists", "to": 0}, {"sculpt": [0, 3, 5], "into": 2}, {"wait": 16}],
        # A part put away while its portal is open is still the whole of its portal's
        [card, {"sculpt": [1, "#counter"]}, {"wait": 16}, {"sculpt": [2, "#counter"]}, {"sculpt": [1, "#counter"]},
         {"open": ["#counter"]}, {"undo": 1}],
    ]
    seeds = [compact({"steps": steps}).encode() for steps in scripts]
    for _, screen in documents()[:6]:
        steps = [{"open": [i]} for i in range(4)] + [{"wait": 16}, {"wrap": 1}, {"delete": 2}, {"undo": 1},
                                                     {"close": 0}]
        seeds.append(compact({"screen": screen, "steps": steps}).encode())
    return seeds


def forms_seeds():
    """Scripts for the forms target, over its built-in app (tests/fuzz/forms.cpp): each width across each form's
    bound, forms added, changed and removed, pins, actions that pin or move a bound, and a screen of the input's own
    with forms on state and height."""
    sweep = [{"width": w} for w in (900, 701, 700, 381, 380, 120, 40, 2400, 380, 900)]
    scripts = [
        sweep,
        [{"width": 600}, {"wait": 48}, {"width": 300}, {"wait": 48}, {"width": 1000}, {"wait": 300}],
        [{"pin": "focus"}, {"width": 300}, {"pin": "auto"}, {"width": 650}, {"pin": "full"}, {"pin": "nowhere"},
         {"pin": "auto"}],
        [{"action": "mini"}, {"width": 1200}, {"action": "auto"}, {"action": "nowhere"}, {"width": 360}],
        [{"action": "narrower"}, {"width": 300}, {"action": "narrower"}, {"width": 250}, {"action": "more"},
         {"wait": 64}],
        [{"form": ["tiny", "{{window.width <= 200}}", 0]}, {"width": 150}, {"drop": "tiny"}, {"width": 151}],
        [{"form": ["full", None, 0]}, {"form": ["auto", "{{true}}", 0]}, {"form": ["x" * 65, "{{true}}", 0]},
         {"form": ["two words", "{{true}}", 0]}, {"form": ["a/b~c", "{{true}}", 1]}, {"width": 500}],
        [{"form": ["odd", "{{true}}", 3]}, {"form": ["twice", "{{true}}", 4]}, {"form": ["lone", "{{true}}", 5]},
         {"form": ["list", "{{true}}", 6]}, {"form": ["text", "{{true}}", 7]}, {"width": 800}],
        [{"form": ["sized", "{{window.width > 1000 && window.height < 300}}", 2]}, {"width": 1100, "height": 200},
         {"wait": 16}, {"width": 1100, "height": 600}, {"wait": 300}],
        [{"form": ["first", "{{true}}", 1]}, {"width": 900}, {"drop": "first"}, {"drop": "mini"}, {"drop": "compact"},
         {"width": 300}, {"drop": "nowhere"}],
        [{"pin": "compact"}, {"drop": "compact"}, {"width": 1500}, {"pin": "auto"}, {"width": 650}],
        [{"form": [f"f{i}", f"{{{{window.width <= {900 - 50 * i}}}}}", i % 3] } for i in range(18)]
        + [{"width": w} for w in (880, 600, 300)],
        [{"revision": {"author": "user", "set": {"/forms/mini/when": "{{window.width <= 800}}"}}}, {"width": 750},
         {"revision": {"author": "user", "patch": [{"op": "remove", "path": "/forms"}]}}, {"width": 300}],
        [{"revision": {"author": "user", "set": {"/forms/compact/node/children/0/text": "{{form}}!"}}},
         {"width": 600}, {"action": "add", "event": {"id": "d", "v": "Four"}}, {"wait": 32}, {"width": 2000}],
        [{"form": ["deep", "{{window.width < 700}}", {"id": "root", "type": "column", "children": [
            {"type": "column", "children": [{"type": "column", "children": [{"type": "label", "text": "{{form}}"}]}]}]}]},
         {"width": 690}, {"form": ["deep", "{{1/0}}", 0]}, {"width": 680}, {"form": ["deep", 7, 0]}],
    ]
    own = {"format": "affrescoui-screen", "version": 2, "window": {"width": 640, "height": 400},
           "state": {"small": False},
           "actions": {"toggle": [{"toggle": "state.small"}]},
           "root": {"id": "root", "type": "column", "children": [
               {"type": "label", "id": "name", "text": "{{form}}", "onClick": "toggle"}]},
           "forms": {"small": {"when": "{{state.small || window.height < 200}}", "node": {
               "id": "root", "type": "row", "children": [{"type": "label", "id": "name", "text": "{{form}}"}]}}}}
    seeds = [compact({"steps": steps}).encode() for steps in scripts]
    seeds.append(compact({"screen": own, "steps": [{"action": "toggle"}, {"width": 500}, {"action": "toggle"},
                                                    {"width": 640, "height": 150}, {"pin": "small"}]}).encode())
    return seeds


def style_seeds():
    """Scripts for the style target, over its built-in screen (tests/fuzz/style.cpp): backdrop, elevation and drag
    values good and broken (NaN, infinities, huge, negative, unknown keys and springs), backdrops and springs of every
    kind and past the last, carries, flicks, drags and scrolls over cards with momentum, and blurred parts shown,
    hidden and nested."""
    nan, inf = "nan", "inf"
    scripts = [
        [{"backdrop": ["card1", {"blur": 20}]}, {"backdrop": ["menu", {"blur": 1e9, "saturation": -4}]},
         {"backdrop": ["inner", None]}, {"backdrop": ["card2", {"glow": 1}]}, {"backdrop": ["card3", "x" * 300]}],
        [{"elevation": ["card1", 24]}, {"elevation": ["card2", -4]}, {"elevation": ["card3", 1e30]},
         {"elevation": ["menu", "@space.4"]}, {"elevation": ["inner", "high"]}],
        [{"drag": ["card1", {"data": "card1", "momentum": True, "spring": "bouncy"}]},
         {"drag": ["card2", {"data": "card2", "momentum": "yes"}]},
         {"drag": ["card3", {"data": "card3", "spring": "gentle"}]},
         {"drag": ["card1", {"data": "card1", "momentum": True, "spring": "x" * 300}]}],
        [{"color": ["menu", "#ffffff00"]}, {"color": ["inner", "#00000080"]}, {"color": ["tilted", "@nothing"]},
         {"token": ["space.4", nan]}, {"wait": 32}],
        [{"look": ["menu", 48, 2, [1, 1, 1, 0.3]]}, {"look": ["inner", nan, inf]}, {"look": ["tilted", 24]},
         {"look": ["cachedPane", 24]}, {"look": ["fadedPane", 24]}, {"look": ["snapPane", 24]}, {"wait": 48}],
        [{"look": [part, 40, 1.5, [0.9, 0.95, 1, 0.6]]}
         for part in ("menu", "inner", "card1", "card2", "card3", "tilted", "cachedPane", "fadedPane", "snapPane",
                      "board")] + [{"wait": 32}],
        [{"look": ["menu"]}, {"look": ["inner", 0, 1]}, {"look": ["tilted", "-inf", "-inf"]}, {"wait": 16}],
        [{"spring": ["card1", 1]}, {"carry": ["card1", 40, 30]}, {"carryTo": [60, 60]}, {"wait": 16},
         {"carryTo": [90, 120]}, {"drop": [90, 120]}, {"wait": 300}],
        [{"spring": ["card2", k]} for k in (0, 1, 2, 3, 4, 255, 256.5, -1, 1e20, nan)] +
        [{"carry": ["card2", 40, 80]}, {"carryTo": [1e30, nan]}, {"drop": [inf, "-inf"]}],
        [{"spring": ["card3", 3]}, {"carry": ["card3", 40, 130]}, {"carryTo": [300, 130]}, {"cancel": True},
         {"carry": ["card3", 40, 130]}, {"spring": ["card3"]}, {"drop": [40, 130]}],
        [{"spring": ["card1", 2]}, {"drag": {"from": [40, 30], "to": [300, 190], "ms": 24, "hold": 0}},
         {"wait": 200}, {"drag": {"from": [40, 80], "to": [40, 82], "ms": 600, "hold": 600}}],
        [{"press": [40, 30]}, {"move": [44, 34]}, {"move": [140, 60]}, {"wait": 2}, {"move": [260, 90]},
         {"release": [260, 90]}, {"scroll": [70, 100, 0, -3]}, {"scroll": [70, 100, 0, 1e9]}],
        [{"revision": {"author": "fuzz", "set": {"state.shown": False}}}, {"look": ["menu", 24]},
         {"revision": {"author": "fuzz", "set": {"state.shown": True}}},
         {"revision": {"author": "fuzz", "set": {"#menu/rotate": 30}}}, {"wait": 100}],
        [{"look": ["menu", 24]},
         {"revision": {"author": "fuzz", "patch": [{"op": "remove", "path": "/root/children/1"}]}},
         {"carry": ["card1", 10, 10]}, {"revision": {"author": "fuzz", "set": {"#card1/y": 140}}}, {"drop": [10, 10]}],
    ]
    seeds = [compact({"steps": steps}).encode() for steps in scripts]
    # Drawn on a window: the first one opened loads OpenGL through the platform's loader, which the sanitizer checks
    seeds.append(compact({"pixels": True, "steps": scripts[5] + scripts[7]}).encode())
    own = {"format": "affrescoui-screen", "version": 2,
           "root": {"id": "root", "color": "#ffffff", "children": [
               {"id": "a", "x": 10, "y": 10, "width": 200, "height": 150, "color": "#ffffff99",
                "backdrop": {"blur": 30}, "children": [
                   {"id": "b", "x": 20, "y": 20, "width": 100, "height": 60, "color": "#ffffff80",
                    "backdrop": {"blur": 16}, "elevation": 8, "drag": {"data": "b", "momentum": True}, "children": [
                       {"id": "c", "x": 10, "y": 10, "width": 40, "height": 20, "color": "#ffffff66",
                        "backdrop": {"blur": 16}}]}]}]}}
    seeds.append(compact({"screen": own, "steps": [{"look": ["c", 48]}, {"carry": ["b", 30, 30]},
                                                   {"drop": [200, 100]}, {"wait": 300}]}).encode())
    return seeds


def layout_seeds():
    """Every node of the layout and damage screens of the rendering check, with their flex and grid keys, and a few
    that push the limits: as many tracks as a grid may have, cells past them, sizes near the float's limit."""
    seeds = []
    for name in ("layout.screen.json", "damage.screen.json"):
        document = json.loads((ROOT / "tests" / "render" / "screens" / name).read_text(encoding="utf-8"))
        seeds += [compact(node) for node in document["root"]["children"]]
    seeds.append(compact({"type": "grid", "columns": ["1fr"] * 1000, "rows": ["auto"] * 3, "fill": 0,
                          "children": [{"cell": {"column": 1000, "row": 1000, "columnSpan": 5}, "height": 10}]}))
    seeds.append(compact({"type": "row", "wrap": True, "justify": "space-evenly", "alignItems": "stretch",
                          "width": "1e38", "children": [{"width": 3e38, "shrink": 1, "aspectRatio": "16/9"}] * 4}))
    seeds.append(compact({"type": "column", "children": [
        {"height": 40, "gradient": ["#1e3a5f", "#0b1220"]},
        {"height": 40, "radius": 12, "gradient": {"kind": "radial", "stops": ["#ffffff", {"at": 0.4, "color": "#00000000"}]}},
        {"height": 3e38, "radius": [0, 9e9, 1, 0], "gradient": {"angle": -1e300, "stops": ["#ff0000"] * 32}},
        {"width": 1, "height": 1, "hover": {"gradient": {"angle": 45, "stops": [{"at": 1, "color": "#000"}, "#fff"]}}}]}))
    return seeds


def cli_seeds():
    """Screen files as written (tabs, blank lines, members on one line), and nodes without ids for `ids` to name."""
    files = [TEMPLATE] + sorted((ROOT / "tests" / "render" / "screens").glob("*.json"))
    seeds = [path.read_text(encoding="utf-8") for path in files]
    seeds.append('{\n\t"format": "affrescoui-screen",\n\n\t"version": 2,\n\t"root": { "children": [{ "type": "label", '
                 '"text": "{{state.title}}" }, {\n\t\t"type": "row", "children": [] }] }\n}\n')
    return seeds


def schema_words():
    """Every key of the documents and of the docs' examples, as a key: what screens are made of."""
    trees = [document for _, document in documents()] + doc_blocks()
    names = {key for tree in trees for value in walk(tree) if isinstance(value, dict)
             for key in value if re.fullmatch(r"[$a-zA-Z][\w-]{0,31}", key)}
    return [f'"{name}":' for name in sorted(names)]


def action_seeds():
    """The actions target's seeds: every action and inline handler of the templates, and steps that spend a whole
    work budget (loops, nested lists, a value that doubles)."""
    seeds = []
    for _, document in documents():
        seeds += [compact(steps) for steps in document.get("actions", {}).values()]
        for value in walk(document.get("root", {})):
            if isinstance(value, dict):
                seeds += [compact(handler) for key, handler in value.items()
                          if key.startswith("on") and isinstance(handler, (list, dict))]
    seeds += [compact(steps) for steps in [
        [{"while": "{{true}}", "do": [{"increment": "state.spins"}]}],
        [{"while": "{{true}}", "do": [{"forEach": "{{range(100)}}", "do": [{"push": "state.items", "value": "{{it}}"}]}]}],
        [{"set": "state.text", "to": "ab"}, {"while": "{{true}}", "do": [{"set": "state.text",
                                                                           "to": "{{state.text + state.text}}"}]}],
        [{"set": "state.total", "to": "{{sum(range(10000), sum(range(10000), it))}}"}],
        [{"set": "state.text", "to": "{{reduce(range(10000), acc + acc, 'ab')}}"}],
        [{"set": "state.total", "to": "{{pow(pow(10, 300), 300) + sqrt(pow(-1, 0.5))}}"}],
        [{"set": "state.total", "to": "{{sum(range(10000), sin(it) * cos(pow(10, 300)))}}"}],
        [{"set": "state.runs", "to": "{{scan(range(10000), scan(range(10000), acc + it, 0), [])}}"}],
    ]]
    return list(dict.fromkeys(seeds))


def font_tables(path):
    """A font file's tables, by tag (the table directory of a TrueType or OpenType file)."""
    data = path.read_bytes()
    count = int.from_bytes(data[4:6], "big")
    tables = {}
    for index in range(count):
        record = data[12 + 16 * index:28 + 16 * index]
        offset, length = int.from_bytes(record[8:12], "big"), int.from_bytes(record[12:16], "big")
        tables[record[:4].decode("latin-1")] = data[offset:offset + length]
    return tables


def lookups_seeds():
    """The GSUB (first byte 0) and GPOS (first byte 1) tables of the fonts the examples and the check use."""
    fonts = sorted((ROOT / "examples/shared/fonts").glob("*.ttf")) + sorted((ROOT / "tests/render/fonts").glob("*.ttf"))
    seeds = []
    for path in fonts:
        tables = font_tables(path)
        for tag, kind in (("GSUB", b"\x00"), ("GPOS", b"\x01")):
            if tag in tables:
                seeds.append(kind + tables[tag])
    return seeds


def data_uri_seeds():
    """The rendering check's PNG and JPEG images as the data: URIs an image node's source takes, the small ones."""
    folder = ROOT / "tests/render/screens/images"
    seeds = []
    for kind, pattern in (("png", "*.png"), ("jpeg", "*.jpg")):
        for path in sorted(folder.glob(pattern)):
            if path.stat().st_size <= 48 << 10:
                seeds.append(f"data:image/{kind};base64,".encode() + base64.b64encode(path.read_bytes()))
    return seeds


def image_seeds():
    """The images of the rendering check's screens."""
    folder = ROOT / "tests/render/screens/images"
    return [path.read_bytes() for path in sorted(folder.glob("*.png")) + sorted(folder.glob("*.jpg")) +
            sorted(folder.glob("*.svg"))]


def path_seeds():
    """Path data as the path target reads it: a drawing byte (rule, join, cap, dash, scale), then the data. Every "d"
    of the templates, the rendering check's screens and the charts, and a few that push the limits."""
    trees = [document for _, document in documents()]
    trees.append(lisp_as_json(EXAMPLES / "shared" / "components" / "charts.lisp") or {})
    data = [value["d"] for tree in trees for value in walk(tree)
            if isinstance(value, dict) and isinstance(value.get("d"), str) and "{{" not in value["d"]]
    data += ["M0 0 L10 0 L5 8 Z", "M0 0h10v10h-10z m2 2 h6 v6 h-6 z", "M10 80 C 30 10, 70 10, 90 80 S 150 150 180 80",
             "M10 80 Q 52.5 10, 95 80 T 180 80", "M20 50 A 30 30 0 1 1 80 50 a30 20 45 0 0-60 0", "M0 0" + " l1 1" * 4000,
             "M-1e6 -1e6 L1e6 1e6 L-1e6 1e6 Z", "M0 0 A 1e-30 1e-30 0 0 0 1 1", "M.5.5.5.5l-.5-.5e1"]
    return [chr(style) + text for text in dict.fromkeys(data) for style in (0x00, 0x2b, 0x5e, 0xd1)]


def text_model_seeds():
    """Edit commands as the text_model target reads them (the command byte modulo 6): 0 insert (line, column, length,
    bytes), 1 erase (two positions), 2 undo, 3 redo, 4 insert outside a step, 5 the whole text through a view and by
    move (size, length, bytes); bit 3 of an insert (24) merges it with the step before."""
    def insert(line, column, text, command=0):
        """One edit command: its kind, line, column and length, then the text."""
        data = text.encode("utf-8") if isinstance(text, str) else text
        return bytes([command, line, column, len(data)]) + data
    typing = b"".join(insert(0, column, letter, 24) for column, letter in enumerate("hello"))
    lines = insert(0, 0, "one\ntwo\nthree\n") + insert(1, 2, "caf\u00e9 \u20ac")
    return [typing, typing + b"\x02\x02\x03", lines + bytes([1, 0, 1, 2, 2]) + b"\x02\x03",
            lines + insert(0, 3, b"\xff\xc3(\xed\xa0\x80") + insert(9, 99, "\n\n", 4) + b"\x02",
            b"".join(insert(index % 3, index, "ab\n") for index in range(40)) + bytes([1, 3, 0, 30, 5]) + b"\x02" * 8,
            lines + bytes([5, 2, 7]) + b"ab\n\xe2\x82\xac\t" + typing + bytes([5, 3, 2]) + b"\xe2\x82" + b"\x02\x03"]


def terminal_seeds():
    """Program output after the size bytes (rows, columns) and the flags byte (bit 0 allows the title, bits 1-3 the
    piece size, bits 4-7 the scrollback): text, colours, cursor moves, the alternate screen, a title, queries."""
    def seed(rows, columns, flags, output):
        """A terminal of rows x columns, its flags, then the output it is given."""
        return bytes([rows, columns, flags]) + (output.encode("utf-8") if isinstance(output, str) else output)
    return [seed(4, 20, 0x10, "hello\r\n\x1b[31mred\x1b[0m \x1b[1;4mbold\x1b[0m\r\n"),
            seed(3, 10, 0x21, "\x1b]2;title\x07\x1b]0;\u00e9\u4e2d\x1b\\\x1b]52;c;aGk=\x07\x07"),
            seed(5, 30, 0x52, "\x1b[?1049h\x1b[2J\x1b[10;5Hx\x1b[?25l\x1b[?1049l\x1b[6n\x1b[c"),
            seed(2, 8, 0xf4, "".join(f"line {n}\r\n" for n in range(40)) + "\x1b[38;2;1;2;3m\x1b[48;5;200mx"),
            seed(6, 12, 0x0e, b"\xe4\xb8\xad\xff\xc3(\xed\xa0\x80\x1b[999;999H\x1b[r\x1b[2;3r\x1bM\x1bD")]

def find_pattern_seeds():
    """Options byte (1 regex, 2 whole word, 4 case-sensitive), pattern, zero, replacement, zero, subject."""
    def seed(options, pattern, replacement, subject):
        """The options byte, then the pattern, replacement and subject, separated by NUL."""
        return bytes([options]) + "\0".join([pattern, replacement, subject]).encode("utf-8")
    return [seed(0, "foo", "bar", "foo food Foo"), seed(2, "foo", "x", "foo food foo_bar"),
            seed(1, r"(\w+) (foo)\b", "$2 $1", "a foo, b food"), seed(5, "^", "", "line"),
            seed(1, "(a+)+$", "", "a" * 64 + "b"), seed(1, "(?<year>\\d{4})", "${year}$$", "in 2026 and 1999"),
            seed(3, "caf\u00e9", "cafe", "un caf\u00e9, CAF\u00c9"), bytes([1]) + b"(\\x{d800}|.)\0\0\xff\xc3(\xed\xa0\x80",
            seed(1, "((((((((((x))))))))))*", "$10", "xxxx")]


def search_glob_seeds():
    """A glob list, zero, a .gitignore text, zero, then paths one per line."""
    def seed(globs, ignore, paths):
        """The globs, the ignore file and the paths (one per line), separated by NUL."""
        return "\0".join([globs, ignore, "\n".join(paths)]).encode("utf-8")
    paths = ["src/main.cpp", "src/", "build/out.o", "node_modules/a/b.js", "README.md", "sub/x.log", "a/b/c/d.txt"]
    return [seed("*.cpp, src/**", "build/\n*.log\n!keep.log", paths), seed("**/b/**, /README.md", "# a comment\n/out", paths),
            seed("[a-c]*.?pp, [!x]*", "\\#hash\n**/d.txt\n!/sub/", paths), seed("{, ,,*", "[", ["\xe9t\xe9/caf\xe9.md"]),
            seed("**/**/**/*", "*\n!*/\n!*.md", paths), seed("a" * 300 + "*", "/" * 50, paths)]


def scenario_seeds():
    """Every scenarios file of the rendering check, as it is."""
    paths = sorted((ROOT / "tests" / "render" / "scenarios").glob("*.json"))
    return [path.read_text(encoding="utf-8") for path in paths]


def png(width, height, filters, channels=3, level=9):
    """A small PNG file whose rows use the given filters in turn, as encoders write them."""
    def chunk(kind, body):
        """A PNG chunk: its length, kind, body and CRC."""
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    rows = b"".join(bytes([filters[y % len(filters)]]) + bytes((x * 31 + y * 17) % 256 for x in range(width * channels))
                    for y in range(height))
    header = struct.pack(">IIBBBBB", width, height, 8, 2 if channels == 3 else 6, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(rows, level)) +
            chunk(b"IEND", b""))


def png_seeds():
    """PNG files of every kind the reader takes: RGB and RGBA, every row filter, stored and compressed data."""
    return [png(3, 2, [0]), png(5, 4, [0, 1, 2, 3, 4]), png(4, 3, [4], channels=4), png(16, 9, [2], level=0),
            png(1, 1, [0], level=1)]


def wav(channels, rate, bits, frames, float_samples=False, cut=0):
    """A WAV file of a ramp: PCM (8 or 16 bits) or IEEE float (32 bits), less its last `cut` bytes."""
    width = bits // 8
    if float_samples:
        data = b"".join(struct.pack("<f", (i % 50) / 50.0) for i in range(frames * channels))
    elif bits == 8:
        data = bytes((i * 3) % 256 for i in range(frames * channels))
    else:
        data = b"".join(struct.pack("<h", (i * 97) % 32000) for i in range(frames * channels))
    header = struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", 36 + len(data), b"WAVE", b"fmt ", 16, 3 if float_samples else 1,
                         channels, rate, rate * channels * width, channels * width, bits, b"data", len(data))
    whole = header + data
    return whole[:len(whole) - cut] if cut else whole


def audio_seeds():
    """WAV files after a mode byte: bit 0 a stream (else bytes in memory), bits 1-3 the chunk size, bits 4-5 the hint."""
    files = [wav(1, 8000, 16, 64), wav(2, 44100, 16, 32), wav(1, 22050, 8, 48), wav(2, 48000, 32, 16, True),
             wav(1, 16000, 16, 64, cut=30), b"RIFF\x00\x00\x00\x00WAVE", b"fLaC\x00\x00\x00\x22", b"ID3\x04\x00"]
    return [bytes([mode]) + file for file in files for mode in (0x00, 0x13, 0x01, 0x1f)]


def http_response_seeds():
    """Response heads: statuses, headers, a WebSocket handshake, Retry-After values."""
    return ["HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n",
            "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
            "Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n\r\n",
            "HTTP/2 503 Busy\nRetry-After: 3\n\n", "HTTP/1.0 302 Found\r\nLocation: /next\r\n\r\n", "120", "Name:  value "]


def sse_seeds():
    """Event streams and line streams (the first byte picks where chunks are cut)."""
    return ["\x03data: one\n\n", "\x01: comment\r\nevent: update\r\nid: 7\r\ndata: {\"n\":1}\r\n\r\n",
            "\x05data: a\rdata: b\r\rretry: 10\n\n", "\x02{\"a\":1}\n{\"b\":2}\r\n\n{\"c\":3}"]


def mcp_seeds():
    """A Model Context Protocol client's lines: the handshake, lists, calls, readings and what a session refuses."""
    def line(method, params=None, **more):
        return compact({"jsonrpc": "2.0", "method": method, **({"params": params} if params is not None else {}), **more})
    hello = line("initialize", {"protocolVersion": "2025-06-18", "clientInfo": {"name": "c"}}, id=1)
    ready = line("notifications/initialized")
    called = line("tools/call", {"name": "t", "arguments": {"a": 1}, "_meta": {"progressToken": 1}}, id="x")
    return [f"{hello}\n{ready}\n{line('tools/list', id=2)}\n{called}",
            "\n".join(line(method, id=3) for method in ("ping", "resources/list", "resources/templates/list",
                                                        "prompts/list", "no/such")),
            "\n".join(line(method, {"uri": uri}, id=4) for method in ("resources/subscribe", "resources/read")
                      for uri in ("a://r", "a://1/%41.z", "a://none")),
            line("prompts/get", {"name": "p"}, id=5) + "\n" + line("tools/call", {"name": ["t"]}, id=6),
            line("notifications/cancelled", {"requestId": "x"}) + "\n[" + hello + "]\n{\n" + compact({"id": 1, "result": 1})]


def websocket_seeds():
    """Frames to a client (unmasked, even first byte) and to a server (masked, odd first byte)."""
    hello = b"\x81\x05hello"
    masked = b"\x81\x85\x01\x02\x03\x04" + bytes(byte ^ (1, 2, 3, 4)[index % 4] for index, byte in enumerate(b"hello"))
    fragments = b"\x01\x02he\x89\x01p\x80\x03llo"
    close = b"\x88\x05\x03\xe9bye"
    return [b"\x02" + hello, b"\x03" + masked, b"\x08" + fragments, b"\x04" + close, b"\x02\x81\x7f" + bytes(8)]


def http_request_seeds():
    """Requests to the listener, one after another (the first byte says how long the pieces are)."""
    get = "GET /a/b?q=1 HTTP/1.1\r\nHost: x\r\nCookie: a=1; b=2\r\nIf-None-Match: \"a\"\r\n\r\n"
    return ["\x04" + get + get, "\x07POST /a/b HTTP/1.1\r\nHost: x\r\nContent-Length: 5\r\n\r\nhello" + get,
            "\x02PUT /a/b/c HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n0\r\n\r\n" + get,
            "\x00PATCH / HTTP/1.1\r\nHost: x\r\nExpect: 100-continue\r\nContent-Length: 1\r\n\r\na",
            "\x10POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n"]


def peer_handshake_seeds():
    """Upgrade requests (odd first byte) and first messages (even first byte)."""
    head = ("GET /live HTTP/1.1\r\nHost: 127.0.0.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
            "Sec-WebSocket-Version: 13\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n")
    return ["\x01" + head + "\r\n", "\x01" + head + "Authorization: Bearer good\r\n\r\n",
            "\x01" + head + "Origin: https://studio.example.com\r\nOrigin: https://other.example.com\r\n\r\n",
            "\x01GET / HTTP/1.0\r\nUpgrade: h2c\r\n\r\n", '\x00{"type": "auth", "token": "good"}',
            '\x00{"type": "auth", "token": ""}', '\x00{"type": "hello"}']


def html_view_seeds():
    """What a person does on a page of elements, as its script tells it (web/view.js)."""
    return ["\n".join(compact(line) for line in [
                {"kind": "resize", "id": 0, "x": 600, "y": 400, "number": 2}, {"kind": "focus", "id": 5},
                {"kind": "text", "id": 5, "text": "Ada", "start": 3, "end": 3}, {"kind": "key", "key": "Enter", "mods": 0},
                {"kind": "key", "key": "a", "mods": 16, "repeated": True}, {"kind": "character", "text": "e\u0301"}]),
            "\n".join(compact(line) for line in [
                {"kind": "press", "id": 4, "x": 5, "y": 5, "button": 0}, {"kind": "move", "id": 4, "x": 90, "y": 5},
                {"kind": "release", "id": 4, "x": 90, "y": 5, "button": 0}, {"kind": "menu", "id": 4, "x": 5, "y": 5}]),
            "\n".join(compact(line) for line in [
                {"kind": "activate", "id": 8}, {"kind": "check", "id": 8, "number": 1},
                {"kind": "slide", "id": 7, "number": 0.5}, {"kind": "scroll", "id": 2, "x": 0, "y": 40},
                {"kind": "wheel", "id": 2, "x": 0, "y": -3}])]


def web_request_seeds():
    """What a browser says of itself (first byte 0), its languages (1), and its page's messages (2)."""
    seen = '"width": 390, "height": 844, "scale": 3, "dark": true, "touch": true, "contrast": false}'
    return ["\x00gzip, br;q=0, zstd", "\x00?1", "\x00Cross-Site", "\x00localhost:7420",
            "\x01fr-CA,fr;q=0.9,en;q=0.5,*;q=0",
            '\x02h{"session": "' + "a" * 32 + '", "language": "en", "got": 0, "early": 2, ' + seen,
            '\x02d{' + seen, '\x02i12 {"kind": "press", "id": 4, "x": 5, "y": 5}',
            '\x02i13 {"kind": "text", "id": 5, "text": "Ada"}', "\x02g7", "\x02l"]


def device_link_seeds():
    """A phone's requests (first byte 0), a Hello (1), changes to an opening (2), records (3), addresses (4), frames (5)."""
    head = "GET /device.html?v=1 HTTP/1.1\r\nHost: 192.168.1.4:49200\r\nUser-Agent: Mozilla/5.0 (iPhone)\r\n"
    texts = ["\x00" + head + "Accept-Encoding: gzip\r\n\r\n", "\x00HEAD /app.wasm HTTP/1.1\r\nHost: x\r\n\r\n",
             "\x00" + head + "Upgrade: websocket\r\nOrigin: http://192.168.1.4:49200\r\n\r\n",
             "\x03{\"type\": \"hello\"}", "\x04http://192.168.1.4:49200/device.html#" + "A" * 43, "\x04" + "A" * 43,
             "\x04  affrescoui://192.168.1.4:49200/device.html#" + "A" * 43 + "\n",
             "\x04http://127.0.0.1:1/device.html", "\x04https://example.com/device.html#" + "A" * 43]
    changes = [bytes([2, which]) + change for which in range(3) for change in (b"", b"\x00\x01", b"\x00" * 97 + b"x")]
    hello = b"\x01\x01\x01\x00" + bytes(16) + bytes(range(64))
    return [text.encode("latin-1") for text in texts] + changes + [hello, b"\x05\x82\x83\x01\x02\x03\x04\x00\x01\x02"]


EDITOR_MESSAGES = [b"d2:op5:clonee", b"d2:op8:describee", b"d4:code7:(+ 1 2)2:id1:12:op4:eval7:session3:abce"]


def checked_in_seeds(target):
    """The seeds kept in tests/fuzz/seeds/<target>/, as bytes, by name; none while the folder isn't there."""
    folder = ROOT / "tests" / "fuzz" / "seeds" / target
    return [path.read_bytes() for path in sorted(folder.glob("*")) if path.is_file()]


def bencode_seeds():
    """An editor's bytes: nREPL's first messages (clone, describe, eval), one with a string longer than the reader takes
    (64 KiB), then the bencode kept in seeds/bencode/."""
    return EDITOR_MESSAGES + [b"d4:code70000:" + b"x" * 70000 + b"e"] + checked_in_seeds("bencode")


def nrepl_seeds():
    """An editor's messages: nREPL's first messages (clone, describe, eval)."""
    return list(EDITOR_MESSAGES)


def grant_seeds():
    """A record of each kind of grant, what somebody asks to hand on, and the form a person writes."""
    hashed = "0123456789abcdef" * 4
    first = {"hash": hashed, "way": "code", "id": "table-7", "names": {"table": 7}, "until": 1800041400000, "made": 1}
    handed = first | {"to": "agent/assistant", "by": "table-7", "parent": "fedcba9876543210", "may": ["read", "placeOrder"],
                      "when": "(<= it.total 6000)", "on": ["orders"], "runs": 10, "roles": ["guest"]}
    asked = {"to": "agent/assistant", "about": "Tonight.", "may": ["read", "placeOrder"], "when": "(<= it.total 6000)",
             "roles": ["guest"], "until": 1800041400000, "runs": 10}
    form = ('(grant "Tonight." :to agent/assistant :roles [guest] :may [read placeOrder]\n'
            '  :when (and (<= it.total 6000) (= it.table viewer.table)) :until "2027-01-16T03:00:00Z" :runs 10)')
    return ["\x00" + json.dumps(first), "\x00" + json.dumps(handed), "\x01" + json.dumps(asked), "\x02" + form]


def space_seeds():
    """Programs for a space: a list with its work, one in two files, and words that aren't a space's."""
    head = "(ns shop.spaces.clerk.list)\n"
    notes = head + ('(defmodel notes "Notes." :one note :fields {:text (string :maxLength 20)})\n'
                    '(defquery all "All." :from notes)\n(defquery sums "Counted." [] (count data.today))\n'
                    '(defcommand note "Notes." :arguments {:text {:type (string :maxLength 20) :description "What."}} :undo {}\n'
                    '  [text] (insert "notes" :fields {:text text}))\n')
    work = ('(defworker hears "Hears." :from sold [event] (run note {:text (:what event)}))\n'
            '(defjob nightly "Sells." :every "5m" [] (run sell {:what "x"}))\n')
    beyond = ['(defroute r "R." :get "/r" :public true :as clerk [] 1)', '(defrule all "All." :who clerk :may [read] :on all)',
              '(defworker w "W." :from sold :as owner [e] nil)', '(defrole owner "Me." :from code)',
              '(defconnection out "Out." :url "https://example.com")', '(defquery b "B." [] data.books)']
    return [notes + work, notes + "\0" + head.replace("list", "more") + work, *(notes + one for one in beyond)]


def server_seeds():
    """Calls to the small server of server.cpp: reads, pulls, a run with a key, an undo, a watch; and a document."""
    calls = [{"name": "list", "with": {"name": "Chair", "least": 1}, "pull": ["name", {"part": ["name"]}]},
             {"name": "list", "pull": ["cost", {"parts": ["name", "count"]}]}, {"name": "all"},
             {"node": "a", "pull": ["name", "cost"]}, {"node": "c"},
             {"verb": "run", "name": "change", "with": {"thing": "a", "count": 3}, "key": "k1"},
             {"verb": "run", "name": "change", "with": {"thing": "c", "count": -1}},
             {"verb": "watch", "name": "list", "with": {}}, {"verb": "undo", "name": "x", "key": "k2"}]
    program = {"index.server.lisp": {"s": '(defserver s "A server.")'},
               "a": {"service.lisp": {"one": '(defn one "One." [] 1)'}}}
    return [json.dumps(calls), json.dumps(calls[5:8]), *map(json.dumps, calls),
            json.dumps({"format": "affrescoui-server", "version": 1, "program": program})]


def contract_seeds():
    """The example's contracts (examples/osteria/contract), as the server derives them, and one whose type holds what
    its kind has no use for."""
    folder = ROOT / "examples" / "osteria" / "contract"
    derived = [path.read_text(encoding="utf-8") for path in sorted(folder.glob("*.contract.lisp"))]
    return [*derived, *(text.replace("(string", "(string :fields detrue", 1) for text in derived[:1])]


def remote_message_seeds():
    """What a server says in the recorded exchanges (tests/exchanges/live), a patch that fits the target's answer, and
    a small contract."""
    exchanges = sorted((ROOT / "tests" / "exchanges" / "live").glob("*.jsonl"))
    said = [line for path in exchanges for line in path.read_text(encoding="utf-8").splitlines()
            if json.loads(line).get("from") == "server"]
    patch = [{"op": "replace", "path": "/lines/0/count", "value": 3}, {"op": "remove", "path": "/lines/1"},
             {"op": "add", "path": "/lines/-", "value": {"id": "line_3"}}]
    dish = {"one": "dish", "fields": {"name": {"type": "string", "required": True}, "price": {"type": "integer"}}}
    line = {"type": "object", "fields": {"dish": {"type": "reference", "to": "dishes", "required": True},
                                         "count": {"type": "integer", "minimum": 1}}}
    contract = {"format": "affrescoui-contract", "version": 1, "server": "s", "role": "guest", "commit": "a",
                "models": {"dishes": dish},
                "queries": {"menu": {"arguments": {"course": {"type": "string"}},
                                     "returns": {"type": "list", "of": "dish"}, "pull": ["name", "price"]}},
                "commands": {"place": {"arguments": {"lines": {"type": "list", "of": line}}, "returns": "dish"}},
                "topics": {"ready": {"fields": {"dish": {"type": "string"}}}}}
    return [*said, json.dumps({"type": "change", "id": 1, "version": 2, "patch": patch}), json.dumps(contract),
            json.dumps({"type": "contract", "id": 1, "role": "guest", "commit": "a", "contract": contract}),
            json.dumps({"type": "contract", "role": "guest", "commit": "a", "kind": "breaking"}),
            json.dumps({"commands": ["place"], "queries": {"menu": ["lines.dish.name", "price"]}, "topics": ["ready"]})]


def graphql_seeds():
    """GraphQL documents for the small server of graphql.cpp, with their variables after a line of dashes; and the
    example's (rfcs/prototypes), which its schema refuses."""
    prototype = ROOT / "rfcs" / "prototypes" / "0009-client-server" / "osteria" / "wire" / "order.graphql"
    documents = [
        "{ list(name: \"Chair\", least: 1) { id name count kind madeAt part { name count } parts { name } } }",
        "query Q($name: String, $all: Boolean = true) { list(name: $name) { ...T parts @include(if: $all) { ...T } } all }"
        "\nfragment T on Thing { id: __typename title: name }\n---\n" + json.dumps({"name": "Leg", "all": False}),
        "mutation M($thing: ID!, $counts: [ChangeCount!]) { change(input: {thing: $thing, count: 3, counts: $counts}) "
        "{ thing { id count } undo } }\n---\n"
        + json.dumps({"thing": "a", "counts": [{"n": 1, "at": "2027-01-02T19:00:00Z"}]}),
        "mutation { change(input: {thing: \"c\", count: -1}) { thing { id } undo } undo(token: \"x\") { done } }",
        "subscription { list { name count } }",
        "{ node(id: \"a\") { __typename id ... on Thing { name part { id } } } c: node(id: \"c\") { id } }",
        "{ __schema { queryType { name } types { name kind fields { name type { name ofType { name } } args { name } } "
        "enumValues { name } inputFields { name defaultValue } } directives { name locations } } __type(name: \"Thing\") "
        "{ description } }",
        "{ a: list { name } a: list(least: 2) { name } b: nothing @skip(if: true) }",
        "# a comment\n{ list(name: \"\"\"\n  A block \\\"\"\" text\n\"\"\") { name } }",
        "{ list(name: \"\\u{1F600}\\uD83D\\uDE00\\n\", least: -1.5e3) { name } }"]
    return documents + [prototype.read_text(encoding="utf-8")]


def api_request_seeds():
    """A query's address, a path's part, a header, a cookie and an event's id, each on a line; then a body."""
    return ["\n".join(parts) for parts in (
        ("text=main&count=3&open=true", "evt_1", "2", "yes", "4812-c1", '{"text":"a","count":1,"lines":[{"count":2}]}'),
        ("state,total,lines(count,dish(name,price))", "", "", "", "4812", ""),
        ("pull=text,lines(count)&price=1.5", "a", "1", "", "", "text=Ada&count=2&more=1"),
        ("lines=%5B%7B%22count%22%3A1%7D%5D&day=2027-01-15", "a", "x", "no", "x", '{"lines":[{"count":1,"more":2}]}'))]


def change_message_seeds():
    """Messages of a guest, an owner and their assistant about a small app, each on a line behind its sender's letter."""
    at = "/server/program/rooms.lisp/"
    free = '(defquery free "The rooms, dearest last." :from rooms :sort [price])'
    model = ('(defmodel rooms "The rooms." :one room :version 2 :fields {:name (string) :price (string)} :migrations '
             '[{:from 1 :to 2 :steps [{:convert price :with (str value) :inverse (int value)}]}])')
    signed = {"saw": "sha256:" + "0" * 64, "signature": "ed25519:" + "0" * 128}
    def propose(change, **more):
        return {"type": "propose", "id": 1, "message": "Why", "revision": change, **more}
    def decide(what, **more):
        return {"type": "decide", "id": 2, "proposal": "p_1", "decision": what, **signed, **more}
    return ["\n".join(who + json.dumps(message) for who, message in lines) for lines in (
        [("a", propose({"set": {at + "free": free}})), ("o", {"type": "review", "id": 3, "proposal": "p_1"}),
         ("o", decide("accept")), ("o", decide("sendBack", words="Not yet"))],
        [("a", propose({"set": {at + "seen": None}})), ("g", propose({"remove": [at + "seen"]}))],
        [("a", propose({"set": {at + "rooms": model, "/clients/guest/program/rooms.lisp/title": None}})),
         ("o", propose({"set": {at + "seen": '(defrule seen "All." :who guest :may [read] :on rooms)'}}, onto="p_1")),
         ("a", decide("accept"))],
        [("o", propose({"set": {"/clients/guest/data/n": 1}})), ("o", {"type": "propose", "id": 4, "revert": "HEAD"}),
         ("o", propose({"run": []}))])]


def server_work_seeds():
    """What other systems send a server: an event, answers of a few statuses, and texts that try to leave a path."""
    event = {"specversion": "1.0", "id": "4813.1", "source": "https://a.example", "type": "example.a.orderPlaced",
             "time": "2027-01-15T19:31:04Z", "subject": "order_1", "datacontenttype": "application/json",
             "traceparent": "00-4bf92f3577b34da6a3ce929d0e0e4736-00f067aa0ba902b7-01", "data": {"table": 7}}
    return ["\x00" + json.dumps(event), "\x00" + '{"id":"charge_1"}', "\x02", "\x04no such page", "\x05{}", "\x06down",
            "\x07https://b.example/", "\x00../../admin?x=1#y", "\x00..", "\x00%2e%2e/\r\nHost: b.example"]


def frames_seeds():
    """Content-Length frames (even first byte) and lines (odd first byte), cut into pieces of a few sizes."""
    body = '{"jsonrpc":"2.0","id":1,"result":{}}'
    return ["\x06Content-Length: %d\r\n\r\n%s" % (len(body), body),
            "\x02content-length: 2\r\nContent-Type: x\r\n\r\n{}Content-Length: 0\r\n\r\n",
            "\x07" + body + "\n{}\r\n", "\x04Content-Length: 999\r\n\r\n"]


def feature_seeds():
    """Forge's feature manifests, and its catalogue's index and manifest copies (examples/forge)."""
    forge = ROOT / "examples" / "forge" / "lisp"
    features = [lisp_as_json(path) for path in sorted(forge.glob("features/*/feature.lisp"))]
    return ([compact(feature) for feature in features if feature]
            + [path.read_text(encoding="utf-8") for path in sorted(forge.glob("catalog/**/*.json"))])


def app_seeds():
    """Every app's manifest (app.lisp, read through the build's CLI), and the documents, which read as screens using
    capabilities."""
    programs = [lisp_as_json(path) for path in sorted(ROOT.glob("examples/*/lisp/app.lisp"))]
    return [compact(app) for app in programs if app] + [compact(document) for _, document in documents()]


def package_seeds():
    """Packages of each kind, made here: a version's document, the delta back to its base and that base's tree."""
    def tree(document):
        """A document's tree hash: SHA-256 of its canonical JSON."""
        canonical = json.dumps(document, sort_keys=True, separators=(",", ":"), ensure_ascii=False)
        return "sha256:" + hashlib.sha256(canonical.encode("utf-8")).hexdigest()
    dot = '<svg xmlns="http://www.w3.org/2000/svg" width="4" height="4"/>'
    document = {"format": "affrescoui-screen", "version": 2,
                "state": {"title": "Notes", "columns": ["To do", "Blocked", "Done"]},
                "program": {"app.lisp": {"count": "(defn count [] 2)"}},
                "assets": {"dot.svg": {"type": "image/svg+xml", "size": len(dot),
                                       "sha256": hashlib.sha256(dot.encode()).hexdigest()}},
                "root": {"type": "label", "id": "title", "text": "{{state.title}}"}}
    delta = [{"op": "remove", "path": "/state/columns/1"},
             {"op": "replace", "path": "/program/app.lisp/count", "value": "(defn count [] 1)"},
             {"op": "remove", "path": "/assets"}]
    base = json.loads(json.dumps(document))
    del base["state"]["columns"][1]
    base["program"]["app.lisp"]["count"] = "(defn count [] 1)"
    del base["assets"]
    changes = {"format": "affrescoui-package", "version": 1, "kind": "changes", "name": "Notes with Blocked",
               "release": "1.1.0", "engine": "1.0.0", "author": "Ada",
               "base": {"app": "notes", "name": "Notes", "release": "1.0.0", "notation": "lisp", "tree": tree(base),
                        "delta": delta},
               "document": document, "state": {"blockedReason": ""},
               "assets": {"dot.svg": {"type": "image/svg+xml", "text": dot}}}
    app = json.loads(json.dumps(changes))
    app["kind"] = "app"
    app["base"]["files"] = {
        "app.lisp": {"text": "{:format affrescoui-app :version 1 :id notes :name Notes :entry index.screen.lisp}"},
        "index.screen.lisp": {"text": "(screen)"}, "seed/notes.csv": {"data": "aWQsVGl0bGUK"}}
    return [json.dumps(changes, indent=1), json.dumps(app, indent=1)]


BUILT = []  # documents(), read once
CLI = None  # the affrescoui command, in the build the corpus is written for (main()), to read Lisp files


def lisp_as_json(path):
    """A file in the Lisp notation as the JSON tree it spells (`affrescoui run --print`), or None without a built CLI."""
    if CLI is None:
        return None
    run = subprocess.run([str(CLI), "run", "--print", str(path)], capture_output=True, text=True)
    return json.loads(run.stdout) if run.returncode == 0 else None


def composition_seeds():
    """The slide sorter's manifest (examples/sinopia/lisp) with each of Tempera's adapters, and Tempera's points and exports
    (examples/tempera/lisp): Lisp, read through the build's CLI, and left out without one."""
    examples = ROOT / "examples"
    manifest = lisp_as_json(examples / "sinopia" / "lisp" / "features" / "slide-sorter" / "feature.lisp")
    if manifest is None:
        return []
    tempera = lisp_as_json(examples / "tempera" / "lisp" / "index.screen.lisp") or {}
    host = {part: tempera[part] for part in ("points", "exports") if part in tempera}
    read = (lisp_as_json(path) for path in sorted((examples / "tempera" / "lisp" / "sorter").glob("*.adapter.lisp")))
    adapters = [adapter for adapter in read if adapter is not None]
    return [compact({"manifest": manifest, "adapter": adapter, **host}) for adapter in [None] + adapters]


def base64url(data):
    """Bytes as base64url without padding, as in a JSON Web Token."""
    return base64.urlsafe_b64encode(data).rstrip(b"=").decode()


def url_seeds():
    """Allowlist entries and URLs, admitted and not."""
    return ["https://studio.example.com\nhttps://studio.example.com/live?x=1", "\nhttp://127.0.0.1:8080/",
            "http://localhost\nws://localhost:9/peer", "https://*.example.com\nwss://a.example.com:443/#frag",
            "https://Example.COM.\nhttps://example.com:0/", "https://a@b\nhttps://user:pw@[::1]:8/%2e%2e/",
            "\n..", "\n.", "\nhttps://xn--bcher-kva.example/\u00e9 ?q=a b"]


def oauth_seeds():
    """Responses of a sign-in provider (OAuth 2.0, OpenID Connect), with placeholder values only."""
    claims = {"iss": "https://sign-in.example.com", "aud": "affrescoui-fuzz", "sub": "s1", "nonce": "n0nce",
              "exp": 1900000000, "email": "person@example.com"}
    id_token = ".".join([base64url(b'{"alg":"none"}'), base64url(compact(claims).encode()), ""])
    tokens = {"access_token": "example-access", "token_type": "Bearer", "expires_in": 3600,
              "refresh_token": "example-refresh", "scope": "openid", "id_token": id_token}
    device = {"device_code": "example-device", "user_code": "ABCD-EFGH", "interval": 5, "expires_in": 600,
              "verification_uri": "https://sign-in.example.com/device"}
    return ["\x00" + compact({k: v for k, v in tokens.items() if k != "id_token"}), "\x01" + compact(tokens),
            "\x00" + compact({"error": "invalid_grant", "error_description": "expired"}),
            "\x00" + compact({**tokens, "expires_in": 1e300}), "\x02" + compact(device),
            "\x02" + compact({**device, "interval": -1, "expires_in": "600"}), "\x03" + id_token,
            "\x03error=access_denied&state=s&code=c"]


def token_file_seeds():
    """Token files: a SHA-256 in hex and a name per line (modules/server/documents)."""
    line = hashlib.sha256(b"placeholder").hexdigest()
    return [f"# who may connect\n{line} reviewer\n\n{line[::-1]} agent-1\n", f"{line} \n", f"{line.upper()} a b\n",
            "# only a comment", f"{line}\treviewer\r\n"]


def git_output_seeds():
    """git's output as the git grant asks for it (services' GitOutput.hpp), and texts to diff."""
    status = ["# branch.oid 0123456789abcdef0123456789abcdef01234567", "# branch.head main",
              "# branch.upstream origin/main", "# branch.ab +2 -1",
              "1 .M N... 100644 100644 100644 0123456789abcdef0123456789abcdef01234567 "
              "0123456789abcdef0123456789abcdef01234567 src/main.cpp",
              "2 R. N... 100644 100644 100644 0123456789abcdef0123456789abcdef01234567 "
              "0123456789abcdef0123456789abcdef01234567 R100 new name.txt", "old name.txt",
              "u UU N... 100644 100644 100644 100644 0123456789abcdef0123456789abcdef01234567 "
              "0123456789abcdef0123456789abcdef01234567 0123456789abcdef0123456789abcdef01234567 both.txt",
              "? notes.md", "! build/"]
    return ["\x00" + "\0".join(status) + "\0", "\x00# branch.oid (initial)\0# branch.head (detached)\0",
            "\x01*\0main\n \0feature/x\n \0fix\n", "\x01*\0a\n*\0b\n",
            "\x02one\ntwo\nthree\n\0one\n2\nthree\nfour", "\x02\0added\n", "\x02a\r\nb\0a\nb\n"]


def git_policy_seeds():
    """Git runs the git grant takes and refuses, and repositories' own configs (services' GitPolicy.cpp, GitConfig.cpp)."""
    runs = [["status", "--porcelain=v2", "-z", "--branch", "--untracked-files=all"], ["add", "--", "src/a.cpp"],
            ["restore", "--staged", "--", "a", "b"], ["switch", "-c", "feature/x"], ["show", "--no-textconv", "HEAD:a"],
            ["log", "--format=%H%x00%an%x00%at%x00%s", "-n", "50", "--", "src"], ["commit", "-F", "-"], ["init"],
            ["add", "--", "../x"], ["-c", "core.pager=sh", "status"], ["push"]]
    configs = ["[core]\n\trepositoryformatversion = 0\n\tfilemode = true\n\tbare = false\n"
               "[remote \"origin\"]\n\turl = https://example.com/x.git\n[branch \"main\"]\n\tremote = origin\n",
               "[filter \"x\"]\n\tclean = cat\n", "[filter.x] clean = cat\n", "[core]\n\tbare = \\\n[diff \"x\"]\n",
               "\ufeff[user]\r\n\tname = A ; B\r\n", "[include]\n\tpath = other\n"]
    return ["\0".join(run) for run in runs] + configs


def settings_file_seeds():
    """Settings and colour theme files, which allow comments and trailing commas (plainJson; openFile's "comments")."""
    dark = {"name": "Fuzz Dark", "type": "dark", "colors": {"editor.background": "#1e1e1e",
            "editor.foreground": "#d4d4d4", "focusBorder": "#007fd4", "statusBar.background": "#007acc80",
            "list.hoverBackground": "#2a2d2e", "errorForeground": "#f48771"},
            "tokenColors": [{"scope": ["comment"], "settings": {"foreground": "#6a9955"}}]}
    light = {"name": "Fuzz Light", "type": "light", "colors": {"editor.background": "#fff", "foreground": "red"}}
    return [json.dumps(dark, indent=2), compact(light), '// a comment\n{"name": "Ünïcode ✓", "colors": {},}',
            '{"type": "hc", "colors": {"editor.background": "#12345"}}', '{"name": "' + "x" * 300 + '"}']


def history_seeds():
    """A history's files (VERSION_CONTROL.md, "History on disk"): refs.json, and a commit object."""
    refs = {"version": 2, "main": "0" * 64, "proposals": {}, "nextProposal": 1, "grants": [], "mode": "default",
            "packs": [], "checksum": "0" * 64}
    commit = {"parents": [], "author": "agent", "committer": "studio", "time": 0, "message": "Start",
              "patch": [], "tree": "0" * 64}
    return ["\x00" + compact(refs), "\x00{}", "\x00" + compact({**refs, "version": 1}),
            "\x01" + compact(commit), "\x01" + compact({**commit, "delta": [{"op": "add", "path": "/x", "value": 1}]}),
            "\x01" + compact({**commit, "snapshot": True})]


def adapters_seeds():
    """Documents in another format (SCREEN_FORMAT.md, "Other formats"): the A2UI stream and Adaptive Card the rendering
    check converts, and small ones."""
    screens = ROOT / "tests/render/screens"
    card = {"type": "AdaptiveCard", "version": "1.5", "body": [{"type": "TextBlock", "text": "Hi ${name}"},
            {"type": "Input.Text", "id": "name"}], "actions": [{"type": "Action.Submit", "title": "Send"}]}
    update = {"surfaceUpdate": {"surfaceId": "s", "components": [{"id": "root", "component": {"Text": {
              "text": {"literalString": "Hi"}}}}]}}
    return [(screens / "a2ui.jsonl").read_text(encoding="utf-8"), (screens / "adaptive-card.json").read_text(
            encoding="utf-8"), compact(card), compact(update) + "\n" + compact({"beginRendering": {
            "surfaceId": "s", "root": "root"}}), compact({**card, "body": [{"type": "Container", "items": []}]})]


def dap_seeds():
    """Message bodies a debug adapter writes (modules/ui/services/src/dap/DapProtocol.hpp): responses, events and the reverse
    requests, with sources inside and outside the fuzz target's folder (/work)."""
    frame = {"id": 1, "name": "main", "line": 3, "column": 1, "source": {"name": "a.c", "path": "/work/a.c"}}
    return [compact({"seq": 1, "type": "response", "request_seq": 1, "success": True, "command": "stackTrace",
                     "body": {"stackFrames": [frame, {**frame, "source": {"path": "/elsewhere/b.c"}}]}}),
            compact({"seq": 2, "type": "response", "request_seq": 2, "success": False, "command": "evaluate",
                     "message": "no such variable"}),
            compact({"seq": 3, "type": "event", "event": "output", "body": {"category": "stdout", "output": "hi\n"}}),
            compact({"seq": 4, "type": "event", "event": "stopped", "body": {"reason": "breakpoint", "threadId": 1}}),
            compact({"seq": 5, "type": "request", "command": "runInTerminal", "arguments": {"cwd": "/work",
                     "args": ["./a.out", "--flag"]}}),
            compact({"seq": 6, "type": "response", "request_seq": 3, "success": True, "command": "variables",
                     "body": {"variables": [{"name": "x", "value": "1", "variablesReference": 0}]}})]


def lsp_seeds():
    """What a language server sends (modules/ui/services/src/lsp/LspProtocol.hpp), each after the byte that picks what it
    answers in tests/fuzz/lsp.cpp: results with locations inside and outside the fuzz target's folder (/folder)."""
    def place(path, line, character):
        """An LSP location: a file and a four-character range on one line."""
        return {"uri": "file://" + path, "range": {"start": {"line": line, "character": character},
                                                   "end": {"line": line, "character": character + 4}}}
    inside, outside = place("/folder/src/a.cpp", 1, 2), place("/elsewhere/b.cpp", 0, 0)
    edit = {"range": inside["range"], "newText": "start"}
    results = [
        (0, {"contents": {"kind": "markdown", "value": "```cpp\nint main()\n```"}}),
        (1, {"isIncomplete": False, "items": [{"label": "puts", "insertTextFormat": 2, "insertText": "puts(${1:s})"}]}),
        (2, {"signatures": [{"label": "int puts(const char* s)", "parameters": [{"label": [9, 22]}]}]}),
        (3, inside), (4, [inside, outside]),
        (5, {"changes": {inside["uri"]: [edit]}}), (5, {"changes": {outside["uri"]: [edit]}}),
        (6, [edit]),
        (7, [{"name": "main", "kind": 12, "range": inside["range"], "selectionRange": inside["range"],
              "children": [{"name": "x", "kind": 13, "range": inside["range"], "selectionRange": inside["range"]}]}]),
        (8, [{"name": "main", "kind": 12, "location": inside}]),
        (9, {"data": [0, 0, 3, 0, 0, 1, 2, 4, 1, 0], "legend": {"tokenTypes": ["type", "function"]}}),
        (10, {"uri": inside["uri"], "diagnostics": [{"range": inside["range"], "severity": 1, "message": "bad"}]})]
    return [chr(kind) + compact(result) for kind, result in results]


def syntax_seeds():
    """Texts for the syntax engine (tests/fuzz/syntax.cpp): the first byte picks the language, then the text, a zero
    byte and edits of five bytes each."""
    texts = ["int main() { return (1 + 2) * 3; }\n", "def f(x):\n    return [x, {'a': 1}]\n",
             '{"a": [1, 2, {"b": null}]}\n', "# Title\n\n- item `code`\n", "const f = (a) => { return `x${a}`; };\n",
             "template <class T> struct S { T t; };\n/* open"]
    edit = "\x00\x00\x05\x01\x02x\x00\x10\x00\x01("
    return [chr(language) + text + edit for language, text in enumerate(texts)] + [chr(index) for index in range(8)]


def gltf_model():
    """A small .gltf: one triangle with its material, in a node a clip moves, its buffer a data: URI."""
    data = struct.pack("<9f", 0, 0, 0, 1, 0, 0, 0, 1, 0) + struct.pack("<3H2x", 0, 1, 2)
    data += struct.pack("<2f", 0, 1) + struct.pack("<6f", 0, 0, 0, 0, 2, 0)
    uri = "data:application/octet-stream;base64," + base64.b64encode(data).decode()
    return {"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}],
            "nodes": [{"name": "tri", "mesh": 0, "translation": [0, 0, 1], "children": [1]}, {"name": "child"}],
            "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "indices": 1, "material": 0}]}],
            "materials": [{"name": "red", "pbrMetallicRoughness": {"baseColorFactor": [1, 0, 0, 1],
                                                                   "metallicFactor": 0, "roughnessFactor": 0.5}}],
            "buffers": [{"byteLength": len(data), "uri": uri}],
            "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": 36},
                            {"buffer": 0, "byteOffset": 36, "byteLength": 6},
                            {"buffer": 0, "byteOffset": 44, "byteLength": 8},
                            {"buffer": 0, "byteOffset": 52, "byteLength": 24}],
            "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
                           "min": [0, 0, 0], "max": [1, 1, 0]},
                          {"bufferView": 1, "componentType": 5123, "count": 3, "type": "SCALAR"},
                          {"bufferView": 2, "componentType": 5126, "count": 2, "type": "SCALAR", "min": [0], "max": [1]},
                          {"bufferView": 3, "componentType": 5126, "count": 2, "type": "VEC3"}],
            "animations": [{"name": "rise", "samplers": [{"input": 2, "output": 3, "interpolation": "LINEAR"}],
                            "channels": [{"sampler": 0, "target": {"node": 0, "path": "translation"}}]}]}


def gltf_seeds():
    """glTF files (modules/ui/scene3d/src/gltf/): the small model, broken copies of it, and a .glb holding it."""
    model = gltf_model()
    text = compact(model)
    chunk = text.encode() + b" " * (-len(text) % 4)
    glb = struct.pack("<3I", 0x46546C67, 2, 12 + 8 + len(chunk)) + struct.pack("<2I", len(chunk), 0x4E4F534A) + chunk
    broken = [{**model, "accessors": [{**model["accessors"][0], "count": 1000000}, *model["accessors"][1:]]},
              {**model, "nodes": [{"children": [0]}]}, {**model, "buffers": [{"byteLength": 4, "uri": "missing.bin"}]},
              {**model, "bufferViews": [{"buffer": 0, "byteOffset": 70, "byteLength": 36}]}]
    return [text, glb, *[compact(each) for each in broken], compact({"asset": {"version": "2.0"}})]


def image_operations():
    """The "image" step's operations and the "with" keys they read, from SCREEN_FORMAT.md's generated table."""
    text = (ROOT / "SCREEN_FORMAT.md").read_text(encoding="utf-8")
    table = text.split("<!-- generated: imageOperations -->", 1)[1].split("<!-- end generated -->", 1)[0]
    operations = {}
    for name, keys in re.findall(r"^\| `(\w+)` \| ([^|]*) \|", table, re.M):
        operations[name] = re.findall(r"`(\w+)`", keys)
    return operations


def image_documents():
    """The documents with an "images" section: the rendering check's screens, and the examples of SCREEN_FORMAT.md."""
    documents = [json.loads(path.read_text(encoding="utf-8"))
                 for path in sorted((ROOT / "tests" / "render" / "screens").glob("*.json"))]
    for text in re.findall(r"```json\n(.*?)```", (ROOT / "SCREEN_FORMAT.md").read_text(encoding="utf-8"), re.S):
        try:
            documents.append(json.loads("{" + text + "}"))  # the examples of Images are a document's keys
        except json.JSONDecodeError:
            pass
    return [document for document in documents
            if isinstance(document, dict) and isinstance(document.get("images"), dict)]


def images_seeds():
    """The images target's input (tests/fuzz/images.cpp): each document's images with the "image" steps it runs."""
    operations = image_operations()
    seeds = []
    for document in image_documents():
        steps = [value for value in walk(document) if isinstance(value, dict)
                 and isinstance(value.get("image"), str) and value["image"] in operations]
        seeds.append(compact({"images": document["images"], "steps": steps}))
    return seeds + board_seeds(operations) + pointer_seeds()


def board_seeds(operations):
    """Steps on a board with tools: a stroke, every operation once, the geometry operations, and layer groups."""
    seeds = []
    board = {"board": {"width": 64, "height": 48, "into": "state.board",
                       "tools": {"pen": {"gesture": "paint", "size": 4}, "box": {"gesture": "select-rectangle"}}}}
    pointer = [{"image": "setTool", "with": {"tool": "pen"}}] + [
        {"image": "pointer", "with": {"phase": phase, "x": x, "y": 20}}
        for phase, x in [("press", 4), ("move", 30), ("release", 60)]]
    seeds.append(compact({"images": board, "steps": pointer + [{"image": "undo"}, {"image": "redo"}]}))
    seeds.append(compact({"images": board, "steps": [{"image": name, "with": {}} for name in operations]}))
    box = [{"image": "select", "with": {"kind": "rectangle", "from": {"x": 4, "y": 4}, "to": {"x": 30, "y": 20}}}]
    geometry = [{"image": "addLayer", "with": {"name": "Ink"}}, *box, {"image": "fillSelection", "with": {"color": "#204080"}},
                {"image": "copy", "with": {"merged": True}}, {"image": "cut"}, {"image": "paste"},
                {"image": "transformLayer", "with": {"x": 7, "scaleX": -150, "scaleY": 80, "angle": 33}},
                {"image": "alignLayer", "with": {"edge": "middle"}},
                {"image": "rotateCanvas", "with": {"angle": 90}}, {"image": "flipCanvas", "with": {"direction": "vertical"}},
                {"image": "canvasSize", "with": {"width": 80, "height": 40, "anchor": "bottom-right"}},
                {"image": "imageSize", "with": {"width": 20}}, {"image": "mergeDown"}, {"image": "mergeVisible"},
                {"image": "deleteHidden"}, {"image": "flatten", "with": {"background": "#ffffff"}}, {"image": "clear"},
                {"image": "undo"}, {"image": "redo"}]
    seeds.append(compact({"images": board, "steps": geometry}))
    groups = [{"image": "addLayer", "with": {"name": "Ink"}}, {"image": "addLayer", "with": {"kind": "group"}},
              {"image": "moveLayer", "with": {"id": "2", "into": "3"}}, {"image": "moveLayer", "with": {"id": "3", "into": "3"}},
              {"image": "moveLayer", "with": {"id": "2", "onto": "3"}}, {"image": "undo"}]
    seeds.append(compact({"images": board, "steps": groups}))
    return seeds


def pointer_seeds():
    """Pointer gestures with held modifiers, the move tool picking layers, and histograms."""
    seeds = []
    held = [{"image": "setTool", "with": {"tool": tool}} if i == 0 else
            {"image": "pointer", "with": {"phase": phase, "x": x, "y": x, "modifiers": mods}}
            for tool in ["select-rectangle", "polygon-lasso", "magic-wand"]
            for i, (phase, x, mods) in enumerate([(None, 0, None), ("press", 4, ["shift"]), ("move", 30, ["alt"]),
                                                  ("release", 30, ["shift", "alt"]), ("press", 4, ["alt"]),
                                                  ("release", 4, [])])]
    seeds.append(compact({"images": {"board": {"width": 64, "height": 48}}, "steps": held}))
    # move with autoSelect: presses on paint, in a group, off the image and on nothing
    picked = [{"image": "setTool", "with": {"tool": "move"}}, {"image": "setOptions", "with": {"autoSelect": True}},
              {"image": "addLayer", "with": {"kind": "group"}}, {"image": "addLayer", "with": {"name": "Ink"}},
              {"image": "select", "with": {"kind": "rectangle", "from": {"x": 8, "y": 8}, "to": {"x": 20, "y": 20}}},
              {"image": "fillSelection", "with": {"color": "#204080"}}, {"image": "select", "with": {"kind": "none"}}]
    picked += [{"image": "pointer", "with": {"phase": phase, "x": x, "y": x}}
               for x in [10, -10, 1000, 40] for phase in ["press", "release"]]
    seeds.append(compact({"images": {"board": {"width": 64, "height": 48}}, "steps": picked}))
    # histogram: bins in and out of range, with a hidden layer, and on a large image measured at a mip level
    measured = [{"image": "histogram", "with": {"bins": bins}} for bins in [64, 1, 300, -5, "x"]]
    measured += [{"image": "setLayer", "with": {"visible": False}}, {"image": "histogram"}]
    seeds.append(compact({"images": {"board": {"width": 64, "height": 48}}, "steps": measured}))
    seeds.append(compact({"images": {"board": {"width": 1500, "height": 900}}, "steps": measured[:1]}))
    return seeds


def scene_seeds():
    """Scene nodes' input (tests/fuzz/scene.cpp): scenes of primitives, lights and materials, clips, a placed model."""
    nodes = [{"id": "cube", "mesh": "cube", "material": "paint", "translation": [0, 1, 0], "rotationDegrees": [0, 45, 0]},
             {"id": "ball", "parent": "cube", "mesh": "sphere", "scale": [0.5, 0.5, 0.5], "rotation": [0, 0, 0, 1]},
             {"id": "sun", "light": {"type": "directional", "intensity": 3}},
             {"id": "lamp", "light": {"type": "spot", "color": [1, 0.9, 0.8], "range": 10, "innerCone": 0.2,
                                      "outerCone": 0.6}, "translation": [2, 4, 2]},
             {"id": "floor", "mesh": "plane", "scale": [10, 1, 10], "visible": False}]
    materials = [{"id": "paint", "baseColor": [0.8, 0.2, 0.1, 1], "metallic": 0.1, "roughness": 0.4,
                  "alphaMode": "BLEND", "doubleSided": True}]
    clip = [{"name": "spin", "tracks": [{"node": "cube", "path": "rotation", "interpolation": "linear",
                                         "times": [0, 1], "values": [[0, 0, 0, 1], [0, 0.7071, 0, 0.7071]]},
                                        {"node": "ball", "path": "translation", "interpolation": "step",
                                         "times": [0, 0.5], "values": [[0, 0, 0], [0, 2, 0]]}]}]
    model = [{"id": "robot", "asset": "m", "translation": [3, 0, 0]}, {"id": "arm", "parent": "robot", "mesh": "cone"}]
    return [compact({"scene": {"nodes": nodes, "materials": materials}, "animations": clip, "time": 0.25}),
            compact({"gltf": gltf_model(), "scene": {"nodes": model}, "time": 0.5}),
            compact({"gltf": gltf_model(), "scene": {"nodes": [*model, {"id": "robot/tri", "mesh": "torus"}]}}),
            compact({"scene": {"nodes": [{"id": "a", "parent": "b"}, {"id": "b", "parent": "a"}]}}),
            compact({"scene": {"nodes": [{"id": "a", "mesh": "cylinder", "scale": [1e38, 0, -1]}]}, "time": 1e300}),
            compact({"scene": {"nodes": nodes}, "animations": [{"tracks": [{"node": "cube", "path": "scale",
                     "interpolation": "cubic", "times": [1, 0], "values": [[1, 1, 1]]}]}], "time": -3})]


def ask_reply_seeds():
    """Replies to the screen's own request (tests/fuzz/ask_reply.cpp): one reply or a list, the request's id filled in
    when a reply names none."""
    replies = [{"text": "Done"}, {"text": "On it", "done": False}, {"error": "no agent is connected"},
               {"from": "agent", "text": "Proposed a **blue** title", "done": True}, {"request": "ask-0-0"},
               {"request": 7, "text": 42, "done": "yes", "error": []}, {"text": "\u00e9" * 8 + "\U0001F600"}]
    lists = [[{"text": "On it", "done": False}, {"text": "Done"}], [{"error": "failed"}, {"text": "Again"}], [], [1]]
    return [json.dumps(reply) for reply in replies + lists] + ["null", '"text"', "{"]


def notation_seeds():
    """The notation target's seeds: the documents as JSON (the target writes each in the Lisp notation and reads it
    back), Lisp texts of every construct, and nesting at the limit."""
    seeds = [json.dumps(document, indent=1, ensure_ascii=False) for _, document in documents()]
    seeds += ['; a comment\n(panel#insights :color transparent ; another\n  ; before\n  (node#a) #_ (x :y z)\n  )\n[1, 2]',
              '(panel #insights :color transparent\n  (node #title :style caption :anchors {:left 0 :top 0} '
              ':text "{{t(\'burndown.title\')}}")\n  (column #list :gap 4))\n',
              '{:format affrescoui-screen :version 2 ; a comment\n :root (node :type node #"{{\'nav-\' + tab}}" '
              ':children [])}',
              '[1 -2.5 1e10 -0 true false nil "" "a\\n\\u00e9" $t @color.accent :x {:"#root/color" red}]',
              "[" * MAX_NESTING + "]" * MAX_NESTING, "(row #r " * (MAX_NESTING // 2) + ")" * (MAX_NESTING // 2)]
    return seeds


def lisp_seeds():
    """The lisp target's seeds: the smaller Lisp examples, and every construct of the language."""
    examples = [path.read_text(encoding="utf-8") for path in sorted(EXAMPLES.glob("*/lisp/**/*.lisp"))]
    seeds = [text for text in examples if len(text) < 4096][:40]
    seeds += ['(defn f "doc" [n & more] (if (< n 1) more (f (- n 1) n)))\n(defscreen main (panel#a :x ~(f 3)))',
              '(defmacro m [a & b] `(do ~a ~@b))\n(defn g [] (m 1 2))\n(def x (g))\n(defcustom y 1 "d" :type integer)',
              '(defcommand c :title "T" :category "K" [a] a)',
              '(defscreen main :window {:title "T" :width 300} :state {:n 1} (panel#a))',
              '(defcustom s 60 "d" :title "T" :type integer)',
              '(defcommand c "d" :title "T" [a] (other a))\n(defkey "mod+k" c)\n(add-hook h c)\n(advice c :around g)',
              '(let [[a & b :as c] [1 2 3] {:keys [d] :or {d 4} e :f} {:f 5}] (try (throw {:a a}) (catch x [x b c d e])))',
              '(loop [i 0 v []] (if (< i 9) (recur (inc i) (conj v i)) (map inc (filter (fn [x] (mod x 2)) v))))',
              '(reduce + 0 (range 10))', '(apply str (sort-by identity ["b" "a"]))', '(get-in {:a [1]} [:a 0])',
              '`(a ~(b) ~@[c] {:d ~e} `(f ~(g ~h)))', '(panel :when ~(not x) "(not x)" (not x))',
              '(node :type not (list#a) (map) ~@(list 1))', '{"a b" 1 :c 2, #_ :d #_ 3}', "'x '(y) ~z ~@w",
              '(defn d [n] (+ 1 (d n))) (d 0)', '(loop [] (recur))', '(loop [a [1]] (recur [a a]))',
              '(defmacro m [] `(m)) (m)', '(def a b) (def b a) a', "(" * MAX_NESTING + ")" * MAX_NESTING,
              # Views, repeats, components, handlers, sections as definitions, include (SCREEN_FORMAT.md, "Views")
              '(include "a.lisp" b.lisp)\n(defview v "d" [x i] `(node#n :t ~x.title :h ~(handler f x i)))\n'
              '(defn f "d" [a b] nil)\n(defscreen main (column ~(repeat [c state.cs :index i :key c.id] (v c i))))',
              '(defcomponent k "d" {:on false :t ""} `(label :text ~t :style ~(if on "a" "b")))\n'
              '(defstate s [1] "d" :type (array))\n(defcomputed c (filter (fn [x] (not= x.id state.s)) state.xs))',
              '(defstyle st (label :font small))\n(defmenu m {:a {:run x}})\n(deftokens t {:c 1})\n'
              '(defpart p :persist [a] :watch {:x y})\n(defdefaults d :tokens {:c 2} :keys {"k" z})',
              '(defscreen main (n :x ~(reduce (fn [acc x] (+ acc x.n)) 0 (sort-by (fn [x] x.n) > state.xs))'
              ' :y ~(str "a" (or-else state.z (count state.w))) :z ~(cond (nil? a) 1 :else (get-in b [c :d]))))',
              # A macro writing a map, a vector or a word inside a binding's vector or map (a crash once)
              '(defmacro tr [id k] `{:id ~id :label (t ~k)})\n(defcomputed a "x" [(tr "e" "k")])\n'
              '(defmacro w [] (quote state.x))\n(defmacro v [] [state.y])\n'
              '(defscreen main (n :x ~[(tr 1 2) [(w)]] :y ~{:z (v)} :s ~(str "  " state.n " ")))',
              "`~" * (MAX_NESTING // 2) + "x", "'" * MAX_NESTING + "x",
              # Text under Clojure's names (modules/shared/lisp/reference/strings.md)
              '(str/join "," (str/split (str/replace "a-b--c" "-" "+") "+" -1))\n'
              '(format "%-5s|%05d|%.2f|%x|%%|%.1s" "ab" -4 1.5 255 "\u00e9t\u00e9")\n'
              '(try (throw (ex-info "m" {:a 1})) (catch e [(ex-message e) (ex-data e)]))\n'
              '[(parse-long "-12") (parse-double " .5e2d ") (parse-boolean "true") (str/index-of "abab" "b" 2)\n'
              ' (str/trim-newline "a\\r\\n") (str/capitalize "aBC") (str/blank? nil) (str/split-lines "a\\nb")]',
              # Clojure's forms (modules/shared/lisp/reference/reader.md)
              '(map #(+ % %2 (count %&)) [1] [2]) (#(%1.a) {:a 1}) [#?(:clj 1 :affresco 2) #?@(:default [3 4])]',
              '^:private (defn f "d" ([a] (f a 1)) ([a b & m] (+ a b))) ^{:k 1} [\\a \\newline \\u0041 12N 1.5M 1/2 0x1F]',
              '(try (throw "x") (catch Exception e (str e)) (finally (repeat 3 "y"))) (let [{:strs [a]} {"a" 1}] a)',
              '{:a 1 #?(:clj :b) 2} (list #_ ^:m #(%) #?(:clj 1) ##Inf #\'v ::k :a/b)',
              "#(" * 40 + "%" + ")" * 40, "^" * MAX_NESTING + "x", "#?(:clj 1) " * 100 + "1",
              # A file's ns form (modules/shared/lisp/reference/namespaces.md)
              '; c\n(ns app.parts.board "d" (:require [clojure.string :as s :refer [join]] [app.parts.cell :as c]\n'
              ' ["../x.lisp" :as x] app.y))\n(defn f [a] (s/upper-case (c/g a)))\n(defscreen main (n :t ~(f 1)))',
              '(ns a (:require [clojure.set :refer [union]] (:require clojure.core))) (ns b) (str/join "," [1])',
              '(ns clojure.string (:refer-clojure :exclude [map])) (def ns 1) (in-ns x)']
    return seeds


def key_press_seeds():
    """Chords for the key names (tests/fuzz/key_press.cpp): the documents' "keys", and some written loosely."""
    chords = set()
    for _, screen in documents():
        if isinstance(screen, dict) and isinstance(screen.get("keys"), dict):
            chords.update(screen["keys"])
    return sorted(chords) + ["ctrl+x ctrl+s", "Shift + K", "mod+enter", "alt+shift+5", "esc", "ctrl+ +", "f12",
                             "  ctrl +x   s ", "cmd+option+period", "shift+space"]


def strings_message_seeds():
    """Translations and parameters (tests/fuzz/strings_message.cpp): each example's locale files as one "strings"
    section, a NUL, and parameters for its messages; then messages of every construct with the formats' arguments."""
    seeds = []
    for folder in sorted((ROOT / "examples").glob("*/lisp/locales")):
        section = {"default": "en"}
        for path in sorted(folder.glob("*.lisp")):
            strings = (lisp_as_json(path) or {}).get("strings", {})
            section.update({tag: table for tag, table in strings.items() if isinstance(table, dict)})
        text = json.dumps(section, ensure_ascii=False)
        names = sorted(set(re.findall(r"\{(\w+)", text)))
        parameters = {name: (index if index % 2 else f"{name} {index}") for index, name in enumerate(names)}
        seeds.append(text + "\0" + json.dumps(parameters, ensure_ascii=False))
    messages = {"plain": "Hello {name}", "count": "{n, plural, =0 {No files} one {# file} other {# files}}",
                "kind": "{kind, select, a {first} b {second} other {{n, plural, one {# more} other {# others}}}}",
                "quoted": "It''s '{not}' {name}", "ordinal": "{n, plural, offset:1 =1 {just you} other {# and you}}",
                "nested": "{a, select, x {{b, select, y {{c, select, z {deep} other {c}}} other {b}}} other {a}}"}
    arguments = {"name": "yyyy-MM-dd EEEE h:mm a", "n": 2, "kind": "b", "a": "x", "b": "y", "c": "z",
                 "code": "EUR", "unit": "days", "style": "full", "zero": 0, "negative": -1.25, "large": 1.6e12}
    for tag in ["en", "fr", "ar", "pl", "ja", "ru"]:
        seeds.append(json.dumps({"default": "en", "locale": "{{state.locale}}", tag: messages}) + "\0" +
                     json.dumps(arguments))
    seeds.append(json.dumps({"en": messages}) + "\0" + json.dumps(["short", "medium", "JPY", "week", 3, -0.5]))
    return seeds


JSON_TOKENS = ["{", "}", "[", "]", ",", ":", "true", "false", "null", "\\u0000", "\\ud83d", "1e400", "-0", "/*", "*/",
               "//"]


def expression_words():
    """The function registry's rows (ExpressionFunctions*.cpp), their aliases, and the operators the lowering knows,
    as calls and as $operators, with the expressions' punctuation and roots."""
    registry = "".join(path.read_text() for path in sorted((ROOT / "modules/shared/document/src/functions").glob("ExpressionFunctions*.cpp")))
    operators = set(re.findall(r'\.(?:name|alias) = "(\w+)"', registry))
    operators |= set(re.findall(r'"\$(\w+)"', (ROOT / "modules/shared/document/src/expression/ExpressionLower.cpp").read_text()))
    operators = sorted(operators)
    expression = [f"{name}(" for name in operators] + [f"${name}" for name in operators]
    return expression + ["{{", "}}", "state.", "event.", "window.", "computed.", "nodes.", "&&", "||", "??", "==", "!=",
                         "<=", ">=", "=>", "?", ":", "[", "]", "'", ".length"]


def step_words():
    """The steps and the keys they read, from where each group registers its own (StepRegistry::add)."""
    folders = (ROOT / "modules/shared/document/src", ROOT / "modules/ui/view/src")
    sources = [path.read_text(encoding="utf-8") for folder in folders for path in sorted(folder.rglob("*.cpp"))]
    groups = "".join(source for source in sources if "StepRegistry& registry" in source or "StepGroup" in source)
    keys = "".join(re.findall(r'\.keys = \{([^}]*)\}', groups))
    return sorted(set(re.findall(r'\.name = "(\w+)"', groups)) | set(re.findall(r'"(\w+)"', keys))
                  | {"do", "with", "run", "state.", "to", "value"})


def scenario_words():
    """The steps and keys of scenarios files (SCREEN_FORMAT.md, "Scenarios"), and the JSON template's ids."""
    scenarios = JSON_TOKENS + ["version", "screen", "scenarios", "name", "steps", "note", "nth", "toNth", "moves", "dx",
                               "dy", "event", "capture", "move", "click", "press", "release", "drag", "stroke", "to",
                               "scroll", "type", "key", "revision", "action", "resize", "wait", "choose", "expect",
                               "state", "node", "image", "is", "exists", "text", "property", "shown", "focused", "cmd+",
                               "mod+", "shift+", "enter", "escape", ".length", "[0]"]
    return scenarios + [f"#{node}" for node in template_ids()]


def document_words():
    """The words of documents and their history: JSON, expressions, edits, sessions, deltas, steps and layout."""
    tokens = JSON_TOKENS
    expression = expression_words()
    edits = ["set", "add", "remove", "move", "patch", "op", "path", "from", "value", "author", "message", "parent",
             "proposal", "replace", "copy", "test", "/state/", "/children/-", "#", "/actions/", "studio", "agent"]
    edits += [f"#{node}" for node in template_ids()]
    session = sorted({message["type"] for _, message in protocol_messages()}) + list(FIELD_VALUES) + ["type", "id"]
    delta = tokens + ["from", "to", "delta", "op", "add", "remove", "replace", "move", "copy", "test", "path", "value",
                      "/0", "/-", "~0", "~1", "1.0", "-0.0"]
    return {"json": tokens, "expression": expression, "revision": tokens + edits, "session": tokens + edits + session,
            "delta": delta, "merge": delta + ["base", "main", "proposal", "id", "children", "program"],
            "cli": tokens + ["\n\t", "\n\n", "{{", "}}", "#", "@"] + schema_words(),
            "actions": tokens + expression + step_words(),
            "layout": tokens + schema_words() + ["\"1fr\"", "\"auto\"", "\"minmax(", "\"25%\"", "\"space-between\"",
                                                 "\"stretch\"", "\"16/9\"", "\"none\"", "\"row\"", "\"grid\"",
                                                 "\"column\"", "1e38"],
            "scenarios": scenario_words(),
            "ask_reply": tokens + [f'"{word}"' for word in ["request", "text", "from", "done", "error", "type",
                                                            "reply", "ask-0-0"]],
            "history": tokens + [f'"{word}"' for word in ["version", "main", "proposals", "nextProposal", "grants",
                                                          "mode", "packs", "checksum", "parents", "author",
                                                          "committer", "time", "message", "patch", "tree", "delta",
                                                          "snapshot", "head", "base", "rule", "expires"]]}


def media_words():
    """The words of text, pictures and sound: shaping's special characters, and the files' magic and chunk names."""
    # Characters shaping treats apart: joiners, variation selectors, marks, spaces, line breaks, right-to-left letters
    text = ["\u200d", "\ufe0f", "\u0301", "\u0323", " ", "\n", "\t", "\u0627\u0644", "\u094d", "\U0001F1EE",
            "\U0001F3FD", "fi", "ffl", "->", "!=="]
    pngs = ["PNG", "IHDR", "IDAT", "IEND", "x\x01", "x^", "\x00\x00\x00\x0d"]  # ASCII: the dictionary is written UTF-8
    return {"text": text, "png": pngs,
            "lookups": [chr(0) + chr(value) for value in range(10)],  # big-endian 0..9
            "path": list("MmLlHhVvCcSsQqTtAaZz") + [" ", ",", "-", ".", "e-", "1e6", "0 0 1 1"],
            "audio": ["RIFF", "WAVE", "fmt ", "data", "LIST", "fact", "fLaC", "ID3", "Xing", "Info", "\x01\x00",
                      "\x03\x00", "\x10\x00", "\x00\x00"],  # ASCII: the dictionary is written UTF-8
            "data_uri": ["data:image/png;base64,", "data:image/jpeg;base64,", "iVBORw0KGgo", "/9j/", "=", "=="],
            "image": ["<svg", "viewBox=", "<path d=", "fill=", "stroke=", "transform=", "<g>", "</g>", "IHDR", "IDAT", "IEND", "PLTE", "tRNS", "gAMA", "PNG\r\n", "JFIF", "Exif"],
            "text_model": ["\x00", "\x01", "\x02", "\x03", "\x04", "\x05", "\x18", "\n", "\u00e9", "\u20ac", "\U0001F600"]}


def network_words():
    """The words of what arrives over the network: HTTP, server-sent events, frames, handshakes, URLs and sign-in."""
    return {"http_response": ["HTTP/1.1 ", "HTTP/2 ", "\r\n", "\r\n\r\n", ": ", "Content-Length", "Retry-After",
                              "Location", "Upgrade", "websocket", "Connection", "Sec-WebSocket-Accept"],
            "mcp": ['"jsonrpc":"2.0"', '"method":', '"params":', '"id":', "tools/call", "resources/read", "initialize"],
            "sse": ["data:", "data: ", "event:", "id:", "retry:", ":", "\n", "\r\n", "\r", "\n\n"],
            "frames": ["Content-Length: ", "content-length:", "\r\n", "\r\n\r\n", "\n", '"jsonrpc":"2.0"'],
            "peer_handshake": ["GET ", " HTTP/1.1", "\r\n", "\r\n\r\n", ": ", "Upgrade", "websocket", "Connection",
                               "Sec-WebSocket-Key", "Sec-WebSocket-Version", "13", "Origin", "Authorization",
                               "Bearer ", '"type"', '"auth"', '"token"'],
            "html_view": ['{"kind":"', '","id":', ',"x":', ',"y":', ',"text":"', ',"key":"', ',"mods":', ',"number":',
                          ',"start":', ',"end":', "press", "release", "move", "activate", "text", "check", "slide",
                          "scroll", "wheel", "focus", "key", "character", "menu", "resize", "\n"],
            "server": ["verb", "run", "read", "watch", "undo", "name", "list", "change", "all", "node", "with", "pull", "key",
                       "thing", "least", "parts", "part", "cost", "hidden", "program", "affrescoui-server", ".lisp"],
            "server_work": ["specversion", "1.0", "source", "type", "subject", "datacontenttype", "application/json",
                            "dataschema", "traceparent", "data", "data_base64", "../", "%2e%2e", "//", "?", "#", "@", "\r\n",
                            "lisp", "id"],
            "web_request": ["gzip", "br", "?1", "same-origin", "q=0.5", "fr-CA", "session", "display", "kind", "press", "text",
                            "width", "scale"],
            "device_link": ["GET ", "HEAD ", " HTTP/1.1", "\r\n", "\r\n\r\n", ": ", "Host", "Origin", "Upgrade",
                            "User-Agent", "/device.html", "/link", "http://", "192.168.", "#", "Android", "Mobile"],
            "http_request": ["GET ", "POST ", " HTTP/1.1", "\r\n", "\r\n\r\n", ": ", "Host", "Content-Length",
                             "Transfer-Encoding", "chunked", "Expect", "100-continue", "Connection", "0\r\n\r\n", "%2F"],
            "server": ["(defquery ", "(defcommand ", "(defrule ", ":who ", ":may ", ":when ", ":always ", ":fields ", ":from ",
                       ":pull ", '"with"', '"name"', '"pull"', "guest"],
            "space": ["(ns town.spaces.team.", "(defmodel ", "(defquery ", "(defcommand ", "(defworker ", "(defjob ", ":from ",
                      ":fields {", ":arguments {", ":undo {}", ":may ", ":as ", ":where ", "(insert ", "(update-record ", "(read ",
                      "(run ", "(reference :to ", "(string :required true", "(:me viewer)", "defmacro", "require", ".."],
            "grant": ['"to"', '"may"', '"when"', '"until"', '"runs"', '"roles"', '"parent"', '"names"', "(grant ", ":to ", ":may [",
                      ":when (", "it.total", "viewer.table", "(and ", "(or ", "(not "],
            "contract": [":models ", ":queries ", ":commands ", ":topics ", ":rules ", ":fields ", ":arguments ", ":about ",
                         ":returns ", ":pull ", ":refuses ", ":outside ", ":undo ", "(reference :to ", "(string "],
            "remote_message": ['"type"', '"welcome"', '"result"', '"change"', '"event"', '"done"', '"refused"', '"moving"',
                               '"id"', '"version"', '"value"', '"patch"', '"op"', '"path"', '"/lines/0"', '"viewer"',
                               '"wants"', '"undo"', '"models"', '"queries"', '"commands"', '"arguments"', '"returns"'],
            "api_request": ["pull=", "text=", "count=", "lines=", "&", "=", "(", ")", ",", "%5B", "%7D", "\n", "true",
                            '{"', '":', '"count"', '"lines"', "-c1"],
            "change_message": ['"type"', '"propose"', '"decide"', '"review"', '"revision"', '"set"', '"remove"', '"onto"',
                               '"revert"', '"saw"', '"signature"', '"decision"', '"accept"', '"proposal"', '"p_1"',
                               "/server/program/", "/clients/guest/", "rooms.lisp/", "(defrule ", "(defquery ", "null"],
            "websocket": ["\x81", "\x01", "\x80", "\x88", "\x89", "\x8a", "\x7e", "\x7f", "\x03\xe8"],
            "url": ["https://", "http://", "wss://", "ws://", "\n", "localhost", "127.0.0.1", "[::1]", ":443", ":0",
                    "*.", "/", "?", "#", "%2e", "%2F", "@", ".."],
            "oauth": JSON_TOKENS + ['"access_token"', '"token_type"', '"Bearer"', '"expires_in"', '"refresh_token"',
                                    '"id_token"', '"scope"', '"error"', '"device_code"', '"user_code"', '"interval"',
                                    '"verification_uri"', '"iss"', '"aud"', '"nonce"', '"exp"', '"sub"', ".", "=",
                                    "&", "-", "_"],
            "token_file": ["#", "\n", "\r\n", " ", "\t", "0123456789abcdef"]}


def tool_words():
    """The words of the tools' inputs: search patterns and globs, terminals, git, and key chords."""
    return {"find_pattern": ["\x00", "\x01", "\x03", "\x05", "(", ")", "(?", "*", "+?", "{2,}", "\\b", "\\w", "\\d",
                             "[^", "]", "|", "$1", "${", "}", "$$", "\\p{L}", "(?i)", "(?s)", "\u00e9"],
            "search_glob": ["\x00", "\n", ",", "*", "**", "**/", "/", "?", "[", "]", "[!", "[^", "-", "\\", "!", "#",
                            ".gitignore", "src/", "build"],
            "terminal": ["\x1b[", "\x1b]", "\x07", "\x1b\\", "m", "H", "J", "K", "r", "?1049h", "?25l", "6n", ";", "38;2;",
                         "\r\n", "\u4e2d", "\x1bP", "\x9b"],
            "git_policy": ["\x00", "--", "-c", "status", "add", "restore", "switch", "log", "show", "commit", "HEAD:",
                           "[", "]", "\"", "\\", "\n", "=", "#", ";", ".", "core", "filter", "remote", "branch",
                           "include", "clean", "url", "bare"],
            "git_output": ["\x00", "\n", "# branch.oid ", "# branch.head ", "# branch.upstream ", "# branch.ab ",
                           "1 ", "2 ", "u ", "? ", "! ", ".M", "M.", "R.", "D.", "A.", "UU", "N...", "100644 ",
                           "R100 ", "*"],
            "key_press": ["+", " ", "mod", "cmd", "command", "super", "meta", "ctrl", "control", "alt", "option",
                          "shift", "enter", "return", "escape", "esc", "tab", "backspace", "delete", "space", "up",
                          "down", "left", "right", "home", "end", "pageup", "pagedown", "minus", "equal", "comma",
                          "period", "slash", "f1", "f25"],
            "strings_message": ["\x00", "{", "}", ",", "#", "'", "plural", "select", "selectordinal", "offset:", "=0",
                                "zero", "one", "two", "few", "many", "other", "\"default\"", "\"locale\"", "\"en\"",
                                "yyyy", "MMMM", "LLL", "EEEE", "d", "h", "H", "k", "K", "mm", "ss", "a", "z", "full",
                                "long", "medium", "short", "EUR", "JPY", "year", "month", "week", "day", "hour",
                                "minute", "second"]}


def dictionaries():
    """libFuzzer dictionaries: the words each target's input is made of."""
    return {**document_words(), **media_words(), **network_words(), **tool_words()}


def dictionary_entry(word):
    """A word as a line of a libFuzzer dictionary, which knows only the escapes \\\\, \\" and \\xHH (not JSON's)."""
    escaped = "".join(f"\\{chr(byte)}" if chr(byte) in '\\"' else chr(byte) if 0x20 <= byte < 0x7F else f"\\x{byte:02X}"
                      for byte in word.encode("utf-8"))
    return f'"{escaped}"'


def write(out, target, seeds, words):
    """Writes one target's seeds as files, and its dictionary."""
    directory = out / target
    shutil.rmtree(directory, ignore_errors=True)
    directory.mkdir(parents=True)
    for index, seed in enumerate(seeds):
        path = directory / f"seed-{index:04}"
        if isinstance(seed, bytes):
            path.write_bytes(seed)
        else:
            path.write_text(seed, encoding="utf-8")
    # Inputs that found a bug, kept as they were (regressions/<target>/), so the fuzzer starts from them too
    regressions = sorted((ROOT / "tests" / "fuzz" / "regressions" / target).glob("*"))
    for found in regressions:
        shutil.copyfile(found, directory / f"regression-{found.name}")
    seeds = [*seeds, *regressions]
    entries = [dictionary_entry(word) for word in dict.fromkeys(words)]
    if entries:  # fuzz.sh passes a dictionary only when there is one
        (out / f"{target}.dict").write_text("\n".join(entries) + "\n", encoding="utf-8")
    print(f"{target}: {len(seeds)} seeds, {len(entries)} dictionary words")


LISP_WORDS = ["(", ")", "[", "]", "{", "}", "#_", ":", '"', ";", "'", "`", "~", "~@", "nil", "true", "def ", "defn ",
              "defmacro ", "defscreen ", "defcommand ", "defkey ", "defcustom ", "fn ", "let ", "loop ", "recur ",
              "try ", "catch ", "throw ", "if ", "do ", "map ", "reduce ", "apply ", "gensym", "& ", "str/", "string/",
              "clojure.string/", "split ", "replace ", "index-of ", "format ", "%d", "%s", "%.2f", "%05x", "ex-info ",
              "ex-data ", "parse-long ", "parse-double ", "#\"", "#(", "%", "%1", "%&", "#?(", "#?@(", ":affresco ",
              ":default ", "^", "^:", "\\a", "\\newline", "1N", "1/2", "0x1F", "##Inf", "([", "finally ",
              "catch Exception ", "(ns ", "(:require ", ":as ", ":refer ", "clojure.string"]
FEATURE_WORDS = ["affrescoui-feature", "affrescoui-catalog", "requires", "provides", "points", "exports", "signature",
                 "publisher", "releases", "release", "digest", "url", "size", "ed25519:", "sha512:", "1.0.0", "^1.0.0"]
EDITOR_WORDS = ["d", "e", "l", "i", "0:", "2:op", "4:code", "7:session", "2:id", "5:clone", "8:describe", "4:eval"]
GRAPHQL_WORDS = ["query ", "mutation ", "subscription ", "fragment ", " on ", "...", "@include(if: ", "@skip(if: ", "$", "!",
                 "{", "}", "[", "]", "true", "false", "null", "\"\"\"", "\\u{", "\n---\n", "__schema", "__type", "__typename",
                 "Thing", "ID", "Int", "String", "DateTime", "CHAIR", "LEG", "list", "all", "change", "node", "undo", "parts",
                 "part", "input", "thing", "count", "counts", "name", "least"]


def document_targets(words):
    """The targets of documents, their notations and their history: (target, seeds, dictionary words) each."""
    return [
        ("json", json_seeds() + settings_file_seeds(), words["json"]),
        ("lisp", lisp_seeds(), LISP_WORDS),
        ("notation", notation_seeds(), ["(", ")", "[", "]", "{", "}", "#", ":", '"', ";", "\n", "nil", "true", "false",
                                        "node", "\\u", "\\n", "-", "1e", "#\"", ':"', "\xEF\xBB\xBF"]),
        ("expression", expression_seeds() + ["hexColor('#AbC')", "hexColor(state.colors['editor.background'])",
                                             "slug('Solarized Dark', 40) || 'imported'",
                                             "map(state.keys, find(map(it.keys, hexColor(colors[it])), it != null) ?? it['dark'])"],
         words["expression"]),
        ("diff_functions", diff_seeds(), ["{", "}", "[", "]", '"op"', '"path"', '"value"', '"from"', "add", "remove",
                                          "replace", "move", "copy", "test", "/", "~0", "~1", "\n"]),
        ("revision", revisions(), words["revision"]),
        ("session", session_seeds(), words["session"]),
        ("commands", commands_seeds(), words["session"] + ["getCommands", "runCommand", "undoRun", "withdrawRun",
                                                           "allowRun", "denyRun", "revokeRun", "evidence", "picture",
                                                           "none", "always", "for", "rule", "filter", "!", "~", "?",
                                                           ">"]),
        ("delta", delta_seeds(), words["delta"]),
        ("merge", merge_seeds(), words["merge"]),
        ("undo", undo_seeds(), words["revision"] + ["revisions", "target", "drop", "keep", "then", "all", "HEAD"]),
        ("sculpt", sculpt_seeds(), ["gestures", "kind", "move", "remove", "tuck", "untuck", "place", "resize",
                                    "address", "addresses", "to", "into", "box", "width", "height", "program", "#",
                                    "/root/children/"]),
        ("policy", policy_seeds(), words["revision"] + ["budgets", "data", "read", "write", "never", "over", "role:"]),
    ]


def screen_targets(words):
    """The targets of what screens show and run: text, the tool's input, actions, layout, pictures and terminals."""
    return [
        ("text", text_seeds(), words["text"]),
        ("richtext", richtext_seeds(), words["text"] + ["\x1f", "\x01", "\x02", "\x04", "\x08"]),
        ("cli", cli_seeds(), words["cli"]),
        ("actions", action_seeds(), words["actions"]),
        ("layout", layout_seeds(), words["layout"]),
        ("morph", morph_seeds(), words["layout"] + ["steps", "revision", "action", "event", "morph", "wait",
                                                    "capture", "hold", "progress", "release", "\"all\"",
                                                    "\"changes\"", "\"off\"", "\"inherit\""]),
        ("lenses", lenses_seeds(), words["layout"] + ["steps", "screen", "revision", "action", "event", "shape",
                                                      "smuggle", "lens", "clear", "drag", "click", "wait",
                                                      "\"lens.table\"", "\"lens.board\"", "\"lens.calendar\"",
                                                      "\"lens.gallery\"", "\"date\"", "\"title\"", "\"status\"",
                                                      "lensItems", "lensSet", "lensOf", "lensItem"]),
        ("device_sync", device_sync_seeds(), JSON_TOKENS + sorted({key for message in DEVICE_MESSAGES for key in message}) +
         [message["type"] for message in DEVICE_MESSAGES] + ["/count", "/items/0", "/settings", "/private", "notes"]),
        ("portals", portals_seeds(), words["layout"] + ["steps", "screen", "open", "close", "action", "event",
                                                        "revision", "move", "wrap", "delete", "undo", "restore",
                                                        "wait", "sculpt", "to", "into", "box", "then", "\"#task\"", "\"#ticket\"", "\"#counter\""]),
        ("forms", forms_seeds(), words["layout"] + ["steps", "screen", "revision", "action", "event", "width",
                                                    "height", "form", "drop", "pin", "wait", "when", "node",
                                                    "\"auto\"", "\"full\"", "\"tile\"", "\"mini\"",
                                                    "\"compact\"", "window.width", "window.height", "{{form}}"]),
        ("style", style_seeds(), words["layout"] + ["steps", "screen", "pixels", "backdrop", "elevation",
                                                    "color", "token", "look", "spring", "carry", "carryTo", "drop",
                                                    "cancel", "drag", "press", "move", "release", "scroll", "wait",
                                                    "\"nan\"", "\"inf\"", "\"-inf\"", "blur", "saturation",
                                                    "momentum", "\"smooth\"", "\"gentle\"", "\"snappy\"",
                                                    "\"bouncy\""]),
        ("updates", checked_in_seeds("updates"), words["layout"] + ["steps", "screen", "set", "push", "remove",
                                                                    "toggle", "increment", "repeat", "key", "when"]),
        *[(target, seeds, words[target]) for target, seeds in [
            ("lookups", lookups_seeds()), ("image", image_seeds()), ("data_uri", data_uri_seeds()),
            ("path", path_seeds()), ("text_model", text_model_seeds()), ("terminal", terminal_seeds()),
            ("find_pattern", find_pattern_seeds()), ("search_glob", search_glob_seeds()),
            ("scenarios", scenario_seeds()), ("png", png_seeds()), ("audio", audio_seeds()),
            ("http_response", http_response_seeds()), ("sse", sse_seeds()), ("mcp", mcp_seeds()),
            ("websocket", websocket_seeds()),
            ("http_request", http_request_seeds()),
            ("frames", frames_seeds()), ("peer_handshake", peer_handshake_seeds()),
            ("device_link", device_link_seeds()),
            ("web_request", web_request_seeds()), ("html_view", html_view_seeds()),
            ("server", server_seeds()), ("grant", grant_seeds()), ("space", space_seeds()),
            ("contract", contract_seeds()),
            ("api_request", api_request_seeds()), ("change_message", change_message_seeds()),
            ("remote_message", remote_message_seeds()),
            ("server_work", server_work_seeds())]],
        ("graphql", graphql_seeds(), GRAPHQL_WORDS),
        ("bencode", bencode_seeds(), EDITOR_WORDS),
        ("nrepl", nrepl_seeds(), EDITOR_WORDS + ["9:load-file", "11:completions", "4:info", "5:close", "9:interrupt"]),
    ]


def package_targets(words):
    """The targets of apps and features as files: manifests, packages, migrations, catalogues and signatures."""
    migrations = [path.read_text(encoding="utf-8") for path in sorted((ROOT / "tests" / "migrate").glob("*/*.json"))]
    return [
        ("feature_manifest", feature_seeds(), words["json"] + FEATURE_WORDS),
        ("app_manifest", app_seeds(), words["json"] + ["affrescoui-app", "capabilities", "network", "folders",
                                                       "programs", "audio", "access", "write", "why", "seed", "models",
                                                       "https://*.", "ws://127.0.0.1:", "../"]),
        ("package", package_seeds(), words["json"] + ["affrescoui-package", "changes", "app", "base", "delta", "tree",
                                                      "sha256:", "notation", "files", "text", "data", "document",
                                                      "state", "assets", "add", "remove", "replace", "signature",
                                                      "proof"]),
        ("migrate", migrations, words["json"] + ["from", "justify", "align", "len(", "length(", "requires"]),
        ("catalog_index", feature_seeds(), words["json"] + FEATURE_WORDS),
        ("signature", feature_seeds() + ["ed25519-secret:", "-_8AEA"], words["json"] + FEATURE_WORDS),
        ("composition", composition_seeds(), words["json"] + FEATURE_WORDS + ["needs", "bindings", "adapter", "dock",
                                                                              "affrescoui-adapter", "affrescoui-proof",
                                                                              "list", "action", "image", "{{", "}}"]),
    ]


def outside_targets(words):
    """The targets of the rest that comes from outside: sign-in, git, history files, other formats, tools' protocols,
    3D scenes and edited images."""
    operations = image_operations()
    return [
        *[(target, seeds, words[target]) for target, seeds in [
            ("url", url_seeds()), ("oauth", oauth_seeds()), ("token_file", token_file_seeds()),
            ("git_policy", git_policy_seeds()), ("git_output", git_output_seeds()), ("history", history_seeds()),
            ("key_press", key_press_seeds()), ("strings_message", strings_message_seeds())]],
        ("adapters", adapters_seeds(), words["json"] + ["surfaceUpdate", "beginRendering", "dataModelUpdate",
                                                        "literalString", "explicitList", "AdaptiveCard", "TextBlock",
                                                        "Input.Text", "Action.Submit", "${"]),
        ("dap", dap_seeds(), words["json"] + ["response", "event", "request", "request_seq", "success", "command",
                                              "body", "source", "path", "/work/", "../", "stackFrames", "variables",
                                              "runInTerminal"]),
        ("lsp", lsp_seeds(), words["json"] + ["uri", "range", "start", "end", "line", "character", "file:///folder/",
                                              "file:///elsewhere/", "changes", "documentChanges", "newText", "items",
                                              "label", "data", "legend", "children"]),
        ("gltf", gltf_seeds(), words["json"] + ["asset", "scenes", "nodes", "meshes", "primitives", "attributes",
                                                "POSITION", "NORMAL", "TEXCOORD_0", "accessors", "bufferViews",
                                                "buffers", "byteOffset", "byteLength", "componentType", "count",
                                                "VEC3", "SCALAR", "animations", "channels", "samplers", "data:",
                                                ";base64,", "glTF"]),
        ("scene", scene_seeds(), words["json"] + ["gltf", "scene", "animations", "time", "nodes", "materials", "mesh",
                                                  "parent", "translation", "rotation", "rotationDegrees", "scale",
                                                  "light", "asset", "tracks", "times", "values", "cube", "sphere",
                                                  "cylinder", "cone", "torus", "plane", "directional", "point", "spot",
                                                  "m"]),
        ("ask_reply", ask_reply_seeds(), words["ask_reply"]),
        ("images", images_seeds(), words["json"] + ["images", "steps", "image", "of", "with", "limits"]
         + list(operations) + sorted({key for keys in operations.values() for key in keys})),
        # qr_code: the first byte picks the level (& 3) and the mask (>> 2 & 15, 8 and above meaning automatic)
        ("qr_code", ["\x00Affresca", "\x20https://id.example/enroll?secret=EXAMPLE", "\x03", "\x1f" + "q" * 300],
         ["otpauth://", "id.example", "secret=", "\x00", "\xff"]),
        ("syntax", syntax_seeds(), ["(", ")", "{", "}", "[", "]", "\"", "'", "`", "/*", "*/", "//", "#", "\n"]),
    ]


def fuzz_targets():
    """Every fuzz target tests/fuzz/CMakeLists.txt declares (affrescoui_fuzzer(<name> ...)), by name."""
    text = (ROOT / "tests" / "fuzz" / "CMakeLists.txt").read_text(encoding="utf-8")
    return sorted(set(re.findall(r"^\s*affrescoui_fuzzer\((\w+)", text, re.M)))


def main():
    """Writes every target's seeds and dictionary, then the regressions alone of the targets not written."""
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--out", type=Path, default=ROOT / "build" / "fuzz-corpus", help="where to write them")
    out = parser.parse_args().out
    global CLI  # the build's command line tool, next to the corpus (fuzz.sh writes it in BUILD/fuzz-corpus)
    CLI = next((path for path in (out.parent / "affrescoui", ROOT / "build" / "affrescoui") if path.exists()), None)
    words = dictionaries()
    written = set()
    for group in (document_targets, screen_targets, package_targets, outside_targets):
        for target, seeds, target_words in group(words):
            write(out, target, seeds, target_words)
            written.add(target)
    # The targets without a function here start from their files in seeds/, if any, and the inputs that found their bugs
    targets = fuzz_targets()
    for target in targets:
        if target not in written:
            write(out, target, checked_in_seeds(target), [])
    for folder in sorted((ROOT / "tests" / "fuzz" / "regressions").iterdir()):
        if folder.is_dir() and folder.name not in targets:
            print(f"corpus.py: regressions/{folder.name} has no fuzz target", file=sys.stderr)


if __name__ == "__main__":
    main()
