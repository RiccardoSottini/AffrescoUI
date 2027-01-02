# AffrescoUI in a browser tab

A static site that runs AffrescoUI compiled to WebAssembly with Emscripten, drawing with WebGL2 (the library's
OpenGL ES 3.0 backend). It has these pages:

- `index.html`: the Launcher, the same screen as on a desktop, filling the page;
- `<app>.html`: an app the Launcher lists, from its Lisp version, and `<app>-json.html` from its JSON one;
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
NODE_PATH=<folder>/node_modules node tools/web/compare.mjs --open --browser=chromium
```

It opens every app's page of `build-web/site` in a browser without a window, through Playwright (installed in a folder of
yours), and fails if an app doesn't open and draw: the scenarios above run without a canvas or a window. Without `--open` it
also compares each page with the desktop's first frame at the same size, and writes the pictures and what differs to
`build-web/compare`.

A sign-in's timers are timeouts of the page: a program in a browser has no threads.

To look at the site on this computer, with its compressed copies and headers:

```sh
python3 tools/web/serve.py          # http://localhost:8000/
```

## The pages

`tools/web/site.py` writes the site: the Launcher's list of apps (`examples/launcher/lisp/apps.lisp`) is the site's, and
each page is `template.html` with one app's names in it. `site.js` starts the app.

- **An app fills its page.** Loading, and what went wrong, show over the app's place: a browser without WebGL 2, a file
  that didn't arrive, an app that failed, with the way back to the Launcher.
- **An app has an address of its own.** The Launcher opens an app by going to its page, so back, forward, reload, a
  bookmark and a new tab (Ctrl or Cmd with the press) do what they do everywhere. An app that closes
  its window goes back to the Launcher. The program asks for a page by an app's name only (`page.open`,
  `apps/ui/launcher/Page.cpp`), and the page takes only the names the build wrote in it: no address, no scheme, no other site.
- **A page loads its own app only.** The program and the fonts are in files every page shares; the app's files and
  the shared add-ons they name are one package, `apps/<app>.<hash>.pack`. The program is compiled while it arrives.
- **What an app saves stays in this browser**, in an IndexedDB database under the app's own name, which the program mounts
  as its data folder: an app is given its own and no other's. It is written every few seconds and as the person leaves. A
  second tab with the same app, a private window or a full storage opens the app without it, and says so.
- **What an app asks.** A page can grant one thing, the network, so nothing else is asked. The question comes when the app
  first reaches for a server, names only the servers the app declares, and is drawn by the host, over the app. A no holds
  until the page is left. SECURITY.md, "In a browser", has the rules.
- **Its language** is the browser's, or the nearest one the app has, until the person chooses one in the app.
- **As elements.** An app's address with `?view=html` shows the app as the page's own elements (`view.js`) in place of a
  canvas. `site.js` compares what follows the address's name with that one value, whole, and uses it for nothing else.

Sizes, in bytes, with emsdk 6.0.10 (`tools/web/build.sh` prints them for every page):

| File | Bytes | gzip | Brotli |
|---|---:|---:|---:|
| `affrescoui_launcher.js` | 301,041 | 66,698 | 57,601 |
| `affrescoui_launcher.wasm` | 25,203,069 | 7,713,827 | 5,144,428 |
| `affrescoui_launcher.data` | 1,821,946 | 856,566 | 696,895 |

| Page | Its own files | gzip | Brotli | First visit, gzip | First visit, Brotli |
|---|---:|---:|---:|---:|---:|
| launcher | 741,576 | 340,965 | 317,049 | 8,978,056 | 6,215,973 |
| flow | 545,394 | 120,311 | 95,904 | 8,757,402 | 5,994,828 |
| streak | 381,923 | 87,567 | 72,407 | 8,724,658 | 5,971,331 |
| sign-in | 418,874 | 96,605 | 80,653 | 8,733,696 | 5,979,577 |
| sinopia | 826,180 | 199,147 | 154,251 | 8,836,238 | 6,053,175 |
| tempera | 630,042 | 142,814 | 113,175 | 8,779,905 | 6,012,099 |
| modello | 1,517,205 | 840,224 | 783,408 | 9,477,315 | 6,682,332 |
| forge | 852,273 | 192,524 | 150,300 | 8,829,615 | 6,049,224 |
| quaderno | 423,794 | 98,652 | 81,940 | 8,735,743 | 5,980,864 |
| haven | 540,253 | 124,742 | 101,398 | 8,761,833 | 6,000,322 |
| tempo | 795,785 | 373,668 | 238,161 | 9,010,759 | 6,137,085 |
| arcadia | 2,106,216 | 430,404 | 306,325 | 9,067,495 | 6,205,249 |
| orrery | 437,129 | 100,470 | 82,772 | 8,737,561 | 5,981,696 |
| calamaio | 534,611 | 130,902 | 105,316 | 8,767,993 | 6,004,240 |

## On your phone

*Open on another device* in the desktop host ([`../apps/ui/launcher/README.md`](../apps/ui/launcher/README.md)) shows a code that opens
`device.html` in the phone's browser. The computer itself gives out this folder, on the local network, while the person
shares an app. Build it once with `tools/web/build.sh`: a host run from this source tree finds `build-web/site`. Elsewhere,
put it in a folder `device-site` beside the program, or name it with `--device-site DIR`. The page needs only these files:

`device.html`, `device.css`, `device.js`, `view.css`, `view.js`, the three `affrescoui_launcher` files (`.js`, `.wasm`
and `.data`), `affrescoui-mark.svg`, `favicon.svg`, `apple-touch-icon.png`; and the `.gz` copies of the program's files,
which the computer sends in their place: a third of the size.

The page starts the launcher with `--mirror` (`apps/ui/launcher/Mirror.cpp`): it connects to the computer that gave it out, gets
the app from it and draws it in a canvas that fills what the person sees of the page. A phone's own size picks the app's
form. The Toolbox is off there in this version: its tools need a keyboard or a pointer that hovers.

- **The code** is a secret after the address's `#`, which a browser never sends. `device.js` takes it out of the address
  bar before anything else runs, and gives it to the program once.
- **The ticket** the computer gives for later visits is kept in the page's `localStorage`, under the computer's address,
  replaced at each connection, and forgotten when the computer says it takes it no more, or refuses it three times in a
  row. A page added to the home screen has a storage of its own on some phones, so its first opening may ask for a new code.
- **A lost connection** (a phone's browser closes it in the background) is tried again after 0.5 s, then twice as long
  each time up to 15 s, and at once when the person looks at the page again.
- **Open in AffrescoUI** is a link on the page while the program downloads: AffrescoUI installed on the phone opens the
  app itself, with the code, which is still unspent then. The link goes when the page connects; pressed, the page doesn't
  connect any more, as the code is the other's.
- **The handle** at the screen's edge opens the page's own choices: *Continue at the computer* offers what the person is
  in the middle of to the computer, which asks whether to take it; *Whole app* shows when the computer sent only one part.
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

Each page carries its Content Security Policy in a `<meta>` tag: scripts and styles from the site only, none inline (and
`'wasm-unsafe-eval'`, which WebAssembly needs), connections to the site and to the servers the page's app declares, no
forms posted anywhere, no `<base>`, no plug-ins, and no referrer. A page shown inside another site's says so and doesn't
start its app; only a header can keep it from being shown there at all.

What a host adds, if it can:

- **Headers.** `_headers` has them in the form Cloudflare Pages and Netlify read. For another host, on every file:
  `Content-Security-Policy: frame-ancestors 'none'`, `X-Frame-Options: DENY`, `X-Content-Type-Options: nosniff`,
  `Referrer-Policy: no-referrer` and `Cache-Control: no-cache`; and, on the files with a hash in their name
  (`affrescoui_launcher.*`, `site.*`, `view.*`, `apps/*`), `Cache-Control: public, max-age=31536000, immutable` in place
  of the last.
- **Compression.** Those files have a `.br` and a `.gz` copy beside them, for a host that sends copies made before
  (nginx's `gzip_static` and `brotli_static`, Caddy's `file_server { precompressed br gzip }`). A host that compresses by
  itself needs neither.

Without any of it the site works: it is larger to download, and asks for its files again at each visit.

## What the site trusts

Nothing from the page's address. Which app a page opens, the files it loads and the pages it may go to come from its own
`<body>` (`data-app`, `data-package`, `data-files`, `data-apps`), written by the build. A query string or fragment is
never read, but for two things: the code in `device.html`'s fragment ("On your phone"), which is only a secret to prove
and names no program, app or server; and the ending `?view=html` ("The pages"), compared whole.

## Remote peers

A browser tab can't open local sockets, so a screen in a tab reaches a host only through a remote-peer server
(`affresco::net::PeerServer`, `modules/shared/net/README.md`), such as the document server. A screen whose `"channels"` entry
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

## Screen readers and text fields

The page holds the app's elements over the canvas, not seen but in their places, with real text fields
([ACCESSIBILITY.md](../ACCESSIBILITY.md#in-a-browser)). Any page that starts the program has them:

- The canvas's container needs `position: relative` (or absolute), and no style of the page's that reaches the elements
  inside it. The layer follows the canvas's place and size.
- The layer takes no pointer: a mouse or a finger reaches the canvas. Only once a screen reader pressed something on a
  touch device does it take the fingers too, so that what is under one is found; they go to the app all the same.
- `Module.accessibility = false`, set before the program starts, leaves the layer out. It is out as well when the app is
  shown as elements of the page (`Module.page`).

`check_access.mjs` reads and drives Streak and Flow through it, in headless Chromium and WebKit. It needs Playwright, and
checks axe's rules too when axe-core is there:

```sh
npm install --prefix /tmp/check playwright axe-core && npx --prefix /tmp/check playwright install chromium webkit
NODE_PATH=/tmp/check/node_modules node tools/web/check_access.mjs build-web/site
```

## Checking

`compare.mjs` draws every app at one size and scale on the desktop (`affrescoui render`, from a desktop build) and in the
site's pages, in headless Chromium and WebKit, and compares the pictures. A pixel is different when a channel is off by
more than 16 levels of 255, and a page passes with at most 0.5% of its pixels different, as two graphics drivers round
edges and letters a few levels apart; the pages that differ by design are listed in the script, each with its share and
why. It writes the pictures, and one that marks what differs, to `build-web/compare/`:

```sh
npm install --prefix /tmp/check playwright && npx --prefix /tmp/check playwright install chromium webkit
NODE_PATH=/tmp/check/node_modules node tools/web/compare.mjs build-web/site --size=1280x800 --scale=1
```

With `--open` it needs no desktop build: a page passes if its app opens and draws something.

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

`fs` works, on the page's own files in memory: `/assets`, gone when the tab closes, and the app's data folder, which is
kept ("The pages").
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
