# Shared

What more than one example uses. How the programs find this folder and the templates: `apps/ui/shared`
([README](../../apps/ui/shared/README.md)).

| File | What it is |
|---|---|
| `addons/` | Add-ons to `include`: `assistant/` (a chat with the connected agents, [README](addons/assistant/README.md)) and `intelligence/` (its settings) |
| `host/` | The host's own windows: a proposal's changes, the permissions an app asks for, the person's devices |
| `components/` | Components to `include`: `charts.lisp` (line, bar and area charts) |
| `languages/` | Declarative languages for the `editor` (C++, CMake, JavaScript, JSON, Markdown, Python, shell, TypeScript): `include` `languages.lisp` for all of them |
| `fonts/` | The fonts every template uses, and their licences ([`fonts/README.md`](fonts/README.md)) |
