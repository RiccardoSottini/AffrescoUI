#!/usr/bin/env python3
"""Writes each example's lisp/ folder: the app of its json/ folder, complete, in the Lisp notation.

An example holds the same app twice, examples/<app>/json/ and examples/<app>/lisp/. The json/ folder is the source, so a
change is made there and this is run again; `--check` fails if what is there isn't what it would write
(`ctest -R cli_lisp_examples`). An app written as a program (RFC 0005), whose lisp/ folder holds code, has two sources:
its json/ folder and its lisp/ folder, each written by hand, so this leaves both alone.

Every document becomes a .lisp file: an app's manifest, its entry and every other screen, what they include, its themes,
models and seed data, its policies, adapters and features' manifests, but a feature written as a program, whose folder in
lisp/ holds its code beside its manifest, written by hand. Two kinds stay JSON and are copied: scenarios, and
a signed catalogue (its index pins each package's bytes, so spelling one differently needs the publisher's key). Assets
are never copied: both folders read examples/<app>/assets/. What
the apps share in examples/shared/ gets a .lisp file beside its JSON, as the fonts there serve both, unless that file is
written by hand as a program (a shared add-on, with its locales beside it): then it is a source of its own, never
overwritten.

    python3 tools/notation/lisp_examples.py [--check] [--cli build/affrescoui]
"""

import argparse
import functools
import json
import os
import re
import shutil
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from _common import EXAMPLES, ROOT, default_cli, run_cli  # noqa: E402  pylint: disable=wrong-import-position

JSON_FOLDER = os.sep + "json" + os.sep
LISP_FOLDER = os.sep + "lisp" + os.sep
SHARED = "shared" + os.sep

# What a running app never reads: code and tests
SKIPPED_SUFFIXES = (".py", ".cpp", ".hpp", ".c", ".h", ".cmake")
# Written for the folder it is copied to, not the one it is in: the Launcher's blank app, always copied from the JSON
LEFT_OUT = os.path.join("launcher", "json", "starters") + os.sep


def source_files():
    """The files in examples/ the generator reads (paths from there, git's ignored files left out)."""
    listed = run_cli(["git", "ls-files", "--cached", "--others", "--exclude-standard", "-z", "examples"],
                     cwd=ROOT, check=True, capture_output=True, text=True).stdout
    paths = [os.path.relpath(os.path.join(ROOT, path), EXAMPLES) for path in listed.split("\0") if path]
    return sorted(path for path in paths if os.path.exists(os.path.join(EXAMPLES, path)) and not is_generated(path)
                  and not path.startswith(LEFT_OUT) and not of_program(path, JSON_FOLDER))


@functools.cache
def is_program(app):
    """Whether an example (its path from examples/) is written as a program (RFC 0005): a file of its lisp/ folder is
    code, starting with a comment or a form where a document starts with a map. Its lisp/ folder is then a source of its
    own, written by hand beside its json/ folder."""
    for place, _, names in os.walk(os.path.join(EXAMPLES, app, "lisp")):
        if holds_feature_program(os.path.relpath(place, EXAMPLES)):
            continue  # a feature written as a program makes its folder a source, not the app a program
        for name in names:
            if name.endswith(".lisp"):
                with open(os.path.join(place, name), encoding="utf-8") as file:
                    if file.read().lstrip()[:1] in (";", "("):
                        return True
    return False


def holds_feature_program(folder):
    """Whether a feature's folder in a lisp/ folder (its path from examples/) holds code written by hand: a program file
    beside its feature.lisp, which that manifest lists. The folder is then a source of its own, never generated from the
    json/ folder's feature.json, which stays the static apps' version (SCREEN_FORMAT.md, "A feature written as a
    program")."""
    parts = folder.split(os.sep)
    if len(parts) < 3 or parts[-2] != "features" or "lisp" not in parts[:-2]:
        return False
    place = os.path.join(EXAMPLES, folder)
    return os.path.isdir(place) and any(name.endswith(".lisp") and name != "feature.lisp"
                                        and is_program_file(os.path.join(folder, name)) for name in os.listdir(place))


def of_program(path, folder):
    """Whether a file of examples/ is in the json/ or lisp/ folder (as given) of an app written as a program."""
    place = (os.sep + path).find(folder)
    return place >= 0 and is_program(path[:place])


def is_program_file(path):
    """Whether a .lisp file of examples/ is code written by hand: it starts with a comment or a form, where a document
    starts with a map."""
    with open(os.path.join(EXAMPLES, path), encoding="utf-8") as file:
        return file.read().lstrip()[:1] in (";", "(")


def is_written_by_hand(path):
    """Whether a shared .lisp file is a source of its own: a program, or a file with no JSON twin (a program's locales)."""
    twin = os.path.join(EXAMPLES, path[:-len(".lisp")] + ".json")
    return not os.path.exists(twin) or (os.path.exists(os.path.join(EXAMPLES, path)) and is_program_file(path))


def is_generated(path):
    """Whether a file of examples/ is one the generator writes: in the lisp/ folder of an app with a json/ folder, but
    not one written as a program, whose two folders are both sources; in shared/, a .lisp file beside its JSON, but
    one written by hand as a program, with its locales."""
    if path.startswith(SHARED):
        return path.endswith(".lisp") and not is_written_by_hand(path)
    place = (os.sep + path).find(LISP_FOLDER)
    return (place >= 0 and os.path.isdir(os.path.join(EXAMPLES, path[:place], "json"))
            and not of_program(path, LISP_FOLDER) and not holds_feature_program(os.path.dirname(path)))


def read_json(path):
    """A JSON file's value, its keys in their order."""
    with open(os.path.join(EXAMPLES, path), encoding="utf-8") as file:
        return json.load(file)


def includes_of(document):
    """The files a document includes, as it names them: only a screen's top-level "include" is one."""
    named = document.get("include", []) if isinstance(document, dict) else []
    return [named] if isinstance(named, str) else named


def as_lisp(name):
    """A .json file's name in the Lisp notation."""
    return name[:-len(".json")] + ".lisp"


def target_of(path):
    """Where a file of a json/ folder goes in the lisp/ folder beside it; a shared file stays in its folder."""
    return path if path.startswith(SHARED) else path.replace(JSON_FOLDER, LISP_FOLDER, 1)


def documents_of(path, found):
    """Adds a document and what it includes, relative to examples/, to a set."""
    path = os.path.normpath(path)
    if path in found:
        return
    found.add(path)
    for name in includes_of(read_json(path)):
        documents_of(os.path.join(os.path.dirname(path), name), found)


def documents(files):
    """Every document the example apps load, as paths relative to examples/."""
    found = set()
    for path in files:
        if path.endswith(".screen.json"):
            documents_of(path, found)
        elif os.path.basename(path) == "app.json":
            app = read_json(path)
            folder = os.path.dirname(path)
            data = app.get("data", {})
            named = [app.get("entry", "index.screen.json"), *app.get("themes", [])]
            named += [data["models"]] if "models" in data else []
            named += [file for file in data.get("seed", {}).values() if file.endswith(".json")]
            for name in named:
                documents_of(os.path.join(folder, name), found)
    return found


def named_by_programs(files):
    """The shared JSON documents that an app written as a program names in the Lisp notation (its lisp/ folder is its
    source, so no JSON app may include them any more), with what they include."""
    programs = [path for path in files if path.endswith(".lisp") and LISP_FOLDER in os.sep + path]
    texts = []
    for path in programs:
        with open(os.path.join(EXAMPLES, path), encoding="utf-8") as file:
            texts.append(file.read())
    found = set()
    for path in files:
        if path.startswith(SHARED) and path.endswith(".json"):
            named = as_lisp(path).replace(os.sep, "/")
            if any(named in text for text in texts):
                documents_of(path, found)
    return found


def is_named_document(path):
    """Whether a file of a json/ folder is a document its reader finds by name or is pointed at."""
    if JSON_FOLDER not in os.sep + path or os.sep + "catalog" + os.sep in path:
        return False
    return os.path.basename(path) in ("app.json", "feature.json") or path.endswith((".policy.json", ".adapter.json"))


def is_copied(path):
    """Whether a file that isn't a document belongs in a lisp/ folder: one of a json/ folder, read when running."""
    return JSON_FOLDER in os.sep + path and not path.endswith(SKIPPED_SUFFIXES) and not path.endswith(".md")


def lisp_document(path, loaded):
    """A document as its lisp/ folder holds it: the same value, naming its files in the Lisp notation."""
    document = read_json(path)
    if os.path.basename(path) == "app.json":
        return lisp_manifest(document, os.path.dirname(path), loaded)
    if path.endswith(".policy.json") and str(document.get("screen", "")).endswith(".screen.json"):
        document["screen"] = as_lisp(document["screen"])
    if includes_of(document):
        if isinstance(document["include"], str):
            document["include"] = as_lisp(document["include"])
        else:
            document["include"] = [as_lisp(name) for name in document["include"]]
    return document


def write_lisp(path, out, cli, loaded):
    """Writes a document in the Lisp notation."""
    target = os.path.join(out, as_lisp(target_of(path)))
    os.makedirs(os.path.dirname(target), exist_ok=True)
    document = lisp_document(path, loaded)
    source = os.path.join(EXAMPLES, path)
    if document != read_json(path):
        source = target + ".json"
        with open(source, "w", encoding="utf-8") as file:
            json.dump(document, file, ensure_ascii=False)
    run_cli([cli, "convert", source, "--to", "lisp", "-o", target], check=True)
    if source == target + ".json":
        os.remove(source)


def lisp_manifest(app, folder, loaded):
    """An app's manifest for its lisp/ folder: the same app, naming its files in the Lisp notation."""

    def named(name):
        """A file's name in the manifest: its Lisp name if it was converted, else as it is."""
        return as_lisp(name) if os.path.normpath(os.path.join(folder, name)) in loaded else name

    app["entry"] = named(app.get("entry", "index.screen.json"))
    if "themes" in app:
        app["themes"] = [named(name) for name in app["themes"]]
    data = app.get("data", {})
    if "models" in data:
        data["models"] = named(data["models"])
    if "seed" in data:
        data["seed"] = {collection: named(name) for collection, name in data["seed"].items()}
    return app


def scenarios_text(path):
    """A scenarios file for the lisp/ folder: its screen in the Lisp notation."""
    with open(os.path.join(EXAMPLES, path), encoding="utf-8") as file:
        return re.sub(r'("screen"\s*:\s*"[^"]*\.screen)\.json"', r'\1.lisp"', file.read())


def write_tree(out, cli):
    """Writes every generated file, at its path from examples/, into a folder."""
    files = source_files()
    loaded = documents(files) | named_by_programs(files) | {path for path in files if is_named_document(path)}
    for path in files:
        if path in loaded and path.startswith(SHARED) and is_written_by_hand(as_lisp(path)):
            continue  # a shared add-on written as a program: its Lisp is a source of its own
        if path in loaded and holds_feature_program(os.path.dirname(target_of(path))):
            continue  # its lisp/ twin is a feature written as a program, by hand
        if path in loaded:
            write_lisp(path, out, cli, loaded)
        elif is_copied(path):
            target = os.path.join(out, target_of(path))
            os.makedirs(os.path.dirname(target), exist_ok=True)
            text = scenarios_text(path) if path.endswith(".scenarios.json") else None
            if text is None:
                shutil.copyfile(os.path.join(EXAMPLES, path), target)
            else:
                with open(target, "w", encoding="utf-8", newline="\n") as file:
                    file.write(text)


def generated_files():
    """The generated files in examples/, as paths from there."""
    found = set()
    for place, _, names in os.walk(EXAMPLES):
        found.update(os.path.relpath(os.path.join(place, name), EXAMPLES) for name in names)
    return {path for path in found if is_generated(path)}


def written_files(folder):
    """The files under a folder, relative to it."""
    found = set()
    for place, _, names in os.walk(folder):
        found.update(os.path.relpath(os.path.join(place, name), folder) for name in names)
    return found


def contents(path):
    """A file's bytes, its line ends as git keeps them: a Windows checkout's are its own."""
    with open(path, "rb") as file:
        return file.read().replace(b"\r\n", b"\n")


def differences(written):
    """What differs between what would be written and what is there, one line each."""
    wanted, there = written_files(written), generated_files()
    lines = [f"missing: {path}" for path in sorted(wanted - there)]
    lines += [f"not generated: {path}" for path in sorted(there - wanted)]
    lines += [f"out of date: {path}" for path in sorted(wanted & there)
              if contents(os.path.join(written, path)) != contents(os.path.join(EXAMPLES, path))]
    return lines


def main():
    """Writes the lisp/ folders or, with --check, compares them; returns the exit code."""
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="fail if a lisp/ folder is out of date; write nothing")
    parser.add_argument("--cli", default=default_cli(), help="the affrescoui program")
    arguments = parser.parse_args()
    with tempfile.TemporaryDirectory() as scratch:
        write_tree(scratch, arguments.cli)
        if arguments.check:
            lines = differences(scratch)
            for line in lines[:40]:
                print(line)
            if lines:
                print(f"the Lisp examples are out of date ({len(lines)} files): run tools/notation/lisp_examples.py")
                return 1
            print(f"the Lisp examples are up to date ({len(written_files(scratch))} files)")
            return 0
        for path in generated_files():
            os.remove(os.path.join(EXAMPLES, path))
        for path in written_files(scratch):
            target = os.path.join(EXAMPLES, path)
            os.makedirs(os.path.dirname(target), exist_ok=True)
            shutil.copyfile(os.path.join(scratch, path), target)
        print(f"wrote the Lisp examples ({len(written_files(scratch))} files)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
