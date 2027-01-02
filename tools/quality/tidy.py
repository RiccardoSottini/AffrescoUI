"""clang-tidy: runs it on the project's files in parallel, with the repository's .clang-tidy, and collects what it finds.

The gate does what clang-tidy-diff.py does (keeps the findings on the changed lines), here rather than through that
script because the gate also needs the changed lines for the function checks, runs changed headers too, and fails
when a changed file can't be parsed: a file clang-tidy can't read would otherwise pass without being checked.
"""

import functools
import json
import os
import re
import shlex
import subprocess
from collections import Counter
from concurrent.futures import ThreadPoolExecutor

# "path:line:column: warning: message [check-name,alias-name]"
FINDING = re.compile(r"^(?P<file>.+?):(?P<line>\d+):(?P<column>\d+): (?P<severity>warning|error): "
                     r"(?P<message>.*) \[(?P<checks>[\w.,-]+)\]$")


def version(clang_tidy):
    """The clang-tidy version, e.g. "18.1.3"."""
    output = subprocess.run([clang_tidy, "--version"], check=True, capture_output=True, text=True).stdout
    match = re.search(r"version (\d+[\w.]*)", output)
    return match[1] if match else output.strip()


def module_of(path):
    """The part of the repository a file belongs to: "format" for modules/ui/format/..., else its top folder."""
    parts = path.split("/")
    return parts[2] if parts[0] == "modules" and len(parts) > 3 else parts[0]


def compile_database(build):
    """The build's compile_commands.json, read once while it stays the same file (the gate reads it for the
    translation units and again for the headers' include folders), or None if the build has none."""
    path = os.path.join(build, "compile_commands.json")
    try:
        status = os.stat(path)
    except FileNotFoundError:
        return None
    return read_database(path, status.st_mtime_ns, status.st_size)


@functools.lru_cache(maxsize=4)
def read_database(path, modified, size):
    """A compilation database's entries, by its path and what identifies its version (time and size), which are part
    of the cache's key so a rewritten file is read again. The entries are shared: callers only read them."""
    with open(path, encoding="utf-8") as file:
        return json.load(file)


def translation_units(build, root, sources):
    """The project's .cpp files in the compilation database, relative to root (not external/ or fetched code)."""
    entries = compile_database(build)
    if entries is None:
        raise FileNotFoundError(f"no compile_commands.json in {build}")
    units = set()
    for entry in entries:
        path = relative(os.path.join(entry["directory"], entry["file"]), root)
        if path and path.endswith(".cpp") and path.split("/")[0] in sources:
            units.add(path)
    return sorted(units)


def unbuilt(paths, units, root=None):
    """The files among `paths` that this platform doesn't build, sorted: the .cpp files that aren't among the build's
    translation `units`, and, with `root`, the headers beside .cpp files of which none is (another platform's folder,
    whose library may not be here). Other headers are kept: clang-tidy reads them through the files that include them."""
    units = set(units)

    def beside(path):
        """The .cpp files in the folder of a file, relative to root."""
        folder = os.path.dirname(path)
        try:
            return [f"{folder}/{name}" for name in os.listdir(os.path.join(root, folder)) if name.endswith(".cpp")]
        except OSError:
            return []

    def left_out(path):
        """Whether this platform doesn't build a file."""
        if path.endswith(".cpp"):
            return path not in units
        sources = beside(path) if root is not None else []
        return bool(sources) and units.isdisjoint(sources)

    return sorted(filter(left_out, paths))


def relative(path, root):
    """A path relative to root, with forward slashes, or None if it is outside root (a name that only starts with two
    dots, like "..cache", is inside)."""
    path = os.path.relpath(os.path.realpath(path), os.path.realpath(root))
    if path == os.pardir or path.startswith((os.pardir + os.sep, os.pardir + "/")):
        return None
    return path.replace(os.sep, "/")


def include_arguments(build):
    """clang-tidy's arguments for a header: every folder the build includes from. A header has no compile command, so
    clang-tidy borrows one from the file nearest it by name, which may not see what the header includes: a header of
    `core`, which no file of its own compiles and whose JSON is opt-in, may be given a file of `render`'s flags."""
    entries = compile_database(build)
    if entries is None:
        return []
    folders = {}
    for entry in entries:
        words = entry.get("arguments") or shlex.split(entry.get("command", ""))
        for at, word in enumerate(words):
            for flag in ("-I", "-isystem"):
                if word == flag and at + 1 < len(words):
                    folders.setdefault(os.path.join(entry["directory"], words[at + 1]))
                elif word.startswith(flag) and word != flag:
                    folders.setdefault(os.path.join(entry["directory"], word[len(flag):]))
    return [f"--extra-arg=-I{folder}" for folder in folders]


def run(clang_tidy, build, root, files, sources, jobs, changed_lines=None, config_file=None):
    """Runs clang-tidy on each file and returns (findings, failures). Findings are dicts (file, line, column, check,
    message, module), once each even when a header is reached from several files, and only in `sources`.
    `changed_lines` ({path: [(first, last)]}) keeps only findings on those lines. `config_file` replaces the
    .clang-tidy files of the working tree (the gate passes the base's). Failures are (file, output) for files
    clang-tidy couldn't parse or crashed on."""
    command = [clang_tidy, "-p", build, "--quiet"]
    if config_file is not None:
        command.append("--config-file=" + config_file)

    headers = include_arguments(build)

    def check(path):
        """Runs clang-tidy on one file (a header with the include folders too); returns the file and the run."""
        extra = headers if path.endswith((".hpp", ".h")) else []
        return path, subprocess.run([*command, *extra, path], cwd=root, capture_output=True, text=True)

    findings, failures = {}, []
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        for path, result in pool.map(check, files):
            for line in result.stdout.splitlines():
                finding = parse(line, root, sources)
                if finding and on_lines(finding, changed_lines):
                    findings[(finding["file"], finding["line"], finding["column"], finding["check"])] = finding
            # clang-tidy exits with 0 after warnings, so any other status means the file wasn't fully checked: a
            # compile error, or a crash that printed no "error:" at all
            if result.returncode != 0:
                output = (result.stdout + result.stderr).strip()
                failures.append((path, output or f"clang-tidy exited with status {result.returncode}"))
    return sorted(findings.values(), key=lambda f: (f["file"], f["line"], f["column"])), failures


def on_lines(finding, changed_lines):
    """Whether a finding is on the changed lines ({path: [(first, last)]}), or any line when that is None. The filter
    is applied here rather than with clang-tidy's --line-filter: that is one argument, which a change to many files
    makes longer than the system allows one argument to be (128 KiB on Linux)."""
    if changed_lines is None:
        return True
    return any(first <= finding["line"] <= last for first, last in changed_lines.get(finding["file"], ()))


def part_number(text):
    """(K, N) from "K/N", the part of the files one runner checks; ValueError unless 1 <= K <= N."""
    index, _, count = text.partition("/")
    if not (index.isdigit() and count.isdigit() and 1 <= int(index) <= int(count)):
        raise ValueError(f"a part is K/N, with 1 <= K <= N: {text!r}")
    return int(index), int(count)


def merge(parts, units, commit):
    """(findings, failures) of the whole repository from the parts' results (tidy-part-K.json, as dicts), as run()
    returns them. The parts must be of `commit` and cover each of `units` exactly once: a missing part would otherwise
    make a report that looks whole. Raises ValueError naming what doesn't match."""
    stale = sorted({part.get("commit", "") for part in parts} - {commit})
    if stale:
        raise ValueError(f"parts of another commit than {commit[:7]}: {', '.join(c[:7] or '?' for c in stale)}")
    covered = Counter(unit for part in parts for unit in part["units"])
    problems = []
    for title, paths in (("not checked by any part", set(units) - set(covered)),
                         ("not in this build", set(covered) - set(units)),
                         ("checked by more than one part", {unit for unit, times in covered.items() if times > 1})):
        if paths:
            problems.append(f"{len(paths)} files {title} (first: {sorted(paths)[0]})")
    if problems:
        raise ValueError(f"{len(parts)} parts don't cover the {len(units)} files: " + "; ".join(problems))
    findings, failures = {}, []
    for part in parts:
        for finding in part["findings"]:
            findings[(finding["file"], finding["line"], finding["column"], finding["check"])] = finding
        failures += [tuple(failure) for failure in part["failures"]]
    return sorted(findings.values(), key=lambda f: (f["file"], f["line"], f["column"])), sorted(failures)


def parse(line, root, sources):
    """One finding from a line of clang-tidy's output, or None if the line isn't a finding in our sources."""
    match = FINDING.match(line)
    if not match:
        return None
    path = relative(os.path.join(root, match["file"]), root)
    if not path or path.split("/")[0] not in sources:
        return None
    return {"file": path, "line": int(match["line"]), "column": int(match["column"]),
            "check": match["checks"].split(",")[0], "message": match["message"], "module": module_of(path)}


def counts(findings, key):
    """How many findings there are per value of `key` (e.g. "module" or "check"), most first."""
    totals = Counter(finding[key] for finding in findings)
    return dict(sorted(totals.items(), key=lambda item: (-item[1], item[0])))
