#!/usr/bin/env python3
"""Compares two sets of results (base and head), writes the tables, and fails if an instruction count grew too much.

    python3 tests/perf/compare.py --base out/base --head out/head [--threshold 3] [--allow] [--summary file.md]

Each directory holds *.jsonl files from run.py and tokens.py, one result per line. Results are matched by name, and
the ones only the base has are listed. Only
instruction counts (unit "instructions") are gated: a workload whose count grows by more than --threshold percent
fails, unless --allow is given (the pull request has the perf-change label). Wall clock, allocations, memory, the
hardware's retired instructions and tokens are reported, not gated. A time's change is marked "beyond noise" when it
is over NOISE_FLOOR percent and over twice the larger spread of the two sides (run.py's "spread" and "processSpread").
The gains in locks.json are also checked on the head alone: a workload that costs more than its limit times another
of the same run fails the same way, and so does a lock the base measured and the head didn't (a workload renamed or
removed must not switch its lock off unseen).
"""

import argparse
import glob
import json
import os
import sys


def load(directory):
    """Every result in a directory's *.jsonl files, by name."""
    results = {}
    for path in sorted(glob.glob(os.path.join(directory, "*.jsonl"))):
        with open(path, encoding="utf-8") as file:
            for line in file:
                if line.strip():
                    result = json.loads(line)
                    results[result["name"]] = result
    return results


def number(value):
    """A value for a table: whole numbers with separators, others with three significant decimals."""
    if value is None:
        return "–"
    if float(value).is_integer():
        return f"{int(value):,}"
    return f"{value:,.3f}" if abs(value) < 100 else f"{value:,.1f}"


def change(base, head):
    """The change from base to head, in percent (infinite from zero), or None if there is no base to compare with."""
    if base is None or head is None:
        return None
    if base == 0:
        return 0.0 if head == 0 else float("inf") if head > 0 else float("-inf")
    return (head - base) / abs(base) * 100.0


def percent(value):
    """A change for a table."""
    if value is None:
        return "new"
    return f"{value:+.2f}%" if abs(value) != float("inf") else "from 0"


def rows(base, head, names, field="value"):
    """Table rows (name, unit, base, head, change) for some results, and the changes by name."""
    lines, changes = [], {}
    for name in names:
        before = base.get(name, {}).get(field)
        after = head[name].get(field)
        changes[name] = change(before, after)
        unit = head[name]["unit"] if field == "value" else field
        lines.append(f"| `{name}` | {unit} | {number(before)} | {number(after)} | {percent(changes[name])} |")
    return lines, changes


def section(title, base, head, names, field="value"):
    """A titled table, and its changes."""
    if not names:
        return [], {}
    lines, changes = rows(base, head, names, field)
    header = [f"#### {title}", "", "| Workload | Unit | Base | Head | Change |", "|---|---|---:|---:|---:|"]
    return header + lines + [""], changes


#: The smallest change in time, in percent, that "Beyond noise" can mark: below it, a shared machine can't tell.
NOISE_FLOOR = 3.0


def noise(result):
    """How much a result's time varies, as a fraction: the larger of its runs' spread and its processes' spread."""
    if not result:
        return 0.0
    return max(result.get("spread") or 0.0, result.get("processSpread") or 0.0)


def beyond_noise(base_result, head_result, change_percent):
    """Whether a change in time is more than the noise: over NOISE_FLOOR percent and over twice the larger spread of
    the two sides (in percent)."""
    if change_percent is None:
        return False
    limit = max(NOISE_FLOOR, 2.0 * 100.0 * max(noise(base_result), noise(head_result)))
    return abs(change_percent) > limit


def time_section(base, head, names):
    """The table of times, with a column saying which changes are beyond the noise (beyond_noise())."""
    if not names:
        return []
    lines, changes = rows(base, head, names)
    marked = [line + (" yes |" if beyond_noise(base.get(name), head[name], changes[name]) else " |")
              for line, name in zip(lines, names)]
    title = "Time (wall clock, or the main thread's CPU time for frames; not gated: shared runners are noisy)"
    header = [f"#### {title}", "", "| Workload | Unit | Base | Head | Change | Beyond noise |",
              "|---|---|---:|---:|---:|---|"]
    return header + marked + [""]


def gated_sections(base, head, gated, threshold):
    """The callgrind tables (instructions, gated; allocations and bytes kept, reported), and the workloads whose
    instructions grew by more than the threshold."""
    instructions, changes = section(f"Instructions per operation (callgrind; gated at +{threshold:g}%)", base, head,
                                    gated)
    regressions = [name for name in gated if changes.get(name) is not None and changes[name] > threshold]
    lines = instructions
    lines += section("Allocations per operation (counted under callgrind)", base, head, gated, "allocations")[0]
    lines += section("Bytes kept per operation (counted under callgrind)", base, head, gated, "retainedBytes")[0]
    return lines, regressions, changes


def timed_sections(base, head, timed):
    """The wall-clock runs' tables, all reported only: times, the hardware's retired instructions where both sides
    have them, and allocations."""
    counted = [name for name in timed if "retiredInstructions" in head[name]
               and "retiredInstructions" in base.get(name, {})]
    lines = time_section(base, head, timed)
    lines += section("Instructions retired (hardware counter; report only)", base, head, counted,
                     "retiredInstructions")[0]
    lines += section("Allocations per operation (wall-clock runs)", base, head, timed, "allocations")[0]
    return lines


def removed_section(base, head):
    """The workloads only the base measured, listed: removed or renamed ones are no longer compared."""
    removed = [name for name in base if name not in head]
    if not removed:
        return []
    return (["**Measured on the base but not on the head** (removed or renamed, so not compared):", ""] +
            [f"- `{name}`" for name in removed] + [""])


def verdict_section(regressions, changes, threshold, allow, gated):
    """The closing lines: the workloads that grew beyond the threshold, or that none did."""
    if regressions:
        verdict = "accepted: the pull request has the `perf-change` label" if allow else "the job fails"
        return ([f"**{len(regressions)} workload(s) grew by more than {threshold:g}% in instructions ({verdict}):**", ""] +
                [f"- `{name}`: {percent(changes[name])}" for name in regressions] + [""])
    if gated:
        return [f"No workload grew by more than {threshold:g}% in instructions.", ""]
    return []


def report(base, head, threshold, allow):
    """The markdown report, and the workloads whose instruction counts grew by more than the threshold."""
    gated = [name for name, result in head.items() if result["unit"] == "instructions"]
    timed = [name for name, result in head.items() if result["unit"] in ("ns", "us", "ms")]
    tokens = [name for name, result in head.items() if result["unit"] == "tokens"]

    lines = ["### Benchmarks (tests/perf)", ""]
    if not any(base.get(name) for name in head):  # a base timed with --base has no gated counts, yet compares
        lines += ["The base has no benchmark results: head's numbers are below, with nothing to compare them with.", ""]
    gated_lines, regressions, changes = gated_sections(base, head, gated, threshold)
    lines += gated_lines
    lines += timed_sections(base, head, timed)
    lines += section("Tokens (o200k_base, a stand-in for Claude's tokenizer)", base, head, tokens)[0]
    lines += removed_section(base, head)  # a workload removed or renamed is no longer gated: say so
    lines += verdict_section(regressions, changes, threshold, allow, gated)
    return "\n".join(lines), regressions


def lock_ratio(lock, results):
    """A lock's ratio in some results: its field ("value", the default, or "allocations") of its workload over the
    same of the one it is measured against; None when either wasn't measured, or the values can't be divided
    (different units of time, or a zero)."""
    name, of, field = lock["name"], lock["of"], lock.get("field", "value")
    if name not in results or of not in results:
        return None
    if field == "value" and results[name]["unit"] != results[of]["unit"]:
        return None
    if field not in results[name] or not results[of].get(field):
        return None
    return results[name][field] / results[of][field]


def check_locks(head, path, base=None):
    """The locked-in gains (locks.json) as a markdown table, and the ones head breaks: a workload that costs more than
    atMost times another of the same run, in its field ("value", in the same unit, or "allocations"). A lock whose
    workloads the head didn't measure is listed as such, and breaks when the base did measure them."""
    with open(path, encoding="utf-8") as file:
        locks = json.load(file)["locks"]
    lines = ["#### Gains locked in (tests/perf/locks.json)", "", "| Workload | Of | Ratio | At most | Why |",
             "|---|---|---:|---:|---|"]
    broken = []
    for lock in locks:
        name, of = lock["name"], lock["of"]
        ratio = lock_ratio(lock, head)
        if name not in head or of not in head:
            lost = base is not None and lock_ratio(lock, base) is not None
            mark = " **not measured, but measured on the base**" if lost else ""
            lines.append(f"| `{name}` | `{of}` | not measured{mark} | {lock['atMost']:g} | {lock['why']} |")
            if lost:
                broken.append(f"{name} (of {of}) was measured on the base but not on the head: renamed or removed")
            continue
        if ratio is None:
            continue
        mark = "" if ratio <= lock["atMost"] else " **broken**"
        field = "" if lock.get("field", "value") == "value" else f" ({lock['field']})"
        lines.append(f"| `{name}`{field} | `{of}` | {ratio:.3f}{mark} | {lock['atMost']:g} | {lock['why']} |")
        if ratio > lock["atMost"]:
            broken.append(f"{name} costs {ratio:.3f} of {of}{field}, more than {lock['atMost']:g}")
    return "\n".join(lines + [""]), broken


def main():
    """Reads the base and head results, prints the report, and fails (unless --allow) on a regression or a lost lock."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--base", required=True, help="the base's results (a directory of *.jsonl)")
    parser.add_argument("--head", required=True, help="the head's results")
    parser.add_argument("--threshold", type=float, default=3.0, help="largest growth in instructions, in percent")
    parser.add_argument("--allow", action="store_true", help="report growth without failing (perf-change label)")
    parser.add_argument("--summary", help="also append the report to this file (e.g. $GITHUB_STEP_SUMMARY)")
    parser.add_argument("--locks", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "locks.json"),
                        help="the gains locked in: ratios between workloads of the head's run")
    args = parser.parse_args()

    base, head = load(args.base), load(args.head)
    if not head:
        sys.exit(f"compare.py: no results in {args.head}")
    text, regressions = report(base, head, args.threshold, args.allow)
    locks, broken = check_locks(head, args.locks, base)
    text += "\n" + locks
    print(text)
    if args.summary:
        with open(args.summary, "a", encoding="utf-8") as summary:
            summary.write(text + "\n")
    if regressions and not args.allow:
        for name in regressions:
            print(f"::error title=Benchmarks::{name} grew by more than {args.threshold:g}% in instructions")
    if broken and not args.allow:
        for message in broken:
            print(f"::error title=Benchmarks::A locked-in gain is lost: {message}")
    if (regressions or broken) and not args.allow:
        sys.exit(1)


if __name__ == "__main__":
    main()
