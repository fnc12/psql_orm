#pragma once

#include <cstddef>  //  std::size_t
#include <functional>  //  std::function
#include <memory>  //  std::shared_ptr, std::make_shared
#include <string>
#include <system_error>  //  std::system_error
#include <tuple>  //  std::tuple, std::forward_as_tuple, std::get
#include <vector>  //  std::vector
#include <type_traits>  //  std::is_same
#include <utility>  //  std::move, std::forward, std::index_sequence, std::make_index_sequence

#include "libpq_api.hpp"
#include "connection/connection_holder.hpp"
#include "connection/connection_params.hpp"
#include "errors/orm_error_code.hpp"
#include "executor/executor.hpp"
#include "executor/parameters.hpp"
#include "executor/row_stream.hpp"
#include "statement_serializer/quote_identifier.hpp"
#include "sync_schema/table_description.hpp"
#include "transactions/transaction_guard.hpp"
#include "transactions/transaction_options.hpp"
#include "types/row_reader.hpp"

namespace psql_orm {
    namespace internal {
        template<class O, class Table>
        class mapped_view;

        /**
         *  The fields of a row of select_sql: those of a std::tuple, or the one type of a result of one column.
         */
        template<class Row>
        struct raw_row_fields {
            using type = std::tuple<Row>;
            static constexpr bool is_tuple = false;
        };
        
        template<class ...Fs>
        struct raw_row_fields<std::tuple<Fs...>> {
            using type = std::tuple<Fs...>;
            static constexpr bool is_tuple = true;
        };
        
        struct storage_base {
            storage_base(std::string connectionString, libpq_api libpqApi);
            storage_base(connection_params connectionParams, libpq_api libpqApi);

            /**
             *  Called with the new PGconn every time the storage connects: on the first use, on open() and after
             *  reset(). For per-connection setup, for example `storage.set_config("search_path", "app")`.
             */
            std::function<void(PGconn *)> on_open;
            
            /**
             *  Connects now instead of on first use, to report a failure early. Does nothing if connected.
             */
            void open();
            
            bool is_open() const;
            
            /**
             *  Reconnects with the same parameters (PQreset), for example after a connection_error.
             */
            void reset();
            
            /**
             *  PQserverVersion: 190001 for 19.1. Connects if needed.
             */
            int server_version();
            
            /**
             *  PQbackendPID. Connects if needed.
             */
            int backend_pid();
            
            /**
             *  PQtransactionStatus; PQTRANS_UNKNOWN if not connected.
             */
            PGTransactionStatusType transaction_status() const;
            
            /**
             *  Sets a server setting for the session: `SELECT set_config($1, $2, false)`.
             */
            void set_config(const std::string &name, const std::string &value);
            
            /**
             *  `DROP TABLE "tableName"`, as drop_table of sqlite_orm; fails if there is no such table or another
             *  table references it.
             */
            void drop_table(const std::string &tableName);
            
            /**
             *  `DROP TABLE IF EXISTS "tableName"`, as drop_table_if_exists of sqlite_orm.
             */
            void drop_table_if_exists(const std::string &tableName);
            
            /**
             *  Whether the database has an ordinary or a partitioned table `tableName`, found by the search_path of
             *  the session, as table_exists of sqlite_orm: the storage is not consulted, so the table need not be
             *  declared in it.
             */
            bool table_exists(const std::string &tableName);
            
            /**
             *  Raw SQL for what the DSL does not cover (D9): views, triggers, functions, sequences. Without values
             *  the text goes as it is (`PQexec`) and may hold several statements; with values, `$1`, `$2`, ... in it
             *  are bound to them by type_traits as every query binds its values (D7, D8), and the text is one
             *  statement. A statement that returns rows is an error: select_sql reads rows.
             *
             *      storage.execute_sql("CREATE VIEW adults AS SELECT * FROM users WHERE age >= 18");
             *      storage.execute_sql("UPDATE users SET visits = visits + 1 WHERE id = $1", id);
             */
            template<class ...Vs>
            void execute_sql(const std::string &sql, const Vs &...values) {
                if constexpr (sizeof...(Vs) == 0) {
                    this->get_executor().execute(sql, PGRES_COMMAND_OK);
                } else {
                    parameters parameterValues;
                    (parameterValues.add(values), ...);
                    this->get_executor().execute(sql, parameterValues, PGRES_COMMAND_OK);
                }
            }
            
            /**
             *  The rows of a raw `SELECT` (D9), one statement with `$1`, `$2`, ... bound to `values` by type_traits;
             *  values never go into the text. `Row` is a std::tuple with a field for every column of the result, in
             *  order, or one type for a result of one column:
             *
             *      auto rows = storage.select_sql<std::tuple<int64_t, std::string>>(
             *          "SELECT id, email FROM users WHERE id > $1", 42);
             *      auto emails = storage.select_sql<std::string>("SELECT email FROM users");
             *
             *  The columns are checked as every result is: std::system_error(orm_error_code::column_count_mismatch)
             *  for another number of columns, orm_error_code::type_mismatch for a column whose type is not the one
             *  of its field, `column "2": type OID 25 received, 20 (bigint) expected`.
             */
            template<class Row, class ...Vs>
            std::vector<Row> select_sql(const std::string &sql, const Vs &...values) {
                parameters parameterValues;
                (parameterValues.add(values), ...);
                const result queryResult = this->get_executor().execute(sql, parameterValues, PGRES_TUPLES_OK);
                using Fields = typename raw_row_fields<Row>::type;
                //  a raw query has no names of its own: a column is named by its number, from 1
                std::vector<std::string> names;
                for (std::size_t column = 1; column <= std::tuple_size<Fields>::value; ++column) {
                    names.push_back(std::to_string(column));
                }
                if constexpr (raw_row_fields<Row>::is_tuple) {
                    return row_reader<Fields>::read_all_tuples(queryResult, names);
                } else {
                    return row_reader<Fields>::read_all(queryResult, names);
                }
            }
            
            /**
             *  Runs `function` in a transaction: it commits if the function returns true and rolls back if it
             *  returns false or throws (the exception is rethrown). Returns what the function returned.
             *
             *      storage.transaction([&] {
             *          storage.insert(user);
             *          return true;
             *      });
             *      storage.transaction(isolation::serializable, access::read_only, deferrable(), [&] { ... });
             *
             *  The options before the function are the modes of `BEGIN`, in any order, each at most once. In a
             *  transaction already open, transaction(...) runs in a savepoint of it instead of `BEGIN` (which the
             *  server would only warn about): false or an exception rolls back what the function did, true keeps it
             *  for the outer transaction to commit. A nested transaction cannot have options of its own:
             *  std::system_error(orm_error_code::nested_transaction_options).
             *
             *  A transaction aborted by an error the function caught is not committed:
             *  std::system_error(orm_error_code::transaction_aborted) after the rollback. Serialization failures are
             *  not retried, since a retry runs the function again; `pg_error::is_serialization_failure()` makes the
             *  loop one line.
             */
            template<class ...Args>
            bool transaction(Args &&...args) {
                static_assert(sizeof...(Args) >= 1, "transaction takes a function, after the options if any");
                return this->transaction_from(std::forward_as_tuple(std::forward<Args>(args)...),
                                              std::make_index_sequence<sizeof...(Args) - 1>{});
            }
            
            /**
             *  Begins a transaction (a savepoint, in a transaction already open) with the options of transaction(...)
             *  and returns its guard: `guard.commit()` commits it, the destructor of the guard rolls it back.
             */
            template<class ...Os>
            transaction_guard_t transaction_guard(const Os &...options) {
                const transaction_options transactionOptions = make_transaction_options(options...);
                const executor queries = this->get_executor();
                if (this->transaction_status() == PQTRANS_IDLE) {
                    queries.execute(begin_sql(transactionOptions), PGRES_COMMAND_OK);
                    return {this->connection, std::string()};
                }
                if (!transactionOptions.empty()) {
                    throw std::system_error(make_error_code(orm_error_code::nested_transaction_options));
                }
                queries.execute("SAVEPOINT " + quote_identifier(nested_transaction_savepoint), PGRES_COMMAND_OK);
                return {this->connection, nested_transaction_savepoint};
            }
            
            /**
             *  Runs `function` in `SAVEPOINT "name"` of the transaction open: `RELEASE SAVEPOINT` if it returns true,
             *  `ROLLBACK TO SAVEPOINT` (and `RELEASE SAVEPOINT`) if it returns false or throws. The rest of the
             *  transaction is kept either way. Outside a transaction the server refuses a savepoint: pg_error with
             *  sqlstate::no_active_sql_transaction.
             */
            template<class F>
            bool savepoint(const std::string &name, F &&function) {
                this->get_executor().execute("SAVEPOINT " + quote_identifier(name), PGRES_COMMAND_OK);
                return run_transaction(transaction_guard_t(this->connection, name), function);
            }
            
            /**
             *  `BEGIN` with the options of transaction(...), for a transaction ended by commit() or rollback().
             */
            template<class ...Os>
            void begin_transaction(const Os &...options) {
                this->get_executor().execute(begin_sql(make_transaction_options(options...)), PGRES_COMMAND_OK);
            }
            
            /**
             *  `COMMIT`. A transaction aborted by an error is rolled back instead and
             *  std::system_error(orm_error_code::transaction_aborted) is thrown.
             */
            void commit();
            
            /**
             *  `ROLLBACK`.
             */
            void rollback();
            
        protected:
            template<class O, class Table>
            friend class mapped_view;

            /**
             *  Sends the query of an iteration (D14) and returns the stream of its rows, connecting first if needed;
             *  std::system_error(orm_error_code::connection_busy) during another iteration.
             */
            std::shared_ptr<row_stream> begin_iteration(const std::string &sql, const parameters &values);

            const libpq_api &libpqApi() const {
                return this->connection.api();
            }
            
            /**
             *  The executor of the connection, connecting first if there is no connection yet and closing the
             *  statements left to close by an aborted transaction once it is over.
             */
            executor get_executor();
            
            void open_connection();
            
            /**
             *  Calls on_open; if it throws, the connection is closed, so the next use connects and calls it again.
             */
            void notify_open();
            
            template<class Tuple, std::size_t ...Is>
            bool transaction_from(Tuple &&args, std::index_sequence<Is...>) {
                return run_transaction(this->transaction_guard(std::get<Is>(args)...),
                                       std::get<sizeof...(Is)>(args));
            }
            
            template<class F>
            static bool run_transaction(transaction_guard_t guard, F &function) {
                static_assert(std::is_same<decltype(function()), bool>::value,
                              "the function of a transaction returns bool: true commits, false rolls back");
                const bool committed = function();
                if (committed) {
                    guard.commit();
                } else {
                    guard.rollback();
                }
                return committed;
            }
            
            static constexpr const char *nested_transaction_savepoint = "psql_orm_transaction";
            
            connection_holder connection;
        };

        inline storage_base::storage_base(std::string connectionString, libpq_api libpqApi):
        connection(std::move(connectionString), std::move(libpqApi))
        {}

        inline storage_base::storage_base(connection_params connectionParams, libpq_api libpqApi):
        connection(std::move(connectionParams), std::move(libpqApi))
        {}

        inline void storage_base::open() {
            this->open_connection();
        }

        inline bool storage_base::is_open() const {
            return this->connection.is_open();
        }

        inline void storage_base::reset() {
            if (!this->connection.get()) {
                this->open_connection();
                return;
            }
            this->connection.reset();
            this->notify_open();
        }

        inline int storage_base::server_version() {
            this->open_connection();
            return this->connection.api().PQserverVersion(this->connection.get());
        }

        inline int storage_base::backend_pid() {
            this->open_connection();
            return this->connection.api().PQbackendPID(this->connection.get());
        }

        inline PGTransactionStatusType storage_base::transaction_status() const {
            if (!this->connection.get()) {
                return PQTRANS_UNKNOWN;
            }
            return this->connection.api().PQtransactionStatus(this->connection.get());
        }

        inline void storage_base::set_config(const std::string &name, const std::string &value) {
            parameters values;
            values.add(name);
            values.add(value);
            this->get_executor().execute("SELECT set_config($1, $2, false)", values, PGRES_TUPLES_OK);
        }

        inline void storage_base::drop_table(const std::string &tableName) {
            this->get_executor().execute("DROP TABLE " + quote_identifier(tableName), parameters(), PGRES_COMMAND_OK);
        }

        inline void storage_base::drop_table_if_exists(const std::string &tableName) {
            this->get_executor().execute("DROP TABLE IF EXISTS " + quote_identifier(tableName),
                                         parameters(),
                                         PGRES_COMMAND_OK);
        }

        inline bool storage_base::table_exists(const std::string &tableName) {
            return internal::table_exists(this->get_executor(), quote_identifier(tableName));
        }
    
        inline void storage_base::commit() {
            this->open_connection();
            end_transaction(this->connection, std::string(), true);
        }
    
        inline void storage_base::rollback() {
            this->get_executor().execute("ROLLBACK", PGRES_COMMAND_OK);
        }

        inline executor storage_base::get_executor() {
            this->open_connection();
            this->connection.check_not_busy();
            this->connection.close_pending_statements();
            return this->connection.get_executor();
        }

        inline std::shared_ptr<row_stream> storage_base::begin_iteration(const std::string &sql,
                                                                         const parameters &values) {
            this->get_executor();
            return std::make_shared<row_stream>(this->connection.link(), sql, values);
        }

        inline void storage_base::open_connection() {
            if (this->connection.open()) {
                this->notify_open();
            }
        }

        inline void storage_base::notify_open() {
            if (!this->on_open) {
                return;
            }
            try {
                this->on_open(this->connection.get());
            } catch (...) {
                this->connection.close();
                throw;
            }
        }
    }
}
