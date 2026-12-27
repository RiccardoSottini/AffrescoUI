# AffrescoUI in a browser tab

A static site that runs AffrescoUI compiled to WebAssembly with Emscripten, drawing with WebGL2 (the library's
OpenGL ES 3.0 backend). It has three kinds of page:

- `index.html`: the template picker, a link per template;
- `<template>.html`: one template in the host, the same program as `affrescoui_launcher` on a desktop;
- `device.html`: an app that runs on a computer, opened on a phone ("On your phone", below).

The files here are the site's sources; `tools/web/build.sh` builds the programs and writes the site.

## Building

You need emsdk **6.0.10** (`AFFRESCOUI_EMSDK_VERSION` in `cmake/AffrescoUIWeb.cmake`; another release builds, and the
script warns), Ninja, CMake and Python 3.

```sh
git clone https://github.com/emscripten-core/emsdk.git
emsdk/emsdk install 6.0.10 && emsdk/emsdk activate 6.0.10 && source emsdk/emsdk_env.sh
tools/web/build.sh          # the build in build-web/, the site in build-web/site/
```

The build is Release. It makes `affrescoui_launcher` for the browser, and the command-line tool
`affrescoui` for Node, which plays the templates' scenarios on the same WebAssembly (those that draw pictures are
left out, and counted: Node has no OpenGL):

```sh
node build-web/affrescoui.js test examples/flow/lisp/index.scenarios.json
```

## Checking

```sh
node tools/web/check.mjs    # Node 22 or later, and Chrome (CHROME names another one)
```

It opens every app's page of `build-web/site` in a headless Chrome, presses *Allow selected*, and fails if the app doesn't
draw then: the scenarios above run without a canvas or a window. It takes under a minute, and writes the page's own messages
for what failed.

## What the site holds

The templates' folders (`examples/templates.json`) and `examples/shared` are preloaded into the host under `/assets`
(`/assets/flow`, `/assets/shared`, ..., without their C++ sources), in the `.data` file next to its `.wasm`.

Measured with emsdk 6.0.10 (Release, `gzip -9`):

| File | Size | Gzipped |
|---|---|---|
| `affrescoui_launcher.wasm` | 24.2 MB | 7.40 MB |
| `affrescoui_launcher.data` (the assets) | 5.26 MB | 1.96 MB |

## On your phone

*Open on your phone* in the desktop host ([`../apps/host/README.md`](../apps/host/README.md)) shows a code that opens
`device.html` in the phone's browser. The computer itself gives out this folder, on the local network, while the person
shares an app. Build it once with `tools/web/build.sh`: a host run from this source tree finds `build-web/site`. Elsewhere,
put it in a folder `device-site` beside the program, or name it with `--device-site DIR`. The page needs only these files:

`device.html`, `device.css`, `device.js`, `affrescoui_launcher.js`, `affrescoui_launcher.wasm`,
`affrescoui_launcher.data`, `affrescoui-mark.svg`, `favicon.svg`, `apple-touch-icon.png`; and the `.gz` copies of the
three `affrescoui_launcher` files, which the computer sends in their place: a third of the size.

The page starts the launcher with `--mirror` (`apps/host/Mirror.cpp`): it connects to the computer that gave it out, gets
the app from it and draws it in a canvas that fills what the person sees of the page. A phone's own size picks the app's
form. The Toolbox is off there in this version: its tools need a keyboard or a pointer that hovers.

- **The code** is a secret after the address's `#`, which a browser never sends. `device.js` takes it out of the address
  bar before anything else runs, and gives it to the program once.
- **The ticket** the computer gives for later visits is kept in the page's `localStorage`, under the computer's address,
  replaced at each connection, and forgotten when the computer says it takes it no more, or refuses it three times in a
  row. A page added to the home screen has a storage of its own on some phones, so its first opening may ask for a new code.
- **A lost connection** (a phone's browser closes it in the background) is tried again after 0.5 s, then twice as long
  each time up to 15 s, and at once when the person looks at the page again.
- **What it says**, in English, Spanish or French: connecting, "Scan a new code" (used, expired or forgotten),
  "Disconnected, trying again" (a line over the app's top, which stays usable: what is changed waits for the connection), and a browser without WebGL 2. The app's own
  notices, such as a change the computer didn't take, show the same way for a few seconds, in English.
- **The policy** in its `<meta>` tag: scripts and styles from the same origin only and `'wasm-unsafe-eval'`, no inline
  script, no other origin at all. It lets the page open WebSockets (`ws:`) without naming the computer, whose address
  the file can't know: the computer's server narrows that to itself with its own `Content-Security-Policy` header, and a
  browser applies both.

## Getting the build

Nothing here deploys. The site is plain files: build them with `tools/web/build.sh`, or download them from a workflow
run, and serve the folder with a static server you run yourself that serves `.wasm` as `application/wasm`. The
read-only workflow `.github/workflows/web.yml` builds the folder on pull requests and pushes to `master` (unless they
change prose alone) and keeps it
as the run's `web-site` artifact; the release workflow keeps it, zipped, as its run's `web-build` artifact (it is not a
file of the GitHub Release). Nothing uploads it anywhere else.

Each page carries its Content Security Policy in a `<meta>` tag: scripts from the site only (and
`'wasm-unsafe-eval'`, which WebAssembly needs), styles from the site, no forms posted anywhere, no `<base>`, no
plug-ins, and no referrer. A host that adds headers can repeat them; nothing else is needed.

## What the site trusts

Nothing from the page's address. Which program a page starts and which template it shows come from its own `<body>`
(`data-program`, `data-screen`), written by the build, and `site.js` checks both against fixed lists before loading
anything. A query string or fragment is never read, but for the code in `device.html`'s fragment ("On your phone"),
which is only a secret to prove: it names no program, app or server.

## Remote peers

A browser tab can't open local sockets, so a screen in a tab reaches a host only through a remote-peer server
(`affresco::net::PeerServer`, `modules/net/README.md`), such as the document server. A screen whose `"channels"` entry
has a `ws://` or `wss://` address (SCREEN_FORMAT.md, "Channels and persistence") connects to it, natively through the
net module's client and in a tab through the browser's WebSocket:

```sh
affrescoui_server --folder screens --listen 127.0.0.1:7420 --origin https://your-site.example
```

- Off the loopback, the server needs `--allow-remote` and TLS in front of it (`apps/server/deploy/`, Caddy or nginx),
  so the page connects with `wss://`. `ws://` is accepted on the loopback only, by the page's policy and by the
  library.
- `--origin` names the site's origin: the server refuses an upgrade from any other page.
- The token is never in the screen or the page's address: the program gives it (`Screen::connectChannel()`), and it
  leaves its memory only as the connection's first message (a browser's WebSocket can't send an `Authorization`
  header).
- Every message is bounded by the client's limits, as on a desktop.

## What a browser can't do

The services registry reports these missing, and a screen that declares them gets a refusal it can show, never a
crash:

| Missing | Why |
|---|---|
| Processes and JSON-RPC programs | A page runs no programs |
| Pseudo terminals | The same |
| Watching folders | Files live in the page's memory (MEMFS) and nothing else changes them |
| Local sockets (the host's `studio.sock`, `agent.sock`) | A page can't listen; use a remote-peer server |
| A peer server, a sign-in's loopback redirect | The same: a sign-in uses a window of the page instead |

`fs` works, on the page's own folder in memory: `/assets` and what the screen writes, gone when the tab closes.
The network uses the browser's `fetch` and `WebSocket` (with the library's allowlist and limits, credentials never
sent and redirects refused), not libcurl.

## One thread, and what it costs

The build has no threads: they need `SharedArrayBuffer`, which needs a cross-origin-isolated page (headers a plain
static host may not send). So:

- The main loop runs on `emscripten_set_main_loop`, a frame per browser animation frame, instead of a loop that waits
  for events.
- Background tasks run inline on the main thread: a long one (a big search, a large file) holds up the frame it runs
  in.
- A request goes through `fetch` and its answer comes back on the main thread between frames; there is no worker to
  read a large body.
- A sign-in's timers are timeouts of the page.
- Nothing is watched and no process runs (above).

The page has one canvas, so one window at a time: an app that asks the person for permissions opens once the prompt's
window is destroyed.
