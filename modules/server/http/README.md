# http: the listener

HTTP/1.1, WebSockets (RFC 6455) and server-sent events for the routes a program declares. It knows `core` and `net`
only: not the language, not the data, not the renderer. TLS ends in front of it, at what a deployment calls its entry.

| Header | What it is |
|---|---|
| `Request.hpp` | A request as it came (`Request`), and as a handler sees it (`Call`) |
| `RequestReader.hpp` | Bytes in, requests out, with no socket |
| `Answer.hpp` | An answer, its cookies, and an event stream's events |
| `Socket.hpp` | A WebSocket, and whether a request for one is let in |
| `Router.hpp` | Declared routes: a method and a path, and what each reads |
| `Server.hpp` | The listener: its limits, its entry, `drain()` |
| `SocketChannel.hpp` | A WebSocket as a core `Channel`, for what lives on one thread |

```cpp
auto router = std::make_shared<http::Router>();
router->add({.path = "/api/{name}", .handler = [](const http::Call& call) {
	return http::textAnswer(200, "text/plain", "hello " + call.parameters.at("name"));
}});
http::Server server(router, {.listen = "127.0.0.1:7420"});
```

## How it works

One thread waits for every connection with `kqueue`, `epoll` or, on Windows, `WSAPoll`, reads what comes and writes what can leave.
It never runs a handler: those run on a few threads (`ServerOptions::threads`), and each WebSocket and each stream is
told one thing at a time, in order. An idle connection has no thread and no buffer.

- **Reading.** Whatever two readers could understand in two ways is refused: a length said twice or both ways, a bare
  line feed, a folded header, a space before a colon, a chunk's extension, a trailer. HTTP/1.0 isn't answered.
- **What reaches a handler** is what its route declares: headers and cookies by name, the path's parameters decoded.
  A program's route can't declare `Authorization`, the session's cookie or a forwarded address (`reservedHeader()`).
- **What leaves** always has the security headers, which a handler can't replace. An answer with a line break in a
  value isn't sent: the caller gets a 500 and the log says why.
- **Whom it believes.** `Host` must be one of its names. `X-Forwarded-For` counts only from `Entry::from`. A page of
  another website is told that it may read only when `ServerOptions::origins` names it, and never brings the session.
- **Limits** (`Limits`): the head, the body, messages, connections, requests of one address (an IPv6 client is its /64
  network), and time for each. Behind an entry, a WebSocket or a stream counts for the client it serves. A reader too
  slow for what waits for it is cut.

`GET /healthz` and `GET /livez` answer while the process is alive; `GET /readyz` asks `ServerOptions::ready`. A handler has no time
limit of its own: whoever writes one that waits bounds the wait.

Tests: `tests/server/http_*.cpp`; fuzzing: `tests/fuzz/http_request.cpp`, `tests/fuzz/websocket.cpp`.
