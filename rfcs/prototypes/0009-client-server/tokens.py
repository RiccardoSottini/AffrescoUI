#!/usr/bin/env python3
"""Counts the tokens of the RFC 0009 prototype: its files as they are written, the groups the RFC cites, every entry of
edits.json and every message of the recorded exchanges (minified, as an agent or a client sends them).

    pip install -r tests/perf/requirements.txt
    python3 rfcs/prototypes/0009-client-server/tokens.py

The counter is tiktoken's o200k_base, the stand-in tests/perf/tokens.py uses: Claude's tokenizer isn't public, so
compare ratios, not totals. Keys that explain the prototype ("note", "refused", "evidence", "asks", "from") are left
out of the edits and the messages: an agent or a client wouldn't send them.
"""

import glob
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
APP = os.path.join(HERE, "osteria")
EXPLAINS = ("note", "refused", "evidence", "asks", "from")


def text_of(path):
    """A file's text."""
    with open(path, encoding="utf-8") as file:
        return file.read()


def minified(value):
    """A JSON value as one compact line, the way tools send it."""
    return json.dumps(value, separators=(",", ":"), ensure_ascii=False)


def sent(value):
    """A copy of an edit or a message without the keys that only explain the prototype."""
    return {key: item for key, item in value.items() if key not in EXPLAINS}


def group(encoding, pattern, leave_out=""):
    """The tokens of every file that matches a pattern under the app, without those whose name holds leave_out."""
    paths = sorted(glob.glob(os.path.join(APP, pattern), recursive=True))
    return sum(len(encoding.encode(text_of(path))) for path in paths if not leave_out or leave_out not in path)


def main():
    """Prints the files, the groups, the edits and the messages, each with its tokens."""
    try:
        import tiktoken
    except ImportError:
        sys.exit("tiktoken is missing: pip install -r tests/perf/requirements.txt")
    encoding = tiktoken.get_encoding("o200k_base")

    print("| File | Tokens |\n|---|---|")
    for path in sorted(glob.glob(os.path.join(APP, "**", "*"), recursive=True)):
        if os.path.isfile(path):
            print(f"| `{os.path.relpath(path, APP)}` | {len(encoding.encode(text_of(path)))} |")

    openapi = json.loads(text_of(os.path.join(APP, "contract", "guest.openapi.json")))
    print("\n| Group | Tokens |\n|---|---|")
    print(f"| The server program (`server/`, without its cases) | {group(encoding, 'server/**/*.lisp', 'cases')} |")
    print(f"| One area of it (`server/orders/`, without its cases) | {group(encoding, 'server/orders/*.lisp', 'cases')} |")
    print(f"| The guest's contract | {group(encoding, 'contract/guest.contract.lisp')} |")
    print(f"| The same as a GraphQL schema | {group(encoding, 'contract/guest.schema.graphql')} |")
    print(f"| The same as OpenAPI, minified | {len(encoding.encode(minified(openapi)))} |")
    print(f"| The guest client | {group(encoding, 'clients/guest/*.lisp')} |")
    print(f"| The kitchen client | {group(encoding, 'clients/kitchen/*.lisp')} |")
    print(f"| The infrastructure | {group(encoding, 'infrastructure/*.lisp')} |")
    print(f"| One order's trace, as sentences | {group(encoding, 'wire/trace.txt')} |")

    print("\n| Edit | Tokens |\n|---|---|")
    for name, edit in json.loads(text_of(os.path.join(APP, "edits.json"))).items():
        if name != "note":
            print(f"| {name} | {len(encoding.encode(minified(sent(edit))))} |")

    for name in ("order.jsonl", "change.jsonl"):
        print(f"\n| `wire/{name}` | Tokens |\n|---|---|")
        for number, line in enumerate(text_of(os.path.join(APP, "wire", name)).splitlines(), start=1):
            message = json.loads(line)
            if "type" in message:
                print(f"| {number}: {message['type']} | {len(encoding.encode(minified(sent(message))))} |")


if __name__ == "__main__":
    main()
