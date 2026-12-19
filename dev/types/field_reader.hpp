#pragma once

#include <string>  //  std::string, std::to_string
#include <string_view>  //  std::string_view
#include <system_error>  //  std::system_error

#include "../libpq_api.hpp"
#include "../errors/orm_error_code.hpp"
#include "../executor/result.hpp"
#include "type_traits.hpp"
#include "nullable.hpp"

namespace psql_orm {
    namespace internal {
        /**
         *  Throws type_mismatch if result column `column` cannot be read into a field of type T. Checked once per
         *  result, before the rows. A type without a fixed OID (oid 0: an enum, an extension type) is compared with
         *  the OID its name has on the connection of the result.
         */
        template<class T>
        void check_column_type(const result &queryResult, int column, std::string_view columnName) {
            using value_type = typename nullable_traits<T>::value_type;
            using traits = type_traits<value_type>;
            const Oid oid = queryResult.column_type(column);
            const std::string_view typeName = traits::sql_type_name;
            Oid expected = traits::oid;
            bool accepted = false;
            if constexpr (traits::oid == 0) {
                expected = queryResult.type_oid(typeName);
                accepted = expected != 0 && oid == expected;
            } else {
                accepted = accepts_oid<value_type>(oid);
            }
            if (!accepted) {
                throw std::system_error(make_error_code(orm_error_code::type_mismatch),
                                        "column \"" + std::string(columnName) + "\": type OID " +
                                            std::to_string(oid) + " received, " +
                                            (expected != 0 ? std::to_string(expected) + " (" + std::string(typeName) +
                                                                 ") expected"
                                                           : "type " + std::string(typeName) +
                                                                 " expected, it is not in the database"));
            }
        }

        /**
         *  The value of a cell of a binary result as T. NULL becomes std::nullopt for std::optional<T> and throws
         *  type_mismatch for a type that cannot hold it.
         */
        template<class T>
        T read_field(const result &queryResult, int row, int column, std::string_view columnName) {
            using nullable = nullable_traits<T>;
            using value_type = typename nullable::value_type;
            if (queryResult.is_null(row, column)) {
                if constexpr (nullable::is_nullable) {
                    return nullable::make_null();
                } else {
                    throw std::system_error(make_error_code(orm_error_code::type_mismatch),
                                            "column \"" + std::string(columnName) +
                                                "\": NULL received, the C++ type is not nullable (use std::optional)");
                }
            }
            return nullable::make(type_traits<value_type>::from_binary(queryResult.value(row, column)));
        }
    }
}
