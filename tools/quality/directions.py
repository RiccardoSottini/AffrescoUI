#!/usr/bin/env python3
"""The directions check: the repository's three groups of modules, and what may reach what (ARCHITECTURE.md).

    python3 tools/quality/directions.py [--root DIR] [--base COMMIT]

It reads the modules' and the programs' sources and CMakeLists.txt files, and fails on:
- crosses: a module of modules/shared that includes or links one of modules/ui or modules/server, or one of these two
  that includes or links the other;
- private: a module or a program that includes, compiles or has on its include path a file of another module's src/;
- unknown: an include of <affresco/...> that no module has.

directions-allow.json lists the crossings and the private files still there today, each with its reason. The list only
shrinks: an entry that nothing uses any more fails, and so, with --base, does one that the list of that commit doesn't
have. Only the standard library is needed.
"""

import argparse
import json
import os
import re
import subprocess
import sys
from pathlib import Path

ALLOW = "tools/quality/directions-allow.json"
GROUPS = ("shared", "ui", "server")
PROGRAMS = ("apps/server", "apps/ui/launcher", "apps/ui/player", "apps/ui/shared", "tools/affrescoui")
SOURCES = (".cpp", ".hpp", ".h", ".c", ".mm", ".m", ".inl")
INCLUDE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]', re.M)
LINK = re.compile(r"(?<![\w/])(affrescoui(?:(?:::|_)[a-z0-9_]+)?)\b(?!/)")  # a target, not a folder of a path
MADE = re.compile(r"\b(?:affrescoui_module\((\w+)|add_library\((affrescoui\w*)\s+(?!ALIAS|SHARED|OBJECT))")
FOLDER = re.compile(r"TARGET_PROPERTY:(affrescoui\w*),SOURCE_DIR>/src([\w./-]*)")
PRIVATE = re.compile(r"modules/((?:shared|ui|server)/[\w-]+)/src([\w./-]*)")
PROPERTY = re.compile(r"TARGET_PROPERTY:affrescoui_([a-z0-9_]+),INCLUDE_DIRECTORIES")
# The document's engine is one library in two halves: view adds the window's work to document's, and shares its private files
HALVES = {("ui/view", "shared/document")}


class Tree:
    """The modules and the programs of a repository: their folders, and who has which header."""

    def __init__(self, root):
        self.root = Path(root)
        self.modules = {f"{group}/{path.name}": path for group in GROUPS
                        for path in sorted((self.root / "modules" / group).glob("*")) if path.is_dir()}
        self.targets = {}  # a CMake target, as affrescoui_render or affrescoui -> the module that makes it
        for module, folder in self.modules.items():
            for name, target in MADE.findall(cmake_code(folder)):
                self.targets[target or f"affrescoui_{name}"] = module
        self.public, self.private = {}, {}  # header -> module; file name -> [(module, path below its src/)]
        for module, folder in self.modules.items():
            for path in self.files(folder):
                parts = path.relative_to(folder).parts
                if parts[0] == "include":
                    self.public["/".join(parts[1:])] = module
                elif parts[0] == "src":
                    self.private.setdefault(path.name, []).append((module, "/".join(parts[1:])))

    @staticmethod
    def files(folder):
        """The C, C++ and Objective-C files below a folder, in the order of their paths."""
        return sorted(path for path in folder.rglob("*") if path.suffix in SOURCES)

    def owner(self, target):
        """The module that makes a CMake target, by its name or its alias (affrescoui::render), or None."""
        name = "affrescoui" if target == "affrescoui::affrescoui" else target.replace("::", "_")
        return self.targets.get(name)


def crosses(module, other):
    """Whether a module may not reach another: shared reaches neither side, and the sides never reach each other."""
    group, reached = module.split("/")[0], other.split("/")[0]
    return reached not in ("shared", group)


def cmake_code(folder):
    """The text of a folder's CMakeLists.txt without its comments; "" without one."""
    path = folder / "CMakeLists.txt"
    return re.sub(r"(?m)(^|\s)#.*$", r"\1", path.read_text(encoding="utf-8")) if path.exists() else ""


def check_module(tree, module, allowed=()):
    """What a module includes or links across the groups, but for the modules allowed, and the public headers it names
    that nobody has; and the allowed modules it does reach."""
    folder, found, used = tree.modules[module], [], set()
    for path in tree.files(folder):
        place = path.relative_to(tree.root).as_posix()
        for _, header in INCLUDE.findall(path.read_text(encoding="utf-8", errors="replace")):
            if not header.startswith("affresco/"):
                continue
            if header not in tree.public:
                found.append(("unknown", place, header))
            elif tree.public[header] in allowed:
                used.add(tree.public[header])
            elif crosses(module, tree.public[header]):
                found.append(("crosses", place, f"includes {header} of modules/{tree.public[header]}"))
    for target in sorted(set(LINK.findall(cmake_code(folder)))):
        other = tree.owner(target)
        if other in allowed:
            used.add(other)
        elif other and crosses(module, other):
            found.append(("crosses", f"modules/{module}/CMakeLists.txt", f"names modules/{other}"))
    return found, used


def private_files(tree, folder, itself):
    """The files of other modules' src/ that the code of a folder reaches: {(module, path below its src/)}.

    itself is the folder's own module, or None for a program. An include is one of its own when a file of the folder has
    that name; a folder on the include path from which nothing is included counts too, as "" (the whole of it).
    """
    code = cmake_code(folder)
    named = {(module, below.strip("/")) for module, below in PRIVATE.findall(code)}
    named |= {(tree.owner(target), below.strip("/")) for target, below in FOLDER.findall(code)}
    todo = PROPERTY.findall(code)  # another module's include path, and those it takes in its turn
    for target in todo:
        other = tree.owner(f"affrescoui_{target}")
        named.add((other, ""))
        if other:
            todo += [more for more in PROPERTY.findall(cmake_code(tree.modules[other])) if more not in todo]
    reached = {(module, below) for module, below in named if below.endswith(SOURCES)}  # compiled here
    folders = named - reached
    own = {path.relative_to(folder).as_posix() for path in tree.files(folder)}
    for path in tree.files(folder):
        for quote, header in INCLUDE.findall(path.read_text(encoding="utf-8", errors="replace")):
            name = re.sub(r"^(\.\./)+", "", header)
            if quote == "<" or any(f"/{mine}".endswith(f"/{name}") for mine in own):
                continue
            reached |= {(module, below) for module, below in tree.private.get(name.rsplit("/", 1)[-1], [])
                        if module != itself and f"/{below}".endswith(f"/{name}")
                        and any(module == other for other, _ in folders)}
    used = {module for module, _ in reached}
    return {each for each in reached if each[0] != itself} | {
        (module, "") for module, _ in folders if module not in (itself, None) and module not in used}


def check(root, allow, crossings=None):
    """The findings the allow-list doesn't cover as (rule, place, what), and its entries that cover nothing.

    allow is its private files, {place: {path: reason}}; crossings its modules that cross, {module: {module: reason}},
    each by its folder.
    """
    tree = Tree(root)
    found, left, used, crossings = [], [], set(), crossings or {}
    for module in tree.modules:
        allowed = {other.removeprefix("modules/") for other in crossings.get(f"modules/{module}", {})}
        crossed, reached = check_module(tree, module, allowed)
        found += crossed
        used |= {(f"modules/{module}", f"modules/{other}") for other in reached}
    places = [(f"modules/{module}", module) for module in tree.modules] + [(program, None) for program in PROGRAMS]
    for place, module in places:
        for other, below in sorted(private_files(tree, tree.root / place, module)):
            if (module, other) in HALVES:
                continue
            entry = (place, f"modules/{other}/src/{below}")
            if entry[1] in allow.get(place, {}):
                used.add(entry)
            else:
                left.append(("private", *entry))
    listed = {(place, path) for each in (allow, crossings) for place, paths in each.items() for path in paths}
    return found + left, sorted(listed - used)


def added(root, base, section, allow):
    """The entries of a section of the allow-list ("private" or "crosses") that the one of a commit doesn't have; none
    when that commit has no list."""
    run = subprocess.run(["git", "-C", str(root), "show", f"{base}:{ALLOW}"], capture_output=True, text=True, check=False)
    if run.returncode != 0:
        return []
    before = json.loads(run.stdout).get(section, {})
    return [(place, path) for place, paths in allow.items() for path in paths if path not in before.get(place, {})]


def main():
    """Prints what crosses and exits with 1 when something does, or when the allow-list has a stale or a new entry."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--root", default=Path(__file__).resolve().parents[2], type=Path, help="the repository")
    parser.add_argument("--base", help="a commit whose allow-list this one may not go beyond")
    options = parser.parse_args()
    allow = json.loads((options.root / ALLOW).read_text(encoding="utf-8"))
    found, stale = check(options.root, allow["private"], allow["crosses"])
    lines = [f"{rule}: {place}: {what}" for rule, place, what in found]
    lines += [f"stale: {ALLOW}: {place} no longer reaches {path}: remove the entry" for place, path in stale]
    if options.base:
        lines += [f"new: {ALLOW}: {place}: {path}: the list only shrinks: use a public header"
                  for section in ("private", "crosses")
                  for place, path in added(options.root, options.base, section, allow[section])]
    private, crossings = (sum(map(len, allow[section].values())) for section in ("private", "crosses"))
    print("\n".join(lines) or f"directions: nothing else crosses ({private} private files and {crossings} crossings still "
          "allowed)")
    return 1 if lines else 0


if __name__ == "__main__":
    os.environ.setdefault("LC_ALL", "C")
    sys.exit(main())
