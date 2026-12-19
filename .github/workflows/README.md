# CI

Every pull request runs one short set of checks side by side, each job building once and running all that build can:
one build per kind of compiler and flags, kept warm by a compile cache (ccache) shared across runs. The long checks
(the sanitizers, OpenGL ES, fuzzing, benchmarks, scaling, the quality report) run only when asked: the `full-ci` label
on a pull request, or "Run workflow" on any branch (master before a release, for instance). Nothing runs on a schedule.

| Workflow | When | Jobs |
|---|---|---|
| [`ci.yml`](ci.yml) | Every pull request (opened, pushed to, labelled), every push to `master`, and "Run workflow" | `Changes`, `Linux`, `Quality gate`, `macOS (build only)`, `Windows`; with `full-ci` or "Run workflow" also `Linux (address + undefined sanitizers)`, `Fuzz` and `Benchmarks (callgrind)` (`perf-change` runs the benchmarks too) |
| [`web.yml`](web.yml) | Pull requests and pushes to `master` that change more than prose (`docs/`, `rfcs/`, Markdown) | `Web (Emscripten, WebGL2)`: the browser build with emsdk at a pinned release ([`web/README.md`](../../web/README.md)), the Kanban's scenarios under Node on its WebAssembly, and the site kept as the `web-site` run artifact (nothing is deployed) |
| [`vscode.yml`](vscode.yml) | Pull requests that change `editors/vscode/` or the schemas, every push to `master`, and on demand | `VS Code extension`: the extension's unit tests and its `.vsix` package ([`editors/vscode/README.md`](../../editors/vscode/README.md), artifact `vscode-extension`); no publish |
| [`gles.yml`](gles.yml) | Pull requests with the `full-ci` label, and "Run workflow" | `Linux (OpenGL ES 3.0, Mesa EGL)`: the gles3 backend's build, unit and window tests, and the rendering check against its own golden images (recorded from the base commit's gles3 build); the summary lists the frames that differ from gl41 |
| [`long-checks.yml`](long-checks.yml) | "Run workflow"; a `v*` tag runs its fuzzing only | `Fuzz (15 minutes a target)`, `Scaling (large sizes)`, `Benchmarks (last commit)` (the last commit against the one before), `Quality report` |
| [`release.yml`](release.yml) | A `v*` tag | The release builds, checked on a clean machine of each system. The draft GitHub Release holds five files: the three archives, the MCP wheel and `SHA256SUMS`, with build-provenance attestations. The MCP sdist, `.vsix`, web build, docs site, AppImage, filled package recipes and SBOM are built and checked too, and kept as the run's artifacts; the only job that uploads anywhere |

CodeQL's analyses (`Analyze (actions)`, `Analyze (c-cpp)`, `Analyze (python)`) come from the repository's CodeQL
default setup, a setting, not a workflow here.

## The jobs of `ci.yml`

| Job | Runs | Checks |
|---|---|---|
| `Changes` | Always, about 10 s | Whether the change needs a build ([`changes.sh`](changes.sh)): a change to `docs/`, `rfcs/` or Markdown no test or tool reads builds nothing (a file moved there from elsewhere is a change to where it was), and the jobs below are skipped (a skipped job counts as passing); "Run workflow" always builds. The third-party components and the pictures' metadata |
| `Linux` | Code changes | GCC 13, warnings as errors, one build for all of these: the unit tests (headless windows too), then the templates' scenarios and the CLI's, the MCP server's and the C API's tests side by side; window tests (Xvfb, llvmpipe) and accessibility through AT-SPI; the scenarios through `affrescoui test`; every application's first frame and every application opening ([`open_apps.py`](../../tests/smoke/open_apps.py)); the policy tests and the format version; the Python binding and the embedding demo; the agent benchmark's oracle ([`benchmarks/agents/README.md`](../../benchmarks/agents/README.md)); the rendering check against golden images recorded from the base commit on this runner ([`render-check.sh`](render-check.sh)); the package check; the API reference (Doxygen, warnings as errors); the documentation site, strictly ([`website/README.md`](../../website/README.md), artifact `site`) |
| `Quality gate` | Code changes | The generalism gate, and clang-tidy 18 on the changed lines with function length and complexity, with the base's rules ([`tools/quality/README.md`](../../tools/quality/README.md)). It compiles nothing, so it runs beside `Linux` on a runner of its own |
| `macOS (build only)` | Code changes | Apple clang, warnings as errors; unit tests and the templates' scenarios, headless; every application opens ([`open_apps.py`](../../tests/smoke/open_apps.py), Apple's software OpenGL: the runners have no GPU, so no rendering check) |
| `Windows` | Code changes | MSVC with Ninja and the compile cache, warnings as errors; unit tests, then the templates' scenarios and the CLI's tests side by side, all headless (the runners have no OpenGL 4.1, so `render` isn't checked there). The release builds Windows with Visual Studio's generator |
| `Linux (address + undefined sanitizers)` | `full-ci`, "Run workflow"; 2 to 3 hours | GCC with ASan and UBSan: unit tests and scenarios, window tests, the rendering check (leaks too) |
| `Fuzz` | `full-ci`, "Run workflow"; about 40 minutes | Every fuzz target for 60 s, one per core at a time, from the corpus `long-checks.yml` keeps ([`fuzz.sh`](fuzz.sh)), built as `long-checks.yml` builds them (which fuzzes every target 15 minutes, on demand and on a `v*` tag) |
| `Benchmarks (callgrind)` | `perf-change`, `full-ci`, "Run workflow"; about 2 hours 20 until the commit check is fast again | Base and head built the same way on this runner ([`tests/perf/ci.sh`](../../tests/perf/ci.sh)): instructions under callgrind, frame CPU time, allocations, memory, tokens; fails when a workload's instructions grow over 3%, or when an area's cost grows faster with its n than `tests/perf/scaling-baseline.json` allows ([`tests/perf/README.md`](../../tests/perf/README.md), "Scaling") |

No check is required by the `master` ruleset; a pull request is merged when its checks are green.

**Labels**, set by the maintainer only: `visual-change` makes the rendering checks (here and in `gles.yml`) record the
frames instead of comparing them (they are uploaded), `perf-change` runs the benchmarks and lets them grow, and
`full-ci` runs every long check of `ci.yml` and `gles.yml`. Adding or removing a label runs `ci.yml` and `gles.yml`
again. Every job runs again, not only the one the label decides: a job skipped in the newer run would show as skipped,
which counts as passing, and would hide a failure of the older run.

**Before a release**, run `CI` and `OpenGL ES` from "Run workflow" on `master`: the long checks then run on what the
tag will build, and `Long checks` adds the fuzzing at 15 minutes a target, the scaling and the quality report.

**Less waiting.** A new push cancels the run of the one before (`concurrency`). The compile cache is kept per kind of
build (`ccache-<kind>-...`); a pull request reads the base branch's and writes its own, never master's. GitHub keeps
10 GB of caches for the repository and drops the least recently used beyond that, so the kinds stay few: every pull
request writes only `linux-gcc`, `macos` and `windows`, and master's stay warm for the next pull request. Each job
saves its cache right after the step that compiles ([`keep-cache`](../actions/keep-cache/action.yml)), so a test that
fails afterwards doesn't send the next push back to a cold build.

**Fewer flaky failures.** Configuring downloads the dependencies, and CMake doesn't retry a download that fails with
an HTTP error (GitHub's release downloads sometimes answer 403), so the builds configure through
[`configure.sh`](configure.sh), which tries three times. Every Xvfb runs with `-noreset`: by default it resets when its
last client leaves and drops a client that connects meanwhile, which failed the window tests at random as one test
closed its window and the next opened one.

**What is protected.** Every workflow has `contents: read` only and no `pull_request_target`; every action is pinned by
its commit; checkouts don't keep the token. A pull request's code is built and run with that read-only token, and
nothing it writes reaches `master`'s caches. The golden images and the base benchmarks are built from the base commit
on the same runner. A fuzz input that fails is uploaded under its target's name (`fuzz-found`).

## Running each check locally

| Check | Command |
|---|---|
| Build, unit, window, CLI, MCP, C API, scenarios, rendering | `cmake -S . -B build -G Ninja -DCMAKE_COMPILE_WARNING_AS_ERROR=ON && cmake --build build && ctest --test-dir build` |
| The templates' scenarios | `build/affrescoui test examples/{code-editor,flow,haven,launcher,sign-in,streak,tempo}/json/*.scenarios.json examples/{code-editor,flow,haven,streak,tempo}/lisp/*.scenarios.json` |
| Rendering check | `python3 tests/render/check.py` (never `--update` unless the pictures should change) |
| Package check | `python3 tests/package/check.py` |
| API reference | `doxygen Doxyfile` |
| The Python binding | Configure with `-DAFFRESCOUI_BUILD_CAPI_SHARED=ON`, build, then `AFFRESCOUI_LIBRARY=build/modules/capi/libaffresco.so PYTHONPATH=bindings/python python3 -m pytest bindings/python/tests` (`.dylib` on macOS) |
| The agent benchmark's oracle | `python3 benchmarks/agents/run.py --client oracle --out out/oracle.json` |
| Documentation site | `website/build.sh` ([`website/README.md`](../../website/README.md)) |
| VS Code extension | `cd editors/vscode && npm ci && npm test && npm run package` |
| Quality gate | `tools/quality/run.sh gate origin/master` ([`tools/quality/README.md`](../../tools/quality/README.md)) |
| Sanitizers and fuzzing | `CC=clang CXX=clang++ cmake -S . -B build-fuzz -G Ninja -DCMAKE_BUILD_TYPE=Debug -DAFFRESCOUI_BUILD_FUZZERS=ON`, build, `ctest --test-dir build-fuzz`, then `.github/workflows/fuzz.sh build-fuzz 60` ([`tests/fuzz/README.md`](../../tests/fuzz/README.md) for macOS) |
| Benchmarks | [`tests/perf/README.md`](../../tests/perf/README.md) |
| Coverage and the whole report | `tools/quality/run.sh coverage` and `tools/quality/run.sh report` |
