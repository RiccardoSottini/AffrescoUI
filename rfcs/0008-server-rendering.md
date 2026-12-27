# RFC 0008: Rendered on the server, live in the browser

- **Issue:** none yet
- **Author:** the maintainer
- **Changes:** the server (`apps/server`), the module `html`, the app's manifest (one new key, `web`), the security model (who may
  open an app over the web)
- **Builds on:** RFC 0007 (the HTML view; an app on several devices), RFC 0003 (sign-in and the document server)

## The problem

An app opened by a link in a browser shows nothing until the whole engine has loaded: 9.63 MB with gzip before anything is
drawn. On a phone's connection that is seconds of an empty page. Its records, too, live either in that browser alone or on someone's
computer: there is no server that runs an app for its visitors.

Web frameworks solved this by splitting an app in two: the server makes the first page and keeps what must stay there (data,
secrets, heavy work), and the browser gets only what has to react at once. This RFC brings that split to an app written once in Lisp or JSON,
**without its author writing two programs or an interface between them.**

Out of scope: naming single functions or parts of an app that run only on the server (a later RFC, with what they return and who
may call them); many servers sharing one app; working offline.

## The design

### Why it needs no second program

The same engine runs on a server, natively and without drawing, and in a browser, as WebAssembly. RFC 0007 already splits a running
app between a **home** (history, records, services, permissions) and **devices** (their own state, their own drawing). Here the home is a session on
a server, and the device is a browser. So the line between server and client is the one that exists:

| Runs on the server | Runs in the browser |
|---|---|
| Records, queries, migrations | The state places that are each device's own: what is selected, an open menu, a text being typed |
| Services, connections and their secrets | Layout, animation, scrolling, drawing |
| Permissions, history, review | The actions that touch only those places |

An app moves that line with the keys it has: `devices.own`, `devices.shared` and `permissions.data`.

### One page, three stages

```
 1. first page        the server evaluates the app and sends HTML: text, layout, colours. Readable with no script
 2. live, from server a small script sends presses and typing over a WebSocket, and applies the patches that come back
 3. live, in browser  the engine has loaded in the background: it takes the page over, and the server becomes its home
```

- **Stage 1** is the HTML view's page for the visitor's likely size and form (from the browser's hints, else a wide one), in their language and colour
  scheme. The real size corrects it as soon as stage 2 connects.
- **Stage 2** needs only the script that applies patches. Typing, scrolling and focus are the browser's own, so they don't wait for the network.
  Presses made before the connection is open are kept and sent, in order.
- **Stage 3** takes the state over with RFC 0007's `continue` message (own places, the field with the focus, its text and caret), so nothing the
  person was doing is lost. It is skipped where it isn't worth it. The server's operator turns it on (`--engine SITE`, the
  folder of the browser build): the engine gets the app's program and its whole state, so an app with `connections`, `services`,
  `channels` or rules in `permissions.data` never reaches this stage, and stays live from the server.

An app chooses in its manifest, `app.json` or `app.lisp`; every key has a default, so an app needs no change:

```json
"web": { "render": "auto", "public": false }
```

| `render` | Stages | For |
|---|---|---|
| `"static"` | 1 | A page that is the same for everyone: made once for each revision, language and scheme, then served from a cache |
| `"server"` | 1, 2 | Forms and lists on slow devices; nothing of the engine is downloaded |
| `"client"` | 1, 3 | (needs `--engine`) An app that must react without the network at every press |
| `"auto"` (default) | 1, 2, then 3 | Everything else. Without `--engine` it stays at stage 2 |

`public` is whether someone who hasn't signed in may open it (default `false`). A visitor has a session of their own; what they do
is kept only if the app has a signed-in person.

### Caching

A `static` page is keyed by the app's commit, the language, the colour scheme and the form. A new commit makes a new key, so an accepted
change is online at once and an old page is never served for it. A page made for a signed-in person, or that read a record or a service, is never cached
(`Cache-Control: no-store`). The engine's files have their hash in their name and are cached for good.

### Running it

```sh
affrescoui_server --folder data --app examples/flow/lisp    # serves the app at http://127.0.0.1:7420/
affrescoui_server --folder data --app examples/flow/lisp --engine build-web/site    # and lets the engine take its pages over
affrescoui site examples/streak/lisp -o site                # writes the static pages, for any web server
```

## The alternatives

- **Compile the app to JavaScript for the client.** A second implementation of the language; see RFC 0007.
- **Only a smaller engine.** Worth doing, and RFC 0007 does it; but even one third of the size is seconds on a slow network, and data on a server is
  still missing.
- **Send pictures of the app.** Fast to show, and useless to read, select, translate or search.
- **Mark every part as server or client from the start,** as some frameworks do. It is the most asked-about and the most misunderstood part of
  them. The records and the state already say where a thing belongs; marking single functions can come later, on top.
- **Do nothing.** An app is opened by link only by those who wait.

## The cost in tokens

One optional key in the manifest. Nothing an agent reads or writes for an app's screen changes.

## Performance

Measured on the habit tracker's static page: 126 KB of HTML, 17.7 KB with gzip, and the page's script is 11 KB with gzip, so the text a
visitor reads arrives in under 30 KB, within the aim of 60 KB. The fonts come after it, and the text shows without waiting for them.

Not measured yet: the time to the first text and until a press works, on a slow phone connection; the round trip of a press in stage 2, on the
local machine and at 50 ms; what stage 3's take-over costs, and whether a frame is lost at it; the memory of a session on the server, and how many
sessions one core carries. The aims stay: first text under one second on a slow phone connection, no frame lost at the take-over.

## Security review

- **New input:** events from anyone who can open the page. They go through the engine's input as a person's do, are typed and bounded (size,
  rate, open sessions for each address and in all, idle time), and name parts only by ids the server gave that session. A new fuzz target reads them.
- **Capabilities:** a session gets those the server's operator granted that app, never what an app asks for. A visitor can't review, accept, change
  permissions or reach another session. A change of the app from a session waits for review, as from any device.
- **Secrets:** the server sends HTML made from what is shown, and state only at stage 3, held to `permissions.data`. A test puts a secret in a service, a
  connection and a hidden place, and looks for it in every byte sent.
- **Markup:** as RFC 0007: elements and escaped text, never strings joined into HTML; a strict content security policy with no inline script.
- **The web's own attacks:** the WebSocket checks its origin; the session's token is random, in a cookie that scripts can't read, `SameSite=Strict`; no
  request that only reads changes anything; pages can't be framed by other sites.
- **By default the server listens on this machine only.** Beyond it, it needs a proxy that ends TLS, as the document server does today.
- **Timers and callbacks:** a session's end closes its screen, its timers, its services and its socket; tests count them.

## Compatibility

Additive. `web` is a new optional key of the manifest, in the schema and the reference. The document server's folder, tokens and protocol stay; an app is served beside
them. A browser that has no WebAssembly stays at stage 2.

## Open questions

- **Which form for the first page** when the browser gives no hint of its size: one guessed form, corrected on connection, or two forms and a media query?
- **When stage 3 is worth it:** always once the browser is idle, or only after the person has used the app for a while?
- **Functions that run only on the server,** called from an app's code: the next RFC.
