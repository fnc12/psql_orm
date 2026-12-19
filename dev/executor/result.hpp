#pragma once

#include <string_view>  //  std::string_view
#include <utility>  //  std::exchange

#include "../libpq_api.hpp"
#include "type_oids.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  Owns one PGresult: PQclear in the destructor, on every path, exceptions included. `types` are the OIDs of
         *  the types without a fixed one on the connection of the result, nullptr when there are none.
         */
        class result {
        public:
            result(const libpq_api &libpqApi, PGresult *handle, const type_oids *types = nullptr) :
                libpqApi(&libpqApi), handle(handle), types(types) {}

            result(result &&other) noexcept :
                libpqApi(other.libpqApi), handle(std::exchange(other.handle, nullptr)), types(other.types) {}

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

            /**
             *  The OID of the type `sqlTypeName` on the connection of the result, 0 if it has none.
             */
            Oid type_oid(std::string_view sqlTypeName) const {
                if (!this->types) {
                    return 0;
                }
                const auto found = this->types->find(sqlTypeName);
                return found != this->types->end() ? found->second : 0;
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
            const type_oids *types = nullptr;
        };
    }
}
