# documents: the document server

Keeps screen documents and their history on disk and shares them, live, with the people its tokens name (RFC 0003):
the live protocol over WebSockets, leases, presence, and each person's own documents. `apps/server` runs it.

| Header | What it is |
|---|---|
| `DocumentServer.hpp` | The server: a folder of documents, its people and its address |
| `TokenFile.hpp` | Tokens of people, of which a file keeps the SHA-256 only |
| `UserInfoVerifier.hpp` | OAuth access tokens, checked with their provider; and several verifiers as one |

Every peer shows a token before anything else; the rules are the documents' own `permissions`. Limits: `SECURITY.md`.
