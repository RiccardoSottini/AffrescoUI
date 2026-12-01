#!/usr/bin/env python3
"""Runs affrescoui_bench and writes its results, one JSON object per line (tests/perf/README.md).

    python3 tests/perf/run.py                          # wall clock, every workload
    python3 tests/perf/run.py --only update,frame      # some of them
    python3 tests/perf/run.py --callgrind --skip frame # instruction counts (Linux, valgrind installed)
    python3 tests/perf/run.py --callgrind --only update --annotate update/400 --out out/perf.jsonl

With --callgrind, the program runs under callgrind with instrumentation off, and turns it on only for each workload's
measured run; each run's counts are dumped under the workload's name. The value becomes the instructions per
operation. Instruction counts barely change from run to run, so CI compares them instead of the wall clock.
With --annotate a,b as well, the callgrind output of those workloads is kept beside the results (or in the current
folder without --out), with `callgrind_annotate --inclusive=yes` of each: where the instructions went, per function.

With --repeat N, the program runs N times, one process after another, and each workload's value (and allocations,
retainedBytes, retiredInstructions) is the median of the processes': "processes" says how many, "processSpread" how
much they differed ((max - min) / median). With --base DIR as well (a build folder holding another affrescoui_bench),
the base and the head run alternately, B H B H ..., N times each, so both see the same moments of a busy machine; --out
is then a folder, and gets base/bench.jsonl and head/bench.jsonl for compare.py. Either way, machine.json beside the
results records the cores, the load average before and after, the machine and the commit, and a load above a quarter
of the cores is warned about on stderr: the wall clock means little then, the counts (retiredInstructions,
allocations) still do.

With --budgets, it measures the budgets of BENCHMARKS.md instead (budgets.py, budgets.json): --markdown prints their
tables, --record writes the values into budgets.json, and --from DIR checks CI's measurements in DIR against the
thresholds, failing above one.
"""

import argparse
import datetime
import glob
import json
import os
import shutil
import statistics
import subprocess
import sys
import tempfile

os.environ.setdefault("AFFRESCOUI_HIDDEN", "1")  # its programs never show a window (CONTRIBUTING.md); =0 shows them

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
import budgets  # noqa: E402  (tests/perf/budgets.py: the machine and commit records, the median of repeated runs)


def bench_arguments(args):
    """The options passed through to affrescoui_bench."""
    passed = []
    for name in ("only", "skip", "runs", "scaling"):
        value = getattr(args, name)
        if value is not None:
            passed += ["--" + name, str(value)]
    return passed


def read_results(text):
    """The JSON objects of the program's output, one per line, by name, in order."""
    results = {}
    for line in text.splitlines():
        if line.strip():
            result = json.loads(line)
            results[result["name"]] = result
    return results


def read_dumps(prefix):
    """Instructions per dump, by the name it was dumped under ("Client Request: <name>")."""
    counts = {}
    for path in glob.glob(prefix + "*"):
        name, total = None, None
        with open(path, encoding="utf-8") as dump:
            for line in dump:
                if line.startswith("desc: Trigger: Client Request:"):
                    name = line.split(":", 3)[3].strip()
                elif line.startswith(("summary:", "totals:")):
                    total = int(line.split()[1])
        if name is not None and total is not None:
            counts[name] = total
    return counts


def dump_name(path):
    """The workload a dump was written for ("Client Request: <name>"), or None."""
    with open(path, encoding="utf-8") as dump:
        for line in dump:
            if line.startswith("desc: Trigger: Client Request:"):
                return line.split(":", 3)[3].strip()
    return None


def keep_annotated(prefix, names, folder):
    """Copies the dumps of the named workloads into a folder, each with callgrind_annotate's inclusive counts beside
    it: "<name>.callgrind" and "<name>.annotate.txt", the name's slashes as underscores."""
    os.makedirs(folder, exist_ok=True)
    found = set()
    for path in glob.glob(prefix + "*"):
        name = dump_name(path)
        if name not in names:
            continue
        found.add(name)
        base = os.path.join(folder, name.replace("/", "_"))
        shutil.copyfile(path, base + ".callgrind")
        with open(base + ".annotate.txt", "w", encoding="utf-8") as out:
            subprocess.run(["callgrind_annotate", "--inclusive=yes", base + ".callgrind"], stdout=out, check=True)
    for name in sorted(set(names) - found):
        print(f"run.py: no callgrind output for {name}, so nothing to annotate", file=sys.stderr)


def run_callgrind(bench, passed, annotate=(), folder="."):
    """Runs the program under callgrind: its results, with the value replaced by instructions per operation. The
    workloads named in annotate keep their output, annotated, in folder (keep_annotated())."""
    with tempfile.TemporaryDirectory() as directory:
        prefix = os.path.join(directory, "callgrind.out")
        command = ["valgrind", "--tool=callgrind", "--instr-atstart=no", "--callgrind-out-file=" + prefix,
                   bench, "--callgrind"] + passed
        process = subprocess.run(command, stdout=subprocess.PIPE, text=True)
        results = read_results(process.stdout)
        counts = read_dumps(prefix)
        if annotate:
            keep_annotated(prefix, list(annotate), folder)
    for name, result in results.items():
        if name not in counts:
            sys.exit(f"run.py: callgrind wrote no counts for {name}")
        result.update(value=round(counts[name] / result["operations"]), unit="instructions")
    return results, process.returncode


def run_budgets(args, bench):
    """--budgets: measures the budgets (or checks a folder of CI's measurements against them) and prints them."""
    loaded = budgets.load()
    if args.from_folder:
        failures = budgets.check(loaded, args.from_folder)
        for failure in failures:
            print("BUDGET EXCEEDED " + failure)
        sys.exit(1 if failures else 0)
    load = budgets.load_now()  # at the start: what the measurements ran beside
    values = budgets.measure(loaded, bench, args.repeat)
    if args.record:
        budgets.record(loaded, values, args.repeat, load)
    if args.markdown:
        sys.stdout.write(budgets.markdown(loaded, values))
    else:
        for row in budgets.rows(loaded, values):
            print("  ".join(str(cell) for cell in row))


def run_once(command, passed):
    """One process of the program: its results by name, and its exit status."""
    process = subprocess.run(command + passed, stdout=subprocess.PIPE, text=True)
    return read_results(process.stdout), process.returncode


def run_repeated(command, passed, repeat):
    """The program run repeat times, one process after another: each workload's median over the processes
    (budgets.median_results()), and the worst exit status."""
    runs, status = [], 0
    for _ in range(repeat):
        results, code = run_once(command, passed)
        runs.append(results)
        status = status or code
    return budgets.median_results(runs), status


def run_interleaved(base_command, head_command, passed, repeat):
    """A base and a head, run alternately (B H B H ...), repeat times each: the base's merged results, the head's,
    and the worst exit status. Alternating spreads a busy machine's slow moments over both sides alike."""
    base_runs, head_runs, status = [], [], 0
    for _ in range(repeat):
        for runs, command in ((base_runs, base_command), (head_runs, head_command)):
            results, code = run_once(command, passed)
            runs.append(results)
            status = status or code
    return budgets.median_results(base_runs), budgets.median_results(head_runs), status


def load_average():
    """The one-, five- and fifteen-minute load averages, rounded, or None where the system has none."""
    try:
        return [round(value, 2) for value in os.getloadavg()]
    except (AttributeError, OSError):
        return None


def warn_if_busy():
    """Warns on stderr when the last minute's load is over a quarter of the cores: times are noisy then."""
    load, cores = load_average(), os.cpu_count() or 1
    if load and load[0] > cores / 4:
        print(f"run.py: the machine is busy (load {load[0]:g} on {cores} cores): compare the counts "
              "(retiredInstructions, allocations), not the times", file=sys.stderr)


def write_machine(folder, record):
    """Writes the machine record (machine_record()) as machine.json in a folder."""
    os.makedirs(folder, exist_ok=True)
    with open(os.path.join(folder, "machine.json"), "w", encoding="utf-8") as out:
        out.write(json.dumps(record, indent=2) + "\n")


def machine_record(repeat):
    """What the runs were measured on, before they start: the processor and system, the cores, the commit, the load
    and the time. Nothing that names a person or a path (budgets.machine())."""
    return {"machine": budgets.machine(), "cores": os.cpu_count(), "commit": budgets.commit(), "processes": repeat,
            "loadBefore": load_average(), "started": datetime.datetime.now(datetime.timezone.utc).isoformat(
                timespec="seconds")}


def finish_machine(record):
    """The machine record once the runs are over: the load and the time after them added."""
    return {**record, "loadAfter": load_average(),
            "ended": datetime.datetime.now(datetime.timezone.utc).isoformat(timespec="seconds")}


def write_results(results, path):
    """Writes results, one JSON object per line, to a file (its folder made), or to stdout without one."""
    lines = "".join(json.dumps(result) + "\n" for result in results.values())
    if not path:
        sys.stdout.write(lines)
        return
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, "w", encoding="utf-8") as out:
        out.write(lines)


def parse_arguments(argv=None):
    """The command line's options."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--build", default=os.path.join(ROOT, "build"), help="the build directory")
    parser.add_argument("--only", help="workloads whose names start with one of these (comma-separated)")
    parser.add_argument("--skip", help="leave out the workloads whose names start with one of these")
    parser.add_argument("--runs", type=int, help="measured runs for every workload, instead of each one's own")
    parser.add_argument("--scaling", choices=("small", "large"), help="the scaling workloads instead (scaling.py)")
    parser.add_argument("--callgrind", action="store_true", help="count instructions with callgrind")
    parser.add_argument("--annotate", help="with --callgrind: keep and annotate these workloads' output (comma-separated)")
    parser.add_argument("--repeat", type=int, default=1,
                        help="run the program this many times: the median per workload")
    parser.add_argument("--base", help="a base build folder: run it and --build alternately (needs --out, a folder)")
    parser.add_argument("--out", help="write the results here instead of to stdout")
    parser.add_argument("--budgets", action="store_true", help="measure the budgets of BENCHMARKS.md (budgets.json)")
    parser.add_argument("--markdown", action="store_true", help="with --budgets: print BENCHMARKS.md's tables")
    parser.add_argument("--record", action="store_true", help="with --budgets: write the values into budgets.json")
    parser.add_argument("--from", dest="from_folder", help="with --budgets: check CI's measurements in this folder")
    args = parser.parse_args(argv)
    if args.repeat < 1:
        parser.error("--repeat needs a number of 1 or more")
    if args.callgrind and (args.repeat > 1 or args.base):
        parser.error("--repeat and --base measure the wall clock: callgrind's counts are exact, one process is enough")
    if args.base and not args.out:
        parser.error("--base needs --out, a folder for base/bench.jsonl and head/bench.jsonl")
    if args.annotate and not args.callgrind:
        sys.exit("run.py: --annotate needs --callgrind")
    return args


def bench_in(build):
    """The program in a build folder: exits with how to build it when it isn't there."""
    bench = os.path.join(build, "affrescoui_bench")
    if not os.path.exists(bench):
        sys.exit(f"run.py: no {bench}: configure with -DAFFRESCOUI_BUILD_BENCHMARKS=ON and build affrescoui_bench")
    return bench


def run_compared(args, base_command, head_command):
    """--base: the base and the head alternately, written to <out>/base and <out>/head with the machine record."""
    record = machine_record(args.repeat)
    write_machine(args.out, record)
    warn_if_busy()
    base, head, status = run_interleaved(base_command, head_command, bench_arguments(args), args.repeat)
    write_results(base, os.path.join(args.out, "base", "bench.jsonl"))
    write_results(head, os.path.join(args.out, "head", "bench.jsonl"))
    write_machine(args.out, finish_machine(record))
    return status


def results_file(out):
    """Where --out writes one build's results: the file named, or bench.jsonl in it when it names a folder (an existing
    one, or a path ending in a separator)."""
    if out and (out.endswith(("/", os.sep)) or os.path.isdir(out)):
        return os.path.join(out, "bench.jsonl")
    return out


def run_single(args, command):
    """One build: once, N times with --repeat, or under callgrind; its results written to --out or stdout."""
    passed = bench_arguments(args)
    args.out = results_file(args.out)
    folder = os.path.dirname(os.path.abspath(args.out)) if args.out else os.getcwd()
    if args.callgrind:
        annotate = args.annotate.split(",") if args.annotate else []
        results, status = run_callgrind(command[0], passed, annotate, folder)
        write_results(results, args.out)
        return status
    record = machine_record(args.repeat)
    if args.out:
        write_machine(folder, record)
    warn_if_busy()
    results, status = run_repeated(command, passed, args.repeat) if args.repeat > 1 else run_once(command, passed)
    write_results(results, args.out)
    if args.out:
        write_machine(folder, finish_machine(record))
    return status


def main(argv=None, head_command=None, base_command=None):
    """Reads the options and runs. head_command and base_command replace the programs of --build and --base (the
    harness's own tests pass a script that prints results)."""
    args = parse_arguments(argv)
    if args.budgets and args.from_folder:
        run_budgets(args, os.path.join(args.build, "affrescoui_bench"))
    head_command = head_command or [bench_in(args.build)]
    if args.budgets:
        return run_budgets(args, head_command[0])
    if args.base:
        status = run_compared(args, base_command or [bench_in(args.base)], head_command)
    else:
        status = run_single(args, head_command)
    if status != 0:
        sys.exit(f"run.py: affrescoui_bench failed (exit status {status})")
    return 0


if __name__ == "__main__":
    main()
