#pragma once

#include <cstdint>  //  std::uint64_t

#include "../libpq_api.hpp"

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
        };
    }
}
