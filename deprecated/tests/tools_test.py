#!/usr/bin/env python3
"""Runs the tools for files written in JSON (`affrescoui_convert`'s commands) on every screen the examples had in JSON
(ctest "deprecated_tools"):

- fmt:     a screen formatted once passes fmt --check, and reads back as the same JSON, keys in the same order;
- ids:     a screen whose nodes were given ids has one on every node (ids --check);
- value:   a screen in the Lisp notation reads back as the same JSON, keys in the same order; a program isn't a value;
- strings: literal text moves to a language file, and languages leave a screen for a file each;
- lisp-binding: a `{{...}}` text is the Lisp form a program writes for it;
- migrate: no JSON file of the repository is still in version 1 of the format.

    python3 deprecated/tests/tools_test.py [--convert build/affrescoui_convert]

Nothing is drawn. Only the Python standard library is needed.
"""

import argparse
import glob
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
EXAMPLES = os.path.join(ROOT, "deprecated", "examples")
FONT = os.path.join(HERE, "..", "..", "examples", "shared", "fonts", "JetBrainsMono-Regular.ttf")  # a screen's text
CALL_TIMEOUT = 60  # seconds one call may take, in a debug build


def read(path):
    """A JSON file with its keys' order: objects as lists of pairs."""
    with open(path, encoding="utf-8") as file:
        return json.load(file, object_pairs_hook=list)


class Checker:
    """Runs the converter and keeps the failures."""

    def __init__(self, tool, scratch):
        """A checker of the converter `tool`, writing its files in `scratch`."""
        self.tool = tool
        self.scratch = scratch
        self.failures = []
        self.passed = 0

    def expect(self, condition, failure):
        """Counts a check that passed, or keeps `failure` if `condition` doesn't hold."""
        if condition:
            self.passed += 1
        else:
            self.failures.append(failure)

    def run(self, *args, expect=0):
        """Runs the converter; a different exit code is a failure. Returns its output."""
        result = subprocess.run([self.tool, *args], capture_output=True, text=True, encoding="utf-8",
                                timeout=CALL_TIMEOUT, check=False)
        self.expect(result.returncode == expect, f"affrescoui_convert {' '.join(args)}: exit {result.returncode}, "
                                                 f"expected {expect}\n{result.stdout}{result.stderr}")
        return result.stdout + result.stderr

    def screen(self, path):
        """Lays out a copy of a screen, names its nodes, and writes it in Lisp and back."""
        name = os.path.relpath(path, EXAMPLES)
        copy, lisp, back = (os.path.join(self.scratch, file) for file in ("a.screen.json", "a.screen.lisp", "b.json"))
        shutil.copyfile(path, copy)
        self.run("fmt", copy)
        self.run("fmt", "--check", copy)
        self.expect(read(path) == read(copy), f"fmt {name}: the formatted file reads as different JSON")
        self.run("ids", copy)
        self.run("ids", "--check", copy)
        self.run("value", path, "--to", "lisp", "-o", lisp)
        self.run("value", lisp, "--to", "json", "-o", back)
        self.expect(read(path) == read(back), f"value {name}: the Lisp file reads back as different JSON")

    def values(self):
        """A program isn't a value, a file that isn't JSON or a notation there isn't is refused, and bindings are
        written as forms: an item's member as the keyword that looks it up, a constant key as it is."""
        program = os.path.join(self.scratch, "rooms.lisp")
        Path(program).write_text("(defn card [id] `(label :id ~id))\n(defscreen main (card \"a\"))\n", encoding="utf-8")
        self.expect('"card"' in self.run("value", program, expect=1), "value: a program names what needs running")
        broken = os.path.join(self.scratch, "broken.json")
        Path(broken).write_text('{ "version": 2, ', encoding="utf-8")
        self.run("fmt", broken, expect=1)
        self.run("value", broken, "--to", "yaml", expect=2)
        written = self.run("lisp-binding", "{{sort(state.xs, it.d, 'desc')}}", "{{map(state.xs, it.name)}}",
                           "{{sort(state.xs, 'd')}}").splitlines()
        self.expect(written == ["~(sort-by :d > state.xs)", "~(map :name state.xs)", '~(sort-by (fn [it] "d") state.xs)'],
                    f"lisp-binding: {written}")

    def strings_split(self):
        """Languages leave every file of a screen for one file each; a file left with nothing else goes, what it set
        reaches the screen, and two files that disagree stop it before it writes anything."""
        folder = os.path.join(self.scratch, "split")
        os.makedirs(folder)
        def write(name, value):
            """Writes `value` as JSON to the file `name` in the folder."""
            with open(os.path.join(folder, name), "w", encoding="utf-8") as file:
                json.dump(value, file, indent="\t")
        write("index.screen.json", {"format": "affrescoui-screen", "version": 2, "include": ["texts.json", "part.json"],
                                    "root": {"id": "a", "type": "label", "text": "{{t('a')}}"}})
        write("texts.json", {"note": "text", "strings": {"default": "es", "en": {"a": "A"}, "es": {"a": "B"}}})
        write("part.json", {"components": {"c": {"node": {"id": "c"}}}, "strings": {"en": {"b": "C"}, "es": {"b": "D"}}})
        path = os.path.join(folder, "index.screen.json")
        self.run("strings", "split", path)
        self.expect(os.path.exists(os.path.join(folder, "texts.json")), "strings split: wrote without --write")
        write("wrong.json", {"strings": {"en": {"a": "other"}}})
        with open(path, encoding="utf-8") as file:
            screen = json.load(file)
        before = dict(screen)
        screen["include"] = ["texts.json", "part.json", "wrong.json"]
        write("index.screen.json", screen)
        self.run("strings", "split", path, "--write", expect=1)
        self.expect(not os.path.exists(os.path.join(folder, "locales")), "strings split: wrote despite a conflict")
        write("index.screen.json", before)
        self.run("strings", "split", path, "--write")
        with open(path, encoding="utf-8") as file:
            screen = json.load(file)
        self.expect(screen["include"] == ["locales/en.json", "locales/es.json", "part.json"],
                    f"strings split: include is {screen['include']}")
        self.expect(screen["strings"] == {"default": "es"}, f"strings split: the screen's strings are {screen.get('strings')}")
        self.expect(not os.path.exists(os.path.join(folder, "texts.json")), "strings split: an emptied file stayed")
        with open(os.path.join(folder, "part.json"), encoding="utf-8") as file:
            self.expect(json.load(file) == {"components": {"c": {"node": {"id": "c"}}}}, "strings split: a part's other content")
        with open(os.path.join(folder, "locales", "es.json"), encoding="utf-8") as file:
            self.expect(json.load(file)["strings"]["es"] == {"a": "B", "b": "D"}, "strings split: a language's file")

    def strings_extract(self):
        """Literal text moves to a language file: a text with quotes and braces survives as a message, the file's layout
        stays, and a Lisp file is left alone."""
        folder = os.path.join(self.scratch, "strings")
        os.makedirs(folder)
        shutil.copy(FONT, folder)
        path = os.path.join(folder, "index.screen.json")
        with open(path, "w", encoding="utf-8") as file:
            file.write('''{
  "format": "affrescoui-screen", "version": 2,
  "state": { "name": "" },
  "fonts": { "default": { "file": "JetBrainsMono-Regular.ttf", "size": 14 } },
  "strings": { "default": "en", "required": true, "keep": ["Brand"] },
  "components": { "note": { "params": { "words": "", "tag": "" },
    "node": { "id": "noteLabel", "type": "label", "text": "{{words}}", "tooltip": "{{t(tag)}}" } } },
  "actions": { "go": { "title": "Don't {go}", "category": "Brand", "do": [] } },
  "root": { "id": "root", "children": [
    { "id": "saved", "type": "label", "text": "Saved {{state.name}}" },
    { "id": "plus", "type": "label", "text": "+" },
    { "id": "code", "type": "editor", "text": "not text a person translates" },
    { "id": "hello", "type": "label", "text": "Hello", "hover": { "text": "Hi" } },
    { "id": "use", "use": "note", "with": { "words": "Note", "tag": "key" } }
  ] } }
''')
        self.run("strings", "extract", path)  # lists, and writes nothing
        self.expect(not os.path.exists(os.path.join(folder, "locales")), "strings extract: wrote without --write")
        self.run("strings", "extract", path, "--write")
        with open(os.path.join(folder, "locales", "en.json"), encoding="utf-8") as file:
            messages = json.load(file)["strings"]["en"]
        self.expect(messages == {"action.go.title": "Don't '{'go'}'", "hello.text": "Hello", "hello.hover.text": "Hi",
                                 "use.words": "Note"}, f"strings extract: wrote {messages}")
        with open(path, encoding="utf-8") as file:
            written = file.read()
        self.expect('  "format": "affrescoui-screen", "version": 2,\n  "include": ["locales/en.json"],\n  "state"' in written
                    and '{ "id": "plus", "type": "label", "text": "+" },\n' in written,
                    "strings extract: the file's layout changed")
        lisp = os.path.join(folder, "index.screen.lisp")
        self.run("value", path, "-o", lisp)
        self.run("strings", "extract", lisp, expect=1)

    def migrated(self):
        """No JSON file of the repository is still in version 1 of the format, but for those that test the migration."""
        listed = subprocess.run(["git", "ls-files", "-z", "*.json", ":!:tests/migrate/v1/**"], cwd=ROOT,
                                capture_output=True, check=False)
        files = [os.path.join(ROOT, name) for name in listed.stdout.decode().split("\0") if name]
        if files:  # a checkout without git has nothing to list
            self.run("migrate", "--check", *files)


def main():
    """Runs every check and prints the failures; exits with 1 if there is one."""
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--convert", default=os.path.join(HERE, "..", "..", "build", "affrescoui_convert"))
    options = parser.parse_args()
    screens = sorted(glob.glob(os.path.join(EXAMPLES, "*", "json", "*.screen.json")))
    with tempfile.TemporaryDirectory(prefix="affrescoui-json-") as scratch:
        checker = Checker(os.path.abspath(options.convert), scratch)
        checker.expect(screens, "no screen in JSON to check")
        for path in screens:
            checker.screen(path)
        checker.values()
        checker.strings_split()
        checker.strings_extract()
        checker.migrated()
    for failure in checker.failures:
        print(f"FAILED  {failure}")
    print(f"{len(screens)} screens, {checker.passed} checks passed, {len(checker.failures)} failed")
    sys.exit(1 if checker.failures else 0)


if __name__ == "__main__":
    main()
