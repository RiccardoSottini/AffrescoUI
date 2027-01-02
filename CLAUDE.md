# AffrescoUI

C++23 / OpenGL 4.1 GUI library whose UIs are JSON screen documents that people and AI agents change live, under
version control (started 2017 as sGLGUI). Overview and architecture: `README.md`. Format: `SCREEN_FORMAT.md`.
Version control and permissions: `VERSION_CONTROL.md`.

Build & check: `cmake -S . -B build -G Ninja && cmake --build build`, then
`AFFRESCOUI_SCREENSHOT=out.ppm ./build/affrescoui_launcher` renders the first frame of the Launcher to `out.ppm`
(the Kanban template: `AFFRESCOUI_SCREENSHOT=out.ppm ./build/affrescoui_launcher examples/flow/lisp/index.screen.lisp`).
`AFFRESCOUI_SCREENSHOT_AFTER=<ms>` captures after running that long (e.g. while peers change it).
MCP server (two-way): `./build/affrescoui mcp`. The Launcher: `./build/affrescoui_launcher` (no file).
After any change, `python3 tests/render/check.py` must pass: every template, scripted, pixel for pixel. Update the
golden images (`--update`) only for an intended visual change.

Rules: keep things simple; match the surrounding code (Doxygen on every function, `.clang-format`).
Documentation: whenever a change adds or changes anything Doxygen documents (a file, class, struct, enum, alias,
function, parameter, return value, member or constant), the same change adds or updates its comment. That includes
new parameters, a changed return value or behaviour, and removed parameters (drop their `@param`). The convention is in
`CONTRIBUTING.md`, "Documentation comments": compact Doxygen with autobrief, so no `@brief`, and the first sentence is
the brief. Check with `python3 tools/quality/doc_gaps.py <changed paths>`: no new finding.
License: Apache-2.0 (the NOTICE file and its credit lines must stay).

Ideas are RFCs: every new idea (a feature, a direction, a change of a public contract) is written down first as
`rfcs/NNNN-short-name.md`, from `rfcs/0000-template.md` with the next free number. The RFC is the first commit of the
idea's branch and merges with the code that builds it, updated wherever the design changed on the way. One idea, one
RFC, one branch. Bug fixes, tests and refactors need none. The process: `rfcs/README.md`.

Parallel work (agents and contributors): one roadmap item per branch `roadmap/<id>`, one draft PR to `master`.
Touch only the files the item needs, and leave `README.md` and `CHANGELOG.md` to the maintainer: describe user-visible
changes in the PR. Before a PR is ready, rebase on `origin/master`, build with warnings as errors, and pass the
rendering check without `--update`. Never push to `master`, merge or tag. For live tests, pass the host and the MCP
server the same short folder of your own (`--socket out/s`, and `AFFRESCOUI_SOCKET_DIR=out/s` for the channels
inside screens), so parallel sessions don't meet.
