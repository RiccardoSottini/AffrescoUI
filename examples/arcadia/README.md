# Arcadia, a game launcher

A game launcher built only from what an outsider has: the public docs (`README.md`, `SCREEN_FORMAT.md`,
`VERSION_CONTROL.md`, `CHANGELOG.md`), the public headers, the templates, the CLI and the MCP server. It is a
single screen document, with no C++: the stock host runs it.

```sh
./build/affrescoui_launcher examples/arcadia/lisp/index.screen.lisp
./build/affrescoui test examples/arcadia/lisp/index.scenarios.json --out out/shots
./build/affrescoui test examples/arcadia/lisp/controls.scenarios.json --out out/controls
python3 examples/arcadia/lisp/e2e_test.py build
```

**Its `lisp/` is a real Lisp program** (RFC 0005; SCREEN_FORMAT.md, "The Lisp language"), as it has real behaviour: installs and
downloads, the cart and the wishlist, the library's filters, codes, backups, friends and chat. `json/` beside it is the same app written in JSON, also by hand: the Launcher's Settings choose which one opens, the same scenarios check both, and `tools/notation/lisp_examples.py` leaves both alone. The screen and its parts say what is
shown and keep their keys, the download timer and the first page as data; `lisp/arcadia.lisp` says what happens: every
action is a command, as it was written, with its title, category and description, and the handlers name them. Lists that
hold a game, a swap of two places and a game by its id are one function each (`has`, `toggled`, `swapped`, `game-of`).

## What it shows

- **Library**: collections in a `tree` (all, installed, favourites, genres), sorting by name, last played or play
  time (a chip row, a setting and the chord `mod+k mod+s`), a cover grid driven by the arrow keys (left/right move,
  up/down jump a row), a `table` view and a search field whose down arrow moves into the grid.
- **Game page**: a screenshot `carousel` with a caption, achievements with a progress bar, and dated news.
- **Friends**: made-up names with presence (online, in game, away, offline), an offline toggle and a short
  message box with a character count.
- **Downloads**: a queue that advances on an `every` timer at the speed set in settings, with pause, resume,
  reorder and cancel per item, pause all / resume all (`mod+shift+d`) and installed games when one finishes.
- **Settings**: theme (dark, light), language (English, Español, Français), cover size, sort, speed, uninstalled
  games and confirmations, each a declared setting, with keyboard-usable sliders and a reset.
- **Languages**: every visible text goes through `strings` and `t()`, with ICU plurals, in English, Spanish and
  French (`dir` is `auto` on the body).
- **Keyboard and commands**: every control has a role and a name; the commands back the buttons, menus, the
  context menu and the palette (`mod+shift+p`, `mod+p` for games); keys `mod+1..5`, `mod+f`, `mod+enter`,
  `mod+d`, `alt+left`, `escape` and the chords `mod+k mod+t` (theme) and `mod+k mod+l` (language).
- **Layouts**: from a phone's size to full screen, where the cover grid takes the extra width.
- **On a phone** (or in a window as narrow or as low as one): one page at a time (the `phone` form), with the store, your
  games, the downloads, your friends and you in the bar at the bottom. The library is shelves of covers; a game's page has
  Play as wide as the screen; a chat is a page over the list of friends; the menus, Settings and a game's properties are
  sheets. Held sideways, the places move to a rail on the left. It is the same state and the same commands, so a message
  half written is still there when the window changes size. Couch mode, the previews on hover and F12 stay with the wide
  window; a chip on a running game takes the screenshot (`parts/phone.lisp`, `parts/phone.json`).
- **Scenarios**: 35 in `index.scenarios.json` and `controls.scenarios.json`, covering each of the above, both themes, the three languages,
  keyboard-only use and the bugs found while walking the app across sizes, themes and languages.

- **The client's own controls** (`parts/client.lisp`, `parts/hub.lisp`, `parts/rewards.lisp`, `parts/game-panels.lisp`,
  their commands in `arcadia.lisp`): every menu item, bar button and link does
  something, and `controls.scenarios.json` proves each one. A Settings window (`mod+,`) with Interface, Downloads
  (a download region, a bandwidth limit, a schedule that keeps downloads to 1:00 to 7:00 UTC, downloading while
  playing, clearing the cache), Storage (two drives, usage by game, moving a game between them, uninstall) and Account
  pages; a game's properties with its installed files to browse, its drive, a move to the other drive, and a compatibility
  layer to force; product keys and gift codes (the demo ones are in `state.productKeys` and `state.giftCodes`); a game added
  from this computer; backup and restore through the file dialogs; offline mode; signing out and in; a couch mode in
  full screen with rows of your games, the store's, your friends and settings, driven by the arrow keys or a gamepad; a game's player hub with discussions, guides and screenshots, where a post opens
  on its thread (replies, a helpful vote, a box to reply in) and a screenshot opens big; your own screenshots of a game
  (F12 while it runs) in a viewer that steps and deletes; the controller's layout per game; browsing a game's installed
  files in its properties; notes on a game; filters and collapsing collections in the library, and new ones
  (`parts/collections.lisp`): games picked by hand, or dynamic, filled by a rule (installed, never played, favourites, a
  genre), renamed, changed or deleted from a shelf's pencil or a right click on its heading; votes on reviews. The store bar's Rewards is a points shop (each euro spent earns 100 points, the rewards redeemed shown on the profile) and its
  Experiments hold a discovery queue and a switch that hides owned games from the store. Exit is disabled with a tooltip
  (a document can't close the window it runs in).
- **The look**: aubergine and charcoal with an amber accent, a centred segmented navigation, flat pill bars, rounded
  cover tiles and a round mint play button, all through tokens.

### Gamepad

Not supported yet, on purpose. The library reads no gamepad or joystick today. GLFW already polls pads with
`glfwGetGamepadState`, so the simplest path is a host-level mapping from pad buttons to the key events the screen
already handles (d-pad to arrows, A to enter, B to escape, shoulders to `mod+1..5`). A screen then needs nothing new,
and every keyboard scenario covers the pad as well. A `gamepad` key name in `keys` can come later if a screen needs
buttons that keys can't express.

## What is in it

| Part | How it is made |
|---|---|
| Library, covers, details | A `split` (sidebar, covers, details) with a `tree` of collections, a repeated grid of cards with `image` covers (SVG files in `covers/`), and a `table` view with sorting |
| Top bar | `tabs` bound to `state.view` (role `tablist`), a search field, a palette button and a menu button (built-in `menu`); the window menu bar |
| Game page | The built-in `carousel` over the game's shots, achievements and news, all repeated from state |
| Friends, downloads | Repeated rows over state, an `every` timer for download progress, sliders with key bindings |
| Game actions | `commands` with titles, categories and icons; the same commands back the buttons, the menus, the context menu (built-in `contextMenu`) and the command palette |
| Quick pick | The built-in `quickPick` with two providers: games by name, and commands after `>` |
| Keys | `mod+p`, `mod+shift+p`, `mod+1..5`, `mod+f`, `mod+enter`, `mod+d`, `mod+shift+d`, `alt+left`, `escape` and the chords `mod+k mod+t`, `mod+k mod+l`, `mod+k mod+s` |
| Uninstall | The built-in `dialog`, shown only when the `launcher.confirmUninstall` setting is on |
| Feedback | The built-in `toast`, with a progress bar animated while a game "starts" |
| Stats | Bar, area and line charts from `examples/shared/components/charts.lisp`, stat cards (a local component) and a sessions `list` |
| Settings | Declared `settings` (theme, language, cover size, sort, download speed, uninstalled games, confirmations) and the built-in `settingsPage` |
| Look | Design tokens with dark and light variants switched by the theme setting; Lucide icons as a fallback font; rich text runs with bold, colour, a link and an icon |

## How it was built

1. Read `README.md` and `SCREEN_FORMAT.md`, then the kanban template and its scenarios for the shape of a real
   screen.
2. Wrote the screen in one go, then iterated with `affrescoui check` (fast, structural) and `affrescoui render -o`
   (a picture). Some errors only show at render time, such as a token where a length is expected.
3. Found the parameters of the built-in components (`dialog`, `toast`, `quickPick`, `contextMenu`, `settingsPage`,
   `menu`) from the checker's hints on a probe screen, since the docs name them but don't list their parameters.
4. Wrote nine scenarios (library, filter, table, play, uninstall, context menu, quick pick, stats, settings) and
   played them with `affrescoui test --out`, which also gives the captures. A second pass added the game page,
   friends, downloads, languages and themes, and grew them to 33.
5. Wrote `e2e_test.py`, the agent loop: the host runs the launcher, an agent reads it and proposes a change through
   the MCP server, renders the proposal, a `studio` peer approves it on `studio.sock`, and the change is checked on
   main. It then plays the scenarios. It runs in CI as the `mcp_game_launcher` test.

## How it holds together

- **Permissions:** `studio` peers (the person's client) change it directly; an agent's change waits for the person's review (on its card in the assistant chat, or from a `studio` peer). It keeps nothing with `persist`.
- **Threading and ownership:** it has no C++ of its own. The stock host owns the window and the screen, and runs the document on its UI thread.
- **Extension points:** a game is a record of `data.games` (models.lisp, its first ones in `seed/games.lisp`), a friend of `data.friends`; charts come from `../shared/components/charts.lisp`; `statCard` and `settingRow` are its local components.
- **Assets:** the pictures in `covers/` are simple vector drawings made for this project, under the repository's Apache-2.0 licence. The fonts' licences are with them in `../shared/fonts`.
