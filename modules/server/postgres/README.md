# postgres: the records in a PostgreSQL

A PostgreSQL under a `data::Store`, for a server whose processes are several. Target: `affrescoui::postgres`, in a build
with `-DAFFRESCOUI_POSTGRES=ON`; no other build has it, or anything of it.

| Header | What it is |
|---|---|
| `Postgres.hpp` | `openPostgres(Options)`: a connection, as `data::sql::Engine`; `data::Store::over()` makes a store of it |

An app says it in its infrastructure, and everyone who needs a connection opens one through `data::Where`:

```lisp
(defresource main "The records."
  :is (postgres :url "postgresql://shop@db.example:5432/shop" :password storePassword
      :signing grantsKey))
```

- **The same store.** Statements are those of `modules/shared/data`, in the SQL both databases understand; `PostgresWords` gives
  the tables PostgreSQL's types, and `PostgresDialect` says the few things that differ, so that numbers sort before texts and texts by
  their bytes, as in SQLite. A record's body is kept as it was written, and as `jsonb` beside it.
- **Values are bound**, always. A schema's name is small letters, digits and `_`, and is the only name put into a statement.
- **A connection to another machine is encrypted, and that machine proves who it is** (`sslmode=verify-full`, with the
  machine's own list of authorities, or `sslrootcert` in the address). Anything weaker is refused unless `Options::unverified`.
- **What signs who may enter is a secret too** (`:signing`, 32 characters or more, the same for every process). Beside a SQLite file
  the server makes its own key; here it would be each process's own, so a server with none refuses to start.
- **An address holds no password**: it may be written down. `Options::password` is apart, and no error quotes either.
- **One process writes records at a time**, as in SQLite, so that a rule read before a write still holds when it is kept. Reading
  waits for nobody, and messages are taken by many at once (`FOR UPDATE SKIP LOCKED`).
- **Writes tell the others** (`NOTIFY`, as the transaction is kept); `Engine::wait` listens.
- **A lost connection** fails what was under way, and the next statement connects again.
- **Refused:** a server older than 15, a database that isn't UTF-8, a text with a NUL in it, and what only a file can do
  (`Store::copy`, `Store::replicate`).

The client library is libpq, found by CMake or built alone from its official source (`cmake/AffrescoUIPostgres.cmake`).

Tests: `tests/server/postgres.cpp`; and the tests of the store, the delivery, the sign-in and the served example, which run on it
where `AFFRESCOUI_TEST_POSTGRES` is `postgresql://user:password@127.0.0.1:5432/database`:

```sh
AFFRESCOUI_TEST_POSTGRES=postgresql://... ./build/affrescoui_server_tests
AFFRESCOUI_TEST_POSTGRES=postgresql://... python3 tests/server/kill_osteria.py build/affrescoui_serve
```
