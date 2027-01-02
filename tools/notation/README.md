# Tools for the examples' Lisp

Scripts for writing and checking the apps' Lisp ([`LISP.md`](../../LISP.md)). Each app's `json/` and `lisp/` folders are
both written by hand; only the language tables the apps share are generated. The scripts need Python 3.9 or later and,
but for `lisp_idioms.py`, a build's `affrescoui` (`--cli`, `build/affrescoui` by default). Each script's `--help` lists
its options.

| Script | Does |
|---|---|
| `lisp_examples.py` | Writes `examples/shared/languages/*.lisp` from the JSON beside them. `--check` fails if one is out of date (the test `cli_lisp_examples`) |
| `lisp_program.py` | Drafts a data file as a program, for a person to finish |
| `lisp_idioms.py` | `--check`: no example writes an old spelling ([style.md](../../modules/shared/lisp/reference/style.md)). A place kept is marked with its reason and counted in `idioms/<app>.json` |
| `lisp_rename.py` | Renames an app's camelCase functions, values and views to kebab-case, every use with them |
| `lisp_tree.py` | Saves the tree each example builds (`--save DIR`) and compares it after a change (`--compare DIR`) |
| `lisp_metrics.py` | Measures an app's Lisp: longest definition, deepest line, timing |
| `_common.py` | What they share: the paths, the command line tool |
