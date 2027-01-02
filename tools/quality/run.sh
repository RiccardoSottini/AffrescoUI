#!/usr/bin/env bash
# The quality gates and reports (tools/quality/README.md), the same on macOS, on Linux and in CI.
#
# Usage, from anywhere in the repository:
#   tools/quality/run.sh gate [BASE]  clang-tidy and function size on what changed since BASE, uncommitted changes
#                                     included (default BASE: where HEAD left origin/master), with BASE's rules
#                                     (.clang-tidy, thresholds.json); fails on a new problem
#   tools/quality/run.sh coverage [BASE]
#                                     builds and runs the unit tests with clang's source-based coverage; fails below
#                                     the floor in coverage-baseline.json (BASE's, if given)
#   tools/quality/run.sh report [--part K/N | --parts DIR]
#                                     the whole repository: the longest and most complex functions, tidy findings per
#                                     module, and the coverage if `coverage` ran before. --part K/N runs clang-tidy on
#                                     part K of N of the files only and writes tidy-part-K.json; --parts DIR then
#                                     reports from the parts in DIR instead of running clang-tidy (CI's long checks)
#   tools/quality/run.sh all [BASE]   gate, coverage and report
#   tools/quality/run.sh test         the unit tests of these tools (test_quality.py)
#   tools/quality/run.sh generalism   the generalism gate (generalism.py): apps are Lisp, the engine mechanisms; needs
#                                     neither LLVM nor a build
#   tools/quality/run.sh directions [BASE]
#                                     which module may reach which (directions.py); needs neither either. BASE: the
#                                     commit whose list of exceptions may not grow
#
# Environment:
#   LLVM_BIN       the folder with clang++, llvm-profdata and llvm-cov (found if unset: Xcode's on macOS, the newest
#                  /usr/lib/llvm-*/bin on Linux)
#   CLANG_TIDY     the clang-tidy executable (found if unset: in LLVM_BIN, on the PATH, then Homebrew's llvm)
#   QUALITY_BUILD  the build directory (default build-quality)
#   QUALITY_JOBS   parallel clang-tidy runs and build jobs (default 4)
#
# Output, in the build directory: quality-report.json, and coverage/ (coverage.json, coverage.lcov, html/).
set -euo pipefail

root=$(git rev-parse --show-toplevel)
here="$root/tools/quality"
build="${QUALITY_BUILD:-$root/build-quality}"
jobs="${QUALITY_JOBS:-4}"

# Prints an error and stops.
fail() {
	echo "run.sh: $*" >&2
	exit 1
}

# Finds the LLVM tools that build with coverage: the compiler and llvm-profdata must come from the same release.
find_llvm() {
	if [ -n "${LLVM_BIN:-}" ]; then
		echo "$LLVM_BIN"
	elif [ "$(uname)" = Darwin ]; then
		dirname "$(xcrun -f llvm-cov)"
	else
		# The newest installed release, e.g. /usr/lib/llvm-18/bin (version-sorted, last)
		find /usr/lib -maxdepth 1 -name 'llvm-*' -type d 2>/dev/null | sort -V | tail -n 1 | sed 's|$|/bin|'
	fi
}

# Finds clang-tidy: any release reads .clang-tidy, though newer ones know more checks.
find_clang_tidy() {
	local candidate
	for candidate in "${CLANG_TIDY:-}" "$llvm/clang-tidy" "$(command -v clang-tidy || true)" \
		/opt/homebrew/opt/llvm/bin/clang-tidy /usr/local/opt/llvm/bin/clang-tidy; do
		if [ -n "$candidate" ] && [ -x "$candidate" ]; then
			echo "$candidate"
			return
		fi
	done
	fail "clang-tidy not found: brew install llvm (macOS), apt install clang-tidy (Linux), or set CLANG_TIDY"
}

# A virtual environment in the build directory with lizard, installed by hash (requirements.txt).
setup_python() {
	if [ ! -x "$build/venv/bin/python" ]; then
		python3 -m venv "$build/venv"
	fi
	"$build/venv/bin/python" -m pip install --quiet --disable-pip-version-check --require-hashes \
		-r "$here/requirements.txt"
}

# Configures the build with clang, coverage instrumentation and compile_commands.json (what clang-tidy reads). The
# benchmarks and the fuzz sources (compiled without libFuzzer) are on so tests/perf and tests/fuzz are in it too: a
# file missing from it can't be parsed, so it can't be checked. Configuring downloads the dependencies, so it is tried
# three times: CMake doesn't retry a download that fails with an HTTP error (.github/workflows/configure.sh).
configure() {
	local flags="-fprofile-instr-generate -fcoverage-mapping"
	local attempt
	for attempt in 1 2 3; do
		if cmake -S "$root" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
			-DAFFRESCOUI_BUILD_BENCHMARKS=ON -DAFFRESCOUI_COMPILE_FUZZ_SOURCES=ON \
			-DCMAKE_C_COMPILER="$llvm/clang" -DCMAKE_CXX_COMPILER="$llvm/clang++" \
			"-DCMAKE_C_FLAGS=$flags" "-DCMAKE_CXX_FLAGS=$flags" >/dev/null; then
			return 0
		fi
		[ "$attempt" = 3 ] || sleep $((attempt * 30))
	done
	fail "cmake couldn't configure $build (three tries)"
}

# The gate on the changes since $1 (default: the merge base with origin/master).
#
# This function and coverage() return at their first failing step, explicitly: `all` calls them in a `||` list, where
# bash ignores `set -e`, so a failed step would otherwise go on (e.g. to llvm-profdata on a stale build) and pass.
gate() {
	local base="${1:-}"
	if [ -z "$base" ]; then
		base=$(git -C "$root" merge-base origin/master HEAD) || return $?
	fi
	python3 "$here/directions.py" --root "$root" --base "$base" || return $?
	"$build/venv/bin/python" "$here/quality.py" gate --base "$base" --build "$build" --clang-tidy "$clang_tidy" \
		--jobs "$jobs" || return $?
}

# Builds and runs the unit tests with coverage, then writes coverage.json, coverage.lcov and an HTML report, and
# fails below the coverage floor ($1's, if given).
coverage() {
	local base_option=()
	if [ -n "${1:-}" ]; then
		base_option=(--base "$1")
	fi
	local out="$build/coverage"
	local tests="$build/affrescoui_unit_tests"
	local ignore='(_deps|external|tests)/'
	cmake --build "$build" --target affrescoui_unit_tests -j "$jobs" || return $?
	rm -rf "$out" || return $?
	mkdir -p "$out" || return $?
	LLVM_PROFILE_FILE="$out/unit-%p.profraw" "$tests" || return $?
	"$llvm/llvm-profdata" merge -sparse -o "$out/unit.profdata" "$out"/unit-*.profraw || return $?
	"$llvm/llvm-cov" export -summary-only -instr-profile "$out/unit.profdata" "$tests" \
		-ignore-filename-regex="$ignore" >"$out/export.json" || return $?
	"$llvm/llvm-cov" export -format=lcov -instr-profile "$out/unit.profdata" "$tests" \
		-ignore-filename-regex="$ignore" >"$out/coverage.lcov" || return $?
	"$llvm/llvm-cov" show -format=html -output-dir "$out/html" -instr-profile "$out/unit.profdata" "$tests" \
		-ignore-filename-regex="$ignore" -show-line-counts-or-regions || return $?
	"$build/venv/bin/python" "$here/quality.py" coverage --export "$out/export.json" --output "$out/coverage.json" \
		"${base_option[@]+"${base_option[@]}"}" || return $?
}

# The whole-repository report, with the coverage if it was measured. Its options, if any, are quality.py report's:
# --part K/N (clang-tidy on part K of N only) or --parts DIR (the parts' findings instead of running clang-tidy).
report() {
	local with_coverage=()
	if [ -f "$build/coverage/coverage.json" ]; then
		with_coverage=(--coverage "$build/coverage/coverage.json")
	fi
	"$build/venv/bin/python" "$here/quality.py" report --build "$build" --clang-tidy "$clang_tidy" --jobs "$jobs" \
		--output "$build/quality-report.json" "${with_coverage[@]+"${with_coverage[@]}"}" "$@"
}

command="${1:-}"
case "$command" in
gate | coverage | report | all | test | generalism | directions) ;;
*) fail "usage: tools/quality/run.sh gate [BASE] | coverage | report | all | test | generalism | directions [BASE]" ;;
esac
if [ "$command" = generalism ]; then # the standard library only
	exec python3 "$here/generalism.py" --root "$root"
fi
if [ "$command" = directions ]; then # the standard library only, like it
	exec python3 "$here/directions.py" --root "$root" ${2:+--base "$2"}
fi

mkdir -p "$build"
setup_python
if [ "$command" = test ]; then # the tools' own unit tests need neither LLVM nor a build
	cd "$here"
	exec "$build/venv/bin/python" -m unittest test_quality
fi

llvm=$(find_llvm)
[ -x "$llvm/clang++" ] || fail "no clang++ in '$llvm': set LLVM_BIN to the folder with clang++ and llvm-cov"
clang_tidy=$(find_clang_tidy)
configure

case "$command" in
gate) gate "${2:-}" ;;
coverage) coverage "${2:-}" ;;
report) report "${@:2}" ;;
all)
	status=0
	gate "${2:-}" || status=$?
	coverage "${2:-}" || status=$?
	report
	exit "$status"
	;;
esac
