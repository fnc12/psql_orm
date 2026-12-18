# psql_orm

A header-only C++ ORM for PostgreSQL, built the way [sqlite_orm](https://github.com/fnc12/sqlite_orm) is built: the
schema is declared in C++ over plain structs, queries are C++ expressions serialized to SQL, results come back as
structs. It talks to the server through libpq. Site: [psqlorm.org](https://psqlorm.org).

**Status: early development.** The API is fixed in advance in [docs/api-plan.md](docs/api-plan.md) and implemented
one feature at a time in the order of its section 11. What works today is the 2023 core: `make_storage`,
`make_table`, `make_column`, `primary_key()`, `insert`, `update`, `get`, `get_all`, `remove`, `remove_all`, `begin`,
`end`, with the connection and errors of item 2, the parameters and types of item 3 and the schema of item 4 (below).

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
  `standard_conforming_strings = off` is refused when the connection opens), `primary_key_out_of_range`,
  `nul_in_string_literal`, `column_not_found`.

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

A primary key may have several columns (see Schema): pass one id per key column, in the order of the key, to `get`
and `remove`; `update` compares all of them.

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

## Schema

Tables are declared with their constraints and created from the declaration (D5):

```cpp
auto storage = make_storage("host=localhost dbname=app",
    make_table<User>("users",
        make_column("id", &User::id, primary_key(), identity()),
        make_column("email", &User::email, unique(), collate("C")),
        make_column("name", &User::name),                       // std::optional: nullable
        make_column("status", &User::status, default_value("new")),
        make_column("department_id", &User::departmentId, references(&Department::id).on_delete.cascade()),
        check(length(&User::email) > 3)),
    make_table<Department>("departments",
        make_column("id", &Department::id, primary_key(), identity().always()),
        make_column("name", &Department::name)),
    make_table<Line>("lines",
        make_column("order_id", &Line::orderId),
        make_column("position", &Line::position),
        make_column("price", &Line::price, check(c(&Line::price) >= 0)),
        make_column("quantity", &Line::quantity, default_value(1)),
        make_column("total", &Line::total, generated_always_as(c(&Line::price) * &Line::quantity).stored()),
        primary_key(&Line::orderId, &Line::position)));
storage.create_table<Department>();  // CREATE TABLE "departments" ("id" bigint NOT NULL PRIMARY KEY
                                     //   GENERATED ALWAYS AS IDENTITY, "name" text NOT NULL)
storage.drop_table<Line>();          // DROP TABLE "lines"
```

- `NOT NULL` follows the C++ type: every column is `NOT NULL` except `std::optional` ones.
- Column options: `primary_key()`, `unique()`, `identity()` (`GENERATED BY DEFAULT AS IDENTITY`) or
  `identity().always()`, `default_value(...)`, `check(...)`, `collate("...")`,
  `generated_always_as(...).stored()`, `references(&O::m)` with `.on_delete` / `.on_update` and one of
  `cascade()`, `restrict_()`, `set_null()`, `set_default()`, `no_action()`.
- Table constraints, among the columns: `primary_key(&O::a, &O::b)`, `unique(&O::a, &O::b)`, `check(...)`,
  `foreign_key(&O::a, &O::b).references(&P::x, &P::y)` with the same actions.
- `insert` leaves identity and generated columns to the server; `update` does not set generated columns nor
  `identity().always()` ones.
- Checks, defaults and generated columns are expressions: columns `c(&O::m)` (or a member pointer next to one),
  constants, `==` `!=` `<` `<=` `>` `>=` `&&` `||` `!` `+` `-` `*` `/` `%`, `is_null(...)`, `is_not_null(...)`,
  `length(...)`, `lower(...)`, `upper(...)`, `now()`. A statement such as `CREATE TABLE` takes no parameters, so
  the constants of the declared schema, and only they, are written into its text as literals by one rule
  (D7): strings `'it''s'` (backslashes as they are, never `E'...'`; a NUL character throws
  `orm_error_code::nul_in_string_literal`), integers `42` and `(-1)`, `double` and `float` in a round-trip form
  (`0.5`, `100.0`, `'NaN'::double precision`), `TRUE` / `FALSE`, `NULL`. A type of your own is a constant when its
  `type_traits<T>` has `to_literal`, written as `'<text>'::<sql type>`.
- A primary key may have several columns: either `primary_key()` on each of them, in the order of declaration, or
  `primary_key(&O::a, &O::b)` on the table, in its order; `get` and `remove` take the ids in the order of the key.
- A member pointer that is not a column of its table is `orm_error_code::column_not_found`.

## sync_schema

`sync_schema()` brings every declared table to its declaration, in one transaction: either everything is applied
or, if a statement fails, nothing (D6). `sync_schema_simulate()` returns the same answer without changing anything.

```cpp
std::map<std::string, sync_schema_result> results = storage.sync_schema();
// {"departments": new_table_created, "users": altered, ...}
if (storage.table_exists<User>()) { ... }
```

- A missing table is created; tables are created first and their foreign keys added after, so a table may
  reference one declared after it.
- An existing table is altered in place, never dropped: columns that are only in the database are dropped, declared
  ones are added; types and collations (`ALTER COLUMN ... TYPE ... USING`), `NOT NULL`, defaults and identity are
  changed; a generated column whose expression changed, or which reads a column whose type or collation changes, is
  dropped (before the columns it reads) and added again; a constraint that differs is dropped and the declared one
  added. Constraints are matched by what they constrain, not by name.
- The schema is read from `pg_catalog`. Defaults, checks and generated columns are compared as the server
  normalizes them: the declaration is created as a temporary table in the same transaction and read back the same
  way, then dropped.
- Per table: `new_table_created`, `already_in_sync`, `new_columns_added`, `old_columns_removed`,
  `new_columns_added_and_old_columns_removed` (names of sqlite_orm), or `altered` for any other change. There is no
  `dropped_and_recreated`: a change the data does not allow, such as a `NOT NULL` column without a default added to
  a table with rows, fails on the server, the transaction is rolled back and `pg_error` is thrown.
- Tables of the database that the storage does not declare are left alone. In a transaction already open,
  `sync_schema` runs in a savepoint of it. `preserve` is accepted, as in sqlite_orm, and changes nothing: the rows
  are always kept.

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
