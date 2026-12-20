#pragma once

#include <string>  //  std::string, std::to_string
#include <utility>  //  std::move
#include <vector>  //  std::vector

#include "../libpq_api.hpp"
#include "../errors/connection_error.hpp"
#include "../errors/pg_error.hpp"
#include "../statement_serializer/quote_identifier.hpp"
#include "parameters.hpp"
#include "result.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  Message of libpq without the trailing newline it always has.
         */
        inline std::string libpq_message(const char *message) {
            std::string result = message ? message : "";
            while (!result.empty() && (result.back() == '\n' || result.back() == '\r')) {
                result.pop_back();
            }
            return result;
        }

        /**
         *  Runs statements on an open connection and translates every failure into an exception: connection_error
         *  when the connection is lost, pg_error with the fields of the server's error otherwise. The PGresult is
         *  owned by the returned result from the moment libpq gives it.
         */
        class executor {
        public:
            executor(const libpq_api &libpqApi, PGconn *conn) : libpqApi(libpqApi), conn(conn) {}

            result execute(const std::string &sql, ExecStatusType expectedStatus) const {
                return this->check(this->libpqApi.PQexec(this->conn, sql.c_str()), expectedStatus);
            }

            /**
             *  A query with parameters $1, $2, ... (D7); parameters and the result are in the binary format (D8).
             */
            result execute(const std::string &sql, const parameters &values, ExecStatusType expectedStatus) const {
                const bound_parameters bound(values);
                PGresult *handle = this->libpqApi.PQexecParams(this->conn,
                                                               sql.c_str(),
                                                               values.size(),
                                                               values.oids().data(),
                                                               bound.pointers.data(),
                                                               bound.lengths.data(),
                                                               bound.formats.data(),
                                                               1);
                return this->check(handle, expectedStatus);
            }

            /**
             *  PQsendQueryParams of a query whose results are then read one by one with PQgetResult (D14), with the
             *  parameters and the results in the binary format as execute; connection_error if libpq cannot send it.
             */
            void send(const std::string &sql, const parameters &values) const {
                const bound_parameters bound(values);
                const int sent = this->libpqApi.PQsendQueryParams(this->conn,
                                                                  sql.c_str(),
                                                                  values.size(),
                                                                  values.oids().data(),
                                                                  bound.pointers.data(),
                                                                  bound.lengths.data(),
                                                                  bound.formats.data(),
                                                                  1);
                if (!sent) {
                    this->throw_connection_error();
                }
            }

            /**
             *  PQprepare of `sql` as the statement `name` of the session, the types of its parameters those of
             *  `values` (D13).
             */
            void prepare(const std::string &name, const std::string &sql, const parameters &values) const {
                this->check(this->libpqApi.PQprepare(this->conn,
                                                     name.c_str(),
                                                     sql.c_str(),
                                                     values.size(),
                                                     values.oids().data()),
                            PGRES_COMMAND_OK);
            }

            /**
             *  PQexecPrepared of the statement `name` with `values`, in the binary format as execute.
             */
            result execute_prepared(const std::string &name, const parameters &values,
                                    ExecStatusType expectedStatus) const {
                const bound_parameters bound(values);
                PGresult *handle = this->libpqApi.PQexecPrepared(this->conn,
                                                                 name.c_str(),
                                                                 values.size(),
                                                                 bound.pointers.data(),
                                                                 bound.lengths.data(),
                                                                 bound.formats.data(),
                                                                 1);
                return this->check(handle, expectedStatus);
            }

            /**
             *  Closes the statement `name` of the session (D13): PQclosePrepared with libpq 17, `DEALLOCATE "name"`
             *  with an older libpq.
             */
            void close_prepared(const std::string &name) const {
                if (this->libpqApi.PQclosePrepared) {
                    this->check(this->libpqApi.PQclosePrepared(this->conn, name.c_str()), PGRES_COMMAND_OK);
                } else {
                    this->execute("DEALLOCATE " + quote_identifier(name), PGRES_COMMAND_OK);
                }
            }

            /**
             *  Throws for a result of the status `status` that is not the expected one: connection_error if the
             *  connection is lost, pg_error with the fields of the server's error otherwise.
             */
            [[noreturn]] void throw_error(const PGresult *handle, ExecStatusType status) const {
                if (this->libpqApi.PQstatus(this->conn) == CONNECTION_BAD) {
                    throw connection_error(libpq_message(this->libpqApi.PQerrorMessage(this->conn)));
                }
                pg_error_fields fields = this->error_fields(handle);
                if (fields.message.empty()) {
                    fields.message = "unexpected result status " + std::to_string(int(status));
                }
                throw pg_error(std::move(fields));
            }

            /**
             *  Throws connection_error with the message of libpq: no result where one was due, or a query libpq
             *  could not send.
             */
            [[noreturn]] void throw_connection_error() const {
                throw connection_error(libpq_message(this->libpqApi.PQerrorMessage(this->conn)));
            }

        private:
            /**
             *  The arrays libpq takes for the values of parameters: a pointer to each value (nullptr for NULL), its
             *  length and the binary format.
             */
            struct bound_parameters {
                explicit bound_parameters(const parameters &values) :
                    formats(std::size_t(values.size()), 1) {
                    const int parametersCount = values.size();
                    pointers.reserve(std::size_t(parametersCount));
                    lengths.reserve(std::size_t(parametersCount));
                    for (int index = 0; index < parametersCount; ++index) {
                        const std::string &value = values.value(index);
                        pointers.push_back(values.is_null(index) ? nullptr : value.data());
                        lengths.push_back(int(value.size()));
                    }
                }

                std::vector<const char *> pointers;
                std::vector<int> lengths;
                std::vector<int> formats;
            };

            result check(PGresult *handle, ExecStatusType expectedStatus) const {
                result owner(this->libpqApi, handle);
                if (!handle) {
                    this->throw_connection_error();
                }
                const ExecStatusType status = this->libpqApi.PQresultStatus(handle);
                if (status == expectedStatus) {
                    return owner;
                }
                this->throw_error(handle, status);
            }

            pg_error_fields error_fields(const PGresult *handle) const {
                auto field = [this, handle](int fieldCode) {
                    const char *value = this->libpqApi.PQresultErrorField(handle, fieldCode);
                    return std::string(value ? value : "");
                };
                pg_error_fields fields;
                fields.sqlstate = field(PG_DIAG_SQLSTATE);
                fields.severity = field(PG_DIAG_SEVERITY_NONLOCALIZED);
                fields.message = field(PG_DIAG_MESSAGE_PRIMARY);
                fields.detail = field(PG_DIAG_MESSAGE_DETAIL);
                fields.hint = field(PG_DIAG_MESSAGE_HINT);
                fields.schema_name = field(PG_DIAG_SCHEMA_NAME);
                fields.table_name = field(PG_DIAG_TABLE_NAME);
                fields.column_name = field(PG_DIAG_COLUMN_NAME);
                fields.constraint_name = field(PG_DIAG_CONSTRAINT_NAME);
                return fields;
            }

            const libpq_api &libpqApi;
            PGconn *conn = nullptr;
        };
    }
}
