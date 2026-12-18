#pragma once

#include <functional>  //  std::function
#include <string>
#include <utility>  //  std::move

#include "libpq_api.hpp"
#include "connection/connection_holder.hpp"
#include "connection/connection_params.hpp"
#include "executor/executor.hpp"

namespace psql_orm {
    namespace internal {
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
            
            void begin();
            void end();
            
        protected:
            const libpq_api &libpqApi() const {
                return this->connection.api();
            }
            
            /**
             *  The executor of the connection, connecting first if there is no connection yet.
             */
            executor get_executor();
            
            void open_connection();
            
            /**
             *  Calls on_open; if it throws, the connection is closed, so the next use connects and calls it again.
             */
            void notify_open();
            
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
    
        inline void storage_base::begin() {
            this->get_executor().execute("BEGIN", PGRES_COMMAND_OK);
        }
    
        inline void storage_base::end() {
            this->get_executor().execute("END", PGRES_COMMAND_OK);
        }

        inline executor storage_base::get_executor() {
            this->open_connection();
            return this->connection.get_executor();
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
