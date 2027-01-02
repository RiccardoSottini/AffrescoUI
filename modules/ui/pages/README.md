# pages: an app over the web, as pages

Runs an app for each person who opens it and gives their browser elements, readable with no script (RFC 0008): the
first page as HTML, then patches over a WebSocket, and the engine where a browser may have the app. It listens on
nothing and knows nothing of the server's modules: whatever listens asks it, as `apps/server` does with
`modules/server/http`.

| Header | What it is |
|---|---|
| `AppPages.hpp` | The app: `answer()` a request, `admit()` and `opened()` a page's connection, `turn()` its sessions |
| `PageRequest.hpp` | A request and an answer in this module's words, and what a browser says of itself |
| `AppSession.hpp` | One app for one person, in a window nobody sees |
| `LivePage.hpp` | A session's window as messages for its page |
| `PageEngine.hpp`, `EngineFiles.hpp` | The engine that takes a page over, and its files |
| `FirstPage.hpp` | The document of a first page |
| `StillPage.hpp` | Pages that need no server (`affrescoui site`) |
| `PageMessage.hpp` | What a page's script says, read within bounds |
| `PageFonts.hpp`, `WebFiles.hpp` | The files a page asks for |

`answer()` and `admit()` come from any thread; everything else is the main one's. How it behaves:
[`apps/server`](../../../apps/server/README.md); what it protects: `SECURITY.md`, "An app over the web". The page's scripts and
sheets are in `web/`, built in.
