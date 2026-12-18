# psql_orm

A header-only C++ ORM for PostgreSQL, built the way [sqlite_orm](https://github.com/fnc12/sqlite_orm) is built: the
schema is declared in C++ over plain structs, queries are C++ expressions serialized to SQL, results come back as
structs. It talks to the server through libpq. Site: [psqlorm.org](https://psqlorm.org).

**Status: early development.** The API is fixed in advance in [docs/api-plan.md](docs/api-plan.md) and implemented
one feature at a time in the order of its section 11. What works today is the 2023 core: `make_storage`,
`make_table`, `make_column`, `primary_key()`, `insert`, `update`, `get`, `get_all`, `remove`, `remove_all`, `begin`,
`end`, with the connection and errors of item 2 and the parameters and types of item 3 (below).

```cpp
#include <psql_orm/psql_orm.h>

struct User {
    int id = 0;
    std::string name;
};

int main() {
    using namespace psql_orm;
    auto storage = make_storage("host=localhost dbname=app",
                                make_table<User>("users",
                                                 make_column("id", &User::id, primary_key()),
                                                 make_column("name", &User::name)));
    storage.insert(User{1, "Ann"});  // connects on first use
    User user = storage.get<User>(1);
    std::vector<User> users = storage.get_all<User>();
}
```

## Connection and errors

`make_storage` takes a libpq connection string or URI (`postgresql://user@host/db`), or keyword/value pairs that go to
`PQconnectdbParams` unescaped: `make_storage(connection_params{{"host", "localhost"}, {"dbname", "app"}}, ...)`.
The connection opens on first use; `storage.open()` opens it now and reports a failure early. One storage is one
`PGconn`: movable, not copyable, not thread-safe.

```cpp
storage.on_open = [&storage](PGconn *) {           // after every connect, reset() included
    storage.set_config("search_path", "app");      // SELECT set_config($1, $2, false)
};
storage.server_version();      // 190001 for 19.1
storage.backend_pid();
storage.transaction_status();  // PQTRANS_IDLE, PQTRANS_INTRANS, ...; PQTRANS_UNKNOWN before connecting
storage.is_open();
storage.reset();               // reconnect (PQreset), for example after a connection_error
```

Errors:

- `psql_orm::pg_error` (a `std::system_error`) for errors reported by the server: `sqlstate()`, `severity()`,
  `message()`, `detail()`, `hint()`, `schema_name()`, `table_name()`, `column_name()`, `constraint_name()`;
  `error.code() == psql_orm::sqlstate::unique_violation`, `is_integrity_constraint_violation()`,
  `is_serialization_failure()`.
- `psql_orm::connection_error` when connecting fails or the connection is lost.
- `std::system_error` with `psql_orm::orm_error_code` for errors of the library: `not_found`,
  `column_count_mismatch`, `type_mismatch`, `unsupported_server_setting` (a server with
  `standard_conforming_strings = off` is refused when the connection opens), `primary_key_out_of_range`.

## Parameters and types

No value is ever written into the SQL text: every value goes as a parameter `$1`, `$2`, ... with the OID of its type,
and parameters and results use the binary format of PostgreSQL, which does not depend on session settings and is
exact for floating point. Every identifier is double-quoted, so table and column names keep their case and may be
keywords.

```cpp
storage.insert(User{1, "it's fine"});  // INSERT INTO "users" ("id", "name") VALUES ($1, $2)
storage.get<User>(1);                  // SELECT "id", "name" FROM "users" WHERE "id" = $1
```

| C++ | PostgreSQL |
| --- | --- |
| `bool` | `boolean` |
| `int16_t` | `smallint` |
| `int32_t` | `integer` |
| `int64_t` | `bigint` |
| `float` | `real` |
| `double` | `double precision` |
| `std::string` (read also from `varchar`, `char`, `name`) | `text` |
| `std::optional<T>` | `T` or `NULL` |

Unsigned integers do not compile: PostgreSQL has no unsigned types. The type of every result column is checked against
the C++ field before the rows are read; a column of another type, or a `NULL` into a field that is not
`std::optional`, is `std::system_error` with `orm_error_code::type_mismatch`. Other types follow in the order of the
plan; `psql_orm::type_traits<T>` (D8) is where they plug in.

A primary key may have several columns: mark each with `primary_key()`, and pass one id per key column, in the order
of declaration, to `get` and `remove`; `update` compares all of them.

Each id is converted to the C++ type of its key column, never narrowed: an id that type cannot hold exactly
(`int64_t(1) << 32` for an `int32_t` key, `70000` for `int16_t`, `-1` as `uint64_t`) is `std::system_error` with
`orm_error_code::primary_key_out_of_range` before the query is sent, and a fractional id for an integral key does not
compile.

```cpp
make_table<Membership>("memberships",
                       make_column("team", &Membership::team, primary_key()),
                       make_column("user_id", &Membership::userId, primary_key()),
                       make_column("role", &Membership::role));
storage.get<Membership>("core", 7);  // ... WHERE "team" = $1 AND "user_id" = $2
```

## Requirements

- C++17: GCC 9, Clang with libc++ 8 (Xcode 11), Visual Studio 2017 15.9 or newer (docs/api-plan.md, D1).
- libpq 14 or newer (D3): `libpq-dev` on Debian and Ubuntu, `libpq-devel` on Fedora, `brew install libpq` on macOS,
  the PostgreSQL installer on Windows.

## Using it

The library is one header, `include/psql_orm/psql_orm.h`. With CMake:

```cmake
add_subdirectory(psql_orm)  # or: find_package(psql_orm CONFIG REQUIRED) after `cmake --install`
target_link_libraries(app PRIVATE psql_orm::psql_orm)
```

`psql_orm::psql_orm` brings the include directory, C++17 and libpq (`PostgreSQL::PostgreSQL`, found by
`find_package(PostgreSQL)` or `pkg-config libpq`; point CMake at a non-standard libpq with `-DPostgreSQL_ROOT=...` or
`-DCMAKE_PREFIX_PATH=...`).

## Developing

The sources are the split headers under `dev/`; `include/psql_orm/psql_orm.h` is generated from them and committed.
After changing `dev/`, regenerate it:

```sh
python3 scripts/amalgamate.py
```

Build and run the tests (in one thread):

```sh
cmake -S . -B build
cmake --build build -j1
ctest --test-dir build --output-on-failure
```

ctest runs four tests:

| Test | What it checks | Needs |
| --- | --- | --- |
| `amalgamation_up_to_date` | `include/psql_orm/psql_orm.h` is what `scripts/amalgamate.py` generates | Python 3 |
| `header_check` | the amalgamated header compiles alone and its storage reports a failed connection | — |
| `unit` | Catch2 tests that need no server, libpq replaced through `libpq_api` by `tests/mocks/LibpqFake` | Catch2 3 (fetched if not installed) |
| `integration` | Catch2 tests tagged `[integration]`, against a real server | PostgreSQL |

The integration tests connect with the libpq connection string in `PSQL_ORM_TEST_CONNINFO`; when it is not set, libpq
takes `PGHOST`, `PGPORT`, `PGUSER`, `PGPASSWORD`, `PGDATABASE` and its defaults. They drop and create a table `t`, so
give them a database of their own. A disposable server:

```sh
docker run -d --name psql_orm_test -e POSTGRES_PASSWORD=psql_orm -p 5432:5432 postgres:19
export PSQL_ORM_TEST_CONNINFO="host=localhost user=postgres password=psql_orm dbname=postgres"
```

Without a server, run `ctest --test-dir build -LE integration`.

CI (`.github/workflows/ci.yml`) builds every pull request with the compilers of D1 (the minimums, the minimums of the
asynchronous part and current versions) on Linux, macOS and Windows, and runs the integration tests against the oldest
and the newest supported PostgreSQL.

## License

psql_orm has two licenses, like sqlite_orm:

- [GNU AGPL-3.0](LICENSE) for open-source software;
- a commercial license ([COMM-LICENSE](COMM-LICENSE)) for closed-source software, after purchase: see
  [psqlorm.org/pricing-and-license](https://psqlorm.org/pricing-and-license/) or write to fnc12@me.com.
