# Tools for the examples' Lisp

Scripts for writing and checking the apps' Lisp ([`LISP.md`](../../LISP.md)). The apps are
written by hand. The scripts need Python 3.9 or later and,
but for `lisp_idioms.py`, a build's `affrescoui` (`--cli`, `build/affrescoui` by default). Each script's `--help` lists
its options.

| Script | Does |
|---|---|
| `lisp_idioms.py` | `--check`: no example writes an old spelling ([style.md](../../modules/shared/lisp/reference/style.md)). A place kept is marked with its reason and counted in `idioms/<app>.json` |
| `lisp_rename.py` | Renames an app's camelCase functions, values and views to kebab-case, every use with them |
| `lisp_tree.py` | Saves the tree each example builds (`--save DIR`) and compares it after a change (`--compare DIR`) |
| `lisp_data.py` | `lisp(value)`: a value a script made, as Lisp data |
| `_common.py` | What they share: the paths, the command line tool |
