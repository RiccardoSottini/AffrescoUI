# The screen format, written in JSON

What `SCREEN_FORMAT.md` said of files written in JSON, before apps were written in Lisp alone. The document a program
builds is what such a file held, so the sections, nodes, properties and steps are those of
[SCREEN_FORMAT.md](../../SCREEN_FORMAT.md); this page keeps how the files were spelled. AffrescoUI no longer reads them:
`affrescoui_convert` writes them in Lisp ([README.md](../README.md)).

## A screen

- File extension: `.screen.json`, or `.screen.lisp` for the same document in the Lisp notation ("The Lisp
  notation"). JSON Schema (editor completion and validation):
  [`schema/affrescoui-screen.schema.json`](../schema/affrescoui-screen.schema.json), referenced with `"$schema"`.
- Try any file without writing code: `./build/affrescoui_launcher path/to/file.screen.json`

```json
{
	"$schema": "../schema/affrescoui-screen.schema.json",
	"format": "affrescoui-screen",
	"version": 2,
	"window": { "title": "Hello", "width": 600, "height": 400 },
	"fonts": { "default": { "file": "Roboto-Regular.ttf", "size": 16 } },
	"colors": { "accent": "#6366f1" },
	"state": { "clicks": 0 },
	"root": {
		"color": "#f8fafc",
		"children": [
			{ "type": "label", "text": "Clicked {{state.clicks}} times", "anchors": { "left": 24, "top": 24 }, "width": 200,
			  "height": 44, "align": "center", "color": "@accent", "textColor": "#ffffff", "cursor": "hand",
			  "onClick": { "increment": "state.clicks" } }
		]
	}
}
```

## Apps: app.json

An app is a folder of files that a stock host runs, with nothing compiled for it: screens, its own kits and themes,
data models and seed data, assets. `app.json` in the folder says what it is
([schema/affrescoui-app.schema.json](../schema/affrescoui-app.schema.json)); `affrescoui_launcher <folder>` (or
`<folder>/app.json`) opens it, and `affrescoui check app.json` checks it with its entry screen. The entry screen
given on its own (to the host, `check`, `render`, `test`, `Screen::fromFile()`) is the app too, with its models and
seed data; another screen in the folder is read as written. The manifest can be spelled in the Lisp notation as
`app.lisp` instead, and so can a feature's manifest (`feature.lisp`), a policy test and an adapter: only a folder
without `app.json` reads `app.lisp`. A generated example:
```json
{
  "$schema": "../../schema/affrescoui-app.schema.json",
  "format": "affrescoui-app", "version": 1,
  "id": "reading-list", "name": "Reading list", "description": "Books to read, and notes on the ones read.",
  "icon": "assets/icon.png", "release": "1.2.0",
  "entry": "index.screen.json",
  "themes": ["themes/paper.json"],
  "capabilities": {
    "network": { "https://api.example.com": "Looks books up by their ISBN." },
    "folders": { "workspace": { "access": "read", "why": "Imports a list you exported." } }
  },
  "data": {
    "models": "models.json",
    "seed": { "books": "seed/books.csv", "shelves": "seed/shelves.json" }
  },
  "assets": ["assets"]
}
```
- **`entry`** (default `index.screen.json`): the screen it opens, a `.json` file or a `.lisp` one. Every other key is
  as in `app.lisp` ("Apps: app.lisp").

## Scenarios

The same file in JSON is `<name>.scenarios.json`, with the same words, `"format": "affrescoui-scenarios"` and
`"version": 2`, which a Lisp file leaves out (schema:
[`schema/affrescoui-scenarios.schema.json`](../schema/affrescoui-scenarios.schema.json)). Where a folder holds both, the
Lisp one is played. The tables below spell the steps in JSON: `{ "click": "#id" }` is `{:click "#id"}`.

## The two notations

A file was in the Lisp notation when its name ended in `.lisp`, else in JSON, and the two mixed freely, a JSON screen
including a Lisp file and the other way round. `affrescoui_convert value board.screen.json` writes one file in the other
notation (`--to json` the other way, `-o FILE` to a file). It refuses a program, naming the first definition that needs
running, since a program can't be written in JSON and back.

`affrescoui_convert lisp-binding '{{state.n > 1}}'` writes an expression as its form (`~(> state.n 1)`), and `--prove
<folders>` shows that it does for every text there. `deprecated/tools/notation/lisp_program.py` drafts a data file as a
program (sections as definitions, views cut out of long trees, repeats, every `{{...}}` a form), and `--bindings` and
`--handlers` rewrite a program's texts and step maps in place.

## Migrating a file from version 1

- `affrescoui_convert migrate <file>... [--write]` lists each rewrite, `file: place: what`, and with `--write` writes it. It
  changes only the keys and values above, so ids, key order and spacing stay as written, and
  running it twice changes nothing. `affrescoui_convert migrate --check <file>...` only says which files need it and exits
  with 1 if any does: `deprecated/tests/tools_test.py` runs it over every JSON file of the repository.
