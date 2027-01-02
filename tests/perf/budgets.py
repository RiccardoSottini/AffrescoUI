"""The budgets of BENCHMARKS.md (tests/perf/budgets.json): each one measured, checked against its target, and
written down. Used by run.py --budgets.

    python3 tests/perf/run.py --budgets                 # measures every budget here (release build), prints a table
    python3 tests/perf/run.py --budgets --markdown      # the tables of BENCHMARKS.md
    python3 tests/perf/run.py --budgets --record        # writes the measured values into budgets.json
    python3 tests/perf/run.py --budgets --from DIR      # CI: the instructions and tokens already measured in DIR
    python3 tests/perf/budgets.py --check               # budgets.json's own checks: every entry well formed
    python3 tests/perf/budgets.py --propose-thresholds --from DIR   # the lines that set the "pending" thresholds
    python3 tests/perf/budgets.py --audit [--from DIR]  # what needs a look: thresholds off the rule, names unmatched

Sources: "bench" budgets are affrescoui_bench workloads (wall clock here; instructions under callgrind in CI), the
memory ones and the idle seconds each in a process of their own; "tokens" budgets are counted with tokens.py's functions (tiktoken's
o200k_base) and the oracle's tasks in benchmarks/agents/tasks. A budget fails CI only above its ciThreshold: a number
in what CI measures (tokens, or instructions per operation), "pending" until a Linux callgrind run sets it, or null
with a reason. A miss stays a miss: the targets are never moved, and a missed token budget's threshold is the value
it was recorded at, so it can only get better.
"""

import datetime
import glob
import json
import os
import platform
import statistics
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
BUDGETS = os.path.join(HERE, "budgets.json")
TO_MILLISECONDS = {"ns": 1e-6, "us": 1e-3, "ms": 1.0}


def load():
    """budgets.json, as it is."""
    with open(BUDGETS, encoding="utf-8") as file:
        return json.load(file)


def bench_results(bench, names):
    """Runs affrescoui_bench on some workloads (names are prefixes): their results by name. A workload that fails
    (its error on stderr) has no result, so the budgets it feeds come from the others, or are "not measured"."""
    process = subprocess.run([bench, "--only", ",".join(names)], stdout=subprocess.PIPE, text=True)
    if process.returncode != 0:
        print(f"run.py: affrescoui_bench failed on some of {','.join(names)} (exit status {process.returncode}); "
              "the budgets use the others", file=sys.stderr)
    return {result["name"]: result for result in map(json.loads, filter(str.strip, process.stdout.splitlines()))}


#: The fields of a result that differ between processes of the same build: repeated runs keep their median.
MEASURED_FIELDS = ("value", "allocations", "retainedBytes", "retiredInstructions", "residentBytes", "processMs")


def merge_runs(given):
    """One workload's results from several processes, merged as median_results describes."""
    result = dict(given[0])
    for field in MEASURED_FIELDS:
        values = [entry[field] for entry in given if field in entry]
        if len(values) == len(given):
            result[field] = statistics.median(values)
    if all("minimum" in entry for entry in given):
        result["minimum"] = min(entry["minimum"] for entry in given)
    values = [entry["value"] for entry in given]
    middle = statistics.median(values)
    result["processes"] = len(given)
    result["processSpread"] = round((max(values) - min(values)) / middle, 3) if middle else 0.0
    return result


def median_results(runs):
    """Results of the same program run several times (a list of {name: result}), merged: per workload, the median of
    each measured field over the processes that gave it, the fastest "minimum", "processes" (how many gave it) and
    "processSpread" ((max - min) / median of the values). The other fields come from the first process. One run is
    returned as it is."""
    if len(runs) == 1:
        return runs[0]
    names = dict.fromkeys(name for results in runs for name in results)  # in order, each once
    return {name: merge_runs([results[name] for results in runs if name in results]) for name in names}


def bench_groups(targets):
    """The bench budgets' workloads, in the processes they run in: the memory budgets' each in a process of its own
    (the process's memory is what they report), the idle seconds together in another (a window an earlier workload
    left open runs in the same event loop and would count), the others together."""
    alone = sorted({name for target in targets if target.get("field") == "residentBytes" for name in target["workloads"]})
    idle = sorted({name for target in targets if target.get("field") == "processMs" for name in target["workloads"]})
    together = sorted({name for target in targets if target["source"] == "bench" for name in target["workloads"]} -
                      set(alone) - set(idle))
    return [group for group in [together, idle] + [[name] for name in alone] if group]


def measure_bench(bench, targets, repeat=1):
    """Every bench budget's workloads, wall clock, each process group (bench_groups()) run repeat times in a row: per
    workload, the median over the processes (median_results())."""
    results = {}
    for group in bench_groups(targets):
        results.update(median_results([bench_results(bench, group) for _ in range(repeat)]))
    return results


def matches(name, entry):
    """Whether a workload is one a budget's entry names: the entry itself, or any name it starts when it ends with "/"
    or "-" ("revision/" for every revision, "budgets/idle-" for every template's idle second)."""
    return name == entry or (entry.endswith(("/", "-")) and name.startswith(entry))


def workload_value(result, field, unit):
    """One result's field in a budget's unit: times to ms (the field "processMs" of the idle second to a percentage of
    it), bytes as they are."""
    if field == "processMs":
        return result[field] / 1000.0 * 100.0  # of one second
    if unit == "ms":
        return result[field] * TO_MILLISECONDS[result["unit"]]
    return result[field]


def bench_value(target, results):
    """A bench budget's value: its field of each matching workload, aggregated; and the workload it came from."""
    values = [(workload_value(result, target["field"], target["unit"]), name) for name, result in results.items()
              if any(matches(name, entry) for entry in target["workloads"]) and target["field"] in result]
    if not values:
        return None, None
    if target["aggregate"] == "median":
        return statistics.median(value for value, _ in values), None
    return max(values)


def token_counts(encoding):
    """Every token count tokens.py makes, by name, with this checkout's edits."""
    sys.path.insert(0, HERE)
    import tokens  # tests/perf/tokens.py
    return dict(tokens.counts(ROOT, os.path.join(HERE, "edits"), encoding, tokens.default_cli()))


def guide_topics(mcp, count):
    """The format guide's largest topic, as get_format_guide gives it: (tokens, title)."""
    with open(os.path.join(ROOT, "SCREEN_FORMAT.md"), encoding="utf-8") as guide:
        text = guide.read()
    return max((count(part), title) for title, part in mcp.guide_sections(text))


def feature_requests(mcp, count):
    """The oracle's largest feature: (output tokens, task), over the tasks of the "feature" and "forge" levels, its
    submit_revision arguments as the server's compact JSON."""
    sizes = []
    for path in sorted(glob.glob(os.path.join(ROOT, "benchmarks", "agents", "tasks", "*.json"))):
        with open(path, encoding="utf-8") as file:
            task = json.load(file)
        if task["level"] in ("feature", "forge"):
            sizes.append((sum(count(mcp.compact(call)) for call in task["reference"]), task["id"]))
    return max(sizes) if sizes else (None, None)


def token_values(encoding):
    """Each token budget's value and where it comes from, by id."""
    found = token_counts(encoding)
    sys.path.insert(0, HERE)
    import tokens
    mcp = tokens.load_mcp(ROOT)

    def count(text):
        """A text's tokens in the encoding."""
        return len(encoding.encode(text, disallowed_special=()))

    def largest(suffix, exclude=()):
        """The largest count whose name ends with suffix, and its app: (tokens, app), apps in exclude left out."""
        return max((value, name.split("/")[1]) for name, value in found.items()
                   if name.endswith(suffix) and name.split("/")[1] not in exclude)

    edits = [value for name, value in found.items() if "/edit/" in name]
    # Every command line of the apps tokens.py lists the commands of, for their median
    documents = dict(tokens.screens(ROOT, tokens.default_cli()))
    lines = [count(mcp.command_line(command)) for app in tokens.COMMAND_APPS if app in documents
             for command in tokens.commands_answer(documents[app])["commands"]]
    picks = [(value, f"{name.split('/')[1]} {name.split('/')[3]}") for name, value in found.items()
             if "/pick/" in name and not name.endswith(("/first-read", "/ratio"))]
    return {"template-outline": largest("/outline", ("forge",)),
            "forge-outline": (found["tokens/forge/outline"], "forge"),
            "typical-edit": (statistics.median(edits), f"median of {len(edits)} canonical edits"),
            "reread": largest("/reread"),
            "guide-topic": guide_topics(mcp, count),
            "feature-request": feature_requests(mcp, count),
            "pick-read": max(picks) if picks else (None, None),
            "kit-use": max((value, name.split("/")[2]) for name, value in found.items()
                           if name.startswith("tokens/kit/")),
            "command-list": largest("/commands"),
            "command-line": (statistics.median_low(lines), f"median of {len(lines)} commands"),
            "run-command": (found["tokens/run-command"], "three changes"),
            "command-tools": (found["tokens/command-tools"], "list_commands, run_command, undo_run")}


def machine():
    """The machine measured on, in a few words (its processor and system): nothing that names a person."""
    if sys.platform == "darwin":
        chip = subprocess.run(["sysctl", "-n", "machdep.cpu.brand_string"], stdout=subprocess.PIPE, text=True)
        return f"{chip.stdout.strip()}, macOS {platform.mac_ver()[0]}"
    return f"{platform.machine()}, {platform.system()} {platform.release()}"


def commit():
    """The commit measured, short, marked when the checkout has changes."""
    head = subprocess.run(["git", "-C", ROOT, "rev-parse", "--short", "HEAD"], stdout=subprocess.PIPE, text=True)
    dirty = subprocess.run(["git", "-C", ROOT, "status", "--porcelain", "--untracked-files=no"],
                           stdout=subprocess.PIPE, text=True)
    return head.stdout.strip() + (" (with changes)" if dirty.stdout.strip() else "")


def measure(budgets, bench, repeat=1):
    """Every budget's value now: (value, where it came from) by id, None where it has no value (a workload this build
    lacks, or no oracle tasks yet). The bench budgets' workloads run in repeat processes each (measure_bench())."""
    targets = budgets["targets"]
    results = measure_bench(bench, targets, repeat) if any(target["source"] == "bench" for target in targets) else {}
    try:
        import tiktoken
    except ImportError:
        sys.exit("run.py --budgets: needs tiktoken: pip install --require-hashes -r tests/perf/requirements.txt")
    found = token_values(tiktoken.get_encoding("o200k_base"))
    return {target["id"]: bench_value(target, results) if target["source"] == "bench" else found[target["id"]]
            for target in targets}


def shown(value, unit):
    """A value as BENCHMARKS.md writes it."""
    if value is None:
        return "not measured"
    if unit == "bytes":
        return f"{value / 1e6:,.1f} MB"
    if unit == "percent":
        return f"{value:.1f}%"
    if unit == "tokens":
        return f"{value:,.0f}"
    return f"{value:,.3g} ms" if value < 100 else f"{value:,.0f} ms"


def met(value, target):
    """Whether a value meets its target, compared as it is shown (a percentage to one decimal, the 0% of idle)."""
    if value is None:
        return None
    return (round(value, 1) if target["unit"] == "percent" else value) <= target["limit"]


def threshold(target):
    """A budget's CI threshold, as BENCHMARKS.md writes it."""
    value = target["ciThreshold"]
    if value is None:
        return "not enforced"
    return value if isinstance(value, str) else f"{value:,} {'tokens' if target['source'] == 'tokens' else 'instructions'}"


def rows(budgets, values, recorded=False):
    """One row per budget: the budget, its target, its value, met or MISSED, from where, its CI threshold. With
    recorded, the values written in budgets.json."""
    lines = []
    for target in budgets["targets"]:
        if recorded:
            entry = target["measured"] or {}
            value, source = entry.get("value"), entry.get("from")
        else:
            value, source = values[target["id"]]
        verdict = {True: "met", False: "**missed**", None: "not measured"}[met(value, target)]
        lines.append((target["budget"], shown(target["limit"], target["unit"]), shown(value, target["unit"]),
                      verdict, source or "", threshold(target)))
    return lines


def markdown(budgets, values, recorded=False):
    """The tables of BENCHMARKS.md: speed and memory, then tokens, then where and when they were measured."""
    heading = "| Budget | Target | Measured | | Worst case | CI fails above |\n|---|---:|---:|---|---|---|\n"
    tables = []
    for source, title in (("bench", "Speed and memory"), ("tokens", "Tokens (o200k_base)")):
        chosen = {"targets": [target for target in budgets["targets"] if target["source"] == source]}
        body = "".join("| " + " | ".join(str(cell) for cell in row) + " |\n" for row in rows(chosen, values, recorded))
        tables.append(f"### {title}\n\n{heading}{body}")
    return "\n".join(tables)


def load_now():
    """The last minute's load average, to one decimal, or None where the system has none."""
    try:
        return round(os.getloadavg()[0], 1)
    except (AttributeError, OSError):
        return None


def record(budgets, values, runs=1, load=None):
    """Writes each value into budgets.json's "measured", with the machine, the commit, the date, the load average
    when measuring started and the processes each value is the median of. load is that average (load_now() when
    measuring started); without one, it is read now."""
    where, which, when = machine(), commit(), datetime.date.today().isoformat()
    busy = load if load is not None else load_now()
    for target in budgets["targets"]:
        value, source = values[target["id"]]
        if value is not None:
            rounded = round(value, 3) if isinstance(value, float) else value
            target["measured"] = {"value": rounded, "from": source, "machine": where, "commit": which, "date": when,
                                  "load": busy, "runs": runs}
    with open(BUDGETS, "w", encoding="utf-8") as file:
        file.write(json.dumps(budgets, indent=2) + "\n")


def counted(folder):
    """What CI counted in a folder: callgrind.jsonl's results (instructions per operation), by name."""
    with open(os.path.join(folder, "callgrind.jsonl"), encoding="utf-8") as file:
        return {result["name"]: result for result in map(json.loads, filter(str.strip, file))}


def instructions(target, results):
    """A bench budget's instructions per operation in CI's results: the most of its workloads', and which one."""
    return bench_value({**target, "field": "value", "unit": "instructions"}, results)


def check(budgets, folder):
    """CI: each budget with a numeric threshold against what CI measured in a folder (callgrind.jsonl's instructions
    per operation; the tokens counted now). The failures, as lines."""
    results = counted(folder)
    tokens = None
    failures = []
    for target in budgets["targets"]:
        if not isinstance(target["ciThreshold"], (int, float)):
            continue
        if target["source"] == "tokens":
            if tokens is None:
                import tiktoken
                tokens = token_values(tiktoken.get_encoding("o200k_base"))
            value, source = tokens[target["id"]]
        else:
            value, source = instructions(target, results)
        if value is None:
            failures.append(f"{target['id']}: not measured in {folder}")
        elif value > target["ciThreshold"]:
            failures.append(f"{target['id']}: {value:,.0f} ({source}) above its threshold {target['ciThreshold']:,}")
        else:
            print(f"budget {target['id']}: {value:,.0f} ({source}), threshold {target['ciThreshold']:,}")
    return failures


#: The room a proposed threshold leaves above the count it is proposed from, in percent: compare.py's gate.
THRESHOLD_ROOM = 3.0

#: The fields of bench budgets that callgrind's instructions per operation can't stand for: a process's memory, and an
#: idle process's share of the processor. --propose-thresholds leaves them "pending".
UNCOUNTED_FIELDS = ("residentBytes", "processMs")


def propose_thresholds(budgets, folder):
    """The thresholds a CI run's counts set: for each bench budget whose ciThreshold is "pending" and whose recorded
    value meets its target, its workloads' most instructions per operation in the folder plus THRESHOLD_ROOM percent.
    A missed budget stays "pending": a threshold would lock a miss in as if it were the target. Lines to print: one
    per budget, the proposed ones as the "ciThreshold" line to put in budgets.json."""
    results = counted(folder)
    lines = []
    for target in budgets["targets"]:
        if target["ciThreshold"] != "pending" or target["source"] != "bench":
            continue
        if target["field"] in UNCOUNTED_FIELDS:
            lines.append(f"{target['id']}: stays \"pending\" (its field \"{target['field']}\" isn't a time: "
                         "instructions per operation can't hold it)")
            continue
        recorded = (target.get("measured") or {}).get("value")
        if not met(recorded, target):
            lines.append(f"{target['id']}: stays \"pending\" (recorded {shown(recorded, target['unit'])}, "
                         f"target {shown(target['limit'], target['unit'])})")
            continue
        value, source = instructions(target, results)
        if value is None:
            lines.append(f"{target['id']}: stays \"pending\" (none of its workloads was counted in {folder})")
            continue
        proposed = int(value * (1.0 + THRESHOLD_ROOM / 100.0) + 0.5)
        lines.append(f"{target['id']}: \"ciThreshold\": {proposed},  (from {value:,.0f} instructions, {source})")
    return lines


#: The keys every budget has, and the ones a bench budget adds.
REQUIRED = ("id", "budget", "source", "limit", "unit", "ciThreshold", "measured")
BENCH_REQUIRED = ("workloads", "field", "aggregate")
MEASURED_REQUIRED = ("value", "from", "machine", "commit", "date")


def missing_keys(target):
    """The keys a budget lacks, for its kind."""
    return [key for key in REQUIRED + (BENCH_REQUIRED if target.get("source") == "bench" else ()) if key not in target]


def source_problems(name, target):
    """A budget's source and aggregate, checked: the problems, as lines."""
    found = []
    if target["source"] not in ("bench", "tokens"):
        found.append(f"{name}: source \"{target['source']}\" is neither \"bench\" nor \"tokens\"")
    if target["source"] == "bench" and target["aggregate"] not in ("max", "median"):
        found.append(f"{name}: aggregate \"{target['aggregate']}\" is neither \"max\" nor \"median\"")
    return found


def threshold_problems(name, target):
    """A budget's ciThreshold, checked: a number, "pending" (bench only) or null with its reason."""
    threshold_value = target["ciThreshold"]
    if threshold_value is None and not target.get("ciReason"):
        return [f"{name}: a null ciThreshold needs its ciReason"]
    if threshold_value == "pending" and target["source"] != "bench":
        return [f"{name}: only a bench budget waits for a callgrind run (\"pending\")"]
    if not (threshold_value is None or threshold_value == "pending" or isinstance(threshold_value, (int, float))):
        return [f"{name}: ciThreshold is neither a number, \"pending\" nor null"]
    return []


def measured_problems(name, target):
    """A budget's recorded value, checked: it has its machine, commit and date (other keys, such as the load and the
    runs, are allowed); null when it was never recorded."""
    if target["measured"] is None:
        return []
    return [f"{name}: measured has no \"{key}\"" for key in MEASURED_REQUIRED if key not in (target["measured"] or {})]


def problems(budgets):
    """budgets.json's own checks: each budget has its keys, a known source and aggregate, a threshold that is a number,
    "pending" (bench only) or null with its reason, and a recorded value with its machine, commit and date. The
    problems, as lines."""
    found, seen = [], set()
    for index, target in enumerate(budgets.get("targets", [])):
        name = target.get("id", f"targets[{index}]")
        missing = missing_keys(target)
        found += [f"{name}: no \"{key}\"" for key in missing]
        if missing:
            continue
        if name in seen:
            found.append(f"{name}: a second budget with this id")
        seen.add(name)
        found += source_problems(name, target)
        found += threshold_problems(name, target)
        found += measured_problems(name, target)
    return found


def rule_threshold(target):
    """The ciThreshold budgets.json's note gives a token budget: its recorded value when that missed the target (a
    ratchet), its target when it met it; None without a recorded value."""
    recorded = (target.get("measured") or {}).get("value")
    if recorded is None:
        return None
    return target["limit"] if met(recorded, target) else recorded


def threshold_rule_breaks(budgets):
    """--audit: the token budgets whose numeric ciThreshold isn't the one the note's rule gives, as lines."""
    lines = []
    for target in budgets["targets"]:
        value = target["ciThreshold"]
        if target["source"] != "tokens" or not isinstance(value, (int, float)):
            continue
        expected = rule_threshold(target)
        if expected is not None and value != expected:
            verdict = "met" if met(target["measured"]["value"], target) else "missed"
            lines.append(f"{target['id']}: ciThreshold {value:,} breaks the rule: recorded "
                         f"{target['measured']['value']:,} ({verdict} against {target['limit']:,}), so {expected:,}")
    return lines


def ready_budgets(budgets):
    """--audit: the "pending" bench budgets that met their target when recorded, as lines: ready for a threshold, or
    not countable (UNCOUNTED_FIELDS)."""
    lines = []
    for target in budgets["targets"]:
        if target["source"] != "bench" or target["ciThreshold"] != "pending":
            continue
        if not met((target.get("measured") or {}).get("value"), target):
            continue
        if target["field"] in UNCOUNTED_FIELDS:
            lines.append(f"{target['id']}: met, but its field \"{target['field']}\" can't be held by instructions")
        else:
            lines.append(f"{target['id']}: met when recorded, ready for --propose-thresholds")
    return lines


def result_names(folder):
    """The names of every result in a folder's *.jsonl files."""
    names = set()
    for path in sorted(glob.glob(os.path.join(folder, "*.jsonl"))):
        with open(path, encoding="utf-8") as file:
            names.update(json.loads(line)["name"] for line in file if line.strip())
    return names


def unmatched(budgets, locks, folder):
    """--audit --from DIR: each budget workload entry and each lock workload that no result in the folder matches, as
    lines: a renamed workload would leave them measuring nothing."""
    names = result_names(folder)
    lines = [f"{target['id']}: no result in {folder} matches the workload \"{entry}\""
             for target in budgets["targets"] if target["source"] == "bench" for entry in target["workloads"]
             if not any(matches(name, entry) for name in names)]
    lines += [f"lock {lock['name']} (of {lock['of']}): no result in {folder} named \"{workload}\""
              for lock in locks for workload in dict.fromkeys((lock["name"], lock["of"])) if workload not in names]
    return lines


def audit(budgets, folder=None, locks_path=os.path.join(HERE, "locks.json")):
    """--audit: what in budgets.json (and, with a folder of results, locks.json) needs a person's look. Report only:
    the lines to print, in sections."""
    sections = [("Thresholds that break budgets.json's rule", threshold_rule_breaks(budgets)),
                ("Pending bench budgets that met their target", ready_budgets(budgets))]
    if folder:
        with open(locks_path, encoding="utf-8") as file:
            locks = json.load(file)["locks"]
        sections.append((f"Workloads that nothing in {folder} matches", unmatched(budgets, locks, folder)))
    lines = []
    for title, found in sections:
        lines += [f"{title}:"] + ([f"  {line}" for line in found] or ["  none"])
    return lines


def main():
    """budgets.py on its own: --check, --audit, or --propose-thresholds --from DIR (measuring is run.py --budgets)."""
    import argparse
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true", help="check budgets.json's entries")
    parser.add_argument("--propose-thresholds", action="store_true",
                        help="print the ciThreshold lines a CI run's counts set for the pending budgets it meets")
    parser.add_argument("--audit", action="store_true",
                        help="report the thresholds that break the rule, the budgets ready for one, and (with --from) "
                             "the budget and lock workloads no result matches")
    parser.add_argument("--from", dest="from_folder",
                        help="with --propose-thresholds: CI's measurements (callgrind.jsonl); with --audit: any results")
    args = parser.parse_args()
    budgets = load()
    if args.audit:
        print("\n".join(audit(budgets, args.from_folder)))
        return 0
    if args.propose_thresholds:
        if not args.from_folder:
            parser.error("--propose-thresholds needs --from DIR")
        print("\n".join(propose_thresholds(budgets, args.from_folder)))
        return 0
    found = problems(budgets)
    print("\n".join(found) if found else f"budgets.json: {len(budgets['targets'])} budgets, well formed")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
