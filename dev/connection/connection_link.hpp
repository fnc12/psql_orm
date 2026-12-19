#pragma once

#include <cstdint>  //  std::uint64_t
#include <string>  //  std::string
#include <vector>  //  std::vector

#include "../libpq_api.hpp"
#include "../statement_serializer/quote_identifier.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  What a prepared statement knows of the connection of its storage (D13), shared with it so that it
         *  outlives a move of the storage: the PGconn and the libpq of the storage, nullptr while there is no
         *  connection, and the number of the session. The number changes with every new session (a connect,
         *  a reset) and the statements prepared in an earlier one are prepared again on their next use.
         */
        struct connection_link {
            const libpq_api *api = nullptr;
            PGconn *conn = nullptr;
            std::uint64_t session = 0;

            //  the statements prepared so far, for the names psql_orm_1, psql_orm_2, ...
            std::uint64_t statements_count = 0;

            //  the statements destroyed in an aborted transaction without PQclosePrepared: the server refuses
            //  `DEALLOCATE` there, the storage sends it on its next operation outside of such a transaction
            std::vector<std::string> statements_to_close;

            //  an iteration (D14) is reading the results of its query: until it ends, nothing else is sent
            bool busy = false;
        };

        /**
         *  `DEALLOCATE "name"`; an error is not reported, the server drops the statement with the session anyway.
         */
        inline void deallocate_quietly(const libpq_api &api, PGconn *conn, const std::string &name) noexcept {
            try {
                const std::string sql = "DEALLOCATE " + quote_identifier(name);
                PGresult *handle = api.PQexec(conn, sql.c_str());
                if (handle) {
                    api.PQclear(handle);
                }
            } catch (...) {
            }
        }
    }
}
