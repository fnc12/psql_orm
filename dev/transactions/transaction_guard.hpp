#pragma once

#include <memory>  //  std::shared_ptr
#include <string>  //  std::string
#include <system_error>  //  std::system_error
#include <utility>  //  std::move, std::exchange

#include "../libpq_api.hpp"
#include "../connection/connection_holder.hpp"
#include "../connection/connection_link.hpp"
#include "../errors/orm_error_code.hpp"
#include "../errors/pg_error.hpp"
#include "../executor/executor.hpp"
#include "../statement_serializer/quote_identifier.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  Ends what was begun on the connection: a transaction (`COMMIT` / `ROLLBACK`) or, with a savepoint name,
         *  a savepoint (`RELEASE SAVEPOINT` / `ROLLBACK TO SAVEPOINT` and `RELEASE SAVEPOINT`, so that a rolled
         *  back savepoint does not stay on the stack of the transaction).
         *
         *  A transaction aborted by an error the server reported is never committed: PostgreSQL answers `COMMIT`
         *  of such a transaction by rolling it back without an error. commit() rolls it back and throws
         *  std::system_error(orm_error_code::transaction_aborted) instead.
         */
        inline void end_transaction(const connection_holder &connection, const std::string &savepointName,
                                    bool commit) {
            const executor queries = connection.get_executor();
            const std::string savepoint = savepointName.empty() ? std::string() : quote_identifier(savepointName);
            const PGTransactionStatusType status = connection.api().PQtransactionStatus(connection.get());
            auto rollbackSavepoint = [&queries, &savepoint] {
                queries.execute("ROLLBACK TO SAVEPOINT " + savepoint, PGRES_COMMAND_OK);
                queries.execute("RELEASE SAVEPOINT " + savepoint, PGRES_COMMAND_OK);
            };
            if (commit && status != PQTRANS_INERROR) {
                if (savepoint.empty()) {
                    //  a failed COMMIT ends the transaction on the server: there is nothing left to roll back
                    queries.execute("COMMIT", PGRES_COMMAND_OK);
                    return;
                }
                try {
                    queries.execute("RELEASE SAVEPOINT " + savepoint, PGRES_COMMAND_OK);
                } catch (const pg_error &) {
                    rollbackSavepoint();
                    throw;
                }
                return;
            }
            if (savepoint.empty()) {
                if (status != PQTRANS_IDLE) {
                    queries.execute("ROLLBACK", PGRES_COMMAND_OK);
                }
            } else {
                rollbackSavepoint();
            }
            if (commit) {
                throw std::system_error(make_error_code(orm_error_code::transaction_aborted));
            }
        }

        /**
         *  Leaves the rollback of a transaction (a savepoint) to the iteration that keeps the connection busy:
         *  connection_link::deferred_rollbacks, sent when the iteration ends. The transaction status is not known
         *  until then, and `ROLLBACK` outside a transaction is only a warning of the server.
         */
        inline void defer_rollback(connection_link &link, const std::string &savepointName) {
            if (savepointName.empty()) {
                link.deferred_rollbacks.push_back("ROLLBACK");
                return;
            }
            const std::string savepoint = quote_identifier(savepointName);
            link.deferred_rollbacks.push_back("ROLLBACK TO SAVEPOINT " + savepoint);
            link.deferred_rollbacks.push_back("RELEASE SAVEPOINT " + savepoint);
        }

        /**
         *  A transaction (or a savepoint, in a transaction already open) begun by storage.transaction_guard():
         *  commit() commits it, rollback() rolls it back, and the destructor rolls it back if neither was called.
         *  An error of the rollback in the destructor is not thrown: the destructor runs while an exception
         *  unwinds the stack, and a transaction the server could not roll back ends with the connection anyway.
         *  A guard destroyed during an iteration (D14) leaves its rollback to the iteration, which sends it when
         *  the rows are over (storage.transaction(f) with an iterator kept after f, for example).
         *
         *  The guard refers to the storage and must not outlive it; it is movable, not copyable.
         */
        class transaction_guard_t {
        public:
            transaction_guard_t(const connection_holder &connection, std::string savepointName) :
                connection(&connection), savepointName(std::move(savepointName)) {}

            transaction_guard_t(transaction_guard_t &&other) noexcept :
                connection(other.connection), savepointName(std::move(other.savepointName)),
                active(std::exchange(other.active, false)) {}

            transaction_guard_t(const transaction_guard_t &) = delete;
            transaction_guard_t &operator=(const transaction_guard_t &) = delete;
            transaction_guard_t &operator=(transaction_guard_t &&) = delete;

            ~transaction_guard_t() {
                if (!this->active) {
                    return;
                }
                this->active = false;
                const std::shared_ptr<connection_link> &link = this->connection->link();
                if (link && link->busy) {
                    //  an iteration reads its rows: the rollback is sent when it frees the connection
                    try {
                        defer_rollback(*link, this->savepointName);
                    } catch (...) {
                    }
                    return;
                }
                try {
                    end_transaction(*this->connection, this->savepointName, false);
                } catch (...) {
                }
            }

            /**
             *  `COMMIT`, or `RELEASE SAVEPOINT` for a savepoint. If the server fails it (a deferred constraint, a
             *  serialization failure), pg_error is thrown and the transaction (the savepoint) is rolled back. Either
             *  way the guard is done after it, as after rollback().
             *
             *  During an iteration (D14) it throws std::system_error(orm_error_code::connection_busy) and sends
             *  nothing: the guard is still active, commit() or rollback() after the loop ends it.
             */
            void commit() {
                this->finish(true);
            }

            /**
             *  `ROLLBACK`, or `ROLLBACK TO SAVEPOINT` and `RELEASE SAVEPOINT` for a savepoint. connection_busy
             *  during an iteration, as commit(): the guard is still active.
             */
            void rollback() {
                this->finish(false);
            }

            /**
             *  Neither commit() nor rollback() has been called yet.
             */
            bool is_active() const noexcept {
                return this->active;
            }

        private:
            void finish(bool commit) {
                if (!this->active) {
                    throw std::system_error(make_error_code(orm_error_code::transaction_finished));
                }
                //  before the guard is done: a busy connection has sent nothing, the transaction is still open
                this->connection->check_not_busy();
                this->active = false;
                end_transaction(*this->connection, this->savepointName, commit);
            }

            const connection_holder *connection = nullptr;
            std::string savepointName;
            bool active = true;
        };
    }
}
