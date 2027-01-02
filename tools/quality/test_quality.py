"""Unit tests for the quality tools: `tools/quality/run.sh test`, or with lizard installed:
python3 -m unittest discover -s tools/quality
"""

import argparse
import contextlib
import io
import json
import os
import re
import subprocess
import tempfile
import unittest

import changes
import coverage
import directions
import functions
import generalism
import quality
import tidy

LIMITS = {"length": 10, "complexity": 3}


def function_text(name, branches, parameters="int value"):
    """A C++ function with `branches` ifs (complexity branches + 1), one line each."""
    lines = [f"int {name}({parameters}) {{", "\tint total = 0;"]
    lines += [f"\tif(value == {i}) total += {i};" for i in range(branches)]
    return "\n".join(lines + ["\treturn total;", "}", ""])


def changed(path, ranges, base_path="same"):
    """A ChangedFile with the given changed line ranges."""
    file = changes.ChangedFile(path, path if base_path == "same" else base_path)
    file.ranges = ranges
    return file


def run_gate(head, base, ranges):
    """The function gate on one file, a.cpp, from its base and head texts."""
    file = changed("a.cpp", ranges, "same" if base is not None else None)
    return functions.gate([file], lambda path: head, lambda path: base, LIMITS)


class FunctionGateTest(unittest.TestCase):
    """functions.gate: what fails and what is only noted."""

    def test_a_new_function_over_the_limits_fails(self):
        failures, notes = run_gate(function_text("probe", 12), None, [(1, 3)])
        self.assertEqual(len(failures), 1)
        self.assertIn("probe is 16 lines (limit 10) and complexity 13 (limit 3): new", failures[0][1])
        self.assertEqual(notes, [])

    def test_a_small_function_passes(self):
        self.assertEqual(run_gate(function_text("small", 1), None, [(1, 5)]), ([], []))

    def test_an_untouched_function_over_the_limits_passes(self):
        text = function_text("small", 1) + function_text("big", 12)
        self.assertEqual(run_gate(text, text, [(1, 2)]), ([], []))

    def test_an_old_function_that_did_not_grow_is_only_noted(self):
        base = function_text("big", 12)
        head = base.replace("int total = 0;", "int total = 0; // a comment")
        failures, notes = run_gate(head, base, [(2, 2)])
        self.assertEqual(failures, [])
        self.assertIn("already over before, not worse", notes[0][1])

    def test_an_old_function_that_grew_fails(self):
        failures, _ = run_gate(function_text("big", 13), function_text("big", 12), [(15, 15)])
        self.assertIn("big is 17 lines (limit 10) and complexity 14 (limit 3): was 16 lines and complexity 13",
                      failures[0][1])

    def test_a_function_whose_parameters_changed_is_matched_by_name(self):
        head = function_text("big", 12, "int value, int more")
        failures, notes = run_gate(head, function_text("big", 12), [(1, 1)])
        self.assertEqual((len(failures), len(notes)), (0, 1))

    def test_a_new_overload_of_an_old_function_is_new(self):
        base = function_text("big", 12)
        head = base + function_text("big", 12, "long value")
        failures, notes = run_gate(head, base, [(17, 32)])
        self.assertEqual(len(notes), 0)
        self.assertIn("big is 16 lines (limit 10) and complexity 13 (limit 3): new", failures[0][1])

    def test_a_function_moved_out_of_a_removed_file_is_compared_with_what_it_was(self):
        base = function_text("big", 12)
        head = base.replace("int total = 0;", "int total = 0; // a comment")
        file = changed("b.cpp", [(1, 16)], None)
        failures, notes = functions.gate([file], lambda path: head, lambda path: base if path == "a.cpp" else None,
                                         LIMITS, ["a.cpp"])
        self.assertEqual((len(failures), len(notes)), (0, 1))
        grown = function_text("big", 13)
        failures, _ = functions.gate([file], lambda path: grown, lambda path: base if path == "a.cpp" else None,
                                     LIMITS, ["a.cpp"])
        self.assertIn("was 16 lines and complexity 13", failures[0][1])


class TidyTest(unittest.TestCase):
    """tidy.parse and tidy.counts."""

    def test_a_finding_is_parsed_relative_to_the_root(self):
        root = os.path.realpath(tempfile.gettempdir())
        line = f"{root}/modules/shared/vcs/src/A.cpp:12:3: warning: do not do this [bugprone-x,cert-y]"
        finding = tidy.parse(line, root, ["modules"])
        self.assertEqual(finding, {"file": "modules/shared/vcs/src/A.cpp", "line": 12, "column": 3, "check": "bugprone-x",
                                   "message": "do not do this", "module": "vcs"})

    def test_lines_outside_the_sources_are_ignored(self):
        root = os.path.realpath(tempfile.gettempdir())
        self.assertIsNone(tidy.parse(f"{root}/build/_deps/j.hpp:1:1: warning: x [misc-y]", root, ["modules"]))
        self.assertIsNone(tidy.parse("12 warnings generated.", root, ["modules"]))

    def test_a_header_is_given_every_folder_the_build_includes_from(self):
        with tempfile.TemporaryDirectory() as build:
            with open(os.path.join(build, "compile_commands.json"), "w") as file:
                json.dump([{"directory": "/b", "file": "a.cpp", "command": "c++ -I/x -isystem /y -Irelative -c a.cpp"},
                           {"directory": "/b", "file": "b.cpp", "arguments": ["c++", "-isystem/z", "-I", "/x", "b.cpp"]}], file)
            self.assertEqual(tidy.include_arguments(build), ["--extra-arg=-I/x", "--extra-arg=-I/y",
                                                             "--extra-arg=-I/b/relative", "--extra-arg=-I/z"])
        self.assertEqual(tidy.include_arguments(tempfile.gettempdir()), [])

    def test_a_clang_tidy_that_crashes_is_a_failure(self):
        with tempfile.TemporaryDirectory() as root:
            crashing = os.path.join(root, "clang-tidy")
            with open(crashing, "w") as file:
                file.write("#!/bin/sh\nkill -SEGV $$\n")  # dies by a signal, printing nothing
            os.chmod(crashing, 0o755)
            findings, failures = tidy.run(crashing, root, root, ["modules/A.cpp"], ["modules"], 1, {})
        self.assertEqual(findings, [])
        self.assertEqual(failures, [("modules/A.cpp", "clang-tidy exited with status -11")])

    def test_only_the_findings_on_the_changed_lines_are_kept(self):
        with tempfile.TemporaryDirectory() as root:
            root = os.path.realpath(root)
            fake = os.path.join(root, "clang-tidy")
            with open(fake, "w") as file:
                file.write(f"#!/bin/sh\necho '{root}/modules/A.cpp:3:1: warning: x [misc-a]'\n"
                           f"echo '{root}/modules/A.cpp:9:1: warning: y [misc-b]'\n"
                           f"echo '{root}/modules/B.hpp:3:1: warning: z [misc-c]'\n")
            os.chmod(fake, 0o755)
            findings, failures = tidy.run(fake, root, root, ["modules/A.cpp"], ["modules"], 1,
                                          {"modules/A.cpp": [(2, 4)]})
            self.assertEqual([(f["file"], f["line"]) for f in findings], [("modules/A.cpp", 3)])
            everything, _ = tidy.run(fake, root, root, ["modules/A.cpp"], ["modules"], 1)
            self.assertEqual(len(everything), 3)
        self.assertEqual(failures, [])

    def test_a_change_to_many_files_runs_clang_tidy_with_short_arguments(self):
        with tempfile.TemporaryDirectory() as root:
            fake = os.path.join(root, "clang-tidy")
            with open(fake, "w") as file:
                file.write("#!/bin/sh\nexit 0\n")
            os.chmod(fake, 0o755)
            lines = {f"modules/m/src/File{n}.cpp": [(k, k) for k in range(1, 400, 2)] for n in range(2000)}
            findings, failures = tidy.run(fake, root, root, ["modules/m/src/File0.cpp"], ["modules"], 1, lines)
        self.assertEqual((findings, failures), ([], []))

    def test_a_source_the_platform_does_not_build_is_not_given_to_clang_tidy(self):
        changed = ["modules/r/src/Win32.cpp", "modules/r/src/Desktop.hpp", "modules/r/src/Other.cpp"]
        self.assertEqual(tidy.unbuilt(changed, ["modules/r/src/Other.cpp"]), ["modules/r/src/Win32.cpp"])

    def test_a_header_of_a_folder_the_platform_does_not_build_is_left_out_too(self):
        with tempfile.TemporaryDirectory() as root:
            for name in ("sdl/Sdl.cpp", "sdl/Sdl.hpp", "gl/Gl.cpp", "gl/Gl.hpp", "gl/Win32.cpp", "api/Api.hpp"):
                os.makedirs(os.path.join(root, os.path.dirname(name)), exist_ok=True)
                open(os.path.join(root, name), "w").close()
            changed = ["api/Api.hpp", "gl/Gl.hpp", "gone/Gone.hpp", "sdl/Sdl.hpp"]
            self.assertEqual(tidy.unbuilt(changed, ["gl/Gl.cpp"], root), ["sdl/Sdl.hpp"])

    def test_a_path_is_outside_the_root_only_under_a_real_parent(self):
        with tempfile.TemporaryDirectory() as folder:
            root = os.path.join(folder, "root")
            self.assertEqual(tidy.relative(os.path.join(root, "..cache", "a.cpp"), root), "..cache/a.cpp")
            self.assertEqual(tidy.relative(os.path.join(root, "..", "a.cpp"), root), None)
            self.assertEqual(tidy.relative(folder, root), None)
            self.assertEqual(tidy.relative(os.path.join(root, "modules", "a.cpp"), root), "modules/a.cpp")

    def test_the_compilation_database_is_read_once_while_it_stays_the_same(self):
        with tempfile.TemporaryDirectory() as build:
            database = os.path.join(build, "compile_commands.json")
            with open(database, "w", encoding="utf-8") as file:
                json.dump([{"directory": build, "file": "modules/a.cpp", "command": "c++ -I/x -c modules/a.cpp"}], file)
            tidy.read_database.cache_clear()
            self.assertEqual(tidy.translation_units(build, build, ["modules"]), ["modules/a.cpp"])
            self.assertEqual(tidy.include_arguments(build), ["--extra-arg=-I/x"])
            self.assertEqual((tidy.read_database.cache_info().misses, tidy.read_database.cache_info().hits), (1, 1))
            with open(database, "w", encoding="utf-8") as file:  # rewritten: another size, so read again
                json.dump([{"directory": build, "file": "modules/b.cpp", "command": "c++ -I/y -c modules/b.cpp"}], file)
            self.assertEqual(tidy.translation_units(build, build, ["modules"]), ["modules/b.cpp"])
            self.assertEqual(tidy.read_database.cache_info().misses, 2)

    def test_counts_are_sorted_most_first(self):
        findings = [{"module": "vcs"}, {"module": "format"}, {"module": "format"}]
        self.assertEqual(list(tidy.counts(findings, "module").items()), [("format", 2), ("vcs", 1)])

    def test_a_part_is_k_of_n(self):
        self.assertEqual(tidy.part_number("2/4"), (2, 4))
        for text in ("0/4", "5/4", "4", "a/b", "-1/2"):
            with self.assertRaises(ValueError):
                tidy.part_number(text)

    def test_parts_put_together_are_the_whole_repository(self):
        header = {"file": "modules/a/H.hpp", "line": 3, "column": 1, "check": "misc-x", "message": "m", "module": "a"}
        own = {"file": "modules/a/B.cpp", "line": 9, "column": 2, "check": "misc-y", "message": "m", "module": "a"}
        parts = [{"commit": "abc", "units": ["modules/a/A.cpp"], "findings": [header], "failures": []},
                 {"commit": "abc", "units": ["modules/a/B.cpp"], "findings": [own, header],
                  "failures": [["modules/a/B.cpp", "error"]]}]
        findings, failures = tidy.merge(parts, ["modules/a/A.cpp", "modules/a/B.cpp"], "abc")
        self.assertEqual(findings, [own, header])  # the header's finding once, though both parts reached it
        self.assertEqual(failures, [("modules/a/B.cpp", "error")])

    def test_parts_that_do_not_cover_the_build_once_are_refused(self):
        part = {"commit": "abc", "units": ["a.cpp"], "findings": [], "failures": []}
        with self.assertRaisesRegex(ValueError, "1 files not checked by any part"):
            tidy.merge([part], ["a.cpp", "b.cpp"], "abc")
        with self.assertRaisesRegex(ValueError, "checked by more than one part"):
            tidy.merge([part, part], ["a.cpp"], "abc")
        with self.assertRaisesRegex(ValueError, "another commit"):
            tidy.merge([part], ["a.cpp"], "def")


class ScratchRepository(unittest.TestCase):
    """A git repository in a temporary folder, with one commit: modules/a.cpp and modules/b.cpp."""

    def git(self, *arguments):
        """Runs git in the scratch repository."""
        # Signing off: a developer's global commit.gpgsign would otherwise ask for a key in the middle of the tests
        subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@t", "-c", "commit.gpgsign=false", "-c",
                        "tag.gpgsign=false", *arguments], cwd=self.root, check=True, capture_output=True)

    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.root = self.directory.name
        os.makedirs(os.path.join(self.root, "modules"))
        self.git("init", "-q")
        self.write("modules/a.cpp", "one\ntwo\nthree\nfour\n")
        self.write("modules/b.cpp", "keep\n")
        self.git("add", ".")
        self.git("commit", "-q", "-m", "base")

    def tearDown(self):
        self.directory.cleanup()

    def write(self, path, text):
        """Writes a file of the scratch repository, and the folders it is in."""
        os.makedirs(os.path.dirname(os.path.join(self.root, path)), exist_ok=True)
        with open(os.path.join(self.root, path), "w") as file:
            file.write(text)


class ChangesTest(ScratchRepository):
    """changes.changed_files on a scratch repository."""

    def test_added_and_modified_lines_are_ranges_of_the_new_file(self):
        self.write("modules/a.cpp", "one\nTWO\nthree\nfour\nfive\nsix\n")
        self.write("modules/new.cpp", "x\n")
        self.write("modules/untracked.cpp", "x\n")
        self.git("add", "modules/new.cpp")  # git diff sees new files once they are added
        files = {file.path: file for file in changes.changed_files(self.root, "HEAD", ["modules"], (".cpp",))}
        self.assertEqual(files["modules/a.cpp"].ranges, [(2, 2), (5, 6)])
        self.assertEqual(files["modules/a.cpp"].base_path, "modules/a.cpp")
        self.assertEqual(files["modules/new.cpp"].base_path, None)
        self.assertNotIn("modules/b.cpp", files)
        self.assertNotIn("modules/untracked.cpp", files)

    def test_a_file_with_only_removed_lines_is_left_out(self):
        self.write("modules/a.cpp", "one\nfour\n")
        self.assertEqual(changes.changed_files(self.root, "HEAD", ["modules"], (".cpp",)), [])

    def test_removed_files_are_listed_by_their_base_paths(self):
        os.remove(os.path.join(self.root, "modules/a.cpp"))
        self.write("modules/a/split.cpp", "one\ntwo\n")
        self.git("add", "-A")
        self.assertEqual(changes.removed_files(self.root, "HEAD", ["modules"], (".cpp",)), ["modules/a.cpp"])

    def test_a_renamed_file_keeps_its_base_path(self):
        self.git("mv", "modules/a.cpp", "modules/c.cpp")
        self.write("modules/c.cpp", "one\ntwo\nthree\nfour\nfive\n")
        files = changes.changed_files(self.root, "HEAD", ["modules"], (".cpp",))
        self.assertEqual([(file.path, file.base_path, file.ranges) for file in files],
                         [("modules/c.cpp", "modules/a.cpp", [(5, 5)])])
        self.assertEqual(changes.file_at(self.root, "HEAD", "modules/a.cpp"), "one\ntwo\nthree\nfour\n")
        self.assertIsNone(changes.file_at(self.root, "HEAD", "modules/c.cpp"))

    def test_files_git_writes_in_quotes_are_judged_too(self):
        # git quotes these names, and they used to be skipped: their changes passed the gate unseen
        for name in ("modules/café.cpp", 'modules/a "b".cpp', "modules/tab\there.cpp"):
            self.write(name, "x\n")
            self.git("add", name)
        self.write("modules/a.cpp", "one\ntwo\nthree\nFOUR\n")
        self.git("mv", "modules/a.cpp", "modules/à.cpp")
        files = changes.changed_files(self.root, "HEAD", ["modules"], (".cpp",))
        self.assertEqual(sorted((file.path, file.base_path, file.ranges) for file in files),
                         [('modules/a "b".cpp', None, [(1, 1)]), ("modules/café.cpp", None, [(1, 1)]),
                          ("modules/tab\there.cpp", None, [(1, 1)]), ("modules/à.cpp", "modules/a.cpp", [(4, 4)])])

    def test_bytes_that_are_not_utf8_are_replaced(self):
        with open(os.path.join(self.root, "modules/a.cpp"), "wb") as file:
            file.write(b"one\n\xe9\n")  # a Latin-1 byte
        self.git("commit", "-q", "-am", "latin-1")
        self.write("modules/a.cpp", "one\nchanged\n")
        files = changes.changed_files(self.root, "HEAD", ["modules"], (".cpp",))
        self.assertEqual([(file.path, file.ranges) for file in files], [("modules/a.cpp", [(2, 2)])])
        self.assertEqual(changes.file_at(self.root, "HEAD", "modules/a.cpp"), "one\n�\n")


class CoverageTest(unittest.TestCase):
    """coverage.summarize: per module figures, and which files were measured."""

    def test_modules_add_up_and_unmeasured_files_are_listed(self):
        with tempfile.TemporaryDirectory() as root:
            root = os.path.realpath(root)
            for path in ("modules/shared/vcs/src/A.cpp", "modules/shared/vcs/src/B.cpp", "modules/ui/render/src/C.cpp"):
                os.makedirs(os.path.dirname(os.path.join(root, path)), exist_ok=True)
                open(os.path.join(root, path), "w").close()
            open(os.path.join(root, "modules/.DS_Store"), "w").close()  # a file, not a module

            def summary(covered, count):
                return {kind: {"covered": covered, "count": count, "percent": 100.0 * covered / count}
                        for kind in ("lines", "functions")}

            export = {"data": [{"totals": summary(3, 8), "files": [
                {"filename": f"{root}/modules/shared/vcs/src/A.cpp", "summary": summary(1, 4)},
                {"filename": f"{root}/modules/shared/vcs/include/A.hpp", "summary": summary(2, 4)}]}]}
            result = coverage.summarize(export, root)
        self.assertEqual(list(result["modules"]), ["render", "vcs"])
        vcs = result["modules"]["vcs"]
        self.assertEqual(vcs["figures"]["lines"], {"covered": 3, "count": 8, "percent": 37.5})
        self.assertEqual((vcs["measured"], vcs["unmeasured"]), (["modules/shared/vcs/src/A.cpp"], ["modules/shared/vcs/src/B.cpp"]))
        self.assertEqual(result["modules"]["render"]["figures"], {})
        self.assertIn("| render | – | – | – | 0 of 1 |", coverage.markdown(result))

    def test_the_floor_fails_a_module_or_file_below_it(self):
        result = {"modules": {"vcs": {"figures": {"lines": {"percent": 90.0}}},
                              "core": {"figures": {"lines": {"percent": 84.99}}}},
                  "files": {"modules/ui/format/src/Rules.cpp": {"lines": {"percent": 80.0}}}}
        baseline = {"modules": {"vcs": {"lines": 85}, "core": {"lines": 85}, "channel": {"lines": 85}},
                    "files": {"modules/ui/format/src/Rules.cpp": {"lines": 80}}}
        # core is below; channel isn't measured at all, so it has lost its coverage; the rest are at or above
        self.assertEqual(coverage.below_floor(result, baseline),
                         [("core", "lines", 84.99, 85), ("channel", "lines", 0.0, 85)])
        self.assertIn("**passed**", coverage.floor_markdown([], "the floor"))
        self.assertIn("`core` lines: 84.99%, the floor is 85%",
                      coverage.floor_markdown(coverage.below_floor(result, baseline), "the floor"))


class RulesFromTheBaseTest(ScratchRepository):
    """quality.rule_file: a change is judged by the rules of the commit it started from."""

    THRESHOLDS = "tools/quality/thresholds.json"

    def setUp(self):
        super().setUp()
        self.write(self.THRESHOLDS, json.dumps({"function": LIMITS}))
        self.write(".clang-tidy", "Checks: 'bugprone-*'\n")
        self.git("add", ".")
        self.git("commit", "-q", "-m", "rules")

    def test_a_change_that_loosens_a_threshold_is_still_judged_by_the_old_one(self):
        # The change makes a function far over the limits, and raises the limits to let it through
        self.write(self.THRESHOLDS, json.dumps({"function": {"length": 1000, "complexity": 1000}}))
        self.write(".clang-tidy", "Checks: '-*'\n")
        head = function_text("grown", 20)
        self.write("modules/a.cpp", head)

        limits = json.loads(quality.rule_file(self.root, "HEAD", self.THRESHOLDS))["function"]
        self.assertEqual(limits, LIMITS)
        self.assertEqual(quality.rule_file(self.root, "HEAD", ".clang-tidy"), "Checks: 'bugprone-*'\n")
        file = changed("modules/a.cpp", [(1, head.count("\n"))], None)
        too_big, _ = functions.gate([file], lambda path: head, lambda path: None, limits)
        self.assertEqual(len(too_big), 1)
        # What the change's own rules would have said
        loose = json.loads(quality.rule_file(self.root, None, self.THRESHOLDS))["function"]
        self.assertEqual(functions.gate([file], lambda path: head, lambda path: None, loose), ([], []))

    def test_a_rule_file_the_base_lacks_is_read_from_the_working_tree(self):
        self.write("tools/quality/coverage-baseline.json", "{}")
        self.assertEqual(quality.rule_file(self.root, "HEAD", "tools/quality/coverage-baseline.json"), "{}")
        self.assertIsNone(quality.rule_file(self.root, "HEAD", "tools/quality/missing.json"))


class GateTest(ScratchRepository):
    """quality.gate's setup and its GitHub annotations."""

    def test_a_gate_without_thresholds_stops_with_a_message(self):
        arguments = argparse.Namespace(base="HEAD", build=self.root, clang_tidy="clang-tidy", jobs=1)
        root, quality.ROOT = quality.ROOT, self.root  # the scratch repository has no thresholds.json at either end
        errors = io.StringIO()
        try:
            with contextlib.redirect_stderr(errors):
                self.assertEqual(quality.gate(arguments), 1)
        finally:
            quality.ROOT = root
        self.assertIn("tools/quality/thresholds.json is neither at HEAD nor in the working tree", errors.getvalue())

    def test_clang_tidy_is_given_only_the_changed_lines_that_hold_code(self):
        text = "/// @file A.\n\nint a; // b\n/* c\n   d */\nauto s = R\"x(\n// in a raw string\n)x\";\n"
        self.assertEqual(quality.code_ranges(text, [(1, 2), (3, 5), (6, 8)]), [(3, 3), (6, 8)])
        self.assertEqual(quality.code_ranges(text, [(1, 2), (4, 5)]), [])

    def test_an_annotation_escapes_its_properties_and_message(self):
        self.assertEqual(quality.annotation("modules/a,b.cpp", 3, "clang-tidy: misc-x", "50%\r\nnext: a, b"),
                         "::error file=modules/a%2Cb.cpp,line=3,title=clang-tidy%3A misc-x::50%25%0D%0Anext: a, b")


class RunScriptTest(unittest.TestCase):
    """run.sh's gate() and coverage(): each stops at its first failing step, though `all` calls them where bash
    ignores `set -e` (in a `||` list)."""

    def run_function(self, name, stubs, folder):
        """Runs one function of run.sh the way `all` does, in `folder` with `stubs` (shell code) defined first, and
        returns its exit status."""
        with open(os.path.join(quality.HERE, "run.sh"), encoding="utf-8") as file:
            script = file.read()
        function = re.search(rf"^{name}\(\) {{\n.*?^}}\n", script, re.M | re.S)[0]
        program = (f"set -euo pipefail\nroot={folder}\nhere={folder}\nbuild={folder}\nllvm={folder}\njobs=1\n"
                   f"clang_tidy=clang-tidy\n{stubs}\n{function}\nstatus=0\n{name} || status=$?\nexit $status\n")
        return subprocess.run(["bash", "-c", program], cwd=folder, capture_output=True).returncode

    def executable(self, path, text):
        """Writes a shell script that can be run."""
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as file:
            file.write("#!/bin/sh\n" + text)
        os.chmod(path, 0o755)

    def test_coverage_stops_when_the_build_or_the_tests_fail(self):
        with tempfile.TemporaryDirectory() as folder:
            marker = os.path.join(folder, "measured")
            self.executable(os.path.join(folder, "llvm-profdata"), f"touch {marker}\n")
            self.executable(os.path.join(folder, "affrescoui_unit_tests"), "exit 0\n")
            self.assertEqual(self.run_function("coverage", "cmake() { return 3; }", folder), 3)
            self.assertFalse(os.path.exists(marker))
            self.executable(os.path.join(folder, "affrescoui_unit_tests"), "exit 5\n")
            self.assertEqual(self.run_function("coverage", "cmake() { return 0; }", folder), 5)
            self.assertFalse(os.path.exists(marker))

    def test_gate_stops_when_it_has_no_base(self):
        with tempfile.TemporaryDirectory() as folder:  # not a git repository: no merge base with origin/master
            marker = os.path.join(folder, "judged")
            self.executable(os.path.join(folder, "venv", "bin", "python"), f"touch {marker}\n")
            self.assertNotEqual(self.run_function("gate", "", folder), 0)
            self.assertFalse(os.path.exists(marker))


class GeneralismCodeTest(unittest.TestCase):
    """generalism.CodeReader: which parts of C++ lines are code."""

    def code(self, *lines):
        """The code of each line, read in order."""
        reader = generalism.CodeReader()
        return [reader.code(line) for line in lines]

    def test_a_star_line_is_a_comment_only_inside_a_block(self):
        self.assertEqual(self.code('*p = "#ffffff";'), ['*p = "#ffffff";'])
        self.assertEqual(self.code("/** a colour,", ' * "#ffffff"', " */ int a; /* b */ int c; // d"),
                         ["", "", " int a;  int c; "])

    def test_a_hash_line_is_code_in_cpp(self):
        self.assertEqual(self.code('#error "#ffffff"', "#include <a>"), ['#error "#ffffff"', "#include <a>"])

    def test_comment_markers_in_strings_are_text(self):
        self.assertEqual(self.code('a = "x /* y"; b = "http://z"; // c', "char s = '/'; // d"),
                         ['a = "x /* y"; b = "http://z"; ', "char s = '/'; "])

    def test_a_raw_string_is_code_across_lines(self):
        self.assertEqual(self.code('auto s = R"x(', '"#ffffff" // kept', ')x"; // cut'),
                         ['auto s = R"x(', '"#ffffff" // kept', ')x"; '])

    def test_a_cmake_comment_is_a_hash_line(self):
        with tempfile.TemporaryDirectory() as root:
            with open(os.path.join(root, "CMakeLists.txt"), "w", encoding="utf-8") as file:
                file.write("# link affrescoui_themes\nlink(affrescoui_themes) // not a comment in CMake\n")
            self.assertEqual(generalism.code_lines(root, "CMakeLists.txt"),
                             [(1, "# link affrescoui_themes", ""),
                              (2, "link(affrescoui_themes) // not a comment in CMake",
                               "link(affrescoui_themes) // not a comment in CMake")])


class GeneralismTest(ScratchRepository):
    """generalism.check on a scratch repository with one app, Atlas."""

    ALLOW = {"ordinaryWords": ["notes"], "allowed": {}}

    def findings(self, allow=None):
        """The rules of the findings left, and the stale entries."""
        left, stale = generalism.check(self.root, generalism.tracked(self.root), allow or self.ALLOW)
        return sorted(finding[0] for finding in left), stale

    def setUp(self):
        super().setUp()
        self.write("examples/atlas/app.json", '{"id": "atlas", "name": "Atlas"}')
        self.write("examples/notes/app.json", '{"id": "notes", "name": "Notes"}')

    def test_a_general_tree_has_no_finding(self):
        self.write("modules/ui/format/c.cpp", "// \"#ffffff\" in a comment; atlases, atlas-like and atlas't are other words\n")
        self.write("modules/ui/themes/components/k.json", '{"components": {"card": {"node": {}}}}')
        self.write("modules/ui/screen/CMakeLists.txt", "target_link_libraries(s PUBLIC affrescoui::themes)\n")
        self.write("modules/ui/format/notes.cpp", "int notes = 0; // an ordinary word\n")
        self.write("modules/ui/format/README.md", "Atlas uses this module.\n")
        self.write("modules/ui/format/src/reference/Reference.cpp", "R\"({\"color\": \"#336699\"})\" // an example\n")
        self.assertEqual(self.findings(), ([], []))

    def test_each_rule_finds_its_place(self):
        self.write("examples/atlas/Atlas.cpp", "")
        self.write("CMakeLists.txt", "target_sources(affrescoui_launcher PRIVATE examples/atlas/Atlas.cpp)\n")
        self.write("apps/ui/launcher/host.cpp", "types.registerType(\"map\", make);\n")
        self.write("modules/ui/format/d.cpp", "if(app == \"atlas\") {}\nconst char* c = \"#ff0000\";\n"
                                           "/* a block\n * \"#00ff00\" in it\n */\n*p = \"#0000ff\";\n")
        self.write("modules/ui/format/e.json", '{"components": {"card": {"node": {}}}}')
        self.write("modules/shared/net/CMakeLists.txt", "target_link_libraries(n PRIVATE affrescoui_themes)\n")
        self.assertEqual(self.findings()[0], ["app-name", "host-registers-types", "host-sources", "links-themes",
                                              "sources-in-examples", "theme-outside-themes", "theme-outside-themes",
                                              "theme-outside-themes"])

    def test_the_allow_list_covers_a_place_and_fails_when_stale(self):
        self.write("CMakeLists.txt", "target_sources(affrescoui_launcher PRIVATE examples/atlas/a.cpp)\n")
        allow = {"allowed": {"host-sources": {"CMakeLists.txt: examples/atlas/a.cpp": "a leftover"},
                             "app-name": {"modules/gone/": "moved out"}}}
        self.assertEqual(self.findings(allow), ([], ["app-name: modules/gone/"]))
        allow["allowed"]["host-sources"] = {"CMakeLists.txt: examples/other": "another"}
        self.assertEqual(self.findings(allow)[0], ["host-sources"])


class DirectionsTest(ScratchRepository):
    """directions.check on a scratch repository with a module in each group."""

    def setUp(self):
        super().setUp()
        self.write("modules/shared/core/include/affresco/core/Json.hpp", "")
        self.write("modules/ui/render/include/affresco/render/Window.hpp", "")
        self.write("modules/ui/render/src/detail/Utf8.hpp", "")
        self.write("modules/server/http/include/affresco/http/Listener.hpp", "")

    def rules(self, allow=None):
        """The findings and the stale entries."""
        found, stale = directions.check(self.root, allow or {})
        return [(rule, place) for rule, place, _ in found], stale

    def test_a_side_may_reach_shared_and_its_own(self):
        self.write("modules/ui/view/src/A.cpp",
                   "#include <affresco/core/Json.hpp>\n#include <affresco/render/Window.hpp>\n#include <vector>\n")
        self.write("modules/ui/view/CMakeLists.txt", "target_link_libraries(v PUBLIC affrescoui::render) # affrescoui::http\n")
        self.assertEqual(self.rules(), ([], []))

    def test_what_crosses_is_found(self):
        self.write("modules/shared/core/include/affresco/core/A.hpp", "#include <affresco/render/Window.hpp>\n")
        self.write("modules/ui/render/src/B.cpp", '#include "affresco/http/Listener.hpp"\n#include <affresco/gone/X.hpp>\n')
        self.write("modules/ui/screen/CMakeLists.txt", "add_library(affrescoui src/Screen.cpp)\n")
        self.write("modules/server/http/CMakeLists.txt",
                   "affrescoui_module(http src/A.cpp)\ntarget_link_libraries(affrescoui_http PUBLIC affrescoui::affrescoui)\n")
        self.assertEqual(self.rules()[0], [("crosses", "modules/shared/core/include/affresco/core/A.hpp"),
                                           ("crosses", "modules/ui/render/src/B.cpp"),
                                           ("unknown", "modules/ui/render/src/B.cpp"),
                                           ("crosses", "modules/server/http/CMakeLists.txt")])

    def test_a_crossing_is_allowed_by_name_while_something_uses_it(self):
        self.write("modules/server/http/src/A.cpp", "#include <affresco/render/Window.hpp>\n")
        crossings = {"modules/server/http": {"modules/ui/render": "a reason"}}
        self.assertEqual(directions.check(self.root, {}, crossings), ([], []))
        self.write("modules/server/http/src/A.cpp", "")
        self.assertEqual(directions.check(self.root, {}, crossings)[1], [("modules/server/http", "modules/ui/render")])

    def test_a_private_file_needs_an_exception_that_something_uses(self):
        self.write("modules/ui/html/src/A.cpp", '#include "detail/Utf8.hpp"\n#include "Own.hpp"\n')
        self.write("modules/ui/html/src/Own.hpp", "")
        self.write("modules/ui/html/CMakeLists.txt", "target_include_directories(h PRIVATE ${X}/modules/ui/render/src)\n")
        utf8 = "modules/ui/render/src/detail/Utf8.hpp"
        self.assertEqual(directions.check(self.root, {})[0], [("private", "modules/ui/html", utf8)])
        self.assertEqual(self.rules({"modules/ui/html": {utf8: "a reason"}}), ([], []))
        allow = {"modules/ui/html": {utf8: "a reason", "modules/ui/render/src/Gone.hpp": "another"}}
        self.assertEqual(self.rules(allow), ([], [("modules/ui/html", "modules/ui/render/src/Gone.hpp")]))

    def test_an_include_path_nothing_uses_is_found(self):
        self.write("apps/server/CMakeLists.txt", "target_include_directories(s PRIVATE modules/ui/render/src)\n")
        self.assertEqual(directions.check(self.root, {})[0], [("private", "apps/server", "modules/ui/render/src/")])

    def test_the_list_may_not_grow_beyond_the_base(self):
        self.assertEqual(directions.added(self.root, "HEAD", "private", {"a": {"b": "no list there yet"}}), [])
        self.write(directions.ALLOW, '{"private": {"a": {"b": "a reason"}}}')
        self.git("add", ".")
        self.git("commit", "-q", "-m", "list")
        self.assertEqual(directions.added(self.root, "HEAD", "private", {"a": {"b": "still"}, "c": {"d": "new"}}),
                         [("c", "d")])


if __name__ == "__main__":
    unittest.main()
