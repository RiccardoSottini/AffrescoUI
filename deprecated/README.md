# Deprecated: apps written in JSON

An AffrescoUI app is written in Lisp ([LISP.md](../LISP.md)). Until version 2.1 it could also be written in JSON, and
this folder keeps what existed only for that: the converter, and what it was made and tested with. **It is removed in the
version after the one that moved it here.**

Nothing here is built by default, needed by the library, or part of a release, and nothing outside this folder reads
from it. One CMake option, which the `deprecated` preset turns on, builds and tests the converter.

## Your app written in JSON

AffrescoUI refuses to open it, and says so. One command writes it in Lisp:

```sh
cmake --preset deprecated
cmake --build --preset deprecated --target affrescoui_convert
./build-deprecated/affrescoui_convert path/to/my-app     # its folder, its app.json, or a screen on its own
```

- **Your files stay.** The Lisp files are written beside the JSON ones, which are no longer read: delete them when you
  are happy with the app.
- **What you changed stays.** The history, the records, the state and the permissions you gave are kept by the app's id,
  and go on from where they were. `--data DIR` says where AffrescoUI keeps them, if it isn't the usual place.
- **A file of version 1** is brought to version 2 on the way.

The result is the same app as data, in the Lisp notation. To make it a program, with functions and views of your own,
start from [LISP.md](../LISP.md) and read one of the [examples](../examples/README.md).

## Still JSON, and not deprecated

The document a program *builds* is JSON inside the engine, and stays so: what the history stores, what peers and the
server exchange, saved state, records, a package's file, and signed catalogue files. `affrescoui run --print` prints
it, and `Screen::fromString()` and the C API take it. Data an app reads (a seed, a list) and scenarios may be written in
either.

## What is here

| Folder | Holds |
|---|---|
| `tools/convert/` | `affrescoui_convert`: the converter, and the commands that worked on JSON files (`value`, `fmt`, `ids`, `strings extract`, `strings split`, `migrate`, `lisp-binding`) |
| `tools/notation/` | The script that drafted a data file as a program |
| `examples/` | The JSON version of every app and of the parts they share |
| `schema/` | The JSON Schemas an editor checked the files with. `affrescoui reference --json` prints today's shape of a built document |
| `docs/` | [How the files were written](docs/SCREEN_FORMAT_JSON.md), and the website's recipes |
| `modules/` | The themes and kits that were JSON files |
| `catalogue/` | A package of an app that was written in JSON |
| `benchmarks/` | The agent benchmark's tasks on JSON apps. Nothing runs them |
| `tests/` | What checks the converter, and the JSON versions of the apps' scenarios |

```sh
ctest --test-dir build-deprecated -R deprecated_
```

`deprecated_convert` takes every app as an earlier version left it on a person's computer, converts it, and checks that it
opens with its history. `deprecated_tools` checks the other commands.
