#pragma once

#include <cstdint>  //  std::int64_t
#include <functional>  //  std::invoke
#include <iterator>  //  std::make_move_iterator
#include <map>  //  std::map
#include <optional>  //  std::optional, std::nullopt
#include <tuple>    //  std::tuple, std::make_tuple, std::forward_as_tuple, std::tuple_element_t
#include <type_traits>  //  std::decay_t, std::is_same, std::enable_if_t, std::conditional_t, std::false_type,
                        //  std::is_member_object_pointer, std::is_integral, std::negation, std::conjunction,
                        //  std::disjunction
#include <vector>   //  std::vector
#include <string>   //  std::string, std::to_string
#include <string_view>  //  std::string_view
#include <system_error>  //  std::system_error
#include <utility>  //  std::index_sequence, std::make_index_sequence

#include "storage_base.hpp"
#include "errors/orm_error_code.hpp"
#include "executor/parameters.hpp"
#include "executor/result.hpp"
#include "table_traits.hpp"
#include "tuple_helper.hpp"
#include "column_traits.hpp"
#include "schema/constraints.hpp"
#include "schema/index.hpp"
#include "statements/on_conflict.hpp"
#include "statements/returning.hpp"
#include "statements/conditions.hpp"
#include "statements/select.hpp"
#include "statements/select_row.hpp"
#include "prepared/prepared_statement.hpp"
#include "result_set/mapped_view.hpp"
#include "prepared/statements.hpp"
#include "expressions/aggregates.hpp"
#include "expressions/cast.hpp"
#include "statement_serializer/conditions.hpp"
#include "statement_serializer/select.hpp"
#include "statement_serializer/create_index.hpp"
#include "statement_serializer/create_table.hpp"
#include "statement_serializer/query_expression.hpp"
#include "statement_serializer/quote_identifier.hpp"
#include "statement_serializer/table_name.hpp"
#include "sync_schema/declare_table.hpp"
#include "sync_schema/index_description.hpp"
#include "sync_schema/index_plan.hpp"
#include "sync_schema/sync_schema_result.hpp"
#include "sync_schema/table_description.hpp"
#include "sync_schema/table_plan.hpp"
#include "types/field_reader.hpp"
#include "types/nullable.hpp"
#include "types/object_reader.hpp"
#include "types/primary_key_value.hpp"
#include "types/row_reader.hpp"

namespace psql_orm {
    namespace internal {
        
        /**
         *  The projection of insert_range by default: the element is the object.
         */
        struct identity_projection {
            template<class T>
            const T &operator()(const T &value) const {
                return value;
            }
        };
        
        struct no_returning_t {};
        
        /**
         *  The last of the arguments is returning(...).
         */
        template<class ...Args>
        struct last_is_returning : std::false_type {};
        
        template<class A, class ...Args>
        struct last_is_returning<A, Args...>
            : std::conditional_t<sizeof...(Args) == 0, is_returning<A>, last_is_returning<Args...>> {};
        
        template<class T>
        struct is_storage_table : std::negation<is_index<T>> {};
        
        template<template<class> class Predicate, class T>
        auto select_element(T &element) {
            if constexpr (Predicate<T>::value) {
                return std::make_tuple(std::move(element));
            } else {
                return std::tuple<>();
            }
        }
        
        /**
         *  The elements of make_storage for which Predicate holds, in their order, moved out of `elements`.
         */
        template<template<class> class Predicate, class ...Ts, std::size_t ...Is>
        auto select_elements(std::tuple<Ts...> &elements, std::index_sequence<Is...>) {
            return std::tuple_cat(select_element<Predicate>(std::get<Is>(elements))...);
        }
        
        template<template<class> class Predicate, class ...Ts>
        auto select_elements(std::tuple<Ts...> &elements) {
            return select_elements<Predicate>(elements, std::make_index_sequence<sizeof...(Ts)>{});
        }
        
        template<class O, class Tables>
        struct has_table_of;
        
        template<class O, class ...Tables>
        struct has_table_of<O, std::tuple<Tables...>>
            : std::disjunction<std::is_same<O, typename Tables::object_type>...> {};
        
        template<class Tables, class Indexes>
        struct indexes_have_tables;
        
        template<class Tables, class ...Indexes>
        struct indexes_have_tables<Tables, std::tuple<Indexes...>>
            : std::conjunction<has_table_of<typename Indexes::object_type, Tables>...> {};
        
        /**
         *  The tables and the indexes (make_index, make_unique_index) of a storage, in any order among the
         *  arguments of make_storage.
         */
        template<class ...Ts>
        struct storage_t : storage_base {
            using elements_type = std::tuple<Ts...>;
            using tables_type = decltype(select_elements<is_storage_table>(std::declval<elements_type &>()));
            using indexes_type = decltype(select_elements<is_index>(std::declval<elements_type &>()));
            
            static_assert(indexes_have_tables<tables_type, indexes_type>::value,
                          "an index is of a table of the storage: its make_table<O>(...) among the arguments of "
                          "make_storage");
            
            tables_type tables;
            indexes_type indexes;
            
            storage_t(std::string connectionString, libpq_api libpqApi, elements_type elements) :
            storage_base(std::move(connectionString), std::move(libpqApi)),
            tables(select_elements<is_storage_table>(elements)), indexes(select_elements<is_index>(elements)) {}
            
            storage_t(connection_params connectionParams, libpq_api libpqApi, elements_type elements) :
            storage_base(std::move(connectionParams), std::move(libpqApi)),
            tables(select_elements<is_storage_table>(elements)), indexes(select_elements<is_index>(elements)) {}
            
            using storage_base::drop_table;
            using storage_base::table_exists;
            
            /**
             *  Deletes the rows that match `where(...)`, every row without it. With `returning(...)` last,
             *  `remove_all<User>(where(c(&User::visits) == 0), returning(&User::email))`, returns those columns of
             *  each deleted row, in the order the server deleted them.
             */
            template<class O, class ...Args>
            auto remove_all(const Args &...args) {
                auto &table = find_table_by_object<O>(this->tables);
                constexpr bool withReturning = last_is_returning<Args...>::value;
                const auto arguments = std::forward_as_tuple(args...);
                const auto conditions =
                    first_arguments(arguments, std::make_index_sequence<sizeof...(Args) - (withReturning ? 1 : 0)>{});
                static_assert(tuple_conditions_check<std::decay_t<decltype(conditions)>>::where_only,
                              "remove_all takes where(...), then returning(...): DELETE of PostgreSQL has no ORDER BY, "
                              "LIMIT or OFFSET");
                
                parameters values;
                std::string sql = this->remove_all_sql(table, conditions, values);
                if constexpr (withReturning) {
                    return this->execute_returning_all(table, std::move(sql), values,
                                                       std::get<sizeof...(Args) - 1>(arguments));
                } else {
                    this->get_executor().execute(sql, values, PGRES_COMMAND_OK);
                }
            }
            
            /**
             *  The objects of the rows that match the conditions: `where(...)`, `order_by(...)` or
             *  `multi_order_by(...)`, `limit(...)`, `offset(...)`, each at most once, in any order; every row
             *  without them.
             */
            template<class O, class ...Conditions>
            std::vector<O> get_all(const Conditions &...conditions) {
                auto &table = find_table_by_object<O>(this->tables);
                
                parameters values;
                const std::string sql = this->get_all_sql(table, std::forward_as_tuple(conditions...), values);
                auto queryResult = this->get_executor().execute(sql, values, PGRES_TUPLES_OK);
                return read_objects<O>(table, queryResult);
            }
            
            /**
             *  The objects of get_all with the same conditions, read from the server row by row instead of all at
             *  once (D14): chunked rows mode with libpq 17, single-row mode with an older libpq.
             *
             *      for (const User &user : storage.iterate<User>(where(c(&User::visits) > 10))) { ... }
             *
             *  The query is sent by begin() of the view and every begin() sends it again. Until its last row is read
             *  (or its last iterator is destroyed) the connection is busy: any other query on this storage, one
             *  inside the loop included, throws std::system_error(orm_error_code::connection_busy). Leaving the loop
             *  early reads and drops the rows left. A failure on the server in the middle of the rows throws
             *  pg_error from the increment of the iterator. No server-side cursor is used.
             */
            template<class O, class ...Conditions>
            auto iterate(const Conditions &...conditions) {
                auto &table = find_table_by_object<O>(this->tables);
                using table_type = std::decay_t<decltype(table)>;
                
                parameters values;
                std::string sql = this->get_all_sql(table, std::forward_as_tuple(conditions...), values);
                return mapped_view<O, table_type>(*this, table, std::move(sql), std::move(values));
            }
            
            /**
             *  The rows of `SELECT`: `select(&User::email, where(...))` gives the values of one expression,
             *  `select(columns(&User::id, count()), from<User>(), inner_join<Department>(on(...)), where(...),
             *  group_by(&User::id).having(...), order_by(...), limit(...))` a std::tuple per row. The clauses are
             *  taken in any order and each, but the joins, at most once. A column that an outer join can leave NULL
             *  is read as std::optional; an expression other than a column, a constant, an aggregate or cast<T>(...)
             *  is selected through cast<T>(...).
             */
            template<class S, class ...Args>
            auto select(S selected, const Args &...args) {
                using Selected = selected_t<S>;
                const Selected expressions = make_selected(std::move(selected));
                
                parameters values;
                const select_statement statement =
                    serialize_select(this->tables, expressions, std::forward_as_tuple(args...), values);
                auto queryResult = this->get_executor().execute(statement.sql, values, PGRES_TUPLES_OK);
                return read_selected<Selected, Args...>(queryResult, statement.names);
            }
            
            /**
             *  `SELECT count(*) FROM` the table of `O` with the clauses of select: `count<User>(where(...))`.
             */
            template<class O, class ...Args>
            std::int64_t count(const Args &...args) {
                return aggregate_value(this->select(psql_orm::count(), from<O>(), args...));
            }
            
            /**
             *  The number of rows where the column is not NULL: `count(&User::name, where(...))`.
             */
            template<class M, class ...Args, std::enable_if_t<std::is_member_object_pointer<M>::value, bool> = true>
            std::int64_t count(M member, const Args &...args) {
                return aggregate_value(this->select(psql_orm::count(member), args...));
            }
            
            /**
             *  `sum` of a column, std::nullopt without rows: std::int64_t for smallint, integer and bigint (a sum
             *  of bigint, numeric in PostgreSQL, is cast to bigint and an overflow throws pg_error with
             *  sqlstate::numeric_value_out_of_range), the type itself for numeric, real and double precision;
             *  select(sum(&T::m)) of a bigint column gives the numeric as it is.
             */
            template<class M, class ...Args>
            auto sum(M member, const Args &...args) {
                static_assert(std::is_member_object_pointer<M>::value,
                              "sum(...) takes a member pointer: sum(&User::visits)");
                using value_type = typename nullable_traits<member_field_type_t<M>>::value_type;
                if constexpr (std::is_same<value_type, std::int64_t>::value) {
                    return aggregate_value(
                        this->select(cast<std::optional<std::int64_t>>(psql_orm::sum(member)), args...));
                } else {
                    return aggregate_value(this->select(psql_orm::sum(member), args...));
                }
            }
            
            /**
             *  `avg` of a column, std::nullopt without rows: double for smallint, integer and bigint (the numeric
             *  of PostgreSQL is cast to double precision) and for real and double precision, numeric for numeric.
             */
            template<class M, class ...Args>
            auto avg(M member, const Args &...args) {
                static_assert(std::is_member_object_pointer<M>::value,
                              "avg(...) takes a member pointer: avg(&User::visits)");
                using value_type = typename nullable_traits<member_field_type_t<M>>::value_type;
                if constexpr (std::is_integral<value_type>::value) {
                    return aggregate_value(this->select(cast<std::optional<double>>(psql_orm::avg(member)), args...));
                } else {
                    return aggregate_value(this->select(psql_orm::avg(member), args...));
                }
            }
            
            /**
             *  The smallest value of a column, std::nullopt without rows.
             */
            template<class M, class ...Args>
            auto min(M member, const Args &...args) {
                static_assert(std::is_member_object_pointer<M>::value,
                              "min(...) takes a member pointer: min(&User::visits)");
                return aggregate_value(this->select(psql_orm::min(member), args...));
            }
            
            /**
             *  The largest value of a column, std::nullopt without rows.
             */
            template<class M, class ...Args>
            auto max(M member, const Args &...args) {
                static_assert(std::is_member_object_pointer<M>::value,
                              "max(...) takes a member pointer: max(&User::visits)");
                return aggregate_value(this->select(psql_orm::max(member), args...));
            }
            
            /**
             *  Sets the columns of `set(...)` in the rows that match `where(...)`, in every row without it:
             *  `update_all(set(c(&User::visits) = c(&User::visits) + 1), where(c(&User::id) == id))`. The table is
             *  the one of the assigned columns. With `returning(...)` last, returns those columns of each updated
             *  row, as they are after the update.
             */
            template<class ...As, class ...Args>
            auto update_all(const set_t<As...> &assigns, const Args &...args) {
                using First = std::tuple_element_t<0, std::tuple<As...>>;
                using O = member_object_type_t<typename First::left_type::member_pointer_t>;
                auto &table = find_table_by_object<O>(this->tables);
                constexpr bool withReturning = last_is_returning<Args...>::value;
                const auto arguments = std::forward_as_tuple(args...);
                const auto conditions =
                    first_arguments(arguments, std::make_index_sequence<sizeof...(Args) - (withReturning ? 1 : 0)>{});
                static_assert(tuple_conditions_check<std::decay_t<decltype(conditions)>>::where_only,
                              "update_all takes set(...), where(...), then returning(...): UPDATE of PostgreSQL has no "
                              "ORDER BY, LIMIT or OFFSET");
                
                parameters values;
                std::string sql = this->update_all_sql(table, assigns, conditions, values);
                if constexpr (withReturning) {
                    return this->execute_returning_all(table, std::move(sql), values,
                                                       std::get<sizeof...(Args) - 1>(arguments));
                } else {
                    this->get_executor().execute(sql, values, PGRES_COMMAND_OK);
                }
            }
            
            /**
             *  Deletes the object with the given primary key: one id per key column, in the order of declaration.
             *  Each id is converted to the C++ type of its key column; an id that type cannot hold exactly throws
             *  std::system_error with orm_error_code::primary_key_out_of_range before the query is sent.
             *
             *  With `returning(...)` after the ids, `remove<User>(id, returning(&User::email))`, returns those
             *  columns of the deleted row, or std::nullopt if there was no row with this key.
             */
            template<class O, class ...Args>
            auto remove(const Args &...args) {
                auto &table = find_table_by_object<O>(this->tables);
                using Table = std::decay_t<decltype(table)>;
                static_assert(Table::primary_key_columns_count > 0, "can't DELETE object with no primary key");
                constexpr bool withReturning = last_is_returning<Args...>::value;
                static_assert(int(sizeof...(Args)) - (withReturning ? 1 : 0) == Table::primary_key_columns_count,
                              "one id for every primary key column is expected");
                
                //  the ids are the first elements of the tuple; returning(...), if any, is the last one
                const auto arguments = std::forward_as_tuple(args...);
                parameters values;
                std::string sql = remove_sql(table, arguments, values);
                if constexpr (withReturning) {
                    return this->execute_returning_one<O>(table,
                                                          std::move(sql),
                                                          values,
                                                          std::get<sizeof...(Args) - 1>(arguments));
                } else {
                    this->get_executor().execute(sql, values, PGRES_COMMAND_OK);
                }
            }
            
            /**
             *  The object with the given primary key: one id per key column, in the order of declaration. Throws
             *  std::system_error with orm_error_code::not_found if there is none. The ids are converted as in remove.
             */
            template<class O, class ...Ids>
            O get(const Ids &...ids) {
                auto &table = find_table_by_object<O>(this->tables);
                using Table = std::decay_t<decltype(table)>;
                static_assert(Table::primary_key_columns_count > 0, "can't get object with no primary key");
                static_assert(int(sizeof...(Ids)) == Table::primary_key_columns_count,
                              "one id for every primary key column is expected");
                
                parameters values;
                const std::string sql = get_sql(table, std::forward_as_tuple(ids...), values);
                auto queryResult = this->get_executor().execute(sql, values, PGRES_TUPLES_OK);
                return read_found_object<O>(table, queryResult);
            }
            
            /**
             *  Sets every column that is not in the primary key, for the row with the object's primary key. Generated
             *  columns and `identity().always()` ones are not set: the server computes them. With nothing else to
             *  set there is nothing to do and no query is sent.
             */
            template<class O>
            void update(const O &object) {
                auto &table = find_table_by_object<O>(this->tables);
                
                parameters values;
                const std::string sql = update_sql(table, object, values);
                if (sql.empty()) {
                    return;
                }
                this->get_executor().execute(sql, values, PGRES_COMMAND_OK);
            }
            
            /**
             *  update with `UPDATE ... RETURNING`: the columns of `returned` of the updated row, as the server has
             *  them after the update, or std::nullopt if there is no row with the object's primary key. With nothing
             *  to set, the columns are read with `SELECT` instead.
             */
            template<class O, class ...Ms>
            std::optional<row_type_t<std::tuple<member_field_type_t<Ms>...>>>
            update(const O &object, const returning_t<Ms...> &returned) {
                auto &table = find_table_by_object<O>(this->tables);
                
                parameters values;
                std::string sql = update_sql(table, object, values);
                if (sql.empty()) {
                    std::vector<std::string> names;
                    sql = "SELECT " + returning_columns(table, returned, names) + " FROM " + quote_table_name(table) +
                          " WHERE " + primary_key_condition(table, 1);
                    table.for_each_primary_key_column([&values, &object](auto &column) {
                        values.add(object.*column.member_pointer);
                    });
                    auto queryResult = this->get_executor().execute(sql, values, PGRES_TUPLES_OK);
                    return first_row(read_rows<typename returning_t<Ms...>::fields_type>(queryResult, names));
                }
                return this->execute_returning_one<O>(table, std::move(sql), values, returned);
            }
            
            /**
             *  Inserts every column except identity and generated ones, which the server fills; with no other
             *  column, `INSERT ... DEFAULT VALUES`. Returns the primary key of the inserted row as the server has it,
             *  read with `INSERT ... RETURNING` its columns: the value of a one-column key, a std::tuple in the
             *  order of the key for a composite one; nothing for a table without a primary key. If the server
             *  inserted no row (a `BEFORE INSERT` trigger skipped it), throws std::system_error with
             *  orm_error_code::not_found.
             */
            template<class O>
            auto insert(const O &object) {
                auto &table = find_table_by_object<O>(this->tables);
                using Table = std::decay_t<decltype(table)>;
                
                parameters values;
                std::vector<std::string> names;
                const std::string sql = insert_returning_key_sql(table, object, values, names);
                if constexpr (Table::primary_key_columns_count == 0) {
                    this->get_executor().execute(sql, values, PGRES_COMMAND_OK);
                } else {
                    auto queryResult = this->get_executor().execute(sql, values, PGRES_TUPLES_OK);
                    return read_inserted_key<Table>(queryResult, names);
                }
            }
            
            /**
             *  insert with `INSERT ... RETURNING` the columns of `returned` instead of the primary key:
             *  `storage.insert(user, returning(&User::id, &User::createdAt))`. Defaults and identity values are
             *  returned as the server filled them.
             */
            template<class O, class ...Ms>
            row_type_t<std::tuple<member_field_type_t<Ms>...>> insert(const O &object,
                                                                    const returning_t<Ms...> &returned) {
                auto &table = find_table_by_object<O>(this->tables);
                check_returning<O, Ms...>();
                
                parameters values;
                std::vector<std::string> names;
                const std::string sql = insert_sql(table, object, values) + returning_sql(table, returned, names);
                auto queryResult = this->get_executor().execute(sql, values, PGRES_TUPLES_OK);
                return only_row(read_rows<typename returning_t<Ms...>::fields_type>(queryResult, names));
            }
            
            /**
             *  Inserts the objects of [first, last) with one multi-row `INSERT ... VALUES (...), (...)`, the columns
             *  as insert sends them; an empty range sends nothing. `projection` turns an element into the object,
             *  `[](const User *user) -> const User & { return *user; }` for a range of pointers.
             *
             *  PostgreSQL takes at most 65535 parameters in one statement. A range with more values is inserted with
             *  as many statements as needed, all in one transaction (in a savepoint of a transaction already open),
             *  so the range is still inserted whole or not at all.
             */
            template<class It, class P = identity_projection, std::enable_if_t<!is_returning<P>::value, bool> = true>
            void insert_range(It first, It last, P projection = {}) {
                this->insert_rows(first, last, projection, no_returning_t{});
            }
            
            /**
             *  insert_range with `RETURNING` the columns of `returned`: one row for each inserted object, in the order
             *  the server returns them. For `VALUES` PostgreSQL returns them in the order of the rows, but does not
             *  document it as a guarantee: where it matters, return a key and match the rows by it.
             */
            template<class It, class ...Ms>
            auto insert_range(It first, It last, const returning_t<Ms...> &returned) {
                return this->insert_rows(first, last, identity_projection{}, returned);
            }
            
            template<class It, class P, class ...Ms>
            auto insert_range(It first, It last, P projection, const returning_t<Ms...> &returned) {
                return this->insert_rows(first, last, projection, returned);
            }
            
            /**
             *  `INSERT ... ON CONFLICT ...`: inserts the object as insert does, and when that conflicts with a
             *  unique index or constraint, does what `conflict` says instead:
             *  `upsert(user, on_conflict(&User::email).do_update(set(c(&User::name) = excluded(&User::name))))`.
             *  Identity and generated columns are left to the server as in insert, so a conflict on an identity
             *  key cannot happen; upsert by such a key needs the key declared without identity().
             */
            template<class O, class T, class A>
            void upsert(const O &object, const on_conflict_t<T, A> &conflict) {
                auto &table = find_table_by_object<O>(this->tables);
                
                parameters values;
                const std::string sql = upsert_sql(table, object, conflict, values);
                this->get_executor().execute(sql, values, PGRES_COMMAND_OK);
            }
            
            /**
             *  upsert with `RETURNING` the columns of `returned` of the inserted or updated row; std::nullopt when
             *  nothing was written: `do_nothing()`, or a `where(...)` of `do_update` that the row does not satisfy.
             */
            template<class O, class T, class A, class ...Ms>
            std::optional<row_type_t<std::tuple<member_field_type_t<Ms>...>>>
            upsert(const O &object, const on_conflict_t<T, A> &conflict, const returning_t<Ms...> &returned) {
                auto &table = find_table_by_object<O>(this->tables);
                
                parameters values;
                std::string sql = upsert_sql(table, object, conflict, values);
                return this->execute_returning_one<O>(table, std::move(sql), values, returned);
            }
            
            /**
             *  `DROP TABLE` for the table of `O`; fails if there is none or another table references it.
             */
            template<class O>
            void drop_table() {
                auto &table = find_table_by_object<O>(this->tables);
                this->get_executor().execute("DROP TABLE " + quote_table_name(table),
                                             parameters(),
                                             PGRES_COMMAND_OK);
            }
            
            /**
             *  Whether the table of `O` exists, found by the search_path of the session.
             */
            template<class O>
            bool table_exists() {
                auto &table = find_table_by_object<O>(this->tables);
                return internal::table_exists(this->get_executor(), quote_table_name(table));
            }
            
            /**
             *  Brings every table of the storage to its declaration, in one transaction: everything is applied or,
             *  if a statement fails, nothing (D6). A missing table is created; an existing one is altered in place,
             *  never dropped: columns are added and dropped, types, collations, NOT NULL, defaults and identity are
             *  changed, a generated column whose expression changed is dropped and added again, constraints that
             *  differ are dropped and the declared ones added. The current schema is read from pg_catalog and the
             *  declaration is read back from a temporary table, so expressions are compared as the server normalizes
             *  them. Tables of the database that the storage does not declare are left alone.
             *
             *  The schemas of `.schema(...)` that the database does not have are created first. An index of
             *  make_index is created if the database has none of its name; one that differs from its declaration
             *  (columns, expressions, INCLUDE, predicate, method, uniqueness, table) is dropped and created again,
             *  compared as the server describes the same index on the temporary table. Indexes the storage does not
             *  declare are left alone.
             *
             *  A change the data does not allow (a NOT NULL column without a default added to a table with rows, a
             *  type the values cannot be cast to) fails on the server: the transaction is rolled back and pg_error is
             *  thrown. In a transaction already open, sync_schema runs in a savepoint of it.
             *
             *  `preserve` is accepted for code moved from sqlite_orm and changes nothing: PostgreSQL drops a column
             *  in place, so the rows and their other columns are always kept.
             *
             *  Returns what was done, by the name of the table or the index, `app.users` for one in a schema.
             */
            std::map<std::string, sync_schema_result> sync_schema(bool preserve = false) {
                (void)preserve;
                return this->sync_tables(true);
            }
            
            /**
             *  What sync_schema would do, by the name of the table or the index, without changing anything: the same
             *  reading of the schema in a transaction that is rolled back.
             */
            std::map<std::string, sync_schema_result> sync_schema_simulate(bool preserve = false) {
                (void)preserve;
                return this->sync_tables(false);
            }
            
            /**
             *  Prepares a statement on the connection of the storage (D13), connecting first if needed: `PQprepare`
             *  under the name `psql_orm_<n>`, n counted by the storage, of the SQL the call of the same name sends.
             *
             *      auto statement = storage.prepare(get_all<User>(where(c(&User::id) > 10)));
             *      auto users = storage.execute(statement);
             *      get<0>(statement) = 20;
             *      users = storage.execute(statement);
             *
             *  get_all, get, insert, update, remove, remove_all, update_all and select are prepared; execute returns
             *  what the call of the storage returns. The parameter types are fixed by the C++ types of the values.
             */
            template<class S>
            prepared_statement_t<S> prepare(S statement) {
                const executor queries = this->get_executor();
                const std::shared_ptr<connection_link> &link = this->connection.link();
                parameters values;
                std::vector<std::string> names;
                std::string sql = this->serialize_statement(statement, values, names);
                std::string name = "psql_orm_" + std::to_string(++link->statements_count);
                if (!sql.empty()) {
                    queries.prepare(name, sql, values);
                }
                return {std::move(statement), std::move(name), std::move(sql), link, link->session};
            }
            
            /**
             *  `PQexecPrepared` of a statement of prepare(...) with its values as they are now. A statement prepared
             *  in an earlier session (before reset(), or before the connection was closed and opened again) is
             *  prepared again first; so is one whose SQL changed with its values, a list of `in(std::vector)` of
             *  another length: closed (PQclosePrepared or `DEALLOCATE`) and prepared under the same name. A statement
             *  of another storage throws std::system_error(orm_error_code::statement_of_another_storage).
             */
            template<class S>
            auto execute(prepared_statement_t<S> &statement) {
                const executor queries = this->get_executor();
                const std::shared_ptr<connection_link> &link = this->connection.link();
                if (statement.connectionLink != link) {
                    throw std::system_error(make_error_code(orm_error_code::statement_of_another_storage));
                }
                parameters values;
                std::vector<std::string> names;
                std::string sql = this->serialize_statement(statement.expression, values, names);
                if constexpr (is_update_statement<S>::value) {
                    if (sql.empty()) {
                        return;
                    }
                }
                if (statement.preparedSession != link->session || sql != statement.statementSql) {
                    if (statement.is_prepared_in_session()) {
                        queries.close_prepared(statement.statementName);
                    }
                    //  not prepared until PQprepare succeeds: the destructor does not close a missing statement
                    statement.preparedSession = 0;
                    queries.prepare(statement.statementName, sql, values);
                    statement.statementSql = std::move(sql);
                    statement.preparedSession = link->session;
                }
                auto queryResult =
                    queries.execute_prepared(statement.statementName, values, expected_status(statement.expression));
                return this->read_statement(statement.expression, queryResult, names);
            }
            
        private:
            /**
             *  PostgreSQL takes at most this many parameters in one statement (the protocol counts them in 16 bits).
             */
            static constexpr int max_parameters = 65535;
            
            template<class O, class ...Ms>
            static void check_returning() {
                static_assert(are_members_of<O, Ms...>::value, "returning(...) names columns of the written table");
            }
            
            /**
             *  `INSERT INTO "t" ("a", "b") VALUES ($1, $2)` for the object, its values added to `values`; with no
             *  insertable column, `INSERT INTO "t" DEFAULT VALUES`.
             */
            template<class Table, class O>
            static std::string insert_sql(const Table &table, const O &object, parameters &values) {
                std::string columns;
                std::string placeholders;
                table.for_each_column([&columns, &placeholders, &values, &object](auto &column) {
                    using Column = std::decay_t<decltype(column)>;
                    if (Column::is_insertable) {
                        if (!columns.empty()) {
                            columns += ", ";
                            placeholders += ", ";
                        }
                        values.add(object.*column.member_pointer);
                        columns += quote_identifier(column.name);
                        placeholders += parameter_placeholder(values.size());
                    }
                });
                return "INSERT INTO " + quote_table_name(table) +
                       (columns.empty() ? std::string(" DEFAULT VALUES")
                                        : " (" + columns + ") VALUES (" + placeholders + ")");
            }
            
            /**
             *  `UPDATE "t" SET ... WHERE <key>` for the object, its values added to `values`; empty when there is no
             *  column to set.
             */
            template<class Table, class O>
            static std::string update_sql(const Table &table, const O &object, parameters &values) {
                static_assert(Table::primary_key_columns_count > 0, "can't UPDATE object with no primary key");
                static_assert(Table::columns_count > Table::primary_key_columns_count, "too few columns for UPDATE");
                
                std::string sql = "UPDATE " + quote_table_name(table) + " SET ";
                bool anySet = false;
                table.for_each_column([&sql, &values, &object, &table, &anySet](auto &column) {
                    using Column = std::decay_t<decltype(column)>;
                    if (Column::is_updatable && !table.is_primary_key_column(column)) {
                        if (anySet) {
                            sql += ", ";
                        }
                        anySet = true;
                        values.add(object.*column.member_pointer);
                        sql += quote_identifier(column.name) + " = " + parameter_placeholder(values.size());
                    }
                });
                if (!anySet) {
                    return {};
                }
                sql += " WHERE " + primary_key_condition(table, values.size() + 1);
                table.for_each_primary_key_column([&values, &object](auto &column) {
                    values.add(object.*column.member_pointer);
                });
                return sql;
            }
            
            /**
             *  insert_sql followed by `ON CONFLICT target action`; the values of `SET` and `WHERE` of the action are
             *  added to `values` after those of the object.
             */
            template<class Table, class O, class T, class A>
            std::string upsert_sql(const Table &table,
                                   const O &object,
                                   const on_conflict_t<T, A> &conflict,
                                   parameters &values) const {
                static_assert(!std::is_same<A, no_conflict_action_t>::value,
                              "upsert needs on_conflict(...).do_nothing() or on_conflict(...).do_update(set(...))");
                std::string sql = insert_sql(table, object, values) + " ON CONFLICT";
                if constexpr (std::is_same<T, conflict_constraint_t>::value) {
                    sql += " ON CONSTRAINT " + quote_identifier(conflict.target.name);
                } else if constexpr (!std::is_same<T, no_conflict_target_t>::value) {
                    std::vector<std::string> names;
                    iterate_tuple(conflict.target.members, [&table, &names](auto member) {
                        static_assert(std::is_same<member_object_type_t<decltype(member)>, O>::value,
                                      "on_conflict(...) names columns of the table that is written");
                        table.with_column(member, [&names](auto &column) {
                            names.push_back(column.name);
                        });
                    });
                    sql += " (" + quoted_list(names) + ")";
                }
                if constexpr (std::is_same<A, do_nothing_t>::value) {
                    sql += " DO NOTHING";
                } else {
                    sql += " DO UPDATE SET " + serialize_set(this->tables, table, conflict.action.assigns, values);
                    if constexpr (!is_do_update_without_condition<A>::value) {
                        sql += " WHERE " +
                               serialize_query_expression(this->tables, conflict.action.condition, values, false);
                    }
                }
                return sql;
            }
            
            /**
             *  `"a", "b"` for the columns of `returned`; their names, unquoted, are put into `names`.
             */
            template<class Table, class ...Ms>
            static std::string returning_columns(const Table &table,
                                                 const returning_t<Ms...> &returned,
                                                 std::vector<std::string> &names) {
                check_returning<typename Table::object_type, Ms...>();
                iterate_tuple(returned.members, [&table, &names](auto member) {
                    table.with_column(member, [&names](auto &column) {
                        names.push_back(column.name);
                    });
                });
                return quoted_list(names);
            }
            
            template<class Table, class ...Ms>
            static std::string returning_sql(const Table &table,
                                             const returning_t<Ms...> &returned,
                                             std::vector<std::string> &names) {
                return " RETURNING " + returning_columns(table, returned, names);
            }
            
            /**
             *  `sql` with ` RETURNING ...` of `returned`, for a statement that writes one row or none.
             */
            template<class O, class Table, class ...Ms>
            std::optional<row_type_t<std::tuple<member_field_type_t<Ms>...>>>
            execute_returning_one(const Table &table,
                                  std::string sql,
                                  const parameters &values,
                                  const returning_t<Ms...> &returned) {
                check_returning<O, Ms...>();
                std::vector<std::string> names;
                sql += returning_sql(table, returned, names);
                auto queryResult = this->get_executor().execute(sql, values, PGRES_TUPLES_OK);
                return first_row(read_rows<typename returning_t<Ms...>::fields_type>(queryResult, names));
            }
            
            template<class It, class P, class R>
            auto insert_rows(It first, It last, const P &projection, const R &returned) {
                using O = std::decay_t<decltype(std::invoke(projection, *first))>;
                auto &table = find_table_by_object<O>(this->tables);
                
                std::string columns;
                int columnsCount = 0;
                table.for_each_column([&columns, &columnsCount](auto &column) {
                    using Column = std::decay_t<decltype(column)>;
                    if (Column::is_insertable) {
                        if (!columns.empty()) {
                            columns += ", ";
                        }
                        columns += quote_identifier(column.name);
                        ++columnsCount;
                    }
                });
                //  a row of nothing but defaults still names a column: VALUES (DEFAULT) has no empty form
                const bool onlyDefaults = columnsCount == 0;
                if (onlyDefaults) {
                    table.for_each_column([&columns](auto &column) {
                        if (columns.empty()) {
                            columns = quote_identifier(column.name);
                        }
                    });
                }
                const int rowsPerStatement = onlyDefaults ? max_parameters : max_parameters / columnsCount;
                std::vector<std::string> names;
                std::string returningClause;
                if constexpr (is_returning<R>::value) {
                    returningClause = returning_sql(table, returned, names);
                }

                auto returnedRows = this->make_returned_rows(returned);
                const executor queries = this->get_executor();
                bool inTransaction = false;
                bool wrapped = false;
                try {
                    while (first != last) {
                        parameters values;
                        std::string rows;
                        for (int row = 0; row < rowsPerStatement && first != last; ++row, ++first) {
                            const O &object = std::invoke(projection, *first);
                            if (!rows.empty()) {
                                rows += ", ";
                            }
                            if (onlyDefaults) {
                                rows += "(DEFAULT)";
                                continue;
                            }
                            rows += "(";
                            bool firstValue = true;
                            table.for_each_column([&rows, &values, &object, &firstValue](auto &column) {
                                using Column = std::decay_t<decltype(column)>;
                                if (Column::is_insertable) {
                                    if (!firstValue) {
                                        rows += ", ";
                                    }
                                    firstValue = false;
                                    values.add(object.*column.member_pointer);
                                    rows += parameter_placeholder(values.size());
                                }
                            });
                            rows += ")";
                        }
                        if (!wrapped && first != last) {
                            //  more than one statement: the range is inserted whole or not at all
                            inTransaction = this->transaction_status() != PQTRANS_IDLE;
                            queries.execute(inTransaction ? "SAVEPOINT psql_orm_insert_range" : "BEGIN",
                                            PGRES_COMMAND_OK);
                            wrapped = true;
                        }
                        const std::string sql = "INSERT INTO " + quote_table_name(table) + " (" + columns +
                                                ") VALUES " + rows + returningClause;
                        if constexpr (is_returning<R>::value) {
                            auto queryResult = queries.execute(sql, values, PGRES_TUPLES_OK);
                            auto statementRows = read_rows<typename R::fields_type>(queryResult, names);
                            returnedRows.insert(returnedRows.end(),
                                                std::make_move_iterator(statementRows.begin()),
                                                std::make_move_iterator(statementRows.end()));
                        } else {
                            queries.execute(sql, values, PGRES_COMMAND_OK);
                        }
                    }
                    if (wrapped) {
                        queries.execute(inTransaction ? "RELEASE SAVEPOINT psql_orm_insert_range" : "COMMIT",
                                        PGRES_COMMAND_OK);
                    }
                } catch (...) {
                    if (wrapped) {
                        try {
                            if (inTransaction) {
                                queries.execute("ROLLBACK TO SAVEPOINT psql_orm_insert_range", PGRES_COMMAND_OK);
                                queries.execute("RELEASE SAVEPOINT psql_orm_insert_range", PGRES_COMMAND_OK);
                            } else {
                                queries.execute("ROLLBACK", PGRES_COMMAND_OK);
                            }
                        } catch (...) {
                            //  the connection is lost: the server has rolled back already; the first error is
                            //  reported
                        }
                    }
                    throw;
                }
                if constexpr (is_returning<R>::value) {
                    return returnedRows;
                }
            }
            
            static no_returning_t make_returned_rows(no_returning_t) {
                return {};
            }
            
            template<class ...Ms>
            static std::vector<row_type_t<std::tuple<member_field_type_t<Ms>...>>>
            make_returned_rows(const returning_t<Ms...> &) {
                return {};
            }
            
            /**
             *  `sql` with ` RETURNING ...` of `returned`, for a statement that writes any number of rows.
             */
            template<class Table, class ...Ms>
            std::vector<row_type_t<std::tuple<member_field_type_t<Ms>...>>>
            execute_returning_all(const Table &table,
                                  std::string sql,
                                  const parameters &values,
                                  const returning_t<Ms...> &returned) {
                std::vector<std::string> names;
                sql += returning_sql(table, returned, names);
                auto queryResult = this->get_executor().execute(sql, values, PGRES_TUPLES_OK);
                return read_rows<typename returning_t<Ms...>::fields_type>(queryResult, names);
            }
            
            /**
             *  References to the first elements of `arguments`, those before returning(...).
             */
            template<class Tuple, std::size_t ...Is>
            static auto first_arguments(const Tuple &arguments, std::index_sequence<Is...>) {
                return std::forward_as_tuple(std::get<Is>(arguments)...);
            }
            
            template<class Row>
            static std::optional<Row> first_row(std::vector<Row> rows) {
                if (rows.empty()) {
                    return std::nullopt;
                }
                return std::move(rows.front());
            }
            
            /**
             *  The value of an aggregate selected by count, sum, avg, min or max; group_by, limit or offset among
             *  the clauses may leave no row, then 0 for count and std::nullopt for the others.
             */
            template<class Value>
            static Value aggregate_value(std::vector<Value> rows) {
                if (rows.empty()) {
                    return Value{};
                }
                return std::move(rows.front());
            }
            
            template<class Row>
            static Row only_row(std::vector<Row> rows) {
                if (rows.empty()) {
                    throw std::system_error(make_error_code(orm_error_code::not_found), "the server inserted no row");
                }
                return std::move(rows.front());
            }
            
            /**
             *  `"a", "b"`: the names quoted, in order.
             */
            static std::string quoted_list(const std::vector<std::string> &names) {
                std::string result;
                for (const std::string &name : names) {
                    if (!result.empty()) {
                        result += ", ";
                    }
                    result += quote_identifier(name);
                }
                return result;
            }
            
            /**
             *  The key of a table or an index in what sync_schema returns: its name, `app.users` in a schema.
             */
            static std::string sync_schema_key(const std::string &schemaName, const std::string &name) {
                return schemaName.empty() ? name : schemaName + "." + name;
            }
            
            /**
             *  `CREATE SCHEMA` of every schema of the tables that the database does not have. Not
             *  `CREATE SCHEMA IF NOT EXISTS`, which needs the right to create schemas even when there is one.
             */
            std::vector<std::string> plan_schemas(const executor &queries) const {
                std::vector<std::string> names;
                iterate_tuple(this->tables, [&names](auto &table) {
                    if (!table.schema_name.empty() && !contains(names, table.schema_name)) {
                        names.push_back(table.schema_name);
                    }
                });
                std::vector<std::string> statements;
                for (const std::string &name : names) {
                    if (!schema_exists(queries, name)) {
                        statements.push_back("CREATE SCHEMA " + quote_identifier(name));
                    }
                }
                return statements;
            }
            
            /**
             *  The plans of the indexes of `table`. `temporaryName` is the temporary table of its declaration
             *  (D6), on which the declared index is created to be read back as the server normalizes it; empty for a
             *  table that does not exist yet, whose indexes are all created. `recreatedColumns`: the columns of the
             *  table that its plan drops and adds again; an index that reads one of them is created again.
             */
            template<class Table>
            void plan_indexes(const executor &queries,
                              const Table &table,
                              const std::string &temporaryName,
                              const std::vector<std::string> &recreatedColumns,
                              std::vector<index_plan> &plans,
                              std::map<std::string, sync_schema_result> &results) const {
                iterate_tuple(this->indexes, [&](auto &index) {
                    using Index = std::decay_t<decltype(index)>;
                    if constexpr (std::is_same<typename Index::object_type, typename Table::object_type>::value) {
                        const std::string quotedTable = quote_table_name(table);
                        const std::string quotedName = quote_table_name(table.schema_name, index.name);
                        const std::string createSql = create_index_sql(table, index, quote_identifier(index.name),
                                                                       quotedTable);
                        //  an index of this name on another table is dropped and created on this one
                        const std::optional<index_description> existing =
                            describe_index(queries, quotedName, quotedTable);
                        bool readsRecreated = false;
                        if (existing && existing->on_table && !recreatedColumns.empty()) {
                            for (const std::string &column : index_columns(queries, quotedName)) {
                                readsRecreated = readsRecreated || contains(recreatedColumns, column);
                            }
                        }
                        index_description declared;
                        if (existing && !temporaryName.empty()) {
                            const std::string temporaryIndex = quote_identifier(sync_schema_temporary_index);
                            queries.execute(create_index_sql(table, index, temporaryIndex, temporaryName),
                                            parameters(),
                                            PGRES_COMMAND_OK);
                            declared = *describe_index(queries, temporaryIndex, temporaryName);
                            queries.execute("DROP INDEX " + temporaryIndex, parameters(), PGRES_COMMAND_OK);
                        }
                        plans.push_back(plan_index(quotedName, createSql, existing, declared, readsRecreated));
                        results.emplace(sync_schema_key(table.schema_name, index.name), plans.back().result);
                    }
                });
            }
            
            std::map<std::string, sync_schema_result> sync_tables(bool apply) {
                const executor queries = this->get_executor();
                const bool inTransaction = this->transaction_status() != PQTRANS_IDLE;
                queries.execute(inTransaction ? "SAVEPOINT psql_orm_sync_schema" : "BEGIN", PGRES_COMMAND_OK);
                try {
                    const std::vector<std::string> schemas = this->plan_schemas(queries);
                    std::vector<table_plan> plans;
                    std::vector<index_plan> indexPlans;
                    std::map<std::string, sync_schema_result> results;
                    iterate_tuple(this->tables, [this, &queries, &plans, &indexPlans, &results](auto &table) {
                        const declared_table declared = declare_table(this->tables, table);
                        const std::string quotedName = quote_table_name(table);
                        if (!internal::table_exists(queries, quotedName)) {
                            plans.push_back(plan_new_table(declared));
                            this->plan_indexes(queries, table, std::string(), {}, indexPlans, results);
                        } else {
                            const table_description existing = describe_table(queries, quotedName);
                            const std::string temporaryName = quote_identifier(sync_schema_temporary_table);
                            queries.execute(create_temporary_table_sql(this->tables, table),
                                            parameters(),
                                            PGRES_COMMAND_OK);
                            const table_description target = describe_table(queries, temporaryName);
                            plans.push_back(plan_table_changes(declared, existing, target));
                            this->plan_indexes(queries,
                                               table,
                                               temporaryName,
                                               plans.back().recreated_columns,
                                               indexPlans,
                                               results);
                            queries.execute("DROP TABLE " + temporaryName, parameters(), PGRES_COMMAND_OK);
                        }
                        results.emplace(sync_schema_key(table.schema_name, table.name), plans.back().result);
                    });
                    if (apply) {
                        execute_all(queries, schemas);
                        for (const table_plan &plan : plans) {
                            execute_all(queries, plan.drop_foreign_keys);
                        }
                        for (const index_plan &plan : indexPlans) {
                            execute_all(queries, plan.drop);
                        }
                        for (const table_plan &plan : plans) {
                            execute_all(queries, plan.statements);
                        }
                        for (const table_plan &plan : plans) {
                            execute_all(queries, plan.add_foreign_keys);
                        }
                        for (const index_plan &plan : indexPlans) {
                            execute_all(queries, plan.create);
                        }
                        queries.execute(inTransaction ? "RELEASE SAVEPOINT psql_orm_sync_schema" : "COMMIT",
                                        PGRES_COMMAND_OK);
                    } else {
                        rollback_sync(queries, inTransaction);
                    }
                    return results;
                } catch (...) {
                    try {
                        rollback_sync(queries, inTransaction);
                    } catch (...) {
                        //  the connection is lost: the server has rolled back already; the first error is reported
                    }
                    throw;
                }
            }
            
            static void rollback_sync(const executor &queries, bool inTransaction) {
                if (inTransaction) {
                    queries.execute("ROLLBACK TO SAVEPOINT psql_orm_sync_schema", PGRES_COMMAND_OK);
                    queries.execute("RELEASE SAVEPOINT psql_orm_sync_schema", PGRES_COMMAND_OK);
                } else {
                    queries.execute("ROLLBACK", PGRES_COMMAND_OK);
                }
            }
            
            static void execute_all(const executor &queries, const std::vector<std::string> &statements) {
                for (const std::string &statement : statements) {
                    queries.execute(statement, parameters(), PGRES_COMMAND_OK);
                }
            }
            
            /**
             *  `"a", "b", "c"`: every column of the table, in the order of declaration.
             */
            template<class Table>
            static std::string column_names(const Table &table) {
                std::string result;
                table.for_each_column([&result](auto &column) {
                    if (!result.empty()) {
                        result += ", ";
                    }
                    result += quote_identifier(column.name);
                });
                return result;
            }
            
            /**
             *  `"a" = $n AND "b" = $n+1`: the primary key columns compared with parameters from `firstNumber` on.
             */
            template<class Table>
            static std::string primary_key_condition(const Table &table, int firstNumber) {
                std::string result;
                int number = firstNumber;
                table.for_each_primary_key_column([&result, &number](auto &column) {
                    if (!result.empty()) {
                        result += " AND ";
                    }
                    result += quote_identifier(column.name) + " = " + parameter_placeholder(number++);
                });
                return result;
            }
            
            template<class Table, class Ids>
            static void bind_primary_key(const Table &table, const Ids &ids, parameters &values) {
                table.for_each_primary_key_value(ids, [&values](auto &column, auto &id) {
                    using field_type = typename std::decay_t<decltype(column)>::field_type;
                    values.add(primary_key_value<field_type>(id, column.name));
                });
            }
            
            template<class O, class Table>
            static std::vector<O> read_objects(const Table &table, const result &queryResult) {
                check_columns(table, queryResult);
                const int rowsCount = queryResult.rows_count();
                std::vector<O> objects;
                objects.reserve(std::size_t(rowsCount));
                for (int row = 0; row < rowsCount; ++row) {
                    objects.push_back(read_object<O>(table, queryResult, row));
                }
                return objects;
            }
            
            /**
             *  The object of get: the only row, std::system_error(orm_error_code::not_found) without one.
             */
            template<class O, class Table>
            static O read_found_object(const Table &table, const result &queryResult) {
                if (0 == queryResult.rows_count()) {
                    throw std::system_error(make_error_code(orm_error_code::not_found));
                }
                check_columns(table, queryResult);
                return read_object<O>(table, queryResult, 0);
            }
            
            template<class Table>
            static auto read_inserted_key(const result &queryResult, const std::vector<std::string> &names) {
                return only_row(read_rows<typename Table::primary_key_fields_type>(queryResult, names));
            }
            
            template<class Selected, class ...Args>
            static auto read_selected(const result &queryResult, const std::vector<std::string> &names) {
                using Fields = typename select_fields<Selected, joins_of_t<Args...>>::type;
                if constexpr (is_columns<Selected>::value) {
                    return row_reader<Fields>::read_all_tuples(queryResult, names);
                } else {
                    return read_rows<Fields>(queryResult, names);
                }
            }
            
            template<class Table, class Conditions>
            std::string get_all_sql(const Table &table, const Conditions &conditions, parameters &values) const {
                return "SELECT " + column_names(table) + " FROM " + quote_table_name(table) +
                       serialize_conditions(this->tables, conditions, values);
            }
            
            /**
             *  `SELECT ... WHERE <key>` with the first elements of `ids` bound as the key.
             */
            template<class Table, class Ids>
            static std::string get_sql(const Table &table, const Ids &ids, parameters &values) {
                bind_primary_key(table, ids, values);
                return "SELECT " + column_names(table) + " FROM " + quote_table_name(table) + " WHERE " +
                       primary_key_condition(table, 1);
            }
            
            template<class Table, class Ids>
            static std::string remove_sql(const Table &table, const Ids &ids, parameters &values) {
                bind_primary_key(table, ids, values);
                return "DELETE FROM " + quote_table_name(table) + " WHERE " + primary_key_condition(table, 1);
            }
            
            template<class Table, class Conditions>
            std::string remove_all_sql(const Table &table, const Conditions &conditions, parameters &values) const {
                return "DELETE FROM " + quote_table_name(table) +
                       serialize_conditions(this->tables, conditions, values);
            }
            
            template<class Table, class ...As, class Conditions>
            std::string update_all_sql(const Table &table, const set_t<As...> &assigns, const Conditions &conditions,
                                       parameters &values) const {
                std::string sql = "UPDATE " + quote_table_name(table) + " SET " +
                                  serialize_set(this->tables, table, assigns, values);
                sql += serialize_conditions(this->tables, conditions, values);
                return sql;
            }
            
            /**
             *  insert_sql with ` RETURNING` the key columns, their names put into `names`; without a key, insert_sql.
             */
            template<class Table, class O>
            static std::string insert_returning_key_sql(const Table &table, const O &object, parameters &values,
                                                        std::vector<std::string> &names) {
                std::string sql = insert_sql(table, object, values);
                if constexpr (Table::primary_key_columns_count > 0) {
                    table.for_each_primary_key_column([&names](auto &column) {
                        names.push_back(column.name);
                    });
                    sql += " RETURNING " + quoted_list(names);
                }
                return sql;
            }
            
            /**
             *  The SQL of a statement to prepare and execute, its values added to `values` and the names of the
             *  columns it reads, where it needs them, to `names`: the SQL of the call of the storage of the same name.
             */
            template<class O, class ...Cs>
            std::string serialize_statement(const get_all_t<O, Cs...> &statement, parameters &values,
                                            std::vector<std::string> &) const {
                return this->get_all_sql(find_table_by_object<O>(this->tables), statement.conditions, values);
            }
            
            template<class O, class ...Ids>
            std::string serialize_statement(const get_t<O, Ids...> &statement, parameters &values,
                                            std::vector<std::string> &) const {
                auto &table = find_table_by_object<O>(this->tables);
                using Table = std::decay_t<decltype(table)>;
                static_assert(Table::primary_key_columns_count > 0, "can't get object with no primary key");
                static_assert(int(sizeof...(Ids)) == Table::primary_key_columns_count,
                              "one id for every primary key column is expected");
                return get_sql(table, statement.ids, values);
            }
            
            template<class O>
            std::string serialize_statement(const insert_t<O> &statement, parameters &values,
                                            std::vector<std::string> &names) const {
                return insert_returning_key_sql(find_table_by_object<O>(this->tables), statement.object, values, names);
            }
            
            template<class O>
            std::string serialize_statement(const update_t<O> &statement, parameters &values,
                                            std::vector<std::string> &) const {
                return update_sql(find_table_by_object<O>(this->tables), statement.object, values);
            }
            
            template<class O, class ...Ids>
            std::string serialize_statement(const remove_t<O, Ids...> &statement, parameters &values,
                                            std::vector<std::string> &) const {
                auto &table = find_table_by_object<O>(this->tables);
                using Table = std::decay_t<decltype(table)>;
                static_assert(Table::primary_key_columns_count > 0, "can't DELETE object with no primary key");
                static_assert(int(sizeof...(Ids)) == Table::primary_key_columns_count,
                              "one id for every primary key column is expected");
                return remove_sql(table, statement.ids, values);
            }
            
            template<class O, class ...Cs>
            std::string serialize_statement(const remove_all_t<O, Cs...> &statement, parameters &values,
                                            std::vector<std::string> &) const {
                static_assert(conditions_check<Cs...>::where_only,
                              "remove_all takes where(...): DELETE of PostgreSQL has no ORDER BY, LIMIT or OFFSET");
                return this->remove_all_sql(find_table_by_object<O>(this->tables), statement.conditions, values);
            }
            
            template<class ...As, class ...Cs>
            std::string serialize_statement(const update_all_t<set_t<As...>, Cs...> &statement, parameters &values,
                                            std::vector<std::string> &) const {
                static_assert(conditions_check<Cs...>::where_only,
                              "update_all takes set(...), where(...): UPDATE of PostgreSQL has no ORDER BY, LIMIT or "
                              "OFFSET");
                using First = std::tuple_element_t<0, std::tuple<As...>>;
                using O = member_object_type_t<typename First::left_type::member_pointer_t>;
                return this->update_all_sql(find_table_by_object<O>(this->tables),
                                            statement.assigns,
                                            statement.conditions,
                                            values);
            }
            
            template<class S, class ...Args>
            std::string serialize_statement(const select_t<S, Args...> &statement, parameters &values,
                                            std::vector<std::string> &names) const {
                select_statement serialized =
                    serialize_select(this->tables, statement.selected, statement.clauses, values);
                names = std::move(serialized.names);
                return std::move(serialized.sql);
            }
            
            /**
             *  The status of a successful result of the statement: rows for what reads them, none otherwise.
             */
            template<class S>
            ExecStatusType expected_status(const S &) const {
                return PGRES_COMMAND_OK;
            }
            
            template<class O, class ...Cs>
            ExecStatusType expected_status(const get_all_t<O, Cs...> &) const {
                return PGRES_TUPLES_OK;
            }
            
            template<class O, class ...Ids>
            ExecStatusType expected_status(const get_t<O, Ids...> &) const {
                return PGRES_TUPLES_OK;
            }
            
            template<class O>
            ExecStatusType expected_status(const insert_t<O> &) const {
                using Table = std::decay_t<decltype(find_table_by_object<O>(this->tables))>;
                return Table::primary_key_columns_count > 0 ? PGRES_TUPLES_OK : PGRES_COMMAND_OK;
            }
            
            template<class S, class ...Args>
            ExecStatusType expected_status(const select_t<S, Args...> &) const {
                return PGRES_TUPLES_OK;
            }
            
            /**
             *  What execute returns for the statement: what the call of the storage of the same name returns.
             */
            template<class S>
            void read_statement(const S &, const result &, const std::vector<std::string> &) const {}
            
            template<class O, class ...Cs>
            std::vector<O> read_statement(const get_all_t<O, Cs...> &, const result &queryResult,
                                          const std::vector<std::string> &) const {
                return read_objects<O>(find_table_by_object<O>(this->tables), queryResult);
            }
            
            template<class O, class ...Ids>
            O read_statement(const get_t<O, Ids...> &, const result &queryResult,
                             const std::vector<std::string> &) const {
                return read_found_object<O>(find_table_by_object<O>(this->tables), queryResult);
            }
            
            template<class O>
            auto read_statement(const insert_t<O> &, const result &queryResult,
                                const std::vector<std::string> &names) const {
                using Table = std::decay_t<decltype(find_table_by_object<O>(this->tables))>;
                if constexpr (Table::primary_key_columns_count > 0) {
                    return read_inserted_key<Table>(queryResult, names);
                }
            }
            
            template<class S, class ...Args>
            auto read_statement(const select_t<S, Args...> &, const result &queryResult,
                                const std::vector<std::string> &names) const {
                return read_selected<S, Args...>(queryResult, names);
            }
        };
    }
    
    /**
     *  A storage over a libpq connection string or URI (`postgresql://user@host/db`). Nothing connects until the
     *  first operation or open().
     */
    template<class ...Ts>
    inline internal::storage_t<Ts...> make_storage(std::string_view connectionString, Ts ...tables) {
        return {std::string(connectionString), libpq_api(), std::make_tuple(std::forward<Ts>(tables)...)};
    }
    template<class ...Ts>
    inline internal::storage_t<Ts...> make_storage(std::string_view connectionString,
                                                   libpq_api libpqApi,
                                                   Ts ...tables) {
        return {std::string(connectionString), std::move(libpqApi), std::make_tuple(std::forward<Ts>(tables)...)};
    }
    
    /**
     *  A storage over keyword/value connection parameters, passed to PQconnectdbParams.
     */
    template<class ...Ts>
    inline internal::storage_t<Ts...> make_storage(connection_params connectionParams, Ts ...tables) {
        return {std::move(connectionParams), libpq_api(), std::make_tuple(std::forward<Ts>(tables)...)};
    }
    template<class ...Ts>
    inline internal::storage_t<Ts...> make_storage(connection_params connectionParams,
                                                   libpq_api libpqApi,
                                                   Ts ...tables) {
        return {std::move(connectionParams), std::move(libpqApi), std::make_tuple(std::forward<Ts>(tables)...)};
    }
}
