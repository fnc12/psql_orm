#pragma once

#include <cstddef>  //  std::size_t
#include <cstdint>  //  std::uint64_t
#include <memory>  //  std::shared_ptr
#include <string>  //  std::string
#include <tuple>  //  std::tuple_size, std::get
#include <utility>  //  std::move, std::exchange

#include "../libpq_api.hpp"
#include "../connection/connection_link.hpp"
#include "bound_values.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  A statement prepared by storage.prepare(...) on the connection of the storage (D13): the statement `S`
         *  itself, whose values get<N>(statement) changes, and its name in the session, `psql_orm_<n>`. Run it with
         *  storage.execute(statement). It is closed (PQclosePrepared or `DEALLOCATE`) when the object is destroyed;
         *  after a reconnect of the storage it is prepared again on its next use. Movable, not copyable, like the
         *  statement of the server it names.
         */
        template<class S>
        class prepared_statement_t {
        public:
            using statement_type = S;

            prepared_statement_t(S statement,
                                 std::string name,
                                 std::string sql,
                                 std::shared_ptr<connection_link> link,
                                 std::uint64_t session) :
                expression(std::move(statement)),
                statementName(std::move(name)), statementSql(std::move(sql)), connectionLink(std::move(link)),
                preparedSession(session) {}

            prepared_statement_t(prepared_statement_t &&other) noexcept :
                expression(std::move(other.expression)), statementName(std::move(other.statementName)),
                statementSql(std::move(other.statementSql)), connectionLink(std::move(other.connectionLink)),
                preparedSession(other.preparedSession) {}

            prepared_statement_t &operator=(prepared_statement_t &&other) noexcept {
                if (this != &other) {
                    this->close();
                    this->expression = std::move(other.expression);
                    this->statementName = std::move(other.statementName);
                    this->statementSql = std::move(other.statementSql);
                    this->connectionLink = std::move(other.connectionLink);
                    this->preparedSession = other.preparedSession;
                }
                return *this;
            }

            prepared_statement_t(const prepared_statement_t &) = delete;
            prepared_statement_t &operator=(const prepared_statement_t &) = delete;

            ~prepared_statement_t() {
                this->close();
            }

            /**
             *  The name of the statement in the session: `psql_orm_1`, `psql_orm_2`, ...
             */
            const std::string &name() const noexcept {
                return this->statementName;
            }

            /**
             *  The SQL text the statement is prepared with; empty for an update with no column to set, which sends
             *  nothing.
             */
            const std::string &sql() const noexcept {
                return this->statementSql;
            }

            /**
             *  The statement as it was given to prepare(...), with the values set by get<N> since.
             */
            S expression;

        private:
            template<class ...Ts>
            friend struct storage_t;

            /**
             *  Closes the statement in the session it was prepared in, if it is still open: PQclosePrepared with
             *  libpq 17, which the server takes in an aborted transaction too, `DEALLOCATE` with an older libpq. The
             *  server refuses `DEALLOCATE` in an aborted transaction: there the name is left to the storage, which
             *  sends it on its next operation after the transaction (connection_link::statements_to_close). So it
             *  does during an iteration (D14), when the connection takes no other query. An error is not reported,
             *  the server drops the statement with the session anyway.
             */
            void close() noexcept {
                if (!this->is_prepared_in_session()) {
                    return;
                }
                connection_link &link = *this->connectionLink;
                const libpq_api &api = *link.api;
                if (link.busy || (!api.PQclosePrepared && api.PQtransactionStatus(link.conn) == PQTRANS_INERROR)) {
                    try {
                        link.statements_to_close.push_back(this->statementName);
                    } catch (...) {
                    }
                } else if (api.PQclosePrepared) {
                    PGresult *handle = api.PQclosePrepared(link.conn, this->statementName.c_str());
                    if (handle) {
                        api.PQclear(handle);
                    }
                } else {
                    deallocate_quietly(api, link.conn, this->statementName);
                }
                this->connectionLink.reset();
            }

            bool is_prepared_in_session() const noexcept {
                return this->connectionLink && this->connectionLink->conn && this->connectionLink->api &&
                       !this->statementSql.empty() && this->connectionLink->session == this->preparedSession;
            }

            std::string statementName;
            std::string statementSql;
            std::shared_ptr<connection_link> connectionLink;
            std::uint64_t preparedSession = 0;
        };
    }

    /**
     *  The N-th value of a prepared statement, counted from 0 in the order of its SQL text, to read or to change
     *  before the next storage.execute(statement): `get<0>(statement) = 20` makes the next get_all of
     *  `where(c(&User::id) > 10)` that of `> 20`. For insert and update it is the object, for get and remove the
     *  ids, and for the list of `in(std::vector)` the std::vector.
     */
    template<int N, class S>
    auto &get(internal::prepared_statement_t<S> &statement) {
        using values_type = decltype(internal::bound_values_of(statement.expression));
        static_assert(N >= 0 && std::size_t(N) < std::tuple_size<values_type>::value,
                      "get<N>(statement): N must be less than the number of values of the statement");
        return std::get<std::size_t(N)>(internal::bound_values_of(statement.expression));
    }

    template<int N, class S>
    const auto &get(const internal::prepared_statement_t<S> &statement) {
        return get<N>(const_cast<internal::prepared_statement_t<S> &>(statement));
    }
}
