# signin: who is who

Turns what a caller shows (a code, a token, a session) into a `Viewer`, which the caller can't choose. Target:
`affrescoui::signin`.

| Header | What it is |
|---|---|
| `SignIn.hpp` | `SignIn`: gives codes and tokens, lets in with them, says whether a sign-in still stands, ends it |
| `Grant.hpp` | `Grant`: what is given, its record and its signature; the readers of what is asked for |
| `Book.hpp` | `Book`: the chains of grants as they stand now (`server::Grants`), and the runs counted against them |
| `Vault.hpp` | `Vault`: where codes, tokens and sessions are kept; `openVault(where, key)`, three tables beside the records |
| `Routes.hpp` | `POST /sign-in` and `POST /sign-out`, the cookie, and who a request is (`proofOf`) |

- **What is kept is a hash.** A code or a token has 160 random bits and is shown once; its SHA-256 is found by its first 16 digits and compared
  whole in constant time.
- **A code** carries the names of its viewer (`{:table 7}`) and gives the role that `:signIn {:code {:gives ...}}` says. **A
  token** gives the role that the records say for its id each time it is looked at (a `defrole`'s `:who`), among those `:gives` lists.
- **A session** lasts 12 hours from its last use, 30 days at most, and never longer than what let its owner in. A page has it in
  a cookie no script can read (`HttpOnly`, `SameSite`, `Secure` behind TLS); a device keeps it.
- **One code or token has a thousand sessions** at most (`Options::sessionsEach`): with one more, the one unused longest ends.
- **Signing out**, or taking back a code, ends its sessions; `whenEnded` tells whoever holds connections of theirs, at once. Another
  process on the same store refuses the next call at once, and ends what was open within about a second.
- **A grant** is what each secret gives: whom it signs in, which roles, which commands (`:may`), which records (`:when`, in the small form
  of a rule), until when and how many runs. Whoever holds one hands a part of it on (`handOn`), eight deep at most and a hundred from one; an
  assistant's is such a part of its person's. What is handed on never holds more: a role, a command, a time or a count beyond the
  giver's is refused when it is asked for, and every link is asked again at every call. Taking one back ends all that came from
  it, at once (`POST /sign-in/grants`, `GET /sign-in/grants`, `POST /sign-in/grants/take-back`).
- **Each record is signed** with the server's own key (HMAC-SHA-256, over the record and its parent's signature), kept in `<store>.key`,
  which only its owner reads, or the infrastructure's secret that `:signing` names, where several processes share the store: a record written by anything else lets nobody in.
- **Guessing** is limited for each address, and only what fails counts: whoever shows what signs them in comes in, also
  from an address where others fail, since a whole office may share one. What can't be guessed is the 160 bits.
- `account` (an identity provider) isn't here yet: it is refused by its name.

Tests: `tests/server/signin.cpp`, `grants.cpp`, `grants_chains.cpp` (generated chains that must never widen), `grants_served.cpp`;
`tests/fuzz/grant.cpp`.
