#pragma once

#include <memory>  //  std::shared_ptr, std::make_shared
#include <string>  //  std::string
#include <string_view>  //  std::string_view
#include <system_error>  //  std::system_error
#include <utility>  //  std::move, std::exchange
#include <variant>  //  std::variant, std::get_if
#include <vector>  //  std::vector

#include "../libpq_api.hpp"
#include "../errors/connection_error.hpp"
#include "../errors/orm_error_code.hpp"
#include "../executor/executor.hpp"
#include "connection_link.hpp"
#include "connection_params.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  Owns the PGconn of a storage. Nothing is connected until open(); a failed open leaves no handle behind,
         *  so the next open() tries again. Movable, not copyable, like the PGconn it owns. The prepared statements
         *  of the storage see the connection through link(), which follows the holder when it is moved.
         */
        class connection_holder {
        public:
            connection_holder(std::string conninfo, libpq_api libpqApi) :
                source(std::move(conninfo)), libpqApi(std::move(libpqApi)),
                connectionLink(std::make_shared<connection_link>()) {
                this->connectionLink->api = &this->libpqApi;
            }

            connection_holder(connection_params params, libpq_api libpqApi) :
                source(std::move(params)), libpqApi(std::move(libpqApi)),
                connectionLink(std::make_shared<connection_link>()) {
                this->connectionLink->api = &this->libpqApi;
            }

            connection_holder(connection_holder &&other) noexcept :
                source(std::move(other.source)), libpqApi(std::move(other.libpqApi)),
                conn(std::exchange(other.conn, nullptr)), connectionLink(std::move(other.connectionLink)) {
                if (this->connectionLink) {
                    this->connectionLink->api = &this->libpqApi;
                }
            }

            connection_holder &operator=(connection_holder &&other) noexcept {
                if (this != &other) {
                    this->close();
                    this->source = std::move(other.source);
                    this->libpqApi = std::move(other.libpqApi);
                    this->conn = std::exchange(other.conn, nullptr);
                    this->connectionLink = std::move(other.connectionLink);
                    if (this->connectionLink) {
                        this->connectionLink->api = &this->libpqApi;
                    }
                }
                return *this;
            }

            connection_holder(const connection_holder &) = delete;
            connection_holder &operator=(const connection_holder &) = delete;

            ~connection_holder() {
                this->close();
                if (this->connectionLink) {
                    this->connectionLink->api = nullptr;
                }
            }

            /**
             *  Connects if there is no connection yet; throws connection_error if libpq cannot connect and
             *  std::system_error(orm_error_code::unsupported_server_setting) if standard_conforming_strings is not
             *  on (docs/api-plan.md, D7). Returns true if it connected now.
             */
            bool open() {
                if (this->conn) {
                    return false;
                }
                PGconn *handle = this->connect();
                if (this->libpqApi.PQstatus(handle) != CONNECTION_OK) {
                    const std::string message = libpq_message(this->libpqApi.PQerrorMessage(handle));
                    if (handle) {
                        this->libpqApi.PQfinish(handle);
                    }
                    throw connection_error(message);
                }
                this->conn = handle;
                this->connectionLink->conn = handle;
                ++this->connectionLink->session;
                this->connectionLink->statements_to_close.clear();
                this->connectionLink->deferred_rollbacks.clear();
                this->check_server_settings();
                return true;
            }

            /**
             *  Reconnects with the same parameters (PQreset). Without a connection it opens one. During an
             *  iteration it throws std::system_error(orm_error_code::connection_busy), as every query does.
             */
            void reset() {
                this->check_not_busy();
                if (this->open()) {
                    return;
                }
                this->libpqApi.PQreset(this->conn);
                if (this->libpqApi.PQstatus(this->conn) != CONNECTION_OK) {
                    const std::string message = libpq_message(this->libpqApi.PQerrorMessage(this->conn));
                    this->close();
                    throw connection_error(message);
                }
                //  a new session: the statements prepared in the old one are gone with it
                ++this->connectionLink->session;
                this->connectionLink->statements_to_close.clear();
                this->connectionLink->deferred_rollbacks.clear();
                this->check_server_settings();
            }

            /**
             *  Looks up the OIDs of the types without a fixed one that the storage declares (connection_link), anew:
             *  when the storage connects, after on_open (which may set search_path), and after sync_schema, which may
             *  have created them.
             */
            void look_up_types() {
                this->connectionLink->types.clear();
                this->get_executor().look_up_types(this->connectionLink->type_names);
            }

            void close() noexcept {
                if (this->conn) {
                    if (this->connectionLink) {
                        this->connectionLink->conn = nullptr;
                        this->connectionLink->statements_to_close.clear();
                        this->connectionLink->types.clear();
                        this->connectionLink->deferred_rollbacks.clear();
                        this->connectionLink->busy = false;
                    }
                    this->libpqApi.PQfinish(std::exchange(this->conn, nullptr));
                }
            }

            /**
             *  `DEALLOCATE` of the statements destroyed in an aborted transaction (connection_link), once the
             *  transaction is over: after `ROLLBACK`, `COMMIT` or `ROLLBACK TO SAVEPOINT`.
             */
            void close_pending_statements() noexcept {
                if (!this->conn || !this->connectionLink || this->connectionLink->statements_to_close.empty() ||
                    this->connectionLink->busy) {
                    return;
                }
                if (this->libpqApi.PQtransactionStatus(this->conn) == PQTRANS_INERROR) {
                    return;
                }
                for (const std::string &name: this->connectionLink->statements_to_close) {
                    deallocate_quietly(this->libpqApi, this->conn, name);
                }
                this->connectionLink->statements_to_close.clear();
            }

            /**
             *  A connection exists and libpq has not seen it fail.
             */
            bool is_open() const {
                return this->conn && this->libpqApi.PQstatus(this->conn) == CONNECTION_OK;
            }

            PGconn *get() const noexcept {
                return this->conn;
            }

            const libpq_api &api() const noexcept {
                return this->libpqApi;
            }

            /**
             *  The executor of the connection; std::system_error(orm_error_code::connection_busy) while an iteration
             *  reads the results of its query (D14).
             */
            executor get_executor() const {
                this->check_not_busy();
                return {this->libpqApi, this->conn, this->connectionLink.get()};
            }

            void check_not_busy() const {
                if (this->connectionLink && this->connectionLink->busy) {
                    throw std::system_error(make_error_code(orm_error_code::connection_busy));
                }
            }

            const std::shared_ptr<connection_link> &link() const noexcept {
                return this->connectionLink;
            }

        private:
            PGconn *connect() const {
                if (auto conninfo = std::get_if<std::string>(&this->source)) {
                    return this->libpqApi.PQconnectdb(conninfo->c_str());
                }
                auto &params = std::get<connection_params>(this->source);
                std::vector<const char *> keywords;
                std::vector<const char *> values;
                keywords.reserve(params.entries.size() + 1);
                values.reserve(params.entries.size() + 1);
                for (auto &entry: params.entries) {
                    keywords.push_back(entry.first.c_str());
                    values.push_back(entry.second.c_str());
                }
                keywords.push_back(nullptr);
                values.push_back(nullptr);
                return this->libpqApi.PQconnectdbParams(keywords.data(), values.data(), 0);
            }

            void check_server_settings() {
                const char *value = this->libpqApi.PQparameterStatus(this->conn, "standard_conforming_strings");
                if (!value || std::string_view(value) != "on") {
                    this->close();
                    throw std::system_error(make_error_code(orm_error_code::unsupported_server_setting),
                                            "standard_conforming_strings must be on");
                }
            }

            std::variant<std::string, connection_params> source;
            libpq_api libpqApi;
            PGconn *conn = nullptr;
            std::shared_ptr<connection_link> connectionLink;
        };
    }
}
