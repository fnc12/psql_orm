#pragma once

#include <map>  //  std::map
#include <tuple>    //  std::tuple, std::make_tuple, std::forward_as_tuple
#include <type_traits>  //  std::decay_t
#include <vector>   //  std::vector
#include <string>   //  std::string, std::to_string
#include <string_view>  //  std::string_view
#include <system_error>  //  std::system_error

#include "storage_base.hpp"
#include "errors/orm_error_code.hpp"
#include "executor/parameters.hpp"
#include "executor/result.hpp"
#include "table_traits.hpp"
#include "tuple_helper.hpp"
#include "statement_serializer/create_table.hpp"
#include "statement_serializer/quote_identifier.hpp"
#include "sync_schema/declare_table.hpp"
#include "sync_schema/sync_schema_result.hpp"
#include "sync_schema/table_description.hpp"
#include "sync_schema/table_plan.hpp"
#include "types/field_reader.hpp"
#include "types/primary_key_value.hpp"

namespace psql_orm {
    namespace internal {
        
        /**
         *  `$n`, the placeholder of the n-th parameter.
         */
        inline std::string parameter_placeholder(int number) {
            return "$" + std::to_string(number);
        }
        
        template<class ...Ts>
        struct storage_t : storage_base {
            using tables_type = std::tuple<Ts...>;
            
            tables_type tables;
            
            storage_t(std::string connectionString, libpq_api libpqApi, tables_type tables) :
            storage_base(std::move(connectionString), std::move(libpqApi)), tables(std::move(tables)) {}
            
            storage_t(connection_params connectionParams, libpq_api libpqApi, tables_type tables) :
            storage_base(std::move(connectionParams), std::move(libpqApi)), tables(std::move(tables)) {}
            
            template<class O>
            void remove_all() {
                auto &table = find_table_by_object<O>(this->tables);
                
                const std::string sql = "DELETE FROM " + quote_identifier(table.name);
                this->get_executor().execute(sql, parameters(), PGRES_COMMAND_OK);
            }
            
            template<class O>
            std::vector<O> get_all() {
                auto &table = find_table_by_object<O>(this->tables);
                
                const std::string sql = "SELECT " + column_names(table) + " FROM " + quote_identifier(table.name);
                auto queryResult = this->get_executor().execute(sql, parameters(), PGRES_TUPLES_OK);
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
             *  Deletes the object with the given primary key: one id per key column, in the order of declaration.
             *  Each id is converted to the C++ type of its key column; an id that type cannot hold exactly throws
             *  std::system_error with orm_error_code::primary_key_out_of_range before the query is sent.
             */
            template<class O, class ...Ids>
            void remove(const Ids &...ids) {
                auto &table = find_table_by_object<O>(this->tables);
                using Table = std::decay_t<decltype(table)>;
                static_assert(Table::primary_key_columns_count > 0, "can't DELETE object with no primary key");
                static_assert(int(sizeof...(Ids)) == Table::primary_key_columns_count,
                              "one id for every primary key column is expected");
                
                parameters values;
                bind_primary_key(table, std::forward_as_tuple(ids...), values);
                const std::string sql = "DELETE FROM " + quote_identifier(table.name) + " WHERE " +
                                        primary_key_condition(table, 1);
                this->get_executor().execute(sql, values, PGRES_COMMAND_OK);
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
                bind_primary_key(table, std::forward_as_tuple(ids...), values);
                const std::string sql = "SELECT " + column_names(table) + " FROM " + quote_identifier(table.name) +
                                        " WHERE " + primary_key_condition(table, 1);
                auto queryResult = this->get_executor().execute(sql, values, PGRES_TUPLES_OK);
                if (0 == queryResult.rows_count()) {
                    throw std::system_error(make_error_code(orm_error_code::not_found));
                }
                check_columns(table, queryResult);
                return read_object<O>(table, queryResult, 0);
            }
            
            /**
             *  Sets every column that is not in the primary key, for the row with the object's primary key. Generated
             *  columns and `identity().always()` ones are not set: the server computes them. With nothing else to
             *  set there is nothing to do and no query is sent.
             */
            template<class O>
            void update(const O &object) {
                auto &table = find_table_by_object<O>(this->tables);
                using Table = std::decay_t<decltype(table)>;
                static_assert(Table::primary_key_columns_count > 0, "can't UPDATE object with no primary key");
                static_assert(Table::columns_count > Table::primary_key_columns_count, "too few columns for UPDATE");
                
                std::string sql = "UPDATE " + quote_identifier(table.name) + " SET ";
                parameters values;
                table.for_each_column([&sql, &values, &object, &table](auto &column) {
                    using Column = std::decay_t<decltype(column)>;
                    if (Column::is_updatable && !table.is_primary_key_column(column)) {
                        if (values.size() > 0) {
                            sql += ", ";
                        }
                        values.add(object.*column.member_pointer);
                        sql += quote_identifier(column.name) + " = " + parameter_placeholder(values.size());
                    }
                });
                if (values.size() == 0) {
                    return;
                }
                sql += " WHERE " + primary_key_condition(table, values.size() + 1);
                table.for_each_primary_key_column([&values, &object](auto &column) {
                    values.add(object.*column.member_pointer);
                });
                this->get_executor().execute(sql, values, PGRES_COMMAND_OK);
            }
            
            /**
             *  Inserts every column except identity and generated ones, which the server fills; with no other
             *  column, `INSERT ... DEFAULT VALUES`.
             */
            template<class O>
            void insert(const O &object) {
                auto &table = find_table_by_object<O>(this->tables);
                
                std::string columns;
                std::string placeholders;
                parameters values;
                table.for_each_column([&columns, &placeholders, &values, &object](auto &column) {
                    using Column = std::decay_t<decltype(column)>;
                    if (Column::is_insertable) {
                        if (values.size() > 0) {
                            columns += ", ";
                            placeholders += ", ";
                        }
                        values.add(object.*column.member_pointer);
                        columns += quote_identifier(column.name);
                        placeholders += parameter_placeholder(values.size());
                    }
                });
                const std::string sql = "INSERT INTO " + quote_identifier(table.name) +
                                        (values.size() > 0 ? " (" + columns + ") VALUES (" + placeholders + ")"
                                                           : std::string(" DEFAULT VALUES"));
                this->get_executor().execute(sql, values, PGRES_COMMAND_OK);
            }
            
            /**
             *  `CREATE TABLE` for the table of `O` as declared: columns, their constraints and the table constraints
             *  (D5); constants are written as literals (D7). Tables referenced by foreign keys must exist first.
             */
            template<class O>
            void create_table() {
                auto &table = find_table_by_object<O>(this->tables);
                this->get_executor().execute(create_table_sql(this->tables, table), parameters(), PGRES_COMMAND_OK);
            }
            
            /**
             *  `DROP TABLE` for the table of `O`; fails if there is none or another table references it.
             */
            template<class O>
            void drop_table() {
                auto &table = find_table_by_object<O>(this->tables);
                this->get_executor().execute("DROP TABLE " + quote_identifier(table.name),
                                             parameters(),
                                             PGRES_COMMAND_OK);
            }
            
            /**
             *  Whether the table of `O` exists, found by the search_path of the session.
             */
            template<class O>
            bool table_exists() {
                auto &table = find_table_by_object<O>(this->tables);
                return internal::table_exists(this->get_executor(), quote_identifier(table.name));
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
             *  A change the data does not allow (a NOT NULL column without a default added to a table with rows, a
             *  type the values cannot be cast to) fails on the server: the transaction is rolled back and pg_error is
             *  thrown. In a transaction already open, sync_schema runs in a savepoint of it.
             *
             *  `preserve` is accepted for code moved from sqlite_orm and changes nothing: PostgreSQL drops a column
             *  in place, so the rows and their other columns are always kept.
             *
             *  Returns what was done, by table name.
             */
            std::map<std::string, sync_schema_result> sync_schema(bool preserve = false) {
                (void)preserve;
                return this->sync_tables(true);
            }
            
            /**
             *  What sync_schema would do, by table name, without changing anything: the same reading of the schema
             *  in a transaction that is rolled back.
             */
            std::map<std::string, sync_schema_result> sync_schema_simulate(bool preserve = false) {
                (void)preserve;
                return this->sync_tables(false);
            }
            
        private:
            std::map<std::string, sync_schema_result> sync_tables(bool apply) {
                const executor queries = this->get_executor();
                const bool inTransaction = this->transaction_status() != PQTRANS_IDLE;
                queries.execute(inTransaction ? "SAVEPOINT psql_orm_sync_schema" : "BEGIN", PGRES_COMMAND_OK);
                try {
                    std::vector<table_plan> plans;
                    std::map<std::string, sync_schema_result> results;
                    iterate_tuple(this->tables, [this, &queries, &plans, &results](auto &table) {
                        const declared_table declared = declare_table(this->tables, table);
                        const std::string quotedName = quote_identifier(table.name);
                        if (!internal::table_exists(queries, quotedName)) {
                            plans.push_back(plan_new_table(declared));
                        } else {
                            const table_description existing = describe_table(queries, quotedName);
                            const std::string temporaryName = quote_identifier(sync_schema_temporary_table);
                            queries.execute(create_temporary_table_sql(this->tables, table),
                                            parameters(),
                                            PGRES_COMMAND_OK);
                            const table_description target = describe_table(queries, temporaryName);
                            queries.execute("DROP TABLE " + temporaryName, parameters(), PGRES_COMMAND_OK);
                            plans.push_back(plan_table_changes(declared, existing, target));
                        }
                        results.emplace(table.name, plans.back().result);
                    });
                    if (apply) {
                        for (const table_plan &plan : plans) {
                            execute_all(queries, plan.drop_foreign_keys);
                        }
                        for (const table_plan &plan : plans) {
                            execute_all(queries, plan.statements);
                        }
                        for (const table_plan &plan : plans) {
                            execute_all(queries, plan.add_foreign_keys);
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
            
            /**
             *  The result has one column per table column, each of a type its C++ field can be read from.
             */
            template<class Table>
            static void check_columns(const Table &table, const result &queryResult) {
                const int columnsCount = queryResult.columns_count();
                if (columnsCount != Table::columns_count) {
                    throw std::system_error(make_error_code(orm_error_code::column_count_mismatch),
                                            std::to_string(columnsCount) + " received, " +
                                                std::to_string(Table::columns_count) + " expected");
                }
                int columnIndex = 0;
                table.for_each_column([&queryResult, &columnIndex](auto &column) {
                    using field_type = typename std::decay_t<decltype(column)>::field_type;
                    check_column_type<field_type>(queryResult, columnIndex++, column.name);
                });
            }
            
            template<class O, class Table>
            static O read_object(const Table &table, const result &queryResult, int row) {
                O object;
                int columnIndex = 0;
                table.for_each_column([&queryResult, &columnIndex, &object, row](auto &column) {
                    using field_type = typename std::decay_t<decltype(column)>::field_type;
                    object.*column.member_pointer =
                        read_field<field_type>(queryResult, row, columnIndex++, column.name);
                });
                return object;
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
