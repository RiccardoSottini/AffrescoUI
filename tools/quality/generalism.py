"""The generalism gate: the engine holds mechanisms, and an app is a folder of JSON (tools/quality/README.md).

Its rules, each a finding per place:
- sources-in-examples: no C++ under examples/ (an app is JSON the stock host runs);
- host-sources: the stock host (affrescoui_launcher) compiles nothing from examples/;
- host-registers-types: apps/ui/launcher registers no node type;
- app-name: no app's name (an examples/*/app.lisp's id or name) in modules/ or apps/ui/launcher, Markdown aside;
- theme-outside-themes: no component definition or colour value in modules/ outside modules/ui/themes (the format's
  reference aside: its colours are the text of its documentation's examples);
- links-themes: no module but screen links themes (the entry points, outside modules/, may).

What is left over is in generalism-allow.json, each place with its reason. An entry that matches nothing fails too,
so the list only shrinks.

Usage: python3 tools/quality/generalism.py [--root DIR] [--allow FILE]
"""

import argparse
import json
import os
import re
import subprocess
import sys

CPP = (".cpp", ".hpp", ".h")
CODE = CPP + (".json", ".txt", ".cmake", ".in", ".py")
COLOUR = re.compile(r'"#[0-9a-fA-F]{6}(?:[0-9a-fA-F]{2})?"')
COMPONENTS = re.compile(r'"components"\s*:\s*\{|\{\s*"components"\s*,\s*\{')
THEMES = re.compile(r"affrescoui(?:::|_)themes\b")
REFERENCE = "modules/ui/view/src/reference/"  # the format's documentation: its examples' text, never a theme


def tracked(root):
    """The repository's files, tracked or new but not ignored, relative to root."""
    output = subprocess.run(["git", "-C", root, "ls-files", "--cached", "--others", "--exclude-standard"],
                            check=True, capture_output=True, text=True).stdout
    return sorted({path for path in output.splitlines() if os.path.isfile(os.path.join(root, path))})


def read(root, path):
    """A file's lines, with bytes that aren't UTF-8 replaced."""
    with open(os.path.join(root, path), encoding="utf-8", errors="replace") as file:
        return file.read().splitlines()


# What can hide a comment marker in C++: a raw string's opening (its text runs to ")delimiter\""), a string or a
# character literal (left as they are), and the two comment markers
TOKEN = re.compile(r'R"(?P<delimiter>[^()\\\s]{0,16})\(|"(?:\\.|[^"\\])*"?|\'(?:\\[^\']{1,8}|[^\'\\])\'|//|/\*')


class CodeReader:
    """Reads a C++ file's lines in order and gives each one's code, its comments taken out. It remembers what spans
    lines: a /* ... */ block (a line inside one is a comment, however it starts) and a raw string (its text is code)."""

    def __init__(self):
        """A reader at the start of a file: in neither a block comment nor a raw string."""
        self.closing = None  # what ends the block comment ("*/") or the raw string (")delimiter\"") the reader is in

    def code(self, line):
        """The line without its comments: the code before a //, and none of a /* ... */."""
        kept, at = [], 0
        while True:
            if self.closing is not None:
                at = self.leave(line, at, kept)
                if at is None:
                    return "".join(kept)
                continue
            match = TOKEN.search(line, at)
            if match is None or match[0] == "//":
                kept.append(line[at:match.start() if match else len(line)])
                return "".join(kept)
            kept.append(line[at:match.start() if match[0] == "/*" else match.end()])
            at = match.end()
            if match[0] == "/*":
                self.closing = "*/"
            elif match["delimiter"] is not None:
                self.closing = ")" + match["delimiter"] + '"'

    def leave(self, line, at, kept):
        """Goes to the end of the block comment or raw string the reader is in, keeping a raw string's text: where
        the line goes on after it, or None if it doesn't end on this line."""
        end = line.find(self.closing, at)
        stop = len(line) if end < 0 else end + len(self.closing)
        if self.closing != "*/":
            kept.append(line[at:stop])
        if end < 0:
            return None
        self.closing = None
        return stop


def code_lines(root, path):
    """A C++ or CMake file's lines with their code, as (line number, line, code): the code is the line without its
    comments, empty for a whole comment line. In CMake a comment is a line that starts with #; in C++ it is what
    follows // or is between /* and */."""
    lines = read(root, path)
    if not path.endswith(CPP):
        return [(number, line, "" if line.lstrip().startswith("#") else line) for number, line in enumerate(lines, 1)]
    reader = CodeReader()
    return [(number, line, reader.code(line)) for number, line in enumerate(lines, 1)]


def app_names(root, paths, ordinary):
    """The names apps go by, lower case: each app.lisp's :id and :name, but for ordinary words."""
    names = set()
    for path in paths:
        if path.startswith("examples/") and path.endswith("/app.lisp"):
            text = "\n".join(read(root, path))
            for key in ("id", "name"):
                found = re.search(r"(?m)^[ {]:" + key + r'\s+(?:"([^"]*)"|([^\s{}]+))', text)
                names.add((found[1] or found[2]).lower() if found else "")
    return sorted(name for name in names if name and name not in ordinary)


def check_sources(root, paths):
    """sources-in-examples, host-sources and host-registers-types."""
    findings = [("sources-in-examples", path, 0, "C++ in an app's folder")
                for path in paths if path.startswith("examples/") and path.endswith(CPP)]
    for path in paths:
        if os.path.basename(path) == "CMakeLists.txt" or path.endswith(".cmake"):
            for number, _, text in code_lines(root, path):
                if "affrescoui_launcher" in text and "examples/" in text:
                    findings.append(("host-sources", path, number, text.strip()))
        if path.startswith("apps/ui/launcher/") and path.endswith(CPP):
            for number, line, text in code_lines(root, path):
                if "registerType" in text:
                    findings.append(("host-registers-types", path, number, line.strip()))
    return findings


def check_names(root, paths, names):
    """app-name, in modules/ and apps/ui/launcher."""
    if not names:
        return []
    pattern = re.compile(r"(?<![\w-])(?:" + "|".join(re.escape(name) for name in names) + r")(?![\w-]|'t\b)", re.I)  # "haven't" names no app
    findings = []
    for path in paths:
        if path.startswith(("modules/", "apps/ui/launcher/")) and path.endswith(CODE):
            for number, line in enumerate(read(root, path), 1):
                if match := pattern.search(line):
                    findings.append(("app-name", path, number, match.group(0)))
    return findings


def check_themes(root, paths):
    """theme-outside-themes and links-themes, in modules/."""
    findings = []
    for path in paths:
        if not path.startswith("modules/") or path.startswith("modules/ui/themes/"):
            continue
        if path.endswith(CPP) and not path.startswith(REFERENCE):
            findings += theme_in_code(root, path)
        elif path.endswith(".json"):
            findings += theme_in_json(root, path)
        elif os.path.basename(path) == "CMakeLists.txt" and not path.startswith("modules/ui/screen/"):
            findings += [("links-themes", path, number, line.strip()) for number, line, text in code_lines(root, path)
                         if THEMES.search(text)]
    return findings


def theme_in_code(root, path):
    """theme-outside-themes in a C++ file: a colour value or a component definition in its code."""
    return [("theme-outside-themes", path, number, text.strip()) for number, _, text in code_lines(root, path)
            if COLOUR.search(text) or COMPONENTS.search(text)]


def theme_in_json(root, path):
    """theme-outside-themes in a JSON file: a components section that isn't empty."""
    try:
        document = json.loads("\n".join(read(root, path)))
    except ValueError:
        return []
    if isinstance(document, dict) and isinstance(document.get("components"), dict) and document["components"]:
        return [("theme-outside-themes", path, 0, "a components section")]
    return []


def matches(place, finding):
    """Whether an allow-list place covers a finding: a path prefix, or "path prefix: text" the finding's text has."""
    prefix, _, text = place.partition(": ")
    return finding[1].startswith(prefix) and text in finding[3]


def check(root, paths, allow):
    """Every finding, and the allow-list's entries that matched none.

    allow is generalism-allow.json's content: {"ordinaryWords": [...], "allowed": {rule: {place: reason}}}, a place
    being a path prefix, or "path prefix: text" for the findings there whose text has it. Returns (the findings not
    allowed, the stale entries as "rule: place").
    """
    ordinary = {word.lower() for word in allow.get("ordinaryWords", [])}
    findings = (check_sources(root, paths) + check_names(root, paths, app_names(root, paths, ordinary)) +
                check_themes(root, paths))
    allowed = allow.get("allowed", {})
    used = set()
    left = []  # the findings no place covers
    for finding in findings:
        places = [place for place in allowed.get(finding[0], {}) if matches(place, finding)]
        used.update((finding[0], place) for place in places)
        if not places:
            left.append(finding)
    stale = [f"{rule}: {place}" for rule, entries in allowed.items() for place in entries
             if (rule, place) not in used]
    return left, stale


def main():
    """Runs the gate on the repository; exits 1 on a finding or a stale entry."""
    here = os.path.dirname(os.path.abspath(__file__))
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", default=os.path.dirname(os.path.dirname(here)))
    parser.add_argument("--allow", default=os.path.join(here, "generalism-allow.json"))
    options = parser.parse_args()
    with open(options.allow, encoding="utf-8") as file:
        allow = json.load(file)
    findings, stale = check(options.root, tracked(options.root), allow)
    for rule, path, line, text in findings:
        print(f"{path}:{line}: {rule}: {text}" if line else f"{path}: {rule}: {text}")
    for entry in stale:
        print(f"generalism-allow.json: {entry}: matches nothing now; remove it")
    if findings or stale:
        print(f"generalism: {len(findings)} findings, {len(stale)} stale entries (tools/quality/README.md)")
        return 1
    print("generalism: no findings")
    return 0


if __name__ == "__main__":
    sys.exit(main())
