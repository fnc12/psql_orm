# psql_orm API map

psql_orm repeats the contract of sqlite_orm. Every public name of psql_orm has one row here: the name of sqlite_orm
and the file of the `dev/` branch of [sqlite_orm](https://github.com/fnc12/sqlite_orm/tree/dev/dev) where it is
declared, or, for a name sqlite_orm does not have, the status `new` with the date and where the owner approved it.

`scripts/check_api_map.py` reads the public API from `include/psql_orm/psql_orm.h` and compares it with this file;
CI runs it against sqlite_orm `dev` and fails when

- a public name has no row, or a row names something that is not in the API;
- the file of sqlite_orm does not exist, or it does not declare the name of sqlite_orm where its user reaches it:
  in a namespace or in a public section of a class (a mention in a comment, a string, a call or a qualifier is not a
  declaration, nor is one in a function body, in a private or protected section or an out-of-class definition);
- a `new` row has no date or no reference to the approval;
- a `pending` row names something outside of the closed list `WAITING_NAMES` in `scripts/check_api_map.py` (the 28
  names of 2026-12-19) or is dated after 2026-12-19;
- a public name is one the owner rejected, listed in `REJECTED_NAMES` of `scripts/check_api_map.py`, whatever its row
  says: `create_table` (2026-12-19, tables are made by `sync_schema` only, as in sqlite_orm). The list only grows.

What counts as public: the classes, enums, aliases, functions and constants of the namespace `psql_orm` outside of
`internal` (and the global namespace of the header), the public members of those classes, and the classes of
`internal` listed at the end of this file together with their public member functions. Constructors, operators and
specializations do not have rows. Overloads share the row of their name.

Status:

- empty: the same name as in sqlite_orm, in the file of the row;
- `new, YYYY-MM-DD, <where the owner approved it>`: a name of psql_orm only;
- `pending, 2026-12-19, <the question>`: a name that was in the code when this map was made and has neither a
  counterpart in sqlite_orm nor a name in the plan. It waits for the word of the owner, after which it becomes `new`
  or changes in the code. The check lists these rows on every run. A name leaves `WAITING_NAMES` when it
  becomes `new` or leaves the code; no name joins it.

A row in **bold** in the notes names a difference from sqlite_orm that is not a new name.

## Storage

| psql_orm | sqlite_orm | file in sqlite_orm | status | notes |
|---|---|---|---|---|
| `make_storage` | `make_storage` | `dev/execution/storage.h` |  | takes a libpq connection string or `connection_params` and optionally `libpq_api` (D11) |
| `internal::storage_t` | `internal::storage_t` | `dev/execution/storage.h` |  |  |
| `internal::storage_t::insert` | `storage_t::insert` | `dev/execution/storage.h` |  | `INSERT ... RETURNING` the key; also takes `returning(...)` (D7) |
| `internal::storage_t::insert_range` | `storage_t::insert_range` | `dev/execution/storage.h` |  |  |
| `internal::storage_t::upsert` |  |  | new, 2026-12-17, docs/api-plan.md D4 (the plan of #838, fnc12/psql_orm#1) | `INSERT ... ON CONFLICT`; sqlite_orm writes it as `insert(..., on_conflict(...))` |
| `internal::storage_t::get` | `storage_t::get` | `dev/execution/storage.h` |  |  |
| `internal::storage_t::get_all` | `storage_t::get_all` | `dev/execution/storage.h` |  |  |
| `internal::storage_t::update` | `storage_t::update` | `dev/execution/storage.h` |  |  |
| `internal::storage_t::update_all` | `storage_t::update_all` | `dev/execution/storage.h` |  |  |
| `internal::storage_t::remove` | `storage_t::remove` | `dev/execution/storage.h` |  |  |
| `internal::storage_t::remove_all` | `storage_t::remove_all` | `dev/execution/storage.h` |  |  |
| `internal::storage_t::select` | `storage_t::select` | `dev/execution/storage.h` |  |  |
| `internal::storage_t::iterate` | `storage_t::iterate` | `dev/execution/storage.h` |  | `iterate<O>(conditions...)`: the conditions of `get_all`, rows streamed instead of held in memory (D14); the form over `select(...)` of sqlite_orm is not in psql_orm |
| `internal::storage_t::with` | `storage_t::with` | `dev/execution/storage.h` |  | the rows of `with(...)` |
| `internal::storage_t::with_recursive` | `storage_t::with_recursive` | `dev/execution/storage.h` |  |  |
| `internal::storage_t::count` | `storage_t::count` | `dev/execution/storage.h` |  |  |
| `internal::storage_t::sum` | `storage_t::sum` | `dev/execution/storage.h` |  |  |
| `internal::storage_t::avg` | `storage_t::avg` | `dev/execution/storage.h` |  |  |
| `internal::storage_t::min` | `storage_t::min` | `dev/execution/storage.h` |  |  |
| `internal::storage_t::max` | `storage_t::max` | `dev/execution/storage.h` |  |  |
| `internal::storage_t::prepare` | `storage_t::prepare` | `dev/execution/storage.h` |  |  |
| `internal::storage_t::execute` | `storage_t::execute` | `dev/execution/storage.h` |  |  |
| `internal::storage_t::sync_schema` | `storage_t::sync_schema` | `dev/execution/storage.h` |  |  |
| `internal::storage_t::sync_schema_simulate` | `storage_t::sync_schema_simulate` | `dev/execution/storage.h` |  |  |
| `internal::storage_t::drop_table` |  |  | new, 2026-12-19, the owner on #990: typed drop_table<O>() and table_exists<O>() over the string versions | `drop_table<O>()`; the string version comes from storage_base by `using` |
| `internal::storage_t::table_exists` |  |  | new, 2026-12-19, the owner on #990: typed drop_table<O>() and table_exists<O>() over the string versions | `table_exists<O>()`; the string version comes from storage_base by `using` |
| `internal::mapped_view` | `internal::mapped_view` | `dev/result_set/mapped_view.h` |  | what `iterate<O>()` returns |
| `internal::mapped_view::begin` | `mapped_view::begin` | `dev/result_set/mapped_view.h` |  | sends the query |
| `internal::mapped_view::end` | `mapped_view::end` | `dev/result_set/mapped_view.h` |  |  |
| `internal::mapped_iterator` | `internal::mapped_iterator` | `dev/result_set/mapped_iterator.h` |  |  |
| `internal::storage_base` | `internal::storage_base` | `dev/execution/storage_base.h` |  |  |
| `internal::storage_base::drop_table` | `storage_base::drop_table` | `dev/execution/storage_base.h` |  | `drop_table(const std::string&)` |
| `internal::storage_base::drop_table_if_exists` | `storage_base::drop_table_if_exists` | `dev/execution/storage_base.h` |  | `drop_table_if_exists(const std::string&)` |
| `internal::storage_base::table_exists` | `storage_base::table_exists` | `dev/execution/storage_base.h` |  | `table_exists(const std::string&)` |
| `internal::storage_base::transaction` | `storage_base::transaction` | `dev/execution/storage_base.h` |  | also takes the options of D12 before the function |
| `internal::storage_base::transaction_guard` | `storage_base::transaction_guard` | `dev/execution/storage_base.h` |  | also takes the options of D12 |
| `internal::storage_base::savepoint` | `storage_base::savepoint` | `dev/execution/storage_base.h` |  |  |
| `internal::storage_base::begin_transaction` | `storage_base::begin_transaction` | `dev/execution/storage_base.h` |  | also takes the options of D12 |
| `internal::storage_base::commit` | `storage_base::commit` | `dev/execution/storage_base.h` |  |  |
| `internal::storage_base::rollback` | `storage_base::rollback` | `dev/execution/storage_base.h` |  |  |
| `internal::storage_base::is_open` | `storage_base::is_opened` | `dev/execution/storage_base.h` |  | **other name**: `is_open()` in psql_orm (named so in D11), `is_opened()` in sqlite_orm |
| `internal::storage_base::open` |  |  | new, 2026-12-17, docs/api-plan.md D11 (the plan of #838, fnc12/psql_orm#1) | opens the lazy connection eagerly; sqlite_orm has `open_forever()` with another meaning |
| `internal::storage_base::reset` |  |  | new, 2026-12-17, docs/api-plan.md D11 (the plan of #838, fnc12/psql_orm#1) | `PQreset` |
| `internal::storage_base::server_version` |  |  | new, 2026-12-17, docs/api-plan.md D11 (the plan of #838, fnc12/psql_orm#1) |  |
| `internal::storage_base::backend_pid` |  |  | new, 2026-12-17, docs/api-plan.md D11 (the plan of #838, fnc12/psql_orm#1) |  |
| `internal::storage_base::transaction_status` |  |  | new, 2026-12-17, docs/api-plan.md D11 (the plan of #838, fnc12/psql_orm#1) |  |
| `internal::storage_base::set_config` |  |  | new, 2026-12-17, docs/api-plan.md D11 (the plan of #838, fnc12/psql_orm#1) | `SELECT set_config($1, $2, false)` |
| `internal::transaction_guard_t` | `internal::transaction_guard_t` | `dev/execution/transaction_guard.h` |  |  |
| `internal::transaction_guard_t::commit` | `transaction_guard_t::commit` | `dev/execution/transaction_guard.h` |  |  |
| `internal::transaction_guard_t::rollback` | `transaction_guard_t::rollback` | `dev/execution/transaction_guard.h` |  |  |
| `internal::transaction_guard_t::is_active` |  |  | pending, 2026-12-19, not in sqlite_orm (it has the field commit_on_destroy) and not named in the plan |  |
| `isolation` |  |  | new, 2026-12-17, docs/api-plan.md D12 (the plan of #838, fnc12/psql_orm#1) | `isolation::serializable` and the other levels |
| `access` |  |  | new, 2026-12-17, docs/api-plan.md D12 (the plan of #838, fnc12/psql_orm#1) | `access::read_only`, `access::read_write` |
| `deferrable` |  |  | new, 2026-12-17, docs/api-plan.md D12 (the plan of #838, fnc12/psql_orm#1) |  |
| `internal::prepared_statement_t` | `internal::prepared_statement_t` | `dev/execution/prepared_statement.h` |  |  |
| `internal::prepared_statement_t::sql` | `prepared_statement_t::sql` | `dev/execution/prepared_statement.h` |  | declared in prepared_statement_base there |
| `internal::prepared_statement_t::name` |  |  | pending, 2026-12-19, the server-side name of the statement (D13 names it `psql_orm_<n>`, not the method) |  |

## Connection, libpq and errors

| psql_orm | sqlite_orm | file in sqlite_orm | status | notes |
|---|---|---|---|---|
| `connection_params` |  |  | new, 2026-12-17, docs/api-plan.md D11 (the plan of #838, fnc12/psql_orm#1) | keywords and values for `PQconnectdbParams` |
| `libpq_api` |  |  | new, 2026-12-17, docs/api-plan.md D11 (the plan of #838, fnc12/psql_orm#1) | the table of libpq functions, the injection point of the tests; in the global namespace |
| `connection_error` |  |  | new, 2026-12-17, docs/api-plan.md D10 (the plan of #838, fnc12/psql_orm#1) |  |
| `pg_error` |  |  | new, 2026-12-17, docs/api-plan.md D10 (the plan of #838, fnc12/psql_orm#1) |  |
| `pg_error::sqlstate` |  |  | new, 2026-12-17, docs/api-plan.md D10 (the plan of #838, fnc12/psql_orm#1) |  |
| `pg_error::severity` |  |  | new, 2026-12-17, docs/api-plan.md D10 (the plan of #838, fnc12/psql_orm#1) |  |
| `pg_error::message` |  |  | new, 2026-12-17, docs/api-plan.md D10 (the plan of #838, fnc12/psql_orm#1) |  |
| `pg_error::detail` |  |  | new, 2026-12-17, docs/api-plan.md D10 (the plan of #838, fnc12/psql_orm#1) |  |
| `pg_error::hint` |  |  | new, 2026-12-17, docs/api-plan.md D10 (the plan of #838, fnc12/psql_orm#1) |  |
| `pg_error::schema_name` |  |  | new, 2026-12-17, docs/api-plan.md D10 (the plan of #838, fnc12/psql_orm#1) |  |
| `pg_error::table_name` |  |  | new, 2026-12-17, docs/api-plan.md D10 (the plan of #838, fnc12/psql_orm#1) |  |
| `pg_error::column_name` |  |  | new, 2026-12-17, docs/api-plan.md D10 (the plan of #838, fnc12/psql_orm#1) |  |
| `pg_error::constraint_name` |  |  | new, 2026-12-17, docs/api-plan.md D10 (the plan of #838, fnc12/psql_orm#1) |  |
| `pg_error::is_integrity_constraint_violation` |  |  | new, 2026-12-17, docs/api-plan.md D10 (the plan of #838, fnc12/psql_orm#1) |  |
| `pg_error::is_serialization_failure` |  |  | new, 2026-12-17, docs/api-plan.md D10 (the plan of #838, fnc12/psql_orm#1) |  |
| `pg_error::what` |  |  | new, 2026-12-17, docs/api-plan.md D10 (the plan of #838, fnc12/psql_orm#1) | of std::system_error, which pg_error derives from (D10) |
| `pg_error_fields` |  |  | pending, 2026-12-19, the fields of PQresultErrorField that construct pg_error; not named in the plan |  |
| `sqlstate` |  |  | new, 2026-12-17, docs/api-plan.md D10 (the plan of #838, fnc12/psql_orm#1) | `error.code() == psql_orm::sqlstate::unique_violation` |
| `get_sqlstate_category` |  |  | pending, 2026-12-19, the std::error_category of sqlstate (D10 asks for the category, not this name; the counterpart of get_orm_error_category) |  |
| `orm_error_code` | `orm_error_code` | `dev/error_code.h` |  | PostgreSQL codes added (D10); `connection_busy` during an iteration (D14) |
| `get_orm_error_category` | `get_orm_error_category` | `dev/error_code.h` |  |  |
| `make_error_code` | `make_error_code` | `dev/error_code.h` |  | for orm_error_code and sqlstate |

## Types

| psql_orm | sqlite_orm | file in sqlite_orm | status | notes |
|---|---|---|---|---|
| `type_traits` |  |  | new, 2026-12-17, docs/api-plan.md D8 (the plan of #838, fnc12/psql_orm#1) | the extension point of a type; sqlite_orm splits it into type_printer, statement_binder and row_extractor |
| `numeric` |  |  | new, 2026-12-17, docs/api-plan.md D8 (the plan of #838, fnc12/psql_orm#1) |  |
| `numeric::str` |  |  | pending, 2026-12-19, named in README.md only |  |
| `numeric::is_nan` |  |  | pending, 2026-12-19, named in README.md only |  |
| `numeric::is_infinite` |  |  | pending, 2026-12-19, named in README.md only |  |
| `uuid` |  |  | new, 2026-12-17, docs/api-plan.md D8 (the plan of #838, fnc12/psql_orm#1) |  |
| `uuid::str` |  |  | pending, 2026-12-19, named in README.md only |  |
| `uuid::bytes` |  |  | pending, 2026-12-19, named in README.md only |  |
| `uuid::bytes_type` |  |  | pending, 2026-12-19, the type of bytes(); named in README.md only |  |
| `date` |  |  | new, 2026-12-17, docs/api-plan.md D8 (the plan of #838, fnc12/psql_orm#1) | C++20: converts to std::chrono::year_month_day and sys_days |
| `date::infinity` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `date::minus_infinity` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `date::from_days_since_2000` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `date::days_since_2000` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `date::is_infinity` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `date::is_minus_infinity` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `date::is_finite` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `date::year` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `date::month` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `date::day` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `date::str` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `time` |  |  | new, 2026-12-17, docs/api-plan.md D8 (the plan of #838, fnc12/psql_orm#1) | microseconds since midnight |
| `time::since_midnight` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `time::hour` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `time::minute` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `time::second` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `time::microsecond` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `time::str` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `timestamp` |  |  | new, 2026-12-17, docs/api-plan.md D8 (the plan of #838, fnc12/psql_orm#1) | local, no time zone |
| `timestamp::infinity` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `timestamp::minus_infinity` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `timestamp::from_microseconds_since_2000` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `timestamp::microseconds_since_2000` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `timestamp::is_infinity` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `timestamp::is_minus_infinity` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `timestamp::is_finite` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `timestamp::year` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `timestamp::month` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `timestamp::day` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `timestamp::time_of_day` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `timestamp::str` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `timestamptz` |  |  | new, 2026-12-17, docs/api-plan.md D8 (the plan of #838, fnc12/psql_orm#1) | alias of std::chrono::sys_time<std::chrono::microseconds> |
| `interval` |  |  | new, 2026-12-17, docs/api-plan.md D8 (the plan of #838, fnc12/psql_orm#1) | months, days and microseconds, as PostgreSQL keeps it |
| `interval::infinity` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `interval::minus_infinity` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `interval::is_infinity` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `interval::is_minus_infinity` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |
| `interval::str` |  |  | new, 2026-12-19, the owner approved the names of the methods on #1011 |  |

## Schema

| psql_orm | sqlite_orm | file in sqlite_orm | status | notes |
|---|---|---|---|---|
| `make_table` | `make_table` | `dev/schema/ordinary_table.h` |  |  |
| `make_column` | `make_column` | `dev/schema/column.h` |  |  |
| `primary_key` | `primary_key` | `dev/schema/constraints/primary_key.h` |  |  |
| `unique` | `unique` | `dev/schema/constraints/unique.h` |  |  |
| `default_value` | `default_value` | `dev/schema/constraints/default.h` |  |  |
| `check` | `check` | `dev/schema/constraints/check.h` |  |  |
| `collate` |  |  | new, 2026-12-17, docs/api-plan.md D5 (the plan of #838, fnc12/psql_orm#1) | `collate("name")`; sqlite_orm has collate_nocase(), collate_binary(), collate_rtrim() (dev/schema/constraints/collate.h) |
| `identity` |  |  | new, 2026-12-17, docs/api-plan.md D5 (the plan of #838, fnc12/psql_orm#1) | instead of autoincrement() of sqlite_orm (D4) |
| `internal::identity_t` |  |  | new, 2026-12-17, docs/api-plan.md D5 (the plan of #838, fnc12/psql_orm#1) |  |
| `internal::identity_t::always` |  |  | new, 2026-12-17, docs/api-plan.md D5 (the plan of #838, fnc12/psql_orm#1) | `GENERATED ALWAYS AS IDENTITY` |
| `generated_always_as` | `generated_always_as` | `dev/schema/constraints/generated_always.h` |  |  |
| `internal::generated_always_as_t` | `internal::generated_always_t` | `dev/schema/constraints/generated_always.h` |  | other name of the class, the user does not write it |
| `internal::generated_always_as_t::stored` | `generated_always_t::stored` | `dev/schema/constraints/generated_always.h` |  |  |
| `references` |  |  | new, 2026-12-17, docs/api-plan.md D5 (the plan of #838, fnc12/psql_orm#1) | the column option `references(&O::m)`; sqlite_orm has references only after foreign_key(...) |
| `foreign_key` | `foreign_key` | `dev/schema/constraints/foreign_key.h` |  |  |
| `internal::foreign_key_columns_t` | `internal::foreign_key_intermediate_t` | `dev/schema/constraints/foreign_key.h` |  | other name of the class, the user does not write it |
| `internal::foreign_key_columns_t::references` | `foreign_key_intermediate_t::references` | `dev/schema/constraints/foreign_key.h` |  |  |
| `internal::referential_actions` | `internal::on_fk_update_delete` | `dev/schema/constraints/foreign_key.h` |  | the type of `.on_delete` and `.on_update`; other name of the class |
| `internal::referential_actions::no_action` | `on_fk_update_delete::no_action` | `dev/schema/constraints/foreign_key.h` |  |  |
| `internal::referential_actions::restrict_` | `on_fk_update_delete::restrict_` | `dev/schema/constraints/foreign_key.h` |  |  |
| `internal::referential_actions::set_null` | `on_fk_update_delete::set_null` | `dev/schema/constraints/foreign_key.h` |  |  |
| `internal::referential_actions::set_default` | `on_fk_update_delete::set_default` | `dev/schema/constraints/foreign_key.h` |  |  |
| `internal::referential_actions::cascade` | `on_fk_update_delete::cascade` | `dev/schema/constraints/foreign_key.h` |  |  |
| `sync_schema_result` | `sync_schema_result` | `dev/execution/sync_schema_result.h` |  |  |
| `now` |  |  | new, 2026-12-17, docs/api-plan.md D5 (the plan of #838, fnc12/psql_orm#1) | `default_value(now())`; also D7 |

## Statements and clauses

| psql_orm | sqlite_orm | file in sqlite_orm | status | notes |
|---|---|---|---|---|
| `get` | `get` | `dev/ast/crud/get.h` |  | `get<T>(id)` for prepare and `get<N>(statement)` of a prepared statement, as in sqlite_orm |
| `get_all` | `get_all` | `dev/ast/crud/get.h` |  |  |
| `insert` | `insert` | `dev/ast/crud/insert.h` |  |  |
| `update` | `update` | `dev/ast/crud/update.h` |  |  |
| `update_all` | `update_all` | `dev/ast/crud/update.h` |  |  |
| `remove` | `remove` | `dev/ast/crud/remove.h` |  |  |
| `remove_all` | `remove_all` | `dev/ast/crud/remove.h` |  |  |
| `select` | `select` | `dev/ast/select.h` |  |  |
| `set` | `set` | `dev/ast/crud/set.h` |  |  |
| `columns` | `columns` | `dev/ast/result_columns.h` |  |  |
| `from` | `from` | `dev/ast/from.h` |  |  |
| `where` | `where` | `dev/ast/where.h` |  |  |
| `order_by` | `order_by` | `dev/ast/order_by.h` |  |  |
| `multi_order_by` | `multi_order_by` | `dev/ast/order_by.h` |  |  |
| `internal::order_by_t` | `internal::order_by_t` | `dev/ast/order_by.h` |  |  |
| `internal::order_by_t::asc` | `order_by_t::asc` | `dev/ast/order_by.h` |  |  |
| `internal::order_by_t::desc` | `order_by_t::desc` | `dev/ast/order_by.h` |  |  |
| `internal::order_by_t::nulls_first` | `order_by_t::nulls_first` | `dev/ast/order_by.h` |  |  |
| `internal::order_by_t::nulls_last` | `order_by_t::nulls_last` | `dev/ast/order_by.h` |  |  |
| `group_by` | `group_by` | `dev/ast/group_by.h` |  |  |
| `internal::group_by_t` | `internal::group_by_t` | `dev/ast/group_by.h` |  |  |
| `internal::group_by_t::having` | `group_by_t::having` | `dev/ast/group_by.h` |  |  |
| `limit` | `limit` | `dev/ast/limit.h` |  |  |
| `offset` | `offset` | `dev/ast/offset.h` |  |  |
| `inner_join` | `inner_join` | `dev/ast/join.h` |  |  |
| `left_join` | `left_join` | `dev/ast/join.h` |  |  |
| `right_join` | `right_join` | `dev/ast/join.h` |  |  |
| `full_join` | `full_join` | `dev/ast/join.h` |  |  |
| `cross_join` | `cross_join` | `dev/ast/join.h` |  |  |
| `on` | `on` | `dev/ast/join.h` |  |  |
| `using_` | `using_` | `dev/ast/join.h` |  |  |
| `exists` | `exists` | `dev/ast/exists.h` |  | `EXISTS (SELECT ...)`; `!exists(...)` is NOT EXISTS |
| `union_` | `union_` | `dev/ast/compound_operator.h` |  |  |
| `union_all` | `union_all` | `dev/ast/compound_operator.h` |  |  |
| `intersect` | `intersect` | `dev/ast/compound_operator.h` |  |  |
| `except` | `except` | `dev/ast/compound_operator.h` |  |  |
| `distinct` | `distinct` | `dev/ast/rowset_deduplicators.h` |  | `SELECT DISTINCT` and `count(DISTINCT ...)` |
| `for_update` |  |  | new, 2026-12-17, docs/api-plan.md D7 (the plan of #838, fnc12/psql_orm#1) | `FOR UPDATE`, a condition of get_all, iterate and select; SQLite has no row locks |
| `internal::locking_t` |  |  | new, 2026-12-17, docs/api-plan.md D7 (the plan of #838, fnc12/psql_orm#1) | what `for_update()` returns, `for_update().skip_locked()` in the plan |
| `internal::locking_t::skip_locked` |  |  | new, 2026-12-17, docs/api-plan.md D7 (the plan of #838, fnc12/psql_orm#1) | `SKIP LOCKED` |
| `with` | `with` | `dev/ast/cte.h` |  | `WITH "cnt" AS (...) query`; several common table expressions in a std::tuple |
| `with_recursive` | `with_recursive` | `dev/ast/cte.h` |  |  |
| `cte` | `cte` | `dev/ast/cte.h` |  | `cte<cnt>(aliases...)`, the moniker made by `1_ctealias` or, in C++20, `"cnt"_cte` |
| `internal::cte_builder` | `internal::cte_builder` | `dev/ast/cte.h` |  |  |
| `internal::cte_builder::as` | `cte_builder::as` | `dev/ast/cte.h` |  |  |
| `column` | `column` | `dev/ast/column_pointer.h` |  | `column<cnt>(alias or member pointer)`, a column of a common table expression |
| `as` | `as` | `dev/ast/alias.h` |  | `expression AS "a"` of the selected expressions; also `expression >>= alias` |
| `alias_tag` | `alias_tag` | `dev/ast/alias.h` |  | the base of a column alias of the user |
| `colalias_a` | `colalias_a` | `dev/ast/alias.h` |  | and `1_colalias`, `"a"_col` in C++20 |
| `colalias_b` | `colalias_b` | `dev/ast/alias.h` |  |  |
| `colalias_c` | `colalias_c` | `dev/ast/alias.h` |  |  |
| `colalias_d` | `colalias_d` | `dev/ast/alias.h` |  |  |
| `colalias_e` | `colalias_e` | `dev/ast/alias.h` |  |  |
| `colalias_f` | `colalias_f` | `dev/ast/alias.h` |  |  |
| `colalias_g` | `colalias_g` | `dev/ast/alias.h` |  |  |
| `colalias_h` | `colalias_h` | `dev/ast/alias.h` |  |  |
| `colalias_i` | `colalias_i` | `dev/ast/alias.h` |  |  |
| `window` | `window` | `dev/ast/window.h` |  | `WINDOW "w" AS (...)`, a clause of select |
| `window_ref` | `window_ref` | `dev/ast/window.h` |  | `OVER "w"` |
| `partition_by` | `partition_by` | `dev/ast/window.h` |  |  |
| `rows` | `rows` | `dev/ast/window.h` |  |  |
| `range` | `range` | `dev/ast/window.h` |  |  |
| `groups` | `groups` | `dev/ast/window.h` |  |  |
| `unbounded_preceding` | `unbounded_preceding` | `dev/ast/window.h` |  |  |
| `preceding` | `preceding` | `dev/ast/window.h` |  |  |
| `current_row` | `current_row` | `dev/ast/window.h` |  |  |
| `following` | `following` | `dev/ast/window.h` |  |  |
| `unbounded_following` | `unbounded_following` | `dev/ast/window.h` |  |  |
| `internal::frame_spec_t` | `internal::frame_spec_t` | `dev/ast/window.h` |  |  |
| `internal::frame_spec_t::exclude_current_row` | `frame_spec_t::exclude_current_row` | `dev/ast/window.h` |  |  |
| `internal::frame_spec_t::exclude_group` | `frame_spec_t::exclude_group` | `dev/ast/window.h` |  |  |
| `internal::frame_spec_t::exclude_ties` | `frame_spec_t::exclude_ties` | `dev/ast/window.h` |  |  |
| `internal::frame_spec_t::exclude_no_others` | `frame_spec_t::exclude_no_others` | `dev/ast/window.h` |  |  |
| `on_conflict` | `on_conflict` | `dev/ast/crud/upsert_clause.h` |  |  |
| `internal::on_conflict_t` | `internal::conflict_target` | `dev/ast/crud/upsert_clause.h` |  | other name of the class, the user does not write it |
| `internal::on_conflict_t::do_nothing` | `conflict_target::do_nothing` | `dev/ast/crud/upsert_clause.h` |  |  |
| `internal::on_conflict_t::do_update` | `conflict_target::do_update` | `dev/ast/crud/upsert_clause.h` |  |  |
| `internal::on_conflict_t::where` |  |  | pending, 2026-12-19, `do_update(...).where(...)`, `DO UPDATE ... WHERE`; sqlite_orm has no such member |  |
| `on_constraint` |  |  | pending, 2026-12-19, `ON CONFLICT ON CONSTRAINT "name"`, not in SQLite; not named in the plan |  |
| `excluded` | `excluded` | `dev/ast/excluded.h` |  |  |
| `returning` |  |  | new, 2026-12-17, docs/api-plan.md D7 (the plan of #838, fnc12/psql_orm#1) | `RETURNING` on every write |

## Expressions

| psql_orm | sqlite_orm | file in sqlite_orm | status | notes |
|---|---|---|---|---|
| `c` | `c` | `dev/ast/quoted_expression.h` |  |  |
| `cast` | `cast` | `dev/ast/cast.h` |  |  |
| `conc` | `conc` | `dev/ast/operators.h` |  |  |
| `is_null` | `is_null` | `dev/ast/is_null.h` |  |  |
| `is_not_null` | `is_not_null` | `dev/ast/is_null.h` |  |  |
| `is_distinct_from` | `is_distinct_from` | `dev/ast/binary_condition.h` |  |  |
| `is_not_distinct_from` | `is_not_distinct_from` | `dev/ast/binary_condition.h` |  |  |
| `in` | `in` | `dev/ast/in.h` |  |  |
| `not_in` | `not_in` | `dev/ast/in.h` |  |  |
| `between` | `between` | `dev/ast/between.h` |  |  |
| `not_between` |  |  | pending, 2026-12-19, `NOT BETWEEN`; sqlite_orm negates with `!between(...)` (dev/ast/negated_condition.h); not named in the plan |  |
| `like` | `like` | `dev/ast/pattern_matching.h` |  |  |
| `not_like` |  |  | pending, 2026-12-19, `NOT LIKE`; sqlite_orm negates with `!like(...)`; not named in the plan |  |
| `ilike` |  |  | new, 2026-12-17, docs/api-plan.md D7 (the plan of #838, fnc12/psql_orm#1) | `ILIKE`, not in SQLite |
| `not_ilike` |  |  | pending, 2026-12-19, `NOT ILIKE`; not named in the plan |  |
| `regex_match` |  |  | pending, 2026-12-19, `~`: D7 lists the operator, not the name |  |
| `iregex_match` |  |  | pending, 2026-12-19, `~*`: D7 lists the operator, not the name |  |
| `length` | `length` | `dev/builtin/functions/core.h` |  |  |
| `lower` | `lower` | `dev/builtin/functions/core.h` |  |  |
| `upper` | `upper` | `dev/builtin/functions/core.h` |  |  |
| `count` | `count` | `dev/builtin/functions/aggregate.h` |  |  |
| `sum` | `sum` | `dev/builtin/functions/aggregate.h` |  |  |
| `avg` | `avg` | `dev/builtin/functions/aggregate.h` |  |  |
| `min` | `min` | `dev/builtin/functions/aggregate.h` |  |  |
| `max` | `max` | `dev/builtin/functions/aggregate.h` |  |  |
| `internal::aggregate_t` | `internal::builtin_aggregate_function_t` | `dev/ast/builtin_function.h` |  | other name of the class, the user does not write it |
| `internal::aggregate_t::filter` | `builtin_aggregate_function_t::filter` | `dev/ast/builtin_function.h` |  |  |
| `internal::aggregate_t::over` | `builtin_aggregate_function_t::over` | `dev/ast/builtin_function.h` |  | an aggregate over a window |
| `row_number` | `row_number` | `dev/builtin/functions/window.h` |  | a bigint, as rank and dense_rank |
| `rank` | `rank` | `dev/builtin/functions/window.h` |  |  |
| `dense_rank` | `dense_rank` | `dev/builtin/functions/window.h` |  |  |
| `percent_rank` | `percent_rank` | `dev/builtin/functions/window.h` |  |  |
| `cume_dist` | `cume_dist` | `dev/builtin/functions/window.h` |  |  |
| `ntile` | `ntile` | `dev/builtin/functions/window.h` |  |  |
| `lag` | `lag` | `dev/builtin/functions/window.h` |  | read as std::optional, as lead, first_value, last_value and nth_value |
| `lead` | `lead` | `dev/builtin/functions/window.h` |  |  |
| `first_value` | `first_value` | `dev/builtin/functions/window.h` |  |  |
| `last_value` | `last_value` | `dev/builtin/functions/window.h` |  |  |
| `nth_value` | `nth_value` | `dev/builtin/functions/window.h` |  |  |
| `internal::window_function_t` | `internal::builtin_window_function_t` | `dev/ast/builtin_function.h` |  | other name of the class, the user does not write it |
| `internal::window_function_t::over` | `builtin_window_function_t::over` | `dev/ast/builtin_function.h` |  |  |
| `internal::condition_methods` | `internal::quoted_expression_t` | `dev/ast/quoted_expression.h` |  | the member notation of `c(...)` and of column pointers; other name of the class |
| `internal::condition_methods::in` | `quoted_expression_t::in` | `dev/ast/quoted_expression.h` |  |  |
| `internal::condition_methods::not_in` | `quoted_expression_t::not_in` | `dev/ast/quoted_expression.h` |  |  |
| `internal::condition_methods::ilike` |  |  | new, 2026-12-17, docs/api-plan.md D7 (the plan of #838, fnc12/psql_orm#1) | the plan writes `c(&User::email).ilike(...)` |
| `internal::condition_methods::like` |  |  | pending, 2026-12-19, member form; sqlite_orm has only the free like() and the members in, not_in, and_, or_ |  |
| `internal::condition_methods::not_like` |  |  | pending, 2026-12-19, member form, not in sqlite_orm |  |
| `internal::condition_methods::not_ilike` |  |  | pending, 2026-12-19, member form, not in sqlite_orm |  |
| `internal::condition_methods::regex_match` |  |  | pending, 2026-12-19, member form, not in sqlite_orm |  |
| `internal::condition_methods::iregex_match` |  |  | pending, 2026-12-19, member form, not in sqlite_orm |  |
| `internal::condition_methods::between` |  |  | pending, 2026-12-19, member form; sqlite_orm has only the free between() |  |
| `internal::condition_methods::not_between` |  |  | pending, 2026-12-19, member form, not in sqlite_orm |  |
| `internal::condition_methods::is_null` |  |  | pending, 2026-12-19, member form; sqlite_orm has only the free is_null() |  |
| `internal::condition_methods::is_not_null` |  |  | pending, 2026-12-19, member form; sqlite_orm has only the free is_not_null() |  |
| `internal::condition_methods::is_distinct_from` |  |  | pending, 2026-12-19, member form; sqlite_orm has only the free is_distinct_from() |  |
| `internal::condition_methods::is_not_distinct_from` |  |  | pending, 2026-12-19, member form; sqlite_orm has only the free is_not_distinct_from() |  |

## Classes of internal the user works with

- `internal::storage_t`
- `internal::storage_base`
- `internal::mapped_view`
- `internal::mapped_iterator`
- `internal::condition_methods`
- `internal::order_by_t`
- `internal::group_by_t`
- `internal::aggregate_t`
- `internal::window_function_t`
- `internal::frame_spec_t`
- `internal::locking_t`
- `internal::cte_builder`
- `internal::on_conflict_t`
- `internal::referential_actions`
- `internal::foreign_key_columns_t`
- `internal::identity_t`
- `internal::generated_always_as_t`
- `internal::transaction_guard_t`
- `internal::prepared_statement_t`
