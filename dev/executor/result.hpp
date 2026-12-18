#pragma once

#include <string_view>  //  std::string_view
#include <utility>  //  std::exchange

#include "../libpq_api.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  Owns one PGresult: PQclear in the destructor, on every path, exceptions included.
         */
        class result {
        public:
            result(const libpq_api &libpqApi, PGresult *handle) : libpqApi(&libpqApi), handle(handle) {}

            result(result &&other) noexcept : libpqApi(other.libpqApi), handle(std::exchange(other.handle, nullptr)) {}

            result(const result &) = delete;
            result &operator=(const result &) = delete;
            result &operator=(result &&) = delete;

            ~result() {
                if (this->handle) {
                    this->libpqApi->PQclear(this->handle);
                }
            }

            PGresult *get() const noexcept {
                return this->handle;
            }

            int columns_count() const {
                return this->libpqApi->PQnfields(this->handle);
            }

            int rows_count() const {
                return this->libpqApi->PQntuples(this->handle);
            }

            Oid column_type(int column) const {
                return this->libpqApi->PQftype(this->handle, column);
            }

            bool is_null(int row, int column) const {
                return this->libpqApi->PQgetisnull(this->handle, row, column) != 0;
            }

            /**
             *  The value as libpq has it: binary bytes in a binary result.
             */
            std::string_view value(int row, int column) const {
                const char *data = this->libpqApi->PQgetvalue(this->handle, row, column);
                const int length = this->libpqApi->PQgetlength(this->handle, row, column);
                return std::string_view(data, std::size_t(length));
            }

        private:
            const libpq_api *libpqApi = nullptr;
            PGresult *handle = nullptr;
        };
    }
}
