#!/usr/bin/env python3
"""An app written in JSON opens again after one command: `affrescoui_convert <folder>`.

Takes the apps as an earlier AffrescoUI left them on a person's machine (the JSON versions of the examples, copied as
the Launcher copied them beside the shared folder, and its blank starter, one screen on its own), converts each, and
checks the Lisp one with `affrescoui check`: it loads, and has no problem its JSON hadn't. Two small apps come with the
history version 2.1 wrote of a change their person made (before/): after the conversion it goes on from there.

    python3 deprecated/tests/convert_test.py --convert build/affrescoui_convert --cli build/affrescoui
"""

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
BEFORE = os.path.join(ROOT, "deprecated", "examples")
EXAMPLES = os.path.join(ROOT, "examples")


def run(*command):
    """Runs a program; returns its exit code and all it printed."""
    done = subprocess.run(command, capture_output=True, text=True, encoding="utf-8", check=False)
    return done.returncode, done.stdout + done.stderr


def problems(cli, folder):
    """What `affrescoui check` says of an app or a screen, one line each, without the file's name."""
    code, output = run(cli, "check", folder, "--json")
    if code not in (0, 1):
        return [output.strip()]
    return [f"{problem['source']}: {problem['place']}: {problem['message']}" for problem in json.loads(output)["problems"]]


def copied_app(place, app):
    """An example as the Launcher copied it into a person's apps: its json folder and its assets."""
    folder = os.path.join(place, app)
    shutil.copytree(os.path.join(BEFORE, app, "json"), os.path.join(folder, "json"))
    assets = os.path.join(EXAMPLES, app, "assets")
    if os.path.isdir(assets):
        shutil.copytree(assets, os.path.join(folder, "assets"))
    return folder


def check_app(options, place, app):
    """Converts one example and checks it; returns what went wrong, or an empty list."""
    folder = copied_app(place, app)
    before = sorted(os.listdir(os.path.join(folder, "json")))
    code, output = run(options.convert, folder, "--data", os.path.join(place, "none"))
    if code != 0:
        return [f"{app}: not converted: {output.strip()}"]
    if sorted(os.listdir(os.path.join(folder, "json"))) != before:
        return [f"{app}: its JSON files changed"]
    if run(options.convert, folder, "--data", os.path.join(place, "none"))[0] == 0:
        return [f"{app}: converted twice, over what was there"]
    return [f"{app}: {problem}" for problem in problems(options.cli, os.path.join(folder, "lisp"))]


def check_blank(options, place):
    """Converts an app made from the Launcher's blank starter, one screen in its folder; returns what went wrong."""
    folder = os.path.join(place, "budget")
    os.makedirs(folder)
    screen = os.path.join(folder, "index.screen.json")
    shutil.copyfile(os.path.join(BEFORE, "launcher", "json", "starters", "blank.screen.json"), screen)
    code, output = run(options.convert, folder, "--data", os.path.join(place, "none"))
    written = os.path.join(folder, "index.screen.lisp")
    if code != 0 or not os.path.exists(written):
        return [f"blank: not converted: {output.strip()}"]
    with open(screen, encoding="utf-8") as file:
        wanted = json.load(file)
    wanted.pop("$schema", None)
    wanted["include"] = [name.replace(".json", ".lisp") for name in wanted["include"]]
    code, output = run(options.cli, "run", "--print", written)
    if code != 0 or json.loads(output) != wanted:
        return [f"blank: the Lisp isn't the same document: {output[:400]}"]
    return [f"blank: {problem}" for problem in problems(options.cli, written)]


def check_changed(options, place):
    """Converts the apps of before/, whose person changed them: the change is there in the Lisp one, and the JSON one is
    refused with the sentence that names the converter; returns what went wrong."""
    failures = []
    before = os.path.join(place, "before")
    shutil.copytree(os.path.join(HERE, "before"), before)
    data = os.path.join(before, "data")
    # Whose data each is, as the program that kept it recorded it: the screen's file, or the app's folder
    for record, owner in (("reading.location", "reading/index.screen.json"), ("apps/recipes/location", "recipes/json")):
        with open(os.path.join(data, record), "w", encoding="utf-8") as file:
            file.write(os.path.realpath(os.path.join(before, owner)) + "\n")
    for app, screen in (("reading", "index.screen"), ("recipes", "lisp/index.screen")):
        code, output = run(options.cli, "check", os.path.join(before, app, screen.replace("lisp/", "json/") + ".json"))
        if code != 1 or "affrescoui_convert" not in output:
            failures.append(f"{app}: its JSON isn't refused by name: {output.strip()}")
        code, output = run(options.convert, os.path.join(before, app), "--data", data)
        if code != 0:
            failures.append(f"{app}: not converted: {output.strip()}")
            continue
        code, output = run(options.cli, "export", os.path.join(before, app, screen + ".lisp"), "--data", data, "--from", "0")
        if code != 0 or "A warmer heading" not in output:
            failures.append(f"{app}: the person's change is gone: {output.strip()}")
    return failures


def main():
    """Converts every app; returns the exit code."""
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--convert", required=True, help="the affrescoui_convert program")
    parser.add_argument("--cli", required=True, help="the affrescoui program")
    options = parser.parse_args()
    options.convert, options.cli = os.path.abspath(options.convert), os.path.abspath(options.cli)
    failures = []
    with tempfile.TemporaryDirectory(prefix="afr-convert-") as place:
        shutil.copytree(os.path.join(EXAMPLES, "shared"), os.path.join(place, "shared"))
        failures += check_blank(options, place)
        failures += check_changed(options, place)
        apps = sorted(app for app in os.listdir(BEFORE) if os.path.isdir(os.path.join(BEFORE, app, "json")))
        for app in apps:
            failures += check_app(options, place, app)
    for failure in failures:
        print(failure)
    print(f"{len(apps) + 3} apps written in JSON converted, {len(failures)} problems")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
