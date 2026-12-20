# psql_orm

A header-only C++ ORM for PostgreSQL, built the way [sqlite_orm](https://github.com/fnc12/sqlite_orm) is built: the
schema is declared in C++ over plain structs, queries are C++ expressions serialized to SQL, results come back as
structs. It talks to the server through libpq. Site: [psqlorm.org](https://psqlorm.org).

**Status: early development.** The API is fixed in advance in [docs/api-plan.md](docs/api-plan.md) and implemented
one feature at a time in the order of its section 11. What works today is the 2023 core: `make_storage`,
`make_table`, `make_column`, `primary_key()`, `insert`, `update`, `get`, `get_all`, `remove`, `remove_all`, `begin`,
`end`, with the connection and errors of item 2, the parameters and types of item 3, the schema of item 4,
`sync_schema` of item 5, the writes of item 6: `insert ... RETURNING`, `insert_range`, `upsert` and `returning(...)`,
the conditions of item 7: `get_all`, `remove_all` and `update_all` with `where`, `order_by`, `limit` and `offset`,
and `select` of item 8 with `columns`, aggregates, joins, `group_by` and `having` (below).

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
    int id = storage.insert(User{1, "Ann"});  // connects on first use; returns the key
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
  `nul_in_string_literal`, `column_not_found`, `join_without_from`.

## Parameters and types

No value is ever written into the SQL text: every value goes as a parameter `$1`, `$2`, ... with the OID of its type,
and parameters and results use the binary format of PostgreSQL, which does not depend on session settings and is
exact for floating point. Every identifier is double-quoted, so table and column names keep their case and may be
keywords.

```cpp
storage.insert(User{1, "it's fine"});  // INSERT INTO "users" ("id", "name") VALUES ($1, $2) RETURNING "id"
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
| `std::vector<std::byte>` | `bytea` |
| `psql_orm::numeric` | `numeric` |
| `psql_orm::uuid` | `uuid` |
| `psql_orm::date` | `date` |
| `psql_orm::time` | `time` |
| `psql_orm::timestamp` | `timestamp` |
| `psql_orm::timestamptz` (`std::chrono::sys_time<std::chrono::microseconds>`) | `timestamptz` |
| `psql_orm::interval` | `interval` |
| `std::optional<T>` | `T` or `NULL` |

Unsigned integers do not compile: PostgreSQL has no unsigned types. The type of every result column is checked against
the C++ field before the rows are read; a column of another type, or a `NULL` into a field that is not
`std::optional`, is `std::system_error` with `orm_error_code::type_mismatch`. Other types follow in the order of the
plan; `psql_orm::type_traits<T>` (D8) is where they plug in.

`numeric` is never a `double`, so money is not rounded on the way: `psql_orm::numeric` keeps the decimal text as the
server prints it and travels in the binary form of the server, base-10000 digits, exact both ways.

```cpp
struct Payment {
    psql_orm::uuid id;
    psql_orm::numeric amount;
    std::vector<std::byte> receipt;
};
psql_orm::numeric price("12.50");  // str() is "12.50", the scale is kept
psql_orm::numeric("1.5e3").str();  // "1500"; numeric(42) from an integer; NaN, Infinity, -Infinity
storage.get_all<Payment>(where(c(&Payment::amount) > psql_orm::numeric("10")));
storage.get<Payment>(psql_orm::uuid("a0eebc99-9c0b-4ef8-bb6d-6bb9bd380a11"));
```

- `numeric(text)` takes decimal digits with an optional sign, point and exponent, and `NaN`, `Infinity`, `-Infinity`
  (also `inf`, in any case), within the limits of the type: 131072 digits before the point, 16383 after it. Other text
  is `std::system_error` with `orm_error_code::invalid_numeric`. Two values are equal when their texts are: `1.5` and
  `1.50` differ, as their scales do. `is_nan()` and `is_infinite()` tell the special values.
- `uuid(text)` takes what the server takes: 32 hexadecimal digits of either case, a hyphen allowed after any group of
  four, optionally in braces; other text is `orm_error_code::invalid_uuid`. `uuid(bytes)` takes the 16 bytes,
  `bytes()` gives them, `str()` gives the lower-case form `8-4-4-4-12`. The default value is the nil uuid. Two uuids
  compare by their bytes (`==`, `!=`, `<`, as the server orders them), and `std::hash<psql_orm::uuid>` is there for
  unordered containers.
- `std::vector<std::byte>` is `bytea`, the bytes as they are; every other `std::vector` will be an array (plan item 13).
- As constants of the schema (`default_value`, `check`) they are written as `'12.50'::numeric`,
  `'a0eebc99-9c0b-4ef8-bb6d-6bb9bd380a11'::uuid` and `'\x000aff'::bytea`.

Dates and times travel in the binary form of the server, so `DateStyle`, `IntervalStyle` and `TimeZone` of the
session never change what is read or written. `timestamp` (a local date and time) and `timestamptz` (a moment in
time) are distinct C++ types, because confusing them is the most common PostgreSQL bug.

```cpp
struct Event {
    int32_t id = 0;
    psql_orm::date day;              // 2026-12-19
    psql_orm::time starts;           // 10:11:12.345678
    psql_orm::timestamp local;       // 2026-12-19 10:11:12.345678, no time zone
    psql_orm::timestamptz moment;    // a time_point of system_clock in microseconds, UTC
    psql_orm::interval length;       // months, days, microseconds
};
psql_orm::date day(2026, 12, 19);                       // year 0 is 1 BC: date(-43, 3, 15) is 0044-03-15 BC
psql_orm::time starts(10, 11, 12, 345678);              // or time(std::chrono::hours(10) + std::chrono::minutes(11))
psql_orm::timestamp local(day, starts);
auto moment = std::chrono::time_point_cast<std::chrono::microseconds>(std::chrono::system_clock::now());
psql_orm::interval length{1, 2, 3600000000};            // 1 mon 2 days 01:00:00
storage.get_all<Event>(where(c(&Event::moment) > moment && c(&Event::day) < psql_orm::date::infinity()));
```

- `date(year, month, day)` takes a day of the proleptic Gregorian calendar that the server keeps (4714-11-24 BC to
  5874897-12-31); another one is `std::system_error` with `orm_error_code::invalid_date`. `year()`, `month()`,
  `day()` give it back; `date::infinity()` and `date::minus_infinity()` are the infinite dates of the server. The
  default value is 1970-01-01.
- `time` is microseconds since midnight, 00:00:00 to 24:00:00; `time(hour, minute, second, microsecond)` or
  `time(std::chrono::microseconds)`, another value is `orm_error_code::invalid_time`. Under `using namespace psql_orm`
  write `psql_orm::time`, the name of `::time` of `<ctime>` clashes with it.
- `timestamp(date, time)` within 4714-11-24 BC to 294276-12-31, otherwise `orm_error_code::invalid_timestamp`;
  `year()`, `month()`, `day()` and `time_of_day()` give the parts, `timestamp::infinity()` and `timestamp::minus_infinity()` the infinite
  values. The default value is 1970-01-01 00:00:00.
- `timestamptz` is `std::chrono::time_point<std::chrono::system_clock, std::chrono::microseconds>`, the same type as
  `std::chrono::sys_time<std::chrono::microseconds>` of C++20; its `max()` and `min()` are `infinity` and
  `-infinity` of the server. A value the server does not keep is `orm_error_code::invalid_timestamp` when it is sent,
  and so are the last 29 years the server keeps (after 294247-01-10), which do not fit the microseconds since 1970 in
  `int64_t`, when they are read.
- `interval` has the three fields PostgreSQL keeps, `months`, `days` and `microseconds`, each with its own sign; they
  are never converted into one another. `==` compares the fields, while the server compares intervals normalized
  (`'1 day' = '24:00:00'` is true there). `interval::infinity()` and `interval::minus_infinity()` are those of
  PostgreSQL 17.
- `str()` of `date`, `time`, `timestamp` and `interval` gives the text the server prints with `DateStyle` ISO and
  `IntervalStyle` postgres: `0044-03-15 BC`, `24:00:00`, `2026-12-19 10:11:12.5`, `-1 days +01:00:00`.
- With the C++20 calendar of the standard library (`__cpp_lib_chrono` 201907) a `date` is also made from
  `std::chrono::year_month_day` and `std::chrono::sys_days` and converts to them explicitly, and a `timestamp` from
  and to `std::chrono::local_time<std::chrono::microseconds>`.
- As constants of the schema they are written as `'2026-12-19'::date`, `'10:11:12.5'::time without time zone`,
  `'2026-12-19 10:11:12.5'::timestamp without time zone`, `'2026-12-19 05:11:12.5+00'::timestamp with time zone`
  (with the offset, so `TimeZone` does not matter) and `'+1 mons +2 days -01:00:00'::interval` (every field with its
  sign, so `IntervalStyle` does not matter).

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
storage.sync_schema();       // CREATE TABLE "departments" ("id" bigint NOT NULL PRIMARY KEY
                             //   GENERATED ALWAYS AS IDENTITY, "name" text NOT NULL), and the other tables
storage.drop_table<Line>();  // DROP TABLE "lines"
storage.drop_table("lines");            // DROP TABLE "lines", by name as in sqlite_orm
storage.drop_table_if_exists("lines");  // DROP TABLE IF EXISTS "lines"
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
if (storage.table_exists("users")) { ... }  // by name, as in sqlite_orm: the table need not be declared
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

## Writes

`insert` sends every column except identity and generated ones, which the server fills, and returns the primary key
of the inserted row as the server has it (`INSERT ... RETURNING` the key columns): the value of a one-column key, a
`std::tuple` in the order of the key for a composite one, nothing for a table without a key.

```cpp
int64_t id = storage.insert(User{0, "ann@example.com"});  // INSERT INTO "users" ("email") VALUES ($1) RETURNING "id"
std::tuple<int64_t, std::string> row = storage.insert(user, returning(&User::id, &User::createdAt));
```

`returning(...)` names columns of the written table and works on every write: one column gives its value, several a
`std::tuple`. A write of one row that may write none gives a `std::optional`:

| Call | Returns |
| --- | --- |
| `insert(object, returning(...))` | the row (throws `not_found` if a trigger skipped it) |
| `insert_range(first, last, returning(...))` | `std::vector` of rows |
| `update(object, returning(...))` | `std::optional`: `std::nullopt` if no row has the key |
| `remove<O>(ids..., returning(...))` | `std::optional`: `std::nullopt` if no row has the key |
| `remove_all<O>([where(...),] returning(...))` | `std::vector` of the deleted rows |
| `update_all(set(...), [where(...),] returning(...))` | `std::vector` of the updated rows, as they are after it |
| `upsert(object, conflict, returning(...))` | `std::optional`: `std::nullopt` if nothing was written |

`insert_range(first, last)` inserts a range with one multi-row `INSERT ... VALUES (...), (...)`; an empty range sends
nothing, and a projection turns elements into objects: `insert_range(pointers.begin(), pointers.end(), [](const User
*user) -> const User & { return *user; })`. PostgreSQL takes at most 65535 parameters in a statement; a larger range
is split into several statements run in one transaction (a savepoint, in a transaction already open), so it is still
inserted whole or not at all. The rows of `returning(...)` come in the order the server returns them, which for
`VALUES` is the order of the range, though PostgreSQL does not document it as a guarantee.

`upsert` is `INSERT ... ON CONFLICT` (there is no `replace`, D4):

```cpp
storage.upsert(user, on_conflict(&User::email).do_update(set(c(&User::name) = excluded(&User::name))));
// INSERT INTO "users" (...) VALUES (...) ON CONFLICT ("email") DO UPDATE SET "name" = excluded."name"
storage.upsert(tag, on_conflict(&Tag::name)
                        .do_update(set(c(&Tag::uses) = c(&Tag::uses) + 1))
                        .where(c(&Tag::uses) < 100));  // ... SET "uses" = "tags"."uses" + $3 WHERE ...
storage.upsert(user, on_conflict(on_constraint("users_email_key")).do_nothing());
storage.upsert(note, on_conflict().do_nothing());       // a conflict with any unique index
```

The target is the columns of a unique index or constraint, a constraint by name, or none (only with `do_nothing()`).
In `set(...)` and `where(...)` a column such as `c(&Tag::uses)` is the existing row, qualified with its table, and
`excluded(&Tag::uses)` the row proposed for insertion; constants go as parameters. As in `insert`, identity and
generated columns are not sent, so a conflict on an identity key cannot happen.

## Conditions

`get_all` takes `where(...)`, `order_by(...)` or `multi_order_by(...)`, `limit(...)` and `offset(...)`, each at most
once and in any order; the SQL always has them in the order `WHERE`, `ORDER BY`, `LIMIT`, `OFFSET`. `remove_all` and
`update_all` take `where(...)` only, as `DELETE` and `UPDATE` of PostgreSQL have no `ORDER BY` or `LIMIT`; without it
they write every row. Every constant is a parameter, the limit and the offset included; so `order_by(1)` sorts by
the constant `$n`, not by the first column as `ORDER BY 1` does.

```cpp
auto page = storage.get_all<User>(where(c(&User::email).ilike("%@example.com") && c(&User::visits) > 0),
                                  order_by(&User::id).desc(), limit(20, offset(40)));
// SELECT ... FROM "users" WHERE ("users"."email" ILIKE $1) AND ("users"."visits" > $2)
//     ORDER BY "users"."id" DESC LIMIT $3 OFFSET $4
storage.get_all<User>(multi_order_by(order_by(&User::name).nulls_last(), order_by(&User::id)), offset(10));
storage.get_all<User>(order_by(&User::id), limit(20), offset(40));  // the same page as limit(20, offset(40))
storage.update_all(set(c(&User::visits) = c(&User::visits) + 1), where(in(&User::id, ids)));
storage.remove_all<User>(where(c(&User::lastSeen).is_null()));
```

| Expression | SQL |
| --- | --- |
| `==`, `!=`, `<`, `<=`, `>`, `>=` | `=`, `<>`, `<`, `<=`, `>`, `>=` |
| `&&`, `\|\|`, `!` | `AND`, `OR`, `NOT` |
| `+`, `-`, `*`, `/`, `%`, unary `-` | the same |
| `conc(a, b)` | `a \|\| b` (the `\|\|` of C++ is `OR`) |
| `is_null(a)`, `is_not_null(a)` | `IS NULL`, `IS NOT NULL` |
| `is_distinct_from(a, b)`, `is_not_distinct_from(a, b)` | `IS [NOT] DISTINCT FROM`: NULL compared as a value |
| `in(a, std::vector<T>)`, `in(a, {1, 2})`, `not_in(...)` | `[NOT] IN ($1, $2)`: a parameter per element; an empty list is `FALSE` (`TRUE` for `not_in`) |
| `in(a, x, c(&T::b))` | `IN ($1, "t"."b")`: operands as written |
| `between(a, low, high)`, `not_between(...)` | `[NOT] BETWEEN low AND high` |
| `like(a, p)`, `not_like`, `ilike`, `not_ilike` | `[NOT] LIKE`, `[NOT] ILIKE` |
| `regex_match(a, p)`, `iregex_match(a, p)` | `~`, `~*` (POSIX regular expressions) |

Each function of two or more arguments is a method of a column and of an expression as well:
`c(&User::email).ilike("%@example.com")`, `lower(c(&User::name)).in("ann", "bob")`, `(c(&User::visits) * 2).between(1,
10)`, `c(&User::name).is_null()`. A column is qualified with its table, `"users"."email"`; operators nest in
parentheses, so the precedence of the server never regroups them. The same expressions in `check(...)` of the schema
write their constants as literals (D7): `check(c(&Task::state).in({"new", "done"}))` is `CHECK ("state" IN ('new',
'done'))`.

`order_by(expression)` sorts ascending; `.asc()`, `.desc()`, `.nulls_first()` and `.nulls_last()` make it explicit
(by default PostgreSQL puts NULL after every value when ascending and before when descending).

## Select

`select` reads expressions rather than objects: one expression gives a `std::vector` of its values, `columns(...)` a
`std::vector` of `std::tuple`s (even of one element). It takes the clauses of `get_all` and `from<T...>()`, joins,
`group_by(...)`, `distinct_on(...)` and `window(...)`, in any order; the SQL has them in the order `DISTINCT ON`, the
selected expressions, `FROM`, joins, `WHERE`, `GROUP BY`, `HAVING`, `WINDOW`, `ORDER BY`, `LIMIT`, `OFFSET`, row locks,
and the parameters are numbered in that order. Without `from<T>()` the tables of `FROM` are those of
the columns in the select, the `ON` of its joins, its `where`, `group_by` and `order_by` that are not joined; with none,
`SELECT $1` has no `FROM`, and a join with no table left for `FROM` (`select(count(), cross_join<Team>())`) throws
`orm_error_code::join_without_from` before anything is sent. Several tables of `FROM` are joined with `CROSS JOIN`
rather than a comma, because in PostgreSQL a join binds tighter than a comma and its `ON` could not see the first ones.

```cpp
std::vector<std::string> emails = storage.select(&User::email, where(c(&User::visits) > 0));
// SELECT "users"."email" FROM "users" WHERE "users"."visits" > $1

auto rows = storage.select(columns(&User::id, &Department::name),
                           left_join<Department>(on(c(&User::departmentId) == &Department::id)),
                           where(c(&User::email).ilike("%@example.com")));
// std::vector<std::tuple<int64_t, std::optional<std::string>>>
// SELECT "users"."id", "departments"."name" FROM "users" LEFT JOIN "departments"
//     ON "users"."department_id" = "departments"."id" WHERE "users"."email" ILIKE $1

auto teams = storage.select(columns(&Department::name, count(), sum(&User::visits)),
                            inner_join<User>(on(c(&User::departmentId) == &Department::id)),
                            group_by(&Department::id, &Department::name).having(count() > 3),
                            order_by(count()).desc());
// std::vector<std::tuple<std::string, int64_t, std::optional<int64_t>>>

int64_t active = storage.count<User>(where(c(&User::visits) > 0));
std::optional<double> average = storage.avg(&User::visits);
std::optional<std::string> first = storage.min(&User::email, where(c(&User::visits) > 0));
```

Joins: `inner_join<T>`, `left_join<T>`, `right_join<T>`, `full_join<T>` with `on(condition)` or `using_(&T::a, ...)`
(the columns of that name in both tables), and `cross_join<T>()`. A column that an outer join can leave NULL is read as
`std::optional`: those of `T` after `LEFT JOIN`, those of the tables before it after `RIGHT JOIN`, both after
`FULL JOIN`. A table is joined once per select; aliases of a table come later.

The C++ type of each expression is the type the server gives it, so that the binary result (D8) is read exactly:

| Expression | C++ type |
| --- | --- |
| a column, a constant | its C++ type |
| `count()` (`count(*)`), `count(a)` | `int64_t` |
| `sum(a)` of `smallint` or `integer` | `std::optional<int64_t>` |
| `sum(a)` of `bigint` or `numeric` | `std::optional<numeric>` |
| `sum(a)` of `real` or `double precision` | `std::optional` of that type |
| `avg(a)` of an integer or `numeric` | `std::optional<numeric>` |
| `avg(a)` of `real` or `double precision` | `std::optional<double>` |
| `min(a)`, `max(a)` | `std::optional` of the type of `a` |
| `cast<T>(a)` (`CAST(a AS type)`) | `T` |
| `select(a, ...)`, a subquery as a value | `std::optional` of the type of `a` |
| `exists(select(...))` | `bool` |
| `column<cnt>(f)` of a common table expression | the type its query selects |

`sum` of `bigint` and `avg` of an integer are `numeric` in PostgreSQL and are read as `psql_orm::numeric`, exact past
the range of `bigint`; `cast<std::optional<int64_t>>(sum(...))` and `cast<std::optional<double>>(avg(...))` read them
as numbers instead. Other expressions (arithmetic, functions) are selected through `cast<T>(...)`:
`cast<int64_t>(c(&User::visits) * 2)`. The aggregates are NULL without rows, `count` is 0. Each takes
`.filter(where(condition))`: `count().filter(where(c(&User::visits) > 10))` is `count(*) FILTER (WHERE ...)`.

`storage.count<T>(clauses...)`, `count(&T::a, clauses...)`, `sum`, `avg`, `min` and `max` of a column select one
aggregate; `storage.sum` of a `bigint` column and `storage.avg` of an integer one cast it as above, so a sum that does
not fit `bigint` throws `pg_error` with `sqlstate::numeric_value_out_of_range`; of a `numeric` column both give
`std::optional<numeric>`. When the clauses leave no row at all
(`group_by`, `limit(0)`, `offset`), `count` is 0 and the others `std::nullopt`.

## Subqueries, compound selects, DISTINCT, row locks, window functions, common table expressions

`select(...)` outside of the storage is a query to put into another one, as in sqlite_orm: `IN (SELECT ...)`,
`EXISTS (SELECT ...)` or a value `(SELECT ...)`, read as its one selected expression, `std::optional` as it is NULL
without rows. Its parameters are numbered where it stands in the text. A subquery that names columns of the query
around it (correlated) gives its tables with `from<T>()`; without it the tables of its `FROM` are those of all its
columns, the outer ones too.

```cpp
auto busy = storage.select(&User::email, where(in(&User::departmentId,
                                                  select(&Department::id, where(c(&Department::budget) > 1.0)))));
// ... WHERE "users"."department_id" IN (SELECT "departments"."id" FROM "departments" WHERE ... > $1)
auto staffed = storage.select(&Department::name,
                              where(exists(select(1, from<User>(), where(c(&User::departmentId) == &Department::id)))));
// !exists(...) is NOT EXISTS
auto sizes = storage.select(columns(&Department::name,
                                    select(count(), from<User>(), where(c(&User::departmentId) == &Department::id))));
// std::vector<std::tuple<std::string, std::optional<int64_t>>>
```

`union_`, `union_all`, `intersect` and `except` take two queries or more, selects or compounds, which select the same
C++ types (`cast<T>(...)` where they differ); the rows are those of the first query. A nested compound and a query
with `ORDER BY`, `LIMIT` or `OFFSET` are written in parentheses. `storage.select(union_(...))` runs one,
`storage.prepare(union_(...))` prepares it, and `in(&User::id, union_(...))` takes it as a subquery.

`distinct(...)` is `SELECT DISTINCT` around the selected expressions, `select(distinct(columns(&User::name,
&User::departmentId)))`, and `DISTINCT` of the argument of an aggregate, `count(distinct(&User::name))`.
`distinct_on(a, ...)` is `SELECT DISTINCT ON (a, ...)`: the first row of each group of rows equal in the
expressions, in the order of `order_by`, which begins with them.

Row locks are conditions of `get_all`, `iterate` and `select`, written after `LIMIT` and `OFFSET`: `for_update()`,
`for_no_key_update()`, `for_share()`, `for_key_share()`, each with `.of<T...>()` (only the rows of these tables of
`FROM`), `.nowait()` (a locked row throws `pg_error` with `sqlstate::lock_not_available`) or `.skip_locked()`. The
rows stay locked until the end of the transaction they were read in. `remove_all` and `update_all` take none.

```cpp
storage.transaction([&] {
    auto jobs = storage.get_all<Job>(where(c(&Job::done) == false), order_by(&Job::id), limit(10),
                                     for_update().skip_locked());
    // SELECT ... FROM "jobs" WHERE "jobs"."done" = $1 ORDER BY "jobs"."id" LIMIT $2 FOR UPDATE SKIP LOCKED
    ...
    return true;
});
```

Window functions take `.over(...)` with `partition_by(...)`, `order_by(...)` or `multi_order_by(...)` and a frame,
`rows(start, end)`, `range(start, end)` or `groups(start, end)` of `unbounded_preceding()`, `preceding(n)`,
`current_row()`, `following(n)` and `unbounded_following()`, with `.exclude_current_row()`, `.exclude_group()`,
`.exclude_ties()`; or `over(window_ref("w"))` for `window("w", ...)` among the clauses of the select. An aggregate
takes `.over(...)` too, after `.filter(...)` if any. The offsets of a frame are parameters, as every value.

```cpp
auto ranked = storage.select(
    columns(&User::email,
            row_number().over(partition_by(&User::departmentId), order_by(&User::visits).desc()),
            sum(&User::visits).over(order_by(&User::id), rows(preceding(2), current_row()))));
// row_number() OVER (PARTITION BY "users"."department_id" ORDER BY "users"."visits" DESC),
// sum("users"."visits") OVER (ORDER BY "users"."id" ROWS BETWEEN $1 PRECEDING AND CURRENT ROW)
```

| Window function | C++ type |
| --- | --- |
| `row_number()`, `rank()`, `dense_rank()` | `int64_t` |
| `percent_rank()`, `cume_dist()` | `double` |
| `ntile(n)` | `int32_t` |
| `lag(a [, offset [, default]])`, `lead(...)`, `first_value(a)`, `last_value(a)`, `nth_value(a, n)` | `std::optional` of the type of `a` |
| an aggregate with `.over(...)` | that of the aggregate |

Common table expressions are those of sqlite_orm: a moniker names one (`using cnt = decltype(1_ctealias);`, in C++20
also `constexpr auto cnt = "cnt"_cte;`), `cte<cnt>(aliases...).as(query)` defines it, and `storage.with(cte,
query)` or `storage.with_recursive(cte, query)` reads the rows of the query, which reads the common table expression
as a table (`from<cnt>()`, joins). Several go into a `std::tuple`. `column<cnt>(f)` is one of its columns: `f` a
column alias (`colalias_a` ... `colalias_i`, your own derived from `alias_tag`, `"a"_col` in C++20), a numeric alias
(`1_colalias`, the first column) or the member pointer the query selected. The columns are named by the aliases of
`cte<cnt>(...)`, or by the query: `as<colalias_a>(expression)` (`expression >>= colalias_a{}`), the name of a selected
column, the position of anything else; their C++ types are those the first query selects, so the recursive part of
`union_all(...)` selects the same types.

```cpp
using cnt = decltype(1_ctealias);
std::vector<int> numbers = storage.with_recursive(
    cte<cnt>(colalias_i{}).as(union_all(select(1),
                                        select(cast<int>(column<cnt>(colalias_i{}) + 1),
                                               where(column<cnt>(colalias_i{}) < 10)))),
    select(column<cnt>(colalias_i{})));
// WITH RECURSIVE "1"("i") AS (SELECT $1 UNION ALL SELECT CAST("1"."i" + $2 AS integer) FROM "1"
//     WHERE "1"."i" < $3) SELECT "1"."i" FROM "1"
```

`storage.prepare(with(...))` and `with_recursive(...)` prepare one; the values of `get<N>` are numbered as the text,
those of the common table expressions first.

## Transactions

```cpp
storage.transaction([&] {
    storage.insert(user);
    storage.update(account);
    return true;  // commits; false rolls back; an exception rolls back and is rethrown
});

storage.transaction(isolation::serializable, access::read_only, deferrable(), [&] {
    report = storage.select(...);
    return true;
});

storage.transaction([&] {
    storage.insert(order);
    storage.savepoint("lines", [&] {   // SAVEPOINT "lines"
        storage.insert_range(lines.begin(), lines.end());
        return valid(lines);           // RELEASE SAVEPOINT, or ROLLBACK TO SAVEPOINT: the order is kept either way
    });
    return true;
});

auto guard = storage.transaction_guard(isolation::repeatable_read);
storage.insert(user);
guard.commit();  // without it the destructor of the guard rolls back

storage.begin_transaction(isolation::serializable);  // the statements themselves
storage.commit();                                     // or storage.rollback()
```

The options are the modes of `BEGIN`, each at most once and in any order: `isolation::read_committed`,
`repeatable_read`, `serializable` (and `read_uncommitted`, which PostgreSQL runs as `read_committed`),
`access::read_only` or `read_write`, `deferrable()` or `deferrable(false)`. Without options the server's defaults of
the session apply.

- A `transaction(...)` or `transaction_guard()` in a transaction already open is a savepoint of it
  (`SAVEPOINT "psql_orm_transaction"`): false or an exception rolls back what it did, and the outer transaction goes
  on. A nested transaction cannot have options: `std::system_error` with `orm_error_code::nested_transaction_options`.
- After an error the server reports, PostgreSQL aborts the transaction, and a `COMMIT` of it would quietly roll it
  back. If the function catches such a `pg_error` and returns true anyway, the transaction is rolled back and
  `std::system_error` with `orm_error_code::transaction_aborted` is thrown; `storage.commit()` does the same. To go
  on after an error, run the statement that may fail in a nested `transaction` or a `savepoint`.
- A `COMMIT` the server fails (a deferred constraint, a serialization failure) throws `pg_error`; the transaction has
  ended.
- Serialization failures are not retried, since a retry runs the function again. The loop is the application's:

```cpp
for (;;) {
    try {
        storage.transaction(isolation::serializable, [&] { ...; return true; });
        break;
    } catch (const pg_error &error) {
        if (!error.is_serialization_failure()) {
            throw;
        }
    }
}
```

## Prepared statements

```cpp
auto statement = storage.prepare(get_all<User>(where(c(&User::id) > 10)));  // PQprepare as "psql_orm_1"
std::vector<User> users = storage.execute(statement);                      // PQexecPrepared
get<0>(statement) = 20;                                                     // the value of $1
users = storage.execute(statement);

auto add = storage.prepare(insert(user));
get<0>(add).email = "bob@example.com";  // for insert and update the value is the object
int64_t id = storage.execute(add);
```

`get_all`, `get`, `insert`, `update`, `remove`, `remove_all`, `update_all` and `select` are prepared with the
arguments of the storage call of the same name, and `execute` returns what that call returns. `get<N>(statement)`
is the N-th value of the statement, counted from 0 in the order of its SQL text (WHERE before ORDER BY, LIMIT and
OFFSET, whatever the order of the arguments); for `get` and `remove` they are the ids, for the list of
`in(std::vector)` the vector.

- A statement belongs to the connection of its storage: `execute` on another storage throws `std::system_error` with
  `orm_error_code::statement_of_another_storage`. It may outlive the storage and follows it when the storage is moved.
- It is closed when the object is destroyed: with `PQclosePrepared` when libpq is 17 or newer, with `DEALLOCATE`
  otherwise. The server refuses `DEALLOCATE` in a transaction aborted by an error, so with an older libpq a statement
  destroyed there is closed by the next operation of the storage after `ROLLBACK`. After `storage.reset()`, or any
  new connection, the server has forgotten it, and `execute` prepares it again before running it.
- A list of `in(std::vector)` given another length changes the SQL: `execute` closes the statement and prepares the
  new text under the same name.
- Prepared statements are not transactional: one prepared in a transaction that is rolled back stays prepared.

## Iteration

```cpp
for (const User &user : storage.iterate<User>(where(c(&User::visits) > 10), order_by(&User::id))) {
    // one row at a time: the result is never held in memory as a whole
}
```

`iterate<O>` takes the conditions of `get_all` and reads the rows as the server sends them: in chunks of 256 rows
with libpq 17 or newer (`PQsetChunkedRowsMode`), one row per result otherwise (`PQsetSingleRowMode`). No server-side
cursor (`DECLARE ... CURSOR`) is used, so it works outside a transaction too. The query is sent by `begin()`, and
every `begin()` sends it again.

- While the rows are read, the connection is busy. Any other query on the same storage, one inside the loop
  included, throws `std::system_error` with `orm_error_code::connection_busy`; so do `reset()` and a second
  iteration. Read what the loop needs into memory first, or use a second storage.
- `commit()` and `rollback()` of a transaction guard throw `connection_busy` inside the loop too, and send nothing:
  the guard is still active, end it after the loop. A guard destroyed during the loop (`storage.transaction(f)` with
  an iterator kept after `f`) leaves its rollback to the iteration, which sends it once the rows are over.
- Leaving the loop early (`break`, an exception) reads and drops the rows left, so the connection is ready for the
  next query. The query is not cancelled: a cancel would abort the transaction it runs in.
- An error of the server in the middle of the rows (`division by zero` at row 500) throws `pg_error` from `++` of the
  iterator, after the rows before it were given to the loop: all of them in single-row mode, those of the whole
  chunks before it in chunked rows mode (rows 1 to 256), since libpq drops the rows of the chunk the error cut.
- The view and its iterators refer to the storage and must not outlive it; dereferencing the end iterator throws
  `std::system_error` with `orm_error_code::trying_to_dereference_null_iterator`.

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

The tests ctest runs:

| Test | What it checks | Needs |
| --- | --- | --- |
| `amalgamation_up_to_date` | `include/psql_orm/psql_orm.h` is what `scripts/amalgamate.py` generates | Python 3 |
| `api_map` | every public name of the header has its row in `docs/api-map.md`; the tests of `scripts/check_api_map.py` | Python 3 |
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

psql_orm repeats the contract of sqlite_orm: every public name has a row in `docs/api-map.md` with the name and the
file of sqlite_orm `dev`, or is a new name with the date and the approval of the owner. A new public name comes with
its row; the check against a checkout of sqlite_orm:

```sh
git clone --branch dev https://github.com/fnc12/sqlite_orm ../sqlite_orm
python3 scripts/check_api_map.py --sqlite-orm ../sqlite_orm
```

CI (`.github/workflows/ci.yml`) builds every pull request with the compilers of D1 (the minimums, the minimums of the
asynchronous part and current versions) on Linux, macOS and Windows, and runs the integration tests against the oldest
and the newest supported PostgreSQL.

## License

psql_orm has two licenses, like sqlite_orm:

- [GNU AGPL-3.0](LICENSE) for open-source software;
- a commercial license ([COMM-LICENSE](COMM-LICENSE)) for closed-source software, after purchase: see
  [psqlorm.org/pricing-and-license](https://psqlorm.org/pricing-and-license/) or write to fnc12@me.com.
