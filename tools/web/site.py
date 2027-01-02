#!/usr/bin/env python3
"""Writes the browser site (web/README.md) from a browser build: tools/web/build.sh runs it.

    python3 tools/web/site.py --build build-web --site build-web/site

The front page is the Launcher; each app it lists (examples/launcher/lisp/apps.lisp) has a page of its own for each
notation it is written in (flow.html, flow-json.html), and its files are a package of their own, so a page loads only what
its app uses. What a page loads has its content's hash in its name: it can be kept for good, and a new build never mixes
with an old one. Each such file has a copy compressed with gzip and one with Brotli beside it, for servers that send them.
"""
import argparse
import hashlib
import html
import json
import pathlib
import re
import shutil
import struct
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
EXAMPLES = ROOT / "examples"
SHARED = EXAMPLES / "shared"
WEB = ROOT / "web"
PROGRAM = "affrescoui_launcher"
HOME = "launcher"

# What an app's folder holds beside the app: its tests, how it is made and what is said about it
LEFT_OUT = re.compile(r"(\.scenarios\.json|\.scenario\.lisp|/e2e\.screen\.(json|lisp)|\.policy\.(json|lisp)|\.(md|py|c|cc|cpp|h|hpp|cmake)|/CMakeLists\.txt)$")
APP_NAME = re.compile(r"[a-z][a-z0-9-]{0,63}")


def files_of(folder):
    """The files a package takes from a folder, sorted, or none if it isn't there. Nothing hidden, at any depth: an
    editor's cache there names this computer's folders."""
    found = sorted(path for path in folder.rglob("*") if path.is_file()) if folder.is_dir() else []
    return [path for path in found if not LEFT_OUT.search(path.as_posix())
            and not any(part.startswith(".") for part in path.relative_to(folder).parts)]


def shared_files(files, notation):
    """The shared files (add-ons, components, languages) an app's files name, and those these name in turn. An add-on is
    taken whole, with its locales; of a file written in both notations only the app's ("json" or "lisp") is, unless the
    app itself names the other. The fonts are in the program, which every page loads."""
    taken, looking = set(), list(files)
    while looking:
        path = looking.pop()
        if path.suffix not in (".json", ".lisp"):
            continue
        text = path.read_text(encoding="utf-8")
        named = [SHARED / name for name in re.findall(r"shared/([\w./-]+)", text)]
        if path.is_relative_to(SHARED):  # a name may have no quotes in Lisp
            named += [(path.parent / name).resolve() for name in re.findall(r"(?<![\w./-])([\w./-]+\.(?:json|lisp))\b", text)]
        for name in named:
            if not name.is_relative_to(SHARED) or name.is_relative_to(SHARED / "fonts") or name == SHARED:
                continue
            parts = name.relative_to(SHARED).parts
            folder = SHARED / "addons" / parts[1] if parts[0] == "addons" and len(parts) > 1 else name
            wanted = files_of(folder) if folder.is_dir() else [folder] if folder.is_file() else []
            for file in wanted:
                twin = file.suffix in (".json", ".lisp") and file.suffix[1:] != notation and \
                    file.with_suffix("." + notation).is_file()
                if file not in taken and (not twin or (file == name and not path.is_relative_to(SHARED))):
                    taken.add(file)
                    looking.append(file)
    return sorted(taken)


def package(folder):
    """An app's files as one file: the length of the list, the list as JSON, then the files (web/site.js unpacks it)."""
    own = files_of(EXAMPLES / folder) + files_of((EXAMPLES / folder).parent / "assets")
    listed, contents = [], []
    for path in own + shared_files(own, pathlib.Path(folder).name):
        data = path.read_bytes()
        listed.append([path.relative_to(EXAMPLES).as_posix(), len(data)])
        contents.append(data)
    head = json.dumps(listed, separators=(",", ":")).encode()
    return struct.pack("<I", len(head)) + head + b"".join(contents)


def entries(text):
    """The maps of a Lisp data file that start with their :id, one for each app: their words and texts, by key."""
    found = []
    for entry in re.split(r"\{(?=:id )", text)[1:]:
        fields = re.findall(r':([\w-]+) ("(?:[^"\\]|\\.)*"|[\w./-]+)', entry)
        found.append({key: json.loads(value) if value.startswith('"') else value for key, value in fields})
    return found


def apps():
    """The site's apps: page name, folder, notation, name and description; the Launcher first."""
    listed = entries((EXAMPLES / HOME / "lisp" / "apps.lisp").read_text(encoding="utf-8"))
    pages = [(HOME, HOME + "/json", "AffrescoUI", "Apps drawn by one engine, on the desktop and in this page.")]
    for app in listed:
        if not APP_NAME.fullmatch(app["id"]) or not APP_NAME.fullmatch(app["folder"]):
            sys.exit(f"tools/web/site.py: {app['id']} ({app['folder']}) isn't a name a page can have")
        for notation, suffix in (("lisp", ""), ("json", "-json")):
            if (EXAMPLES / app["folder"] / notation).is_dir():
                pages.append((app["id"] + suffix, f"{app['folder']}/{notation}", app["name"], app["tagline"]))
    return pages


def servers(folder):
    """The servers an app declares (its app.json, or :network in its app.lisp), for its page's policy."""
    manifest = EXAMPLES / folder / "app.json"
    if manifest.is_file():
        origins = json.loads(manifest.read_text(encoding="utf-8")).get("capabilities", {}).get("network", {})
    else:
        text = (EXAMPLES / folder / "app.lisp").read_text(encoding="utf-8")
        network = re.search(r":network\s*\{(.*?)\}", text, re.DOTALL)
        origins = re.findall(r'"((?:https|wss?|http)://[^"/\s]+)"', network.group(1)) if network else []
    allowed = []
    for origin in origins:
        if not re.fullmatch(r"(https|wss|http|ws)://(\*\.)?[A-Za-z0-9.-]+(:\d+)?", origin):
            sys.exit(f"tools/web/site.py: {folder} declares {origin!r}, which isn't an origin")
        scheme, rest = origin.split("://")
        both = {"https": "wss", "wss": "https", "http": "ws", "ws": "http"}[scheme]  # one origin for the network module
        allowed += [f"{scheme}://{rest}", f"{both}://{rest}"]
    return sorted(set(allowed))


class Site:
    """The site's folder while it is written."""

    def __init__(self, folder):
        """Starts it empty."""
        self.folder = folder
        self.compressed = []  # the files with compressed copies
        if folder.exists():
            shutil.rmtree(folder)
        folder.mkdir(parents=True)

    def add(self, name, data):
        """Writes a file under a name with its content's hash before the extension, and gives that name."""
        stem, dot, extension = name.rpartition(".")
        hashed = f"{stem}.{hashlib.sha256(data).hexdigest()[:12]}{dot}{extension}"
        (self.folder / hashed).parent.mkdir(exist_ok=True)
        (self.folder / hashed).write_bytes(data)
        self.compressed.append(hashed)
        return hashed

    def compress(self):
        """Writes the compressed copies, with Node's own zlib: emsdk has Node."""
        subprocess.run(["node", str(ROOT / "tools/web/compress.mjs"), *(str(self.folder / name) for name in self.compressed)],
                       check=True)

    def sizes(self, name):
        """What a file weighs: as it is, with gzip and with Brotli."""
        return tuple((self.folder / (name + suffix)).stat().st_size for suffix in ("", ".gz", ".br"))


def filled(page, values):
    """A page's source with its @NAMES@ replaced, each as text of an element or of an attribute in double quotes."""
    return re.sub(r"@([A-Z]+)@", lambda name: html.escape(values[name.group(1)]).replace("&#x27;", "'"), page)


def main():
    """Writes the site and prints what its pages weigh."""
    arguments = argparse.ArgumentParser(description=__doc__.split("\n", maxsplit=1)[0])
    arguments.add_argument("--build", type=pathlib.Path, required=True, help="the browser build's folder")
    arguments.add_argument("--site", type=pathlib.Path, required=True, help="the folder to write, emptied first")
    arguments.add_argument("--plain", action="store_true", help="no compressed copies, to try a change quickly")
    options = arguments.parse_args()

    site = Site(options.site)
    for name in ("favicon.ico", "favicon.svg", "apple-touch-icon.png", "affrescoui-mark.svg"):
        shutil.copy(ROOT / "brand" / name, site.folder)
    shutil.copy(WEB / "_headers", site.folder)

    program = {}
    for extension in ("js", "wasm", "data"):
        data = (options.build / f"{PROGRAM}.{extension}").read_bytes()
        program[f"{PROGRAM}.{extension}"] = [site.add(f"{PROGRAM}.{extension}", data), len(data)]
    for name in ("view.js", "view.css"):  # an app as the page's elements (?view=html)
        data = (WEB / name).read_bytes()
        program[name] = [site.add(name, data), len(data)]
    shared = {"SCRIPT": site.add("site.js", (WEB / "site.js").read_bytes()),
              "STYLE": site.add("site.css", (WEB / "site.css").read_bytes()),
              "PROGRAM": program[f"{PROGRAM}.js"][0],
              "FILES": json.dumps(program, separators=(",", ":"))}

    pages, source = apps(), (WEB / "template.html").read_text(encoding="utf-8")
    packages = {}
    for name, folder, title, description in pages:
        packages[name] = site.add(f"apps/{name}.pack", package(folder))
        values = {**shared, "APP": name, "FOLDER": folder, "TITLE": title, "DESCRIPTION": description,
                  "PACKAGE": packages[name], "APPS": " ".join(page[0] for page in pages),
                  "CONNECT": " ".join(["'self'", *servers(folder)])}
        file = "index.html" if name == HOME else f"{name}.html"
        (site.folder / file).write_text(filled(source, values), encoding="utf-8")

    # The page a phone opens (web/device.html), which the computer that shares an app gives out itself
    for name in ("device.html", "device.css", "device.js"):
        text = (WEB / name).read_text(encoding="utf-8")
        (site.folder / name).write_text(filled(text, shared) if name == "device.html" else text, encoding="utf-8")
    if options.plain:
        print(f"Site: {site.folder}, without compressed copies")
        return
    site.compress()

    print(f"Site: {site.folder}")
    total = [0, 0, 0]
    for name in [hashed for name, (hashed, _) in program.items() if name.startswith(PROGRAM)]:
        weighs = site.sizes(name)
        total = [before + more for before, more in zip(total, weighs)]
        print(f"{name}: {weighs[0]} bytes, {weighs[1]} gzipped, {weighs[2]} with Brotli")
    print(f"{'page':14}{'its own files':>14}{'gzip':>10}{'Brotli':>10}{'  first visit, gzip / Brotli':>30}")
    for name, own in packages.items():
        weighs = site.sizes(own)
        print(f"{name:14}{weighs[0]:>14}{weighs[1]:>10}{weighs[2]:>10}{total[1] + weighs[1]:>19} / {total[2] + weighs[2]}")


if __name__ == "__main__":
    main()
