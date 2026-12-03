#!/usr/bin/env python3
"""The benchmark harness's own tests: run.py's repeated and interleaved runs, compare.py's verdicts and tables, the
locks, and budgets.py's checks. No benchmark program is needed: a small script stands in for it, printing results.

    python3 tests/perf/test_harness.py
"""

import contextlib
import io
import json
import os
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import budgets  # noqa: E402
import compare  # noqa: E402
import run  # noqa: E402

#: Stands in for affrescoui_bench: each process prints the next of the values given (one per process, read from a
#: counter file), and appends its label to a log, so a test sees the order processes ran in.
FAKE_BENCH = r'''
import json, sys
counter, log, label, values = sys.argv[1], sys.argv[2], sys.argv[3], json.loads(sys.argv[4])
try:
    with open(counter) as file:
        index = int(file.read() or 0)
except FileNotFoundError:
    index = 0
with open(counter, "w") as file:
    file.write(str(index + 1))
with open(log, "a") as file:
    file.write(label + "\n")
value = values[index % len(values)]
print(json.dumps({"name": "fake/work", "value": value, "unit": "us", "runs": 5, "operations": 1,
                  "allocations": 7.0, "retainedBytes": 0.0, "minimum": value - 1, "spread": 0.01,
                  "retiredInstructions": 1000 + index}))
print(json.dumps({"name": "fake/other", "value": 2.0, "unit": "ns", "runs": 5, "operations": 1,
                  "allocations": 0.0, "retainedBytes": 0.0}))
'''


def write_results(folder, results):
    """Writes results as a folder's bench.jsonl, one per line."""
    os.makedirs(folder, exist_ok=True)
    with open(os.path.join(folder, "bench.jsonl"), "w", encoding="utf-8") as file:
        file.write("".join(json.dumps(result) + "\n" for result in results))


def result(name, value, unit="instructions", **fields):
    """One result line, as the program writes it."""
    return {"name": name, "value": value, "unit": unit, "runs": 1, "operations": 1, "allocations": 1.0,
            "retainedBytes": 0.0, **fields}


#: A saved base and head under callgrind: a grew 2% (allowed), b 5% (a regression), c shrank, d is new, e removed.
SAVED_BASE = [result("a", 1000), result("b", 1000), result("c", 1000), result("e", 1000),
              result("t", 10.0, "us", spread=0.01), result("x/tokens", 100, "tokens")]
SAVED_HEAD = [result("a", 1020), result("b", 1050), result("c", 900), result("d", 10),
              result("t", 11.0, "us", spread=0.01), result("x/tokens", 90, "tokens")]


class Folders(unittest.TestCase):
    """A temporary folder per test."""

    def setUp(self):
        """Makes the folder."""
        self.directory = tempfile.TemporaryDirectory()
        self.folder = self.directory.name

    def tearDown(self):
        """Removes it."""
        self.directory.cleanup()

    def path(self, *parts):
        """A path inside the folder."""
        return os.path.join(self.folder, *parts)

    def locks(self, locks):
        """Writes a locks.json holding these locks: its path."""
        path = self.path("locks.json")
        with open(path, "w", encoding="utf-8") as file:
            json.dump({"note": "test", "locks": locks}, file)
        return path


class CompareVerdicts(Folders):
    """compare.py gives the verdict it gave before the tables were added: only instructions are gated."""

    def compared(self, base, head, locks=()):
        """compare.py run as CI runs it: its exit status and output."""
        write_results(self.path("base"), base)
        write_results(self.path("head"), head)
        process = subprocess.run([sys.executable, os.path.join(HERE, "compare.py"), "--base", self.path("base"),
                                  "--head", self.path("head"), "--locks", self.locks(list(locks))],
                                 stdout=subprocess.PIPE, text=True)
        return process.returncode, process.stdout

    def test_saved_pair_gives_the_same_regressions(self):
        """The saved pair's regressions are the instruction counts that grew over 3%, and nothing else."""
        text, regressions = compare.report(compare.load(self.save("base", SAVED_BASE)),
                                           compare.load(self.save("head", SAVED_HEAD)), 3.0, False)
        self.assertEqual(regressions, ["b"])
        self.assertIn("| `b` | instructions | 1,000 | 1,050 | +5.00% |", text)
        self.assertIn("- `e`", text)  # measured on the base only: listed, not dropped
        self.assertIn("**1 workload(s) grew by more than 3% in instructions (the job fails):**", text)

    def save(self, name, results):
        """Writes results into a folder of the test's: its path."""
        write_results(self.path(name), results)
        return self.path(name)

    def test_timed_base_is_a_base(self):
        """A base with timed results only (run.py --base) is compared, not reported missing; an empty one is."""
        timed = [result("t", 10.0, unit="ms")]
        text, _ = compare.report(compare.load(self.save("base", timed)), compare.load(self.save("head", timed)), 3.0,
                                 False)
        self.assertNotIn("The base has no benchmark results", text)
        text, _ = compare.report({}, compare.load(self.save("head", timed)), 3.0, False)
        self.assertIn("The base has no benchmark results", text)

    def test_four_percent_more_instructions_fails(self):
        """A 4% growth in instructions fails the job; 3% exactly doesn't."""
        status, output = self.compared([result("w", 1000)], [result("w", 1040)])
        self.assertEqual(status, 1)
        self.assertIn("::error title=Benchmarks::w grew by more than 3% in instructions", output)
        status, _ = self.compared([result("w", 1000)], [result("w", 1030)])
        self.assertEqual(status, 0)

    def test_times_and_counts_are_reported_only(self):
        """A time 50% slower and twice the hardware's instructions are reported, never failed."""
        base = [result("t", 10.0, "us", retiredInstructions=100)]
        head = [result("t", 15.0, "us", retiredInstructions=200, allocations=2.0)]
        status, output = self.compared(base, head)
        self.assertEqual(status, 0)
        self.assertIn("#### Instructions retired (hardware counter; report only)", output)
        self.assertIn("| `t` | retiredInstructions | 100 | 200 | +100.00% |", output)
        self.assertIn("| `t` | allocations | 1 | 2 | +100.00% |", output)
        self.assertIn("| +50.00% | yes |", output)

    def test_unknown_fields_are_ignored(self):
        """Fields a later harness adds don't change the verdict."""
        status, _ = self.compared([result("w", 1000, someday=1)], [result("w", 1010, someday=2)])
        self.assertEqual(status, 0)


class BeyondNoise(unittest.TestCase):
    """A change in time is marked beyond noise over max(3%, twice the larger spread)."""

    def test_the_floor(self):
        """Without a spread, the edge is 3%, either way."""
        self.assertFalse(compare.beyond_noise({}, {}, 3.0))
        self.assertTrue(compare.beyond_noise({}, {}, 3.01))
        self.assertTrue(compare.beyond_noise({}, {}, -3.01))
        self.assertFalse(compare.beyond_noise({}, {}, None))

    def test_twice_the_larger_spread(self):
        """A 2% spread on either side, by runs or by processes, moves the edge to 4%."""
        quiet, noisy = {"spread": 0.005}, {"processSpread": 0.02}
        self.assertFalse(compare.beyond_noise(noisy, quiet, 4.0))
        self.assertTrue(compare.beyond_noise(quiet, noisy, 4.01))
        self.assertFalse(compare.beyond_noise({"spread": 0.02}, None, 3.99))


class Locks(Folders):
    """locks.json's gains can't drop silently."""

    LOCK = {"name": "small", "of": "large", "atMost": 0.5, "why": "test"}

    def test_a_renamed_workload_fails(self):
        """The base measured both workloads and the head lacks one: the lock breaks."""
        base = {"small": result("small", 1.0, "us"), "large": result("large", 10.0, "us")}
        head = {"renamed": result("renamed", 1.0, "us"), "large": result("large", 10.0, "us")}
        table, broken = compare.check_locks(head, self.locks([self.LOCK]), base)
        self.assertEqual(len(broken), 1)
        self.assertIn("measured on the base but not on the head", broken[0])
        self.assertIn("not measured", table)

    def test_missing_on_both_sides_is_listed_only(self):
        """Neither side measured it (a workload CI skips): listed as not measured, not broken."""
        head = {"large": result("large", 10.0, "us")}
        table, broken = compare.check_locks(head, self.locks([self.LOCK]), {})
        self.assertEqual(broken, [])
        self.assertIn("| `small` | `large` | not measured | 0.5 | test |", table)
        self.assertEqual(compare.check_locks(head, self.locks([self.LOCK]))[1], [])  # no base: as before

    def test_allocations_field(self):
        """A lock on allocations compares allocations, whatever the units of time."""
        lock = {**self.LOCK, "field": "allocations"}
        head = {"small": result("small", 1.0, "ms", allocations=6.0), "large": result("large", 1.0, "us",
                                                                                      allocations=10.0)}
        _, broken = compare.check_locks(head, self.locks([lock]))
        self.assertEqual(len(broken), 1)
        head["small"]["allocations"] = 5.0
        table, broken = compare.check_locks(head, self.locks([lock]))
        self.assertEqual(broken, [])
        self.assertIn("| `small` (allocations) | `large` | 0.500 |", table)

    def test_value_needs_the_same_unit(self):
        """A lock on the value of two workloads in different units is skipped, as before."""
        head = {"small": result("small", 1.0, "ms"), "large": result("large", 1.0, "us")}
        table, broken = compare.check_locks(head, self.locks([self.LOCK]))
        self.assertEqual(broken, [])
        self.assertNotIn("`small`", table)


class Repeated(Folders):
    """run.py's --repeat and --base, with a script standing in for the program."""

    def command(self, label, values):
        """The fake program's command line: its counter and log in the test's folder."""
        script = self.path("fake_bench.py")
        with open(script, "w", encoding="utf-8") as file:
            file.write(FAKE_BENCH)
        return [sys.executable, script, self.path(label + ".count"), self.path("order.log"), label, json.dumps(values)]

    def test_median_and_spread_of_processes(self):
        """Three processes giving 10, 30 and 20: the value is 20, the spread (30 - 10) / 20."""
        out = self.path("one", "bench.jsonl")
        with contextlib.redirect_stderr(io.StringIO()):
            run.main(["--repeat", "3", "--out", out], head_command=self.command("head", [10.0, 30.0, 20.0]))
        results = compare.load(self.path("one"))
        work = results["fake/work"]
        self.assertEqual(work["value"], 20.0)
        self.assertEqual(work["processes"], 3)
        self.assertEqual(work["processSpread"], 1.0)
        self.assertEqual(work["allocations"], 7.0)
        self.assertEqual(work["retiredInstructions"], 1001)
        self.assertEqual(work["minimum"], 9.0)
        self.assertEqual(results["fake/other"]["processSpread"], 0.0)

    def test_base_and_head_alternate(self):
        """--base runs B H B H, and writes each side where compare.py reads it, with the machine record."""
        with contextlib.redirect_stderr(io.StringIO()):
            run.main(["--repeat", "2", "--base", "unused", "--out", self.path("out")],
                     head_command=self.command("head", [5.0]), base_command=self.command("base", [6.0]))
        with open(self.path("order.log"), encoding="utf-8") as file:
            self.assertEqual(file.read().split(), ["base", "head", "base", "head"])
        self.assertEqual(compare.load(self.path("out", "base"))["fake/work"]["value"], 6.0)
        self.assertEqual(compare.load(self.path("out", "head"))["fake/work"]["value"], 5.0)
        with open(self.path("out", "machine.json"), encoding="utf-8") as file:
            machine = json.load(file)
        self.assertEqual(set(machine), {"machine", "cores", "commit", "processes", "loadBefore", "started",
                                        "loadAfter", "ended"})
        self.assertEqual(machine["processes"], 2)

    def test_a_folder_as_out(self):
        """--out ending in a separator writes bench.jsonl inside it."""
        with contextlib.redirect_stderr(io.StringIO()):
            run.main(["--out", self.path("folder") + os.sep], head_command=self.command("head", [1.0]))
        self.assertIn("fake/work", compare.load(self.path("folder")))

    def test_callgrind_is_refused(self):
        """Callgrind's counts are exact: --repeat and --base refuse it."""
        for extra in (["--repeat", "2"], ["--base", "x", "--out", "y"]):
            with self.assertRaises(SystemExit), contextlib.redirect_stderr(io.StringIO()):
                run.parse_arguments(["--callgrind"] + extra)

    def test_one_run_is_unchanged(self):
        """The median of one process is that process's results, as they are."""
        one = {"w": result("w", 3.0, "us")}
        self.assertIs(budgets.median_results([one]), one)


class Budgets(unittest.TestCase):
    """budgets.py's own checks, on budgets.json and on made-up entries."""

    def bench_budget(self, **fields):
        """A well-formed bench budget, with some fields replaced."""
        return {"id": "b", "budget": "B", "source": "bench", "limit": 2.0, "unit": "ms", "ciThreshold": "pending",
                "measured": {"value": 1.0, "from": "w", "machine": "m", "commit": "c", "date": "d"},
                "workloads": ["w"], "field": "value", "aggregate": "max", **fields}

    def test_the_repository_budgets_are_well_formed(self):
        """budgets.json passes --check."""
        self.assertEqual(budgets.problems(budgets.load()), [])

    def test_load_and_runs_are_accepted(self):
        """A recorded value with the load and the processes it was measured with is well formed."""
        target = self.bench_budget()
        target["measured"].update(load=3.4, runs=3)
        self.assertEqual(budgets.problems({"targets": [target]}), [])

    def test_problems_are_still_found(self):
        """Each kind of problem is still reported, with its message."""
        broken = [self.bench_budget(aggregate="mean"), self.bench_budget(id="c", ciThreshold=None),
                  self.bench_budget(id="d", measured={"value": 1.0})]
        found = budgets.problems({"targets": broken})
        self.assertEqual(found[0], "b: aggregate \"mean\" is neither \"max\" nor \"median\"")
        self.assertEqual(found[1], "c: a null ciThreshold needs its ciReason")
        self.assertIn("d: measured has no \"machine\"", found)

    def test_memory_budgets_get_no_instruction_threshold(self):
        """--propose-thresholds leaves a memory budget pending, and says why."""
        target = self.bench_budget(field="residentBytes", unit="bytes", limit=10, workloads=["w"])
        with tempfile.TemporaryDirectory() as folder:
            with open(os.path.join(folder, "callgrind.jsonl"), "w", encoding="utf-8") as file:
                file.write(json.dumps(result("w", 1000)) + "\n")
            lines = budgets.propose_thresholds({"targets": [target, self.bench_budget(id="t")]}, folder)
        self.assertIn("isn't a time", lines[0])
        self.assertEqual(lines[1], "t: \"ciThreshold\": 1030,  (from 1,000 instructions, w)")

    def test_audit_finds_the_thresholds_off_the_rule(self):
        """A missed token budget whose threshold isn't its recorded value is reported; a met one at its target isn't."""
        missed = {"id": "outline", "source": "tokens", "limit": 600, "unit": "tokens", "ciThreshold": 1272,
                  "measured": {"value": 9164}}
        kept = {**missed, "id": "kept", "ciThreshold": 600, "measured": {"value": 500}}
        lines = budgets.threshold_rule_breaks({"targets": [missed, kept]})
        self.assertEqual(lines, ["outline: ciThreshold 1,272 breaks the rule: recorded 9,164 (missed against 600), "
                                 "so 9,164"])

    def test_audit_of_unmatched_names(self):
        """--audit --from lists a budget workload and a lock workload that no result matches."""
        with tempfile.TemporaryDirectory() as folder:
            write_results(folder, [result("w/1", 1.0), result("large", 1.0)])
            lines = budgets.unmatched({"targets": [self.bench_budget(workloads=["w/", "gone"])]},
                                      [{"name": "small", "of": "large"}], folder)
        self.assertEqual(lines, [f"b: no result in {folder} matches the workload \"gone\"",
                                 f"lock small (of large): no result in {folder} named \"small\""])


if __name__ == "__main__":
    unittest.main()
