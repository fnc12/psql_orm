#pragma once

#include <string>  //  std::string, std::to_string
#include <utility>  //  std::move
#include <vector>  //  std::vector

#include "../libpq_api.hpp"
#include "../types/type_traits.hpp"
#include "../types/nullable.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  `$n`, the placeholder of the n-th parameter.
         */
        inline std::string parameter_placeholder(int number) {
            return "$" + std::to_string(number);
        }

        /**
         *  Values of $1, $2, ... in the order they are added, each with the OID of its type and in the binary format
         *  (D7, D8). A NULL keeps the OID of the C++ type, so the server never has to guess it.
         */
        class parameters {
        public:
            template<class T>
            void add(const T &value) {
                using nullable = nullable_traits<T>;
                using traits = type_traits<typename nullable::value_type>;
                this->types.push_back(traits::oid);
                if (const auto *nonNull = nullable::value(value)) {
                    this->values.push_back(traits::to_binary(*nonNull));
                    this->nulls.push_back(false);
                } else {
                    this->values.emplace_back();
                    this->nulls.push_back(true);
                }
            }

            int size() const {
                return int(this->types.size());
            }

            const std::vector<Oid> &oids() const {
                return this->types;
            }

            const std::string &value(int index) const {
                return this->values[std::size_t(index)];
            }

            bool is_null(int index) const {
                return this->nulls[std::size_t(index)];
            }

        private:
            std::vector<Oid> types;
            std::vector<std::string> values;
            std::vector<bool> nulls;
        };
    }
}
