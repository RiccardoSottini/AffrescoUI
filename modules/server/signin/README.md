# signin: who is who

Turns what a caller shows (a code, a token, a session) into a `Viewer`, which the caller can't choose. Target:
`affrescoui::signin`.

| Header | What it is |
|---|---|
| `SignIn.hpp` | `SignIn`: gives codes and tokens, lets in with them, says whether a sign-in still stands, ends it |
| `Vault.hpp` | `Vault`: where codes, tokens and sessions are kept; `openVault(file)`, two tables of a SQLite file |
| `Routes.hpp` | `POST /sign-in` and `POST /sign-out`, the cookie, and who a request is (`proofOf`) |

- **What is kept is a hash.** A code or a token has 160 random bits and is shown once; its SHA-256 is found by its first 16 digits and compared
  whole in constant time.
- **A code** carries the names of its viewer (`{:table 7}`) and gives the role that `:signIn {:code {:gives ...}}` says. **A
  token** gives the role that the records say for its id each time it is looked at (a `defrole`'s `:who`), among those `:gives` lists.
- **A session** lasts 12 hours from its last use, 30 days at most, and never longer than what let its owner in. A page has it in
  a cookie no script can read (`HttpOnly`, `SameSite`, `Secure` behind TLS); a device keeps it.
- **Signing out**, or taking back a code, ends its sessions; `whenEnded` tells whoever holds connections of theirs, at once.
- **Guessing** is limited for each address, whatever it shows next.
- `account` (an identity provider) isn't here yet: it is refused by its name.

Tests: `tests/server/signin.cpp`.
