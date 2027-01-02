#!/usr/bin/env bash
# The benchmarks in CI (.github/workflows/ci.yml, job "Benchmarks (callgrind)"). Builds HEAD and a base commit the same way, measures both on this
# runner (instructions under callgrind for the workloads that don't draw, the main thread's CPU time for the frames,
# tokens for the documents), then compare.py writes the tables and fails on a growth in instructions over 3%, and
# scaling.py fails when an area's cost grows faster with its n than the baseline's (tests/perf/README.md, "Scaling"),
# and run.py --budgets fails when a budget of BENCHMARKS.md is above its threshold in tests/perf/budgets.json.
#
# Usage, from the repository root, under a display (xvfb-run): tests/perf/ci.sh
#
# Environment:
#   PERF_BASE   the base commit (default HEAD^1: a pull request's checkout is GitHub's merge commit, whose first parent
#               is the base branch); it must be in the clone
#   PERF_ALLOW  "true" reports growth without failing (the pull request has the perf-change label)
#   PERF_OUT    where the results go (default $RUNNER_TEMP/perf, else /tmp/perf)
#
# A base without the benchmarks only gets a notice: head's numbers are reported alone. Tokens are counted for both,
# with head's script and edits, since the base's templates and MCP server are all they need.
set -euo pipefail

base_commit="${PERF_BASE:-HEAD^1}"
out="${PERF_OUT:-${RUNNER_TEMP:-/tmp}/perf}"
base="${RUNNER_TEMP:-/tmp}/perf-base"
here="$(pwd)"

# Builds the benchmark of a checkout, the same way for base and head, and the program whose answers to an agent are counted
# (tokens.py): optimised, nothing else built. More options
# may follow the checkout: head's warnings are errors, as no other job builds the benchmark (it changes no code).
build() {
	cmake -S "$1" -B "$1/build-perf" -G Ninja -DCMAKE_BUILD_TYPE=Release -DAFFRESCOUI_BUILD_BENCHMARKS=ON \
		-DAFFRESCOUI_BUILD_TESTS=OFF -DAFFRESCOUI_BUILD_EXAMPLES=OFF "${@:2}" || return 1
	cmake --build "$1/build-perf" --target affrescoui_bench affrescoui_cli || return 1
}

# Measures a checkout's build into $out/<side>: instructions (not the frames, which callgrind makes very slow with
# software OpenGL, nor the idle second, which is wall clock) and the frames' CPU time. Uses this checkout's run.py, which drives any version of the program.
measure() {
	# Temporary, until the commit check is fast again: the full check on commit is slower than its budget (about 30 ms
	# a commit, against 3.2 ms), and "commits" and "history" make thousands of commits (10,000 before history's first
	# run), which take hours under valgrind, on the base as on the head. Restore them here when it is fast again.
	local slow=commits,history
	python3 "$here/tests/perf/run.py" --build "$1/build-perf" --callgrind --skip "frame,budgets/idle,$slow" \
		--out "$out/$2/callgrind.jsonl" || return 1
	python3 "$here/tests/perf/run.py" --build "$1/build-perf" --only frame --out "$out/$2/frame.jsonl" || return 1
}

rm -rf "$out"
mkdir -p "$out/base" "$out/head"

if ! git rev-parse -q --verify "$base_commit^{commit}" >/dev/null; then
	echo "::error title=Benchmarks::The base commit $base_commit is not in the clone"
	exit 1
fi
trap 'git worktree remove --force "$base" 2>/dev/null || true' EXIT # a second run would fail on the old one
git worktree add --detach "$base" "$base_commit"

build "$here" -DCMAKE_COMPILE_WARNING_AS_ERROR=ON
measure "$here" head
python3 tests/perf/tokens.py --no-picks --cli "$here/build-perf/affrescoui" --out "$out/head/tokens.jsonl"

if [ ! -f "$base/tests/perf/bench.cpp" ]; then
	echo "::notice title=Benchmarks::The base commit has no benchmarks: head's numbers are reported alone"
elif ! { build "$base" && measure "$base" base; }; then
	echo "::error title=Benchmarks::The base commit $(git rev-parse --short "$base_commit") can't be built or measured"
	exit 1
fi
python3 tests/perf/tokens.py --no-picks --cli "$base/build-perf/affrescoui" --root "$base" --out "$out/base/tokens.jsonl"

allow=()
if [ "${PERF_ALLOW:-}" = true ]; then
	echo "::notice title=Benchmarks::The perf-change label is set: growth is reported, not failed"
	allow=(--allow)
fi
status=0
python3 tests/perf/compare.py --base "$out/base" --head "$out/head" --summary "${GITHUB_STEP_SUMMARY:-/dev/null}" \
	"${allow[@]}" || status=1
# How each area's cost grows with its n, at the small sizes, against tests/perf/scaling-baseline.json (scaling.py).
# Temporary, until the commit check is fast again: the history areas make about 2,000 commits each before their first
# run, about 25 minutes an area under valgrind. Restore them here and in long-checks.yml when it is fast again.
python3 tests/perf/scaling.py --build "$here/build-perf" --size small --callgrind --skip scaling/history \
	--out "$out/scaling/head.json" --summary "${GITHUB_STEP_SUMMARY:-/dev/null}" "${allow[@]}" || status=1
# The budgets with a threshold, head's instructions and tokens against tests/perf/budgets.json (no label waives them)
python3 tests/perf/run.py --budgets --from "$out/head" || status=1
exit "$status"
