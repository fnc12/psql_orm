#pragma once

#include <cstdint>  //  std::uint32_t
#include <string>  //  std::string, std::to_string
#include <string_view>  //  std::string_view
#include <type_traits>  //  std::void_t, std::false_type, std::true_type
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
         *  The traits of the elements of an array type, void for any other type.
         */
        template<class Traits, class SFINAE = void>
        struct element_traits_of {
            using type = void;
        };

        template<class Traits>
        struct element_traits_of<Traits, std::void_t<typename Traits::element_traits>> {
            using type = typename Traits::element_traits;
        };

        /**
         *  A parameter whose type has no fixed OID (type_traits with oid 0): its OID, or for an array of such a type
         *  the OID of the element written into the array, is the one `name` has on the connection, filled in by the
         *  executor before the parameters are sent.
         */
        struct named_type_parameter {
            int index = 0;
            std::string name;
            bool element = false;
        };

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
                using element_traits = typename element_traits_of<traits>::type;
                const int index = this->size();
                this->types.push_back(traits::oid);
                if constexpr (traits::oid == 0) {
                    this->named.push_back({index, std::string(std::string_view(traits::sql_type_name)), false});
                }
                if (const auto *nonNull = nullable::value(value)) {
                    this->values.push_back(traits::to_binary(*nonNull));
                    this->nulls.push_back(false);
                    if constexpr (!std::is_void<element_traits>::value) {
                        if constexpr (element_traits::oid == 0) {
                            this->named.push_back(
                                {index, std::string(std::string_view(element_traits::sql_type_name)), true});
                        }
                    }
                } else {
                    this->values.emplace_back();
                    this->nulls.push_back(true);
                }
            }

            const std::vector<named_type_parameter> &named_types() const {
                return this->named;
            }

            void clear_named_types() {
                this->named.clear();
            }

            /**
             *  Fills in the OID of a parameter added with oid 0 (named_types).
             */
            void set_type(const named_type_parameter &parameter, Oid oid) {
                const std::size_t index = std::size_t(parameter.index);
                if (!parameter.element) {
                    this->types[index] = oid;
                    return;
                }
                std::string &value = this->values[index];
                for (std::size_t byte = 0; byte < 4; ++byte) {
                    value[array_element_oid_offset + byte] = char((std::uint32_t(oid) >> ((3 - byte) * 8)) & 0xFF);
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
            std::vector<named_type_parameter> named;
        };
    }
}
