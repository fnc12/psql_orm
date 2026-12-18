#pragma once

#include <string>  //  std::string, std::to_string
#include <utility>  //  std::move
#include <vector>  //  std::vector

#include "../libpq_api.hpp"
#include "../errors/connection_error.hpp"
#include "../errors/pg_error.hpp"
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
             *  Parameters are text values ($1, $2, ...), sent in the binary format as `text` (OID 25); the result is
             *  requested in the binary format.
             */
            result execute(const std::string &sql,
                           const std::vector<std::string> &textParameters,
                           ExecStatusType expectedStatus) const {
                constexpr Oid textOid = 25;
                const int parametersCount = int(textParameters.size());
                std::vector<Oid> types(textParameters.size(), textOid);
                std::vector<const char *> values;
                std::vector<int> lengths;
                std::vector<int> formats(textParameters.size(), 1);
                values.reserve(textParameters.size());
                lengths.reserve(textParameters.size());
                for (auto &parameter: textParameters) {
                    values.push_back(parameter.data());
                    lengths.push_back(int(parameter.size()));
                }
                PGresult *handle = this->libpqApi.PQexecParams(this->conn,
                                                               sql.c_str(),
                                                               parametersCount,
                                                               types.data(),
                                                               values.data(),
                                                               lengths.data(),
                                                               formats.data(),
                                                               1);
                return this->check(handle, expectedStatus);
            }

        private:
            result check(PGresult *handle, ExecStatusType expectedStatus) const {
                result owner(this->libpqApi, handle);
                if (!handle) {
                    throw connection_error(libpq_message(this->libpqApi.PQerrorMessage(this->conn)));
                }
                const ExecStatusType status = this->libpqApi.PQresultStatus(handle);
                if (status == expectedStatus) {
                    return owner;
                }
                if (this->libpqApi.PQstatus(this->conn) == CONNECTION_BAD) {
                    throw connection_error(libpq_message(this->libpqApi.PQerrorMessage(this->conn)));
                }
                pg_error_fields fields = this->error_fields(handle);
                if (fields.message.empty()) {
                    fields.message = "unexpected result status " + std::to_string(int(status));
                }
                throw pg_error(std::move(fields));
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
