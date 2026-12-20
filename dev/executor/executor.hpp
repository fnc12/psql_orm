#pragma once

#include <cstdint>  //  std::int64_t
#include <optional>  //  std::optional
#include <string>  //  std::string, std::to_string
#include <string_view>  //  std::string_view
#include <system_error>  //  std::system_error
#include <utility>  //  std::move
#include <vector>  //  std::vector

#include "../libpq_api.hpp"
#include "../connection/connection_link.hpp"
#include "../errors/connection_error.hpp"
#include "../errors/orm_error_code.hpp"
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
            /**
             *  `link` keeps the OIDs of the types without a fixed one; without it such a type cannot be sent.
             */
            executor(const libpq_api &libpqApi, PGconn *conn, connection_link *link = nullptr) :
                libpqApi(libpqApi), conn(conn), link(link) {}

            result execute(const std::string &sql, ExecStatusType expectedStatus) const {
                return this->check(this->libpqApi.PQexec(this->conn, sql.c_str()), expectedStatus);
            }

            /**
             *  A query with parameters $1, $2, ... (D7); parameters and the result are in the binary format (D8).
             */
            result execute(const std::string &sql, const parameters &values, ExecStatusType expectedStatus) const {
                if (!values.named_types().empty()) {
                    return this->execute(sql, this->with_type_oids(values), expectedStatus);
                }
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
                if (!values.named_types().empty()) {
                    this->send(sql, this->with_type_oids(values));
                    return;
                }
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
                if (!values.named_types().empty()) {
                    this->prepare(name, sql, this->with_type_oids(values));
                    return;
                }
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
                if (!values.named_types().empty()) {
                    return this->execute_prepared(name, this->with_type_oids(values), expectedStatus);
                }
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
             *  Looks up the OIDs of `names` on the server (to_regtype, so a name is read as in a cast and resolved
             *  through search_path) and keeps those found in the connection_link; a name not in the database is
             *  left out.
             */
            void look_up_types(const std::vector<std::string> &names) const {
                if (!this->link || names.empty()) {
                    return;
                }
                parameters values;
                values.add(names);
                const result found = this->execute(look_up_types_sql, values, PGRES_TUPLES_OK);
                const int rowsCount = found.rows_count();
                for (int row = 0; row < rowsCount && std::size_t(row) < names.size(); ++row) {
                    if (found.is_null(row, 0)) {
                        continue;
                    }
                    const std::string_view value = found.value(row, 0);
                    if (value.size() != 8) {
                        throw std::system_error(make_error_code(orm_error_code::type_mismatch),
                                                "the OID of type " + names[std::size_t(row)] + ": " +
                                                    std::to_string(value.size()) + " bytes received, 8 expected");
                    }
                    this->link->types[names[std::size_t(row)]] = Oid(read_big_endian<std::uint64_t>(value));
                }
            }

            /**
             *  The OIDs of types without a fixed one, one row per name in the order of $1, NULL for a name that is
             *  not a type of the database.
             */
            static constexpr const char *look_up_types_sql =
                "SELECT to_regtype(\"name\")::oid::bigint FROM unnest($1) WITH ORDINALITY AS \"names\"(\"name\", "
                "\"position\") ORDER BY \"position\"";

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
             *  `values` with the OIDs of its types without a fixed one filled in, looked up first if the connection
             *  does not know them yet. A type not in the database throws type_mismatch.
             */
            parameters with_type_oids(const parameters &values) const {
                const auto notInDatabase = [](const std::string &name) {
                    return std::system_error(make_error_code(orm_error_code::type_mismatch),
                                             "type " + name + " is not in the database");
                };
                if (!this->link) {
                    throw notInDatabase(values.named_types().front().name);
                }
                std::vector<std::string> unknown;
                for (const named_type_parameter &parameter: values.named_types()) {
                    if (this->link->types.find(parameter.name) == this->link->types.end()) {
                        unknown.push_back(parameter.name);
                    }
                }
                this->look_up_types(unknown);
                parameters resolved = values;
                for (const named_type_parameter &parameter: values.named_types()) {
                    const auto found = this->link->types.find(parameter.name);
                    if (found == this->link->types.end()) {
                        throw notInDatabase(parameter.name);
                    }
                    resolved.set_type(parameter, found->second);
                }
                resolved.clear_named_types();
                return resolved;
            }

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
                result owner(this->libpqApi, handle, this->link ? &this->link->types : nullptr);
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
            connection_link *link = nullptr;
        };
    }
}
