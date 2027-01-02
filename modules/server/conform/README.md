# conform: recorded exchanges with a server

The standard is checked by files, not by reading an implementation (RFC 0009, section 20). This module reads those files
(`tests/exchanges`, whose README describes them) and plays them against a server, however it is reached. It knows no
server: only `core`. Target: `affrescoui::conform`; the command is `affrescoui conform`.

| Header | Offers |
|---|---|
| `Exchange.hpp` | `readExchange`: a file, line by line, bounded; `Names`: the values an exchange names, put into what is sent and compared with what comes |
| `Player.hpp` | `play`: a file against a `Way` to a server; `Played`: kept, broken with the line and what differed, or skipped with what is missing |
| `NetworkWay.hpp` | A `Way` to an address, over a `network::Network` |

A file that a `Way` can't play is skipped and says why, and is never counted as kept: it needs something no message brings
about, nobody is signed in for a role, or it has lines of the live binding and the way has none.

Tests: `tests/server/conform.cpp`, which plays the files in memory, over the loopback, and against the example served
whole; `tests/server/conform_osteria.py`, which plays them with the command against `affrescoui serve`.
