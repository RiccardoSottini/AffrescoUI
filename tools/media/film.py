#!/usr/bin/env python3
"""Films a scenario: its frames as Morph draws them in flight, then an MP4 and a GIF when ffmpeg is installed.

Usage:
    python3 tools/media/film.py FILE NAME [--fps N] [--scale S] [--out DIR] [--build DIR]

FILE is a scenarios file and NAME one of its scenarios. The film is a copy of that scenario with `"morph": true`, in
which every `wait` longer than a frame becomes a run of frames: the clock moves on 16 ms at a time (the grid of a
scenario's clock), and a picture is taken every `--fps`'s frame time (60, the default, takes one each 16 ms; 30 one
each 32 ms). The scenario's own pictures and expectations are left out: a film shows, it doesn't check. The runner is
`affrescoui test` (build first), so the pictures are drawn as the rendering check draws them: hidden, deterministic,
at the scenario's scale or `--scale` (1 to 4, in quarters).

It writes, into `--out` (default `out/films/`, which git ignores):
    <out>/<NAME>/<NAME>-f0001.png ...   the frames
    <out>/<NAME>.mp4, <out>/<NAME>.gif  when ffmpeg is on the PATH (the GIF at 30 frames a second at most)

Exits with 1 if the scenario isn't there, the runner fails, or no frame was drawn. Only the Python standard library
is needed.
"""

import argparse
import json
import math
import os
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TICK_MS = 16            # a frame of the scenario's clock: Morph's timer ticks on this grid
MAX_STEPS = 10000       # a scenario's limit (SCREEN_FORMAT.md, "Scenarios")
GIF_FPS = 30            # GIF players don't keep up with more
RUN_SECONDS = 1800      # a runner that hangs is stopped

os.environ.setdefault("AFFRESCOUI_HIDDEN", "1")  # its programs never show a window (CONTRIBUTING.md)


def parse_arguments(args):
    """Reads the command line into its options."""
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("file", help="the scenarios file")
    parser.add_argument("name", help="the scenario to film")
    parser.add_argument("--fps", type=int, default=60, help="frames a second of the film (1 to 60, default 60)")
    parser.add_argument("--scale", type=float, help="pixels per window unit, 1 to 4 in quarters (default: the scenario's)")
    parser.add_argument("--out", default=os.path.join(ROOT, "out", "films"), help="where to write (default out/films/)")
    parser.add_argument("--build", default=os.path.join(ROOT, "build"), help="the build folder (default build/)")
    options = parser.parse_args(args)
    if not 1 <= options.fps <= 60:
        parser.error("--fps is 1 to 60")
    if options.scale is not None and (not 1 <= options.scale <= 4 or options.scale * 4 != int(options.scale * 4)):
        parser.error("--scale is 1 to 4, in quarters")
    return options


def find_scenario(path, name):
    """The scenarios file's settings and the named scenario, or exits saying why not."""
    with open(path, encoding="utf-8") as file:
        document = json.load(file)
    for scenario in document.get("scenarios", []):
        if scenario.get("name") == name:
            return document, scenario
    sys.exit(f"no scenario '{name}' in {path}")


def frame_steps(wait_ms, every_ms, counter):
    """The steps that replace one wait: the clock moved on a tick at a time, with a picture every every_ms (a
    multiple of the tick) and one at the end. counter is a one-item list, the frames numbered so far."""
    steps, since = [], 0
    ticks = math.ceil(wait_ms / TICK_MS)
    for tick in range(ticks):
        step = min(TICK_MS, wait_ms - tick * TICK_MS)
        steps.append({"wait": step})
        since += step
        if since >= every_ms or tick == ticks - 1:
            counter[0] += 1
            steps.append({"capture": f"f{counter[0]:04d}"})
            since = 0
    return steps


def film_of(document, scenario, file, fps, scale):
    """The scenarios file that films one scenario: its steps with each long wait made frames, and Morph on."""
    every_ms = TICK_MS * max(1, round(60 / fps))
    counter = [1]
    steps = [{"wait": 0}, {"capture": "f0001"}]  # the first frame, before anything is played
    for step in scenario["steps"]:
        if "capture" in step or "expect" in step:
            continue
        if "wait" in step and step["wait"] > TICK_MS:
            steps.extend(frame_steps(step["wait"], every_ms, counter))
        else:
            steps.append(step)
    if len(steps) > MAX_STEPS:
        sys.exit(f"the film has {len(steps)} steps, more than a scenario's {MAX_STEPS}: lower --fps or shorten it")
    film = {key: value for key, value in scenario.items() if key not in ("steps", "note")}
    film.update({"morph": True, "steps": steps})
    film.setdefault("screen", document.get("screen"))
    if scale is not None:
        film["scale"] = scale
    screens = os.path.join(os.path.dirname(os.path.abspath(file)), document.get("screens", "."))
    return {"format": "affrescoui-scenarios", "version": document.get("version", 2), "screens": screens,
            "scenarios": [film]}, counter[0]


def play(build, path, name, folder):
    """Plays the film's scenarios file with affrescoui test; returns the problems it reported."""
    cli = os.path.join(build, "affrescoui")
    if not os.path.exists(cli):
        return [f"{cli} not found: build first"]
    try:
        result = subprocess.run([cli, "test", path, "--only", name, "--out", folder], capture_output=True, text=True,
                                timeout=RUN_SECONDS, check=False)
    except subprocess.TimeoutExpired:
        return [f"affrescoui test ran for more than {RUN_SECONDS} s"]
    output = (result.stdout + result.stderr).splitlines()
    return [line for line in output if line.startswith("FAILED") or "error" in line.lower()]


def encode(frames, name, fps, out):
    """Makes the MP4 and the GIF from the frames with ffmpeg; returns the files written."""
    pattern = os.path.join(frames, f"{name}-f%04d.png")
    even = "pad=ceil(iw/2)*2:ceil(ih/2)*2"  # H.264 wants even sizes
    gif_fps = min(fps, GIF_FPS)
    jobs = [
        (f"{name}.mp4", ["-vf", even, "-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "18"]),
        (f"{name}.gif", ["-vf", f"fps={gif_fps},split[a][b];[a]palettegen=stats_mode=diff[p];[b][p]paletteuse"]),
    ]
    written = []
    for output, arguments in jobs:
        path = os.path.join(out, output)
        command = ["ffmpeg", "-y", "-loglevel", "error", "-framerate", str(fps), "-i", pattern, *arguments, path]
        if subprocess.run(command, check=False).returncode == 0:
            written.append(path)
        else:
            print(f"note    ffmpeg could not write {output}")
    return written


def main():
    """Reads the command line, plays the film, and assembles it; exits with 1 if no frame was drawn."""
    options = parse_arguments(sys.argv[1:])
    started = time.monotonic()
    document, scenario = find_scenario(options.file, options.name)
    film, count = film_of(document, scenario, options.file, options.fps, options.scale)
    frames = os.path.join(options.out, options.name)
    shutil.rmtree(frames, ignore_errors=True)
    os.makedirs(frames)
    path = os.path.join(options.out, f"{options.name}.scenarios.json")
    with open(path, "w", encoding="utf-8") as file:
        json.dump(film, file, indent="\t")
    for problem in play(options.build, path, options.name, frames):
        print(f"        {problem}")
    drawn = len([name for name in os.listdir(frames) if name.endswith(".png")])
    print(f"drew    {drawn} of {count} frames into {frames}")
    if drawn == 0:
        sys.exit(1)
    if shutil.which("ffmpeg"):
        for written in encode(frames, options.name, options.fps, options.out):
            print(f"wrote   {written} ({os.path.getsize(written) // 1024} KiB)")
    else:
        print("note    ffmpeg is not on the PATH: the frames only")
    print(f"took    {time.monotonic() - started:.1f} s")
    sys.exit(0 if drawn == count else 1)


if __name__ == "__main__":
    main()
