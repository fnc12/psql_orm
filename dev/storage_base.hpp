#pragma once

#include <string_view>
#include <string>
#include <stdexcept>  //  std::runtime_error
#include <utility>  //  std::move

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

        inline storage_base::storage_base(std::string_view connectionString, libpq_api libpqApi):
        connectionString(std::string(connectionString)),
        libpqApi(std::move(libpqApi))
        {}
    
        inline storage_base::~storage_base() {
            if (this->conn) {
                this->libpqApi.PQfinish(this->conn);
            }
        }

        inline void storage_base::connect() {
            this->conn = this->libpqApi.PQconnectdb(this->connectionString.c_str());
            if (this->libpqApi.PQstatus(this->conn) != CONNECTION_OK) {
                const char *errorText = this->libpqApi.PQerrorMessage(this->conn);
                throw std::runtime_error(errorText);
            }
        }
    
        inline void storage_base::begin() {
            PGresult *result = this->libpqApi.PQexec(this->conn, "BEGIN");
            if (this->libpqApi.PQresultStatus(result) != PGRES_COMMAND_OK) {
                const char *errorText = this->libpqApi.PQerrorMessage(this->conn);
                this->libpqApi.PQclear(result);
                throw std::runtime_error(errorText);
            } else {
                this->libpqApi.PQclear(result);
            }
        }
    
        inline void storage_base::end() {
            PGresult *result = this->libpqApi.PQexec(this->conn, "END");
            this->libpqApi.PQclear(result);
        }
    
        inline void storage_base::throwIfNotConnected() {
            if (!this->conn) {
                throw std::runtime_error("connection is not opened");
            }
        }
    }
}
