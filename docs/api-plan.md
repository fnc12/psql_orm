# psql_orm API plan

> Purpose: fix the public API of psql_orm once, before the code is written, so that every later feature lands in a place
> decided in advance and nothing has to be renamed or redesigned after users depend on it.
>
> Intention: the decisions, with the reasons for them and the documentation they rest on (PostgreSQL 19 and its libpq,
> the current release as of December 2026), and the order in which the features are built, one per day. Code
> fragments below show the intended *usage*; none of them exists yet. The decisions are numbered (D1, D2, ...) so that
> each one can be approved or changed by its number.

## 0. What psql_orm is

A C++ ORM for PostgreSQL built the way sqlite_orm is built: the schema is declared in C++ with `make_table` /
`make_column` over plain structs, queries are expressions in C++ that are serialized to SQL, and results come back as
structs, tuples or scalars. A user of sqlite_orm should be able to read psql_orm code without a manual. Dual license,
like sqlite_orm: AGPL-3.0 and a commercial license for closed-source use.

Two principles that decide every API question (the owner, 2026-12-22):

- **No strings.** There is no API that takes SQL as text, never. Whatever the DSL lacks is added to the DSL. The point of
  the library is that its user gives up strings for good; a string escape hatch would make it one more ordinary ORM.
- **Map the DBMS, not the SQL standard.** sqlite_orm follows SQLite, not standard SQL: SQLite has both `sum` and `total`
  (one of them nullable), so sqlite_orm has both. psql_orm follows PostgreSQL the same way: what PostgreSQL has, with its
  own names and behaviour, is mapped as it is; nothing "typical for an ORM" is invented on top. A name that sqlite_orm
  does not have is allowed only when it maps a feature of PostgreSQL and the owner approved it.

It talks to the server through libpq, the official C client of PostgreSQL. It does not implement the wire protocol
itself: libpq brings TLS, GSSAPI, SCRAM authentication, `service` files, `PGPASSFILE`, multi-host connection
strings and target-session-attrs for free, and is installed wherever PostgreSQL is.

## 1. What the 2023 code teaches

The two commits of 2023 (`aeba372`, `0baf7be`, about 1.5k lines) already have the right skeleton: `make_storage`,
`make_table<O>`, `make_column`, `primary_key()`, `insert`, `update`, `get`, `get_all`, `remove`, `remove_all`, and
`libpq_api`, a table of libpq function pointers that tests replace with a recording mock (`tests/mocks/LibpqProxy`) to
assert the exact sequence of libpq calls. These are kept.

What is changed, and why:

- **Values are pasted into SQL text.** `serialize(std::string)` writes `'` + value + `'` with no escaping: a name with an
  apostrophe breaks the query, and any user input is an SQL injection. From now on values of queries are never part of
  the SQL text; they are sent separately as parameters `$1, $2, ...`. Utility statements (DDL), which take no
  parameters, get constants from the schema declared in code, written by one escaping rule (D7).
- **`update` with a composite key joins the key comparisons with `", "`** instead of `AND`; `get`/`remove` do not
  support composite keys at all. Composite primary keys become first-class (D5).
- **Identifiers are quoted in some places (`"t"`) and not in others (`id`).** All identifiers are quoted, always (D7).
- **Every operation repeats the PQexec / status check / PQclear / throw block.** One internal executor owns the
  `PGresult` (RAII) and the error translation (D10).
- **Errors are `std::runtime_error` with the message text only.** PostgreSQL gives a SQLSTATE code, the constraint,
  table and column names; they are exposed (D10).
- **Results are read as text and converted with `std::stoi`.** Text output depends on server settings (`DateStyle`,
  `IntervalStyle`, `TimeZone`, `extra_float_digits`, `bytea_output`); results are read in the binary format instead (D8).
- **`.cpp` files, no build system, no README.** The library becomes header-only with CMake, CI and a README (D2).

## 2. Baseline

**D1. Language and platforms.** The synchronous library needs C++17, the baseline of sqlite_orm (since 2025), and the
2023 code already relies on `if constexpr` (`table_traits.hpp:13`) and fold expressions. The asynchronous part needs
C++20 coroutines and is compiled only where they are available, as in sqlite_orm. C++20 additions are used when present
and do not change the API: `std::chrono` calendar types for `date` (D8), `std::span` for parameter ranges. Linux,
macOS, Windows. Minimum compilers are those of sqlite_orm: GCC 9 (libstdc++ 9), Clang with libc++ 8 (Xcode 11),
Visual Studio 2017 15.9 (`_MSC_VER` 1916). The asynchronous part needs GCC 13 or newer, as in sqlite_orm
(`docs/async.md` there): GCC 11 and 12 miscompile temporaries that live across a suspension in a `co_await`
expression, which breaks ordinary code such as `co_await storage.insert(User{...})` (D15). sqlite_orm's async part is
Linux-only and names no Clang or MSVC minimum, so for psql_orm, whose async part runs on all three platforms, Clang 14
and Visual Studio 2019 16.8 are its own decision; the CI compiler matrix set up in item 1 (section 11) includes GCC 13,
Clang 14 and Visual Studio 2019 16.8, and from item 17 on the async tests run on exactly these, so the minimums are
checked, not assumed. Library features newer than these minimums
(floating-point `std::to_chars`, D7) are detected by their feature-test macros and have a fallback.

**D2. Packaging.** Header-only, with a single amalgamated header `include/psql_orm/psql_orm.h` (as `sqlite_orm.h`) and
the split headers under `dev/`. CMake target `psql_orm::psql_orm` that links `PostgreSQL::PostgreSQL`
(`find_package(PostgreSQL)`, falling back to `pkg-config libpq`). vcpkg and Conan ports after the first release.

**D3. libpq and server versions.** Build requirement: libpq 14 or newer, which has pipeline mode
(`PQenterPipelineMode`, `PQpipelineSync`). Features of libpq 17 are used when the header announces them and degrade
otherwise, never changing the API:

| libpq 17 feature | Macro in `libpq-fe.h` | Used for | Without it |
| --- | --- | --- | --- |
| `PQsetChunkedRowsMode` | `LIBPQ_HAS_CHUNK_MODE` | `iterate` in chunks | `PQsetSingleRowMode`, one row per result |
| `PQcancelCreate` / `PQcancelStart` / `PQcancelPoll` | `LIBPQ_HAS_ASYNC_CANCEL` | encrypted, non-blocking cancel | `PQgetCancel` + `PQcancel` (deprecated, unencrypted) |
| `PQclosePrepared` | `LIBPQ_HAS_CLOSE_PREPARED` | freeing prepared statements | `DEALLOCATE "name"` |
| `PQsendPipelineSync` | `LIBPQ_HAS_SEND_PIPELINE_SYNC` | async pipeline | `PQpipelineSync` |

Servers: every version the PostgreSQL project still supports at the time of a release (15 to 19 today). CI runs
against the oldest and the newest of them. The SQL that psql_orm generates must not need anything newer than the
oldest supported server; where a feature needs a newer server (for example `MERGE ... RETURNING`, PostgreSQL 17),
it is documented on that function.

**D4. Namespace and names.** Namespace `psql_orm`; internals in `psql_orm::internal`. Names and argument order follow
sqlite_orm wherever the semantics are the same (`make_storage`, `make_table`, `make_column`, `get`, `get_all`,
`select`, `columns`, `where`, `c(...)`, `order_by`, `limit`, `transaction`, `prepare`, `execute`, `sync_schema`,
`iterate`, `make_async_storage`, `async_task`, `async_io_context`). Where PostgreSQL differs, the PostgreSQL name is
used and there is no alias with the SQLite name: `identity()` instead of `autoincrement()`, `upsert` / `on_conflict`
instead of `replace`. An alias that behaves differently from its namesake would be worse than none.

## 3. Schema

**D5. Declaring tables.**

```cpp
struct User {
    int64_t id = 0;
    std::string email;
    std::optional<std::string> name;
    psql_orm::timestamptz createdAt;
    int64_t departmentId = 0;
};

auto storage = psql_orm::make_storage("host=localhost dbname=app",
    make_table<User>("users",
        make_column("id", &User::id, primary_key(), identity()),
        make_column("email", &User::email, unique()),
        make_column("name", &User::name),
        make_column("created_at", &User::createdAt, default_value(now())),
        make_column("department_id", &User::departmentId, references(&Department::id).on_delete.cascade()),
        check(length(&User::email) > 3)),
    make_table<Department>("departments", ...),
    make_index("users_email_lower", lower(&User::email)).using_(index_method::btree),
    make_enum<Role>("role", {{Role::admin, "admin"}, {Role::member, "member"}}));
```

- `NOT NULL` follows the C++ type: a non-nullable member is `NOT NULL`, `std::optional<T>` and `std::unique_ptr<T>`
  are nullable. As in sqlite_orm, there is no separate `not_null()`.
- Column constraints: `primary_key()`, `unique()`, `default_value(expr)`, `check(expr)`, `references(&O::m)` with
  `on_delete` / `on_update` actions, `identity()` (`GENERATED BY DEFAULT AS IDENTITY`; `identity().always()` for
  `GENERATED ALWAYS`), `generated_always_as(expr).stored()`, `collate("...")`.
- Table constraints: `primary_key(&O::a, &O::b)` (composite keys work in `get`, `remove`, `update`), `unique(...)`,
  `check(...)`, `foreign_key(...).references(...)`, `exclude(...)` later.
- Explicit column type when the C++ type maps to several SQL types: `make_column("price", &Item::price, type("numeric(12,2)"))`,
  `type("varchar(64)")`. Without it, the default type from the type table (D8).
- Schemas: `make_table<User>("users").schema("app")` serializes as `"app"."users"`. Without it the table is
  unqualified and resolved by the server's `search_path`.
- `serial` / `bigserial` are not offered: `identity()` is the form PostgreSQL recommends since version 10.
- Indexes: `make_index` / `make_unique_index` over columns or expressions, `.where(...)` for partial indexes,
  `.using_(index_method::gin)` and the other methods, `.include(...)`.
- Enums: `make_enum<E>(name, mapping)` creates `CREATE TYPE ... AS ENUM` and binds `E` to it.
- Views, triggers, sequences, partitions: not in the first release; they come later through the DSL, as `make_view` and `make_trigger` of sqlite_orm. No raw SQL API (the owner, 2026-12-22).

**D6. `sync_schema`.** Same contract as sqlite_orm (`sync_schema(preserve)` returns what it did per table), with two
PostgreSQL advantages used deliberately: DDL is transactional, so `sync_schema` runs in one transaction and either
applies everything or nothing; and `ALTER TABLE` can add, drop and retype columns and constraints in place, so tables
are altered rather than copied. The current schema is read from `pg_catalog` (not `information_schema`, which hides
identity and expression details). `sync_schema_simulate()` returns the plan without executing it.

Defaults, checks, generated columns and partial-index predicates are compared as expressions, not as the text psql_orm
wrote: the server stores them parsed and `pg_get_expr` prints them back normalized (`(length(email) > 3)`, casts made
explicit, `'x'::text`), so a text comparison with psql_orm's own SQL would report a difference every time. Instead, in
the same transaction, `sync_schema` creates a temporary table with the declared columns, defaults, checks and
generated columns (no foreign keys), reads it back through `pg_get_expr` and compares the server's normalized text on
both sides; the temporary table is dropped with the transaction. Partial-index predicates are compared the same way: a temporary
index with the declared predicate on the temporary table, and only the predicate is compared, `pg_get_expr(indpred,
indrelid)` from `pg_index` on both sides (not `pg_get_indexdef`, which prints the index and table names, and these always
differ). A difference is applied by replacement, never by guessing: `ALTER COLUMN ...
SET DEFAULT` / `DROP DEFAULT`; a check constraint that exists only in the database is dropped and one that exists only
in code is added (checks are matched by normalized expression, so their names do not matter); a generated column or a
partial index whose expression changed is dropped and recreated, which `sync_schema_simulate()` reports beforehand.
Tables are created only by `sync_schema()`, as in sqlite_orm; there is no public `create_table`. `drop_table<T>()` and
`table_exists<T>()` are provided separately.

## 4. Queries

**D7. SQL text and parameters.** Two kinds of statements, two rules.

*Queries* (`SELECT`, `INSERT`, `UPDATE`, `DELETE`, `MERGE`, and `COPY (SELECT ...)`): every value goes as a parameter
(`$1`, `$2`, ...) through `PQexecParams` / `PQsendQueryParams`, with its type OID and binary representation (D8). No
value of a query is ever written into SQL text, including integers, so the same query shape always produces the same
SQL, which is what makes prepared statements and the server's plan cache effective.

*Utility statements* (`CREATE TABLE`, `ALTER TABLE`, `CREATE INDEX`, `CREATE TYPE ... AS ENUM`, `ALTER TYPE`): the
PostgreSQL protocol accepts no parameters in them, yet `default_value(...)`, `check(...)`, `generated_always_as(...)`,
partial indexes `.where(...)` and enum labels (D5) carry constants. These constants are written into the SQL text as
literals, by one rule implemented once (`internal::sql_literal`), without a connection:

- Only constants from the schema declared in code reach utility statements. No function of the public API passes a
  runtime value into one; there is no `create_index(..., user_value)`.
- Strings: a standard SQL string literal, `'` + text with every `'` doubled + `'`. With `standard_conforming_strings =
  on` backslashes are ordinary characters (unlike `quote_literal` / `PQescapeLiteral`, which switch to `E'...'` when
  the text has a backslash); the `E'...'` form is never produced. A string containing a NUL character
  throws, as PostgreSQL cannot store one.
- Integers: decimal digits with no quotes; a negative number is wrapped in parentheses, `(-1)`, so that it never
  merges with a preceding operator.
- `double` / `float`: a round-trip form without quotes: the shortest one through `std::to_chars` where the standard
  library has it for floating point (`__cpp_lib_to_chars`; GCC 11, Visual Studio 2019 16.4), otherwise 17 significant
  digits (9 for `float`) through `std::ostringstream` imbued with `std::locale::classic()`, so the user's locale never
  puts a comma in. libc++ (Clang on macOS, Apple Xcode included) does not define `__cpp_lib_to_chars`, so there the
  fallback is always taken and the literal has 17 significant digits, not the shortest form; the tests pin the literal
  for both paths; `NaN`, `Infinity` and
  `-Infinity` as `'NaN'::double precision` and the like. `bool`: `TRUE` / `FALSE`. `NULL`: `NULL`.
- Other types (`numeric`, `uuid`, dates and times, `json`, arrays): `'<text form>'::<type>`, with the text form produced
  by `type_traits<T>::to_literal` (D8). A type without it cannot be used as a constant in the schema; this fails to
  compile.
- The rule needs `standard_conforming_strings = on`, the server default since PostgreSQL 9.1. The storage checks
  `PQparameterStatus(conn, "standard_conforming_strings")` when the connection opens and throws
  `orm_error_code::unsupported_server_setting` if it is `off`, rather than writing literals that the server would read
  differently.
- Tests compare the exact literal for each case above (apostrophe, backslash, negative number, `NaN`, empty string).

Statements outside both kinds take no constants from the user: `LISTEN` / `UNLISTEN` take the channel as an identifier
(quoted as below), `NOTIFY` is sent as `SELECT pg_notify($1, $2)`, and per-connection settings are applied with
`SELECT set_config($1, $2, false)` rather than `SET`, so both stay parameterized.

Every identifier is double-quoted with embedded quotes doubled (the rule of `PQescapeIdentifier`, implemented without a
connection so serialization stays testable). Tests compare the produced SQL and the parameter list with exact
literals.

The query API mirrors sqlite_orm:

```cpp
User user = storage.get<User>(id);                          // throws not_found
std::optional<User> maybe = storage.get_optional<User>(id);
std::vector<User> users = storage.get_all<User>(where(c(&User::email).ilike("%@example.com")),
                                                order_by(&User::id).desc(), limit(20, offset(40)));
int64_t newId = storage.insert(User{...});                  // INSERT ... RETURNING "id"
storage.insert_range(users.begin(), users.end());           // one multi-row INSERT
storage.update(user);
storage.update_all(set(c(&User::name) = "x"), where(c(&User::id) < 10));
storage.remove<User>(id);
storage.remove_all<User>(where(c(&User::departmentId) == 3));
storage.upsert(user, on_conflict(&User::email).do_update(set(c(&User::name) = excluded(&User::name))));
auto rows = storage.select(columns(&User::id, &User::email), from<User>(),
                           inner_join<Department>(on(c(&User::departmentId) == &Department::id)),
                           where(c(&Department::name) == "R&D"));   // std::vector<std::tuple<int64_t, std::string>>
auto n = storage.count<User>(where(...));                   // also sum, avg, min, max
```

Covered by expressions, in this order of importance: comparison and logical operators, `IS NULL`,
`IS DISTINCT FROM`, `IN`, `BETWEEN`, `LIKE` / `ILIKE` / `~` (regex), arithmetic, `CASE`, `CAST`, aggregates with
`FILTER (WHERE ...)`, `GROUP BY` / `HAVING`, all join kinds, subqueries and `EXISTS`, `UNION` / `INTERSECT` / `EXCEPT`,
CTEs (`with`, `with_recursive`), `DISTINCT ON`, `RETURNING` on every write (`storage.insert(..., returning(...))`),
row locks (`for_update().skip_locked()`), window functions, the common functions (`now()`, `coalesce`, `lower`,
`date_trunc`, `generate_series`, ...), `jsonb` operators (`->`, `->>`, `@>`, `?`) and array operators
(`= ANY(...)`, `@>`, `&&`).

**D8. Types.** Parameters and results use the binary format. The text format of dates, times, intervals, floats and
`bytea` depends on per-session settings (`DateStyle`, `IntervalStyle`, `TimeZone`, `extra_float_digits`,
`bytea_output`); the binary format does not, it is exact for floating point, and it is cheaper to decode. Since
`PQexecParams` takes one result format for all columns, every supported type has a binary decoder, including `numeric`.

Default mapping (OIDs from `pg_type`):

| C++ | PostgreSQL | OID |
| --- | --- | --- |
| `bool` | `boolean` | 16 |
| `int16_t` | `smallint` | 21 |
| `int32_t` | `integer` | 23 |
| `int64_t` | `bigint` | 20 |
| `float` | `real` | 700 |
| `double` | `double precision` | 701 |
| `std::string` (read also from `varchar`, `char`, `name`) | `text` | 25 |
| `std::vector<std::byte>` | `bytea` | 17 |
| `psql_orm::numeric` (decimal digits as text, no rounding) | `numeric` | 1700 |
| `psql_orm::uuid` (16 bytes) | `uuid` | 2950 |
| `psql_orm::date` (C++20: `std::chrono::year_month_day`) | `date` | 1082 |
| `psql_orm::time` (microseconds since midnight) | `time` | 1083 |
| `psql_orm::timestamp` (local, no time zone) | `timestamp` | 1114 |
| `psql_orm::timestamptz` (`std::chrono::sys_time<std::chrono::microseconds>`) | `timestamptz` | 1184 |
| `psql_orm::interval` (months, days, microseconds, as PostgreSQL keeps it) | `interval` | 1186 |
| `psql_orm::json<T>` / `psql_orm::jsonb<T>` (`T` = `std::string` by default) | `json` / `jsonb` | 114 / 3802 |
| `std::vector<T>` for a supported scalar `T` other than `std::byte` | `T[]` | array OID of `T` |
| `std::optional<T>`, `std::unique_ptr<T>`, `std::nullopt` | `NULL` | |
| enum registered with `make_enum` | the enum type | looked up at connect |

Decisions inside the table: `numeric` never maps to `double` implicitly (money must not be rounded); unsigned integers
have no default mapping and fail to compile with a message pointing to `type(...)` (PostgreSQL has no unsigned types,
and `uint32_t` silently becoming `bigint` hides overflow on the way back); `std::vector<std::byte>` is `bytea`, every
other `std::vector` is an array; `timestamp` and `timestamptz` are distinct C++ types because confusing them is the most
common PostgreSQL bug.

Extension point: one trait per type, `psql_orm::type_traits<T>` with the SQL type name, the OID (or the type name to
resolve at connect, for extension types such as `citext`, `hstore` or PostGIS), `to_binary` and `from_binary`, and
optionally `to_literal` (the text form used for constants in utility statements, D7). It
replaces the three traits of sqlite_orm (`type_printer`, `statement_binder`, `row_extractor`), because in PostgreSQL
they always change together.

**D9. No raw SQL.** sqlite_orm has no `execute_sql`/`select_sql`, and neither does psql_orm: everything goes through the typed DSL (the owner, 2026-12-22; the earlier D9 with raw SQL is withdrawn).

**D10. Results and errors.** One internal executor owns each `PGresult` (RAII, `PQclear` on every path). Errors:

- `psql_orm::pg_error`, derived from `std::system_error`, for errors reported by the server: `sqlstate()` (the
  five-character code), `severity()`, `message()`, `detail()`, `hint()`, `schema_name()`, `table_name()`,
  `column_name()`, `constraint_name()` from `PQresultErrorField`. The error code is in a `std::error_category` of
  SQLSTATE values, so `error.code() == psql_orm::sqlstate::unique_violation` (`23505`) works, as do the classes
  (`is_integrity_constraint_violation`, `is_serialization_failure` for `40001` / `40P01`).
- `psql_orm::connection_error` for failures to connect or a lost connection (`PQstatus() == CONNECTION_BAD`).
- `std::system_error` with `psql_orm::orm_error_code` for errors of the library itself, as sqlite_orm does
  (`not_found`, `column_count_mismatch`, `type_mismatch` when a result column's OID does not match the C++ type,
  `unsupported_server_setting` when `standard_conforming_strings` is `off`, D7).

## 5. Connection and storage

**D11.** `make_storage(conninfo, tables...)` takes a libpq connection string or URI (`postgresql://user@host/db`), or
`connection_params{{"host", "..."}, {"dbname", "..."}}` passed to `PQconnectdbParams` (no string escaping needed).
The connection opens lazily on first use, as in sqlite_orm; `storage.open()` opens it eagerly and reports failure
early. One storage owns one `PGconn` and is not thread-safe, like a `PGconn` itself; it is movable, not copyable.
`on_open` callback for per-connection setup (`search_path`, `application_name`; `storage.set_config(name, value)`
sends `SELECT set_config($1, $2, false)`, D7). Connection information:
`server_version()`, `backend_pid()`, `transaction_status()`, `is_open()`, `reset()` (reconnect via `PQreset`).
`libpq_api` stays as the injection point for tests: `make_storage(conninfo, libpq_api, tables...)`.

Connection pooling is not part of the storage. A pool (`psql_orm::pool<Storage>` handing out storages by RAII lease)
is a separate later feature; until then an application uses one storage per thread or an external pooler
(PgBouncer, which supports protocol-level prepared statements since version 1.21).

## 6. Transactions

**D12.** As in sqlite_orm, with PostgreSQL's options:

```cpp
storage.transaction([&] {
    storage.insert(...);
    return true;                     // false rolls back; an exception rolls back and is rethrown
});
storage.transaction(isolation::serializable, access::read_only, deferrable(), [&] { ... });
auto guard = storage.transaction_guard();   // commit() explicitly, rollback in the destructor
storage.savepoint("before_import", [&] { ...; return true; });
storage.begin_transaction(); storage.commit(); storage.rollback();
```

Nested `transaction()` inside a transaction becomes a savepoint automatically, rather than the server's warning
"there is already a transaction in progress". There is no automatic retry on serialization failures: retrying runs
user code twice, which only the user can allow; `is_serialization_failure()` on `pg_error` makes the loop one line.

## 7. Prepared statements and row-by-row results

**D13. Prepared statements.** `auto statement = storage.prepare(get_all<User>(where(c(&User::id) > 10)))` issues
`PQprepare` under a generated name (`psql_orm_<n>`); `storage.execute(statement)` runs `PQexecPrepared`;
`get<N>(statement) = value` rebinds parameter N, as in sqlite_orm. A statement belongs to its connection and is closed
(`PQclosePrepared` or `DEALLOCATE`) when the object is destroyed. After a reconnect, statements are re-prepared
transparently on next use.

**D14. Iteration.** `for (const User& user : storage.iterate<User>(where(...)))` streams the result instead of holding
it in memory: chunked rows mode (libpq 17) or single-row mode. While the iteration runs, the connection is busy, so a
query issued inside the loop on the same storage throws `std::system_error(orm_error_code::connection_busy)`, which is
stated in the documentation. Server-side cursors (`DECLARE ... CURSOR`) are not needed for this and are not used.

## 8. Asynchronous storage

**D15.** The shape of `async_storage` of sqlite_orm (`docs/async.md` there), with one deliberate difference in
transactions described below: `make_async_storage(io, conninfo, tables...)`, every operation returns a lazy
`async_task<T>`, an `async_io_context` is driven by `run()`, embedded into a host event loop through `native_handle()` +
`poll()`, or run on its own thread; `async_when_all`, cursors with `co_await cursor.next()`.

```cpp
psql_orm::async_io_context io;
auto storage = psql_orm::make_async_storage(io, "dbname=app", make_table<User>(...));
io.spawn([&]() -> async_task<void> {
    co_await storage.sync_schema();
    int64_t id = co_await storage.insert(User{...});
    auto users = co_await storage.get_all<User>(where(c(&User::id) > 10));
    co_await storage.transaction([](auto& tx) -> async_task<bool> {
        co_await tx.insert(User{...});
        co_return true;
    });
    auto cursor = storage.iterate<User>();
    while (auto user = co_await cursor.next()) { ... }
}());
io.run();
```

Unlike SQLite, PostgreSQL is a network protocol and libpq already has a non-blocking API, so the design is simpler
and portable:

- No fibers and no VFS. Connecting uses `PQconnectStart` / `PQconnectPoll`; a query is sent with
  `PQsendQueryParams` / `PQsendQueryPrepared`, then `PQflush`, `PQconsumeInput`, `PQisBusy`, `PQgetResult` as the
  socket (`PQsocket`) becomes readable or writable. `async_io_context` waits on those sockets: epoll on Linux, kqueue
  on macOS (both give a single `native_handle()` to embed), `WSAPoll` on Windows (`run()` / `poll()` only).
- One storage is one connection, operations are queued in order, as in sqlite_orm. On top of that, independent
  operations queued while the connection is busy are sent in **pipeline mode** (`PQenterPipelineMode`), so several
  queries share one network round trip. A transaction holds the connection exclusively: the callable receives `tx`,
  an awaitable view of the storage, and other coroutines' operations wait until it ends.
- **Transactions differ from sqlite_orm.** There, `transaction` takes a synchronous callable,
  `[](auto& storage) { storage.insert(...); return true; }`, which runs on a fiber with exclusive access to the file,
  so each statement inside it blocks only that fiber. Here the callable is a coroutine,
  `[](auto& tx) -> async_task<bool> { co_await tx.insert(...); co_return true; }`: every statement inside a transaction
  is a network round trip, and a synchronous callable would block the whole `async_io_context` thread on each of them,
  since there are no fibers (see the first point). Code moved from sqlite_orm's `async_storage` therefore changes in
  its transactions: `co_await` before each operation, `co_return` instead of `return`. `savepoint` follows the same
  form. Everything else keeps sqlite_orm's form.
- Cancellation: `co_await storage.cancel()` sends a cancel request without blocking (`PQcancelStart`, libpq 17), and
  the interrupted operation fails with `pg_error` `57014` (`query_canceled`).
- `LISTEN` / `NOTIFY`: `co_await storage.listen("channel")`, then `co_await storage.next_notification()` (from
  `PQnotifies`). This is the feature that makes the asynchronous storage worth having for servers.

## 9. Bulk data

**D16.** `storage.copy_in(users.begin(), users.end())` streams rows with `COPY ... FROM STDIN (FORMAT binary)`
(`PQputCopyData`, `PQputCopyEnd`), using the same binary encoders as parameters; `storage.copy_out<User>(where(...))`
reads with `COPY (SELECT ...) TO STDOUT`. For bulk loads it is an order of magnitude faster than `insert_range`.

## 10. Testing

- Unit tests (Catch2) on SQL serialization and binding: exact SQL text and exact parameter lists, no substring
  matching.
- Mock tests through `libpq_api` (the 2023 `LibpqProxy`), asserting the exact sequence of libpq calls, for the paths a
  real server cannot easily produce (lost connection, partial results, error fields).
- Integration tests against a real PostgreSQL in CI (containers with the oldest and newest supported server), one
  database per test run. Every feature in section 11 lands with both kinds of tests.
- Builds and tests run in one thread (`-j1`, no `ctest -j`) on the owner's machines.

## 11. Order of work, one feature a day

Each item is one card and one pull request with tests; each leaves the library usable.

1. Repository: CMake, header-only layout, amalgamation script, CI with PostgreSQL and the compiler matrix of D1
   (minimums and current versions), README, LICENSE (AGPL-3.0) and COMM-LICENSE. The 2023 tests run green.
2. Executor and errors (D10), connection (D11) with lazy open, `connection_params`, `on_open`.
3. Parameters and binary format (D7, D8) for `bool`, integers, floats, `text`, `std::optional`; existing CRUD moved to
   parameters, identifiers quoted, composite keys fixed.
4. Schema DSL: constraints, `identity()`, defaults, checks, foreign keys, composite keys (tables are created by
   `sync_schema`); `drop_table`; literals for utility statements (`internal::sql_literal`, D7).
5. `sync_schema` over `pg_catalog`, in one transaction, with `sync_schema_simulate`; expressions compared through a
   temporary table (D6).
6. `insert ... RETURNING`, `insert_range`, `upsert` / `on_conflict`, `returning(...)`.
7. Conditions and operators; `get_all` / `remove_all` / `update_all` with `where`, `order_by`, `limit`, `offset`.
8. `select` with `columns`, aggregates, joins, `group_by` / `having`.
9. Transactions, isolation levels, savepoints, `transaction_guard` (D12).
10. Prepared statements (D13).
11. Types: `bytea`, `numeric`, `uuid`.
12. Types: `date`, `time`, `timestamp`, `timestamptz`, `interval`.
13. Types: `json` / `jsonb`, arrays, enums; `type_traits` extension point documented.
14. `iterate` (D14).
15. CTEs, `UNION` and friends, subqueries, `DISTINCT ON`, row locks, window functions.
16. Indexes, schemas.
17. `async_io_context` and `async_storage`: connect and CRUD (D15).
18. Asynchronous transactions, cursors, pipeline mode.
19. Cancellation, `LISTEN` / `NOTIFY`.
20. `COPY` in and out (D16).
21. Examples, documentation, release 0.1.

## 12. Not in the first release

Connection pool (planned right after 0.1), relationships and lazy loading between objects, views and triggers in the
DSL, partitioning, large objects (`lo_*`), logical replication. Each can be added later without changing anything
above.

## 13. Decisions that need the owner

- D1: C++17 for the synchronous library (same baseline as sqlite_orm), C++20 only for async.
- D7: queries only with parameters; constants of the declared schema written into utility statements as literals by
  one rule; `standard_conforming_strings = off` is refused.
- D3: libpq 14 as the build minimum (pipeline mode); libpq 17 features used when available.
- D4: PostgreSQL names where semantics differ (`identity()`, `upsert`), no SQLite-named aliases.
- D8: binary wire format, `numeric` never as `double`, no implicit unsigned types.
- D11: no connection pool in 0.1.
- D15: asynchronous `transaction` / `savepoint` take a coroutine (`co_await tx.insert(...)`, `co_return true`), not a
  synchronous lambda as in sqlite_orm's `async_storage`.
- Section 11: the order of features.
