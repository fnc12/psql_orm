#pragma once

#include <cstdint>  //  std::uint64_t
#include <memory>  //  std::shared_ptr
#include <optional>  //  std::optional
#include <string>  //  std::string

#include "../libpq_api.hpp"
#include "../connection/connection_link.hpp"
#include "../errors/connection_error.hpp"
#include "executor.hpp"
#include "parameters.hpp"
#include "result.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  The rows of one query, read from the server as they come instead of all at once (D14): PQsendQueryParams,
         *  then chunked rows mode with libpq 17 (LIBPQ_HAS_CHUNK_MODE) or single-row mode with an older libpq, and
         *  PQgetResult for every next chunk or row. One result is held at a time.
         *
         *  While the rows are read, the connection takes no other query: the stream marks it busy
         *  (connection_link::busy) from the moment the query is sent until the last result is read, an error is
         *  thrown or the stream is destroyed; then it sends the rollbacks of the transaction guards destroyed
         *  meanwhile (connection_link::deferred_rollbacks). The destructor reads and drops the results left, so
         *  that the connection is ready for the next query; the query is not cancelled, since a cancel would abort
         *  the transaction it runs in.
         *
         *  The stream copies the libpq of the storage: a result it holds is cleared even after the storage is gone.
         *  Neither copyable nor movable, the results it holds refer to it.
         */
        class row_stream {
        public:
            //  the rows of a chunk in chunked rows mode
            static constexpr int chunk_rows = 256;

            /**
             *  Sends the query on the connection of `link`, which must be open and not busy.
             */
            row_stream(const std::shared_ptr<connection_link> &link, const std::string &sql, const parameters &values) :
                libpqApi(*link->api), connectionLink(link), conn(link->conn), session(link->session) {
                executor(this->libpqApi, this->conn, link.get()).send(sql, values);
                if (!this->set_chunked_rows_mode()) {
                    this->libpqApi.PQsetSingleRowMode(this->conn);
                }
                link->busy = true;
            }

            row_stream(const row_stream &) = delete;
            row_stream &operator=(const row_stream &) = delete;

            ~row_stream() {
                this->drain();
            }

            /**
             *  Moves to the next row: true if there is one, false after the last. A failure of the query on the
             *  server throws pg_error, a lost connection connection_error; the stream is over after either. In
             *  chunked rows mode the rows of the chunk an error cut never come: libpq drops them.
             */
            bool next() {
                ++this->row;
                while (!this->current || this->row >= this->current->rows_count()) {
                    if (this->finished) {
                        return false;
                    }
                    this->fetch();
                }
                return true;
            }

            /**
             *  The result that holds the current row.
             */
            const result &rows() const {
                return *this->current;
            }

            /**
             *  The number of the current row in rows(), from 0.
             */
            int row_index() const noexcept {
                return this->row;
            }

        private:
            bool set_chunked_rows_mode() {
#ifdef LIBPQ_HAS_CHUNK_MODE
                if (this->libpqApi.PQsetChunkedRowsMode) {
                    return this->libpqApi.PQsetChunkedRowsMode(this->conn, chunk_rows) != 0;
                }
#endif
                return false;
            }

            void fetch() {
                this->current.reset();
                this->row = 0;
                if (!this->is_connected()) {
                    this->finished = true;
                    throw connection_error("connection of the iteration is closed");
                }
                PGresult *handle = this->libpqApi.PQgetResult(this->conn);
                if (!handle) {
                    this->end();
                    return;
                }
                result owner(this->libpqApi, handle, &this->connectionLink->types);
                const ExecStatusType status = this->libpqApi.PQresultStatus(handle);
                if (is_rows_status(status)) {
                    this->current.emplace(std::move(owner));
                    return;
                }
                //  the results after an error are read first: the connection is ready when the error is thrown
                this->drain();
                executor(this->libpqApi, this->conn).throw_error(handle, status);
            }

            static bool is_rows_status(ExecStatusType status) noexcept {
#ifdef LIBPQ_HAS_CHUNK_MODE
                if (status == PGRES_TUPLES_CHUNK) {
                    return true;
                }
#endif
                //  PGRES_TUPLES_OK ends the rows; it has them all if libpq did not take the row mode
                return status == PGRES_SINGLE_TUPLE || status == PGRES_TUPLES_OK;
            }

            /**
             *  Reads and drops the results left, then frees the connection.
             */
            void drain() noexcept {
                this->current.reset();
                if (!this->finished && this->is_connected()) {
                    while (PGresult *handle = this->libpqApi.PQgetResult(this->conn)) {
                        this->libpqApi.PQclear(handle);
                    }
                }
                this->end();
            }

            void end() noexcept {
                //  a stream over already must not free the connection of the next iteration
                if (this->finished) {
                    return;
                }
                this->finished = true;
                if (this->is_connected()) {
                    this->connectionLink->busy = false;
                    send_deferred_rollbacks(*this->connectionLink, this->libpqApi, this->conn);
                }
            }

            //  the connection the query was sent on is still that of the storage, in the same session
            bool is_connected() const noexcept {
                return this->connectionLink->conn == this->conn && this->connectionLink->session == this->session;
            }

            libpq_api libpqApi;
            std::shared_ptr<connection_link> connectionLink;
            PGconn *conn = nullptr;
            std::uint64_t session = 0;
            std::optional<result> current;
            int row = -1;
            bool finished = false;
        };
    }
}
