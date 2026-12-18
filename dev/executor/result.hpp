#pragma once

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

        private:
            const libpq_api *libpqApi = nullptr;
            PGresult *handle = nullptr;
        };
    }
}
