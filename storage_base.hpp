#pragma once

#include <string_view>
#include <string>

#include "libpq_api.hpp"

namespace psql_orm {
    namespace internal {
        struct storage_base {
            storage_base(std::string_view connectionString, libpq_api libpqApi);
            ~storage_base();
            
            void connect();
            
            void begin();
            void end();
            
        protected:
            void throwIfNotConnected();
            
            const std::string connectionString;
            const libpq_api libpqApi;
            PGconn* conn = nullptr;
        };
    }
}
