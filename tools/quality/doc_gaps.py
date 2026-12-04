#!/usr/bin/env python3
"""Lists what the C and C++ code is missing against the documentation comments of CONTRIBUTING.md.

    python3 tools/quality/doc_gaps.py                         # the whole repository
    python3 tools/quality/doc_gaps.py modules/render tests    # some folders or files
    python3 tools/quality/doc_gaps.py --summary modules       # counts per folder only
    python3 tools/quality/doc_gaps.py --comments-only origin/master   # the change touches comments only

Doxygen (over private members, anonymous namespaces and `.cpp` files) reports what has no comment, the parameters
with no `@param` and the comments that don't match the code. Then the files themselves are read for: a file with no
`@file`, a `///` block with no `@brief`, a `/** */` (outside C files) or `//!` comment, and a `\\command`. As a hint
that doesn't fail, it also names each function that returns something with no `@return` and whose brief may start
with a verb (a brief naming the answer needs none). One line per finding, `path:line: what`; exit 1 on any finding.
`--comments-only BASE` instead checks that the diff against BASE changes nothing in C and C++ files but comments and
blank lines, and exits 1 if it does.
"""

from __future__ import annotations

import argparse
import difflib
import re
import shutil
import subprocess
import sys
import tempfile
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_PATHS = ["modules", "apps", "examples", "tests", "tools"]
SUFFIXES = {".hpp", ".cpp", ".h", ".c", ".mm"}
SKIPPED_PARTS = {"external", "node_modules", "build", "_deps", "out"}
# Files shown as they are by a test (the Forge scenarios open this folder and capture it): a comment would change them
SKIPPED_FOLDERS = ("tests/render/forge/folder/",)

# Doxygen sees the test framework's macros as undocumented functions: a test's name is its documentation.
# Emscripten's EM_JS defines a JavaScript function, which Doxygen reads as a C++ one with the wrong parameters.
FALSE_POSITIVES = re.compile(r"Member (TEST|TEST_CASE|SUBCASE|TEST_SUITE)\b|<TEST_CASE>|DOCTEST_|\bEM_JS(_DEPS)?\b")
RETURN_WARNING = re.compile(r"warning: return type of member (\S+) is not documented")
WARNING = re.compile(r"^(?P<path>/[^:]+):(?P<line>\d+): warning: (?P<text>.*)$")

SHARED_MEMBER = re.compile(r"^Member \S+ \(variable\) of .* is not documented")

# Words a brief naming its answer starts with: such a brief stands for the @return.
ANSWER_WORDS = {
    "the", "a", "an", "whether", "what", "how", "where", "which", "who", "when", "why", "one", "its", "their", "this",
    "true", "false", "equal", "less", "greater", "same", "every", "each", "all", "any", "some", "no", "none", "not",
    "how", "number", "count", "size", "length", "whose", "that", "first", "last", "next", "previous", "current",
}

BLOCK_START = re.compile(r"^\s*///(?!<)(?!/)")
# A block that has a brief, takes one from elsewhere, or only groups members
BRIEF_OR_GROUPING = re.compile(
    r"@(brief|file|copydoc|copybrief|name|\{|\}|defgroup|ingroup|addtogroup|cond|endcond|overload|private|internal)"
)


def source_files(paths: list[str]) -> list[Path]:
    """Lists the C and C++ files under the paths, skipping vendored and generated folders."""
    files: set[Path] = set()
    for name in paths:
        path = (ROOT / name).resolve()
        candidates = [path] if path.is_file() else path.rglob("*")
        for file in candidates:
            vendored = SKIPPED_PARTS.intersection(file.relative_to(ROOT).parts)
            shown = str(file.relative_to(ROOT)).startswith(SKIPPED_FOLDERS)
            if file.suffix in SUFFIXES and file.is_file() and not vendored and not shown:
                files.add(file)
    return sorted(files)


def doxygen_findings(files: list[Path]) -> list[tuple[str, int, str]]:
    """Runs Doxygen over the files and keeps its documentation warnings."""
    if shutil.which("doxygen") is None:
        sys.exit("doc_gaps: doxygen is not installed (brew install doxygen, apt install doxygen)")
    with tempfile.TemporaryDirectory() as folder:
        config = Path(folder) / "Doxyfile"
        log = Path(folder) / "warnings.txt"
        inputs = " \\\n    ".join(f'"{f}"' for f in files)
        config.write_text(
            f"""INPUT = {inputs}
OUTPUT_DIRECTORY = {folder}/out
EXTRACT_ALL = NO
EXTRACT_PRIVATE = YES
EXTRACT_STATIC = YES
EXTRACT_ANON_NSPACES = YES
EXTRACT_LOCAL_CLASSES = YES
EXTRACT_PRIV_VIRTUAL = YES
WARN_IF_UNDOCUMENTED = YES
WARN_IF_DOC_ERROR = YES
WARN_NO_PARAMDOC = YES
WARN_IF_INCOMPLETE_DOC = YES
WARN_AS_ERROR = NO
WARN_LOGFILE = {log}
QUIET = YES
ENABLE_PREPROCESSING = YES
SEARCH_INCLUDES = NO
GENERATE_HTML = NO
GENERATE_LATEX = NO
GENERATE_XML = NO
"""
        )
        quiet = {"stdout": subprocess.DEVNULL, "stderr": subprocess.DEVNULL}
        for _ in range(3):  # Doxygen 1.1x now and then crashes on a large input: a partial log would hide findings
            if subprocess.run(["doxygen", str(config)], cwd=ROOT, check=False, **quiet).returncode == 0:
                break
        else:
            sys.exit("doc_gaps: doxygen failed three times; run it on fewer paths")
        text = log.read_text(errors="replace")
    findings = []
    for line in text.splitlines():
        match = WARNING.match(line)
        if match is None or FALSE_POSITIVES.search(line):
            continue
        path = Path(match["path"])
        if not path.is_relative_to(ROOT):
            continue
        findings.append((str(path.relative_to(ROOT)), int(match["line"]), match["text"]))
    return findings


def brief_above(lines: list[str], index: int) -> str | None:
    """The brief of the `///` block just above a declaration, if there is one."""
    i = index
    while i + 1 < len(lines) and lines[i].lstrip().startswith("///"):
        i += 1  # Doxygen may give the line of the comment rather than of the declaration
    end = i
    i -= 1
    while i >= 0 and i > end - 4 and not lines[i].lstrip().startswith("///"):
        i -= 1
    block = []
    while i >= 0 and lines[i].lstrip().startswith("///"):
        block.insert(0, lines[i])
        i -= 1
    match = re.search(r"@brief\s+(.*)", " ".join(block))
    return match[1] if match else None


def source_line(path: str, line: int, cache: dict[str, list[str]]) -> str:
    """One line of a file, read once per file."""
    if path not in cache:
        cache[path] = (ROOT / path).read_text(errors="replace").splitlines()
    return cache[path][line - 1] if 0 < line <= len(cache[path]) else ""


def shares_comment(path: str, line: int, cache: dict[str, list[str]]) -> bool:
    """Whether a line declares several names under one comment, trailing (`///<`) or on the lines above."""
    text = source_line(path, line, cache)
    if "///<" in text:
        return True
    return "," in text.split("//")[0] and source_line(path, line - 1, cache).lstrip().startswith("///")


def needs_return(path: str, line: int, cache: dict[str, list[str]]) -> bool:
    """Whether a function Doxygen finds no @return for has a brief that starts with a verb, so it needs one."""
    if path not in cache:
        cache[path] = (ROOT / path).read_text(errors="replace").splitlines()
    lines = cache[path]
    if line - 1 >= len(lines):
        return False
    index = line - 1
    while index + 1 < len(lines) and lines[index].lstrip().startswith("///"):
        index += 1
    declaration = lines[index]
    if re.search(r"\bvoid\b|operator\s*(=|==|<=>|<|!=)", declaration) or "~" in declaration:
        return False
    brief = brief_above(lines, line - 1)
    if not brief:
        return False
    words = [re.sub(r"[^a-z']", "", w.lower()) for w in brief.split()[:2]] + [""]
    if words[1] in {"whether", "what", "how", "which", "where", "if", "who"}:
        return False  # "Tells whether it is a list.": the brief still names the answer
    return words[0] not in ANSWER_WORDS and words[0].endswith("s") and not words[0].endswith("ss")


def file_findings(files: list[Path]) -> list[tuple[str, int, str]]:
    """Reads the files for the rules Doxygen doesn't check."""
    findings = []
    for file in files:
        path = str(file.relative_to(ROOT))
        lines = file.read_text(errors="replace").splitlines()
        if not any("@file" in line for line in lines[:12]):
            findings.append((path, 1, "no `/// @file` and `/// @brief` at the top"))
        previous = ""
        for number, line in enumerate(lines, 1):
            stripped = line.lstrip()
            c_file = file.suffix in {".h", ".c"}  # C's own convention, `/** */`, stays in C files
            if (stripped.startswith("/**") and not c_file) or stripped.startswith("//!"):
                findings.append((path, number, "use `///`, not `/**` or `//!`"))
            if re.search(r"(///|///<).*(?<![\\`])\\(brief|param|return|file|throws|tparam)\b", line):
                findings.append((path, number, "use `@` commands, not `\\`"))
            if BLOCK_START.match(line) and not previous.lstrip().startswith("///"):
                block = [line]
                for after in lines[number:]:
                    if not after.lstrip().startswith("///"):
                        break
                    block.append(after)
                if not BRIEF_OR_GROUPING.search(" ".join(block)):
                    findings.append((path, number, "a `///` block with no `@brief`"))
            previous = line
    return findings


def code_lines(text: str) -> list[str]:
    """A file's non-blank lines with every comment (`//` and `/* */`) taken out, for comparing code alone."""
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m[0].count("\n"), text, flags=re.DOTALL)
    lines = (re.sub(r"//.*$", "", line).rstrip() for line in text.splitlines())
    return [line for line in lines if line.strip()]


def comments_only(base: str) -> int:
    """Checks that the diff against a base changes nothing in C and C++ files but comments and blank lines."""
    changed = subprocess.run(
        ["git", "diff", "--name-only", base, "--", *[f"*{s}" for s in SUFFIXES]],
        cwd=ROOT, capture_output=True, text=True, check=True,
    ).stdout.split()
    bad = 0
    for name in changed:
        shown = subprocess.run(["git", "show", f"{base}:{name}"], cwd=ROOT, capture_output=True, text=True, check=False)
        before = code_lines(shown.stdout) if shown.returncode == 0 else []
        after = code_lines((ROOT / name).read_text(errors="replace")) if (ROOT / name).exists() else []
        if before == after:
            continue
        for line in difflib.unified_diff(before, after, lineterm="", n=0):
            if line[:1] in "+-" and not line.startswith(("+++", "---")):
                print(f"{name}: code {'added' if line[0] == '+' else 'removed'}: {line[1:].strip()}")
                bad += 1
    print(f"doc_gaps: {bad} line(s) of code changed" if bad else "doc_gaps: the change touches comments only")
    return 1 if bad else 0


def main() -> int:
    """Lists the documentation gaps of the paths given on the command line."""
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("paths", nargs="*", default=DEFAULT_PATHS, help="folders or files (default: all the code)")
    parser.add_argument("--summary", action="store_true", help="counts per folder and kind only")
    parser.add_argument("--comments-only", metavar="BASE",
                        help="check that the diff against BASE touches only comments")
    args = parser.parse_args()
    if args.comments_only:
        return comments_only(args.comments_only)

    files = source_files(args.paths)
    cache: dict[str, list[str]] = {}
    findings = []
    for path, line, text in doxygen_findings(files):
        if RETURN_WARNING.search("warning: " + text):
            if needs_return(path, line, cache):
                findings.append((path, line, "hint: if the brief acts, add `@return`"))
            continue
        if SHARED_MEMBER.search(text) and shares_comment(path, line, cache):
            continue  # `int a, b; ///< …`: one comment covers every name on the line
        findings.append((path, line, text))
    findings += file_findings(files)
    findings = sorted(set(findings))

    if args.summary:
        folders = Counter("/".join(Path(p).parts[:2]) for p, _, _ in findings)
        kinds = Counter(re.sub(r" (of )?(member|Member|Compound) .*| '.*", "", t)[:60] for _, _, t in findings)
        for name, count in folders.most_common():
            print(f"{count:6} {name}")
        print()
        for name, count in kinds.most_common(15):
            print(f"{count:6} {name}")
    else:
        for path, line, text in findings:
            print(f"{path}:{line}: {text}")
    hints = sum(text.startswith("hint:") for _, _, text in findings)
    print(f"doc_gaps: {len(findings) - hints} finding(s) and {hints} hint(s) in {len(files)} file(s)")
    return 1 if len(findings) > hints else 0


if __name__ == "__main__":
    sys.exit(main())
