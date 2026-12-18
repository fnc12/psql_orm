#pragma once

#include <string>  //  std::string, std::to_string
#include <string_view>  //  std::string_view
#include <system_error>  //  std::system_error
#include <type_traits>  //  std::void_t, std::false_type, std::true_type
#include <utility>  //  std::declval

#include "../libpq_api.hpp"
#include "../errors/orm_error_code.hpp"
#include "../executor/result.hpp"
#include "type_traits.hpp"
#include "nullable.hpp"

namespace psql_orm {
    namespace internal {
        template<class Traits, class SFINAE = void>
        struct has_accepts : std::false_type {};

        template<class Traits>
        struct has_accepts<Traits, std::void_t<decltype(Traits::accepts(std::declval<Oid>()))>> : std::true_type {};

        template<class T>
        bool accepts_oid(Oid oid) {
            using traits = type_traits<T>;
            if constexpr (has_accepts<traits>::value) {
                return traits::accepts(oid);
            } else {
                return oid == traits::oid;
            }
        }

        /**
         *  Throws type_mismatch if result column `column` cannot be read into a field of type T. Checked once per
         *  result, before the rows.
         */
        template<class T>
        void check_column_type(const result &queryResult, int column, std::string_view columnName) {
            using value_type = typename nullable_traits<T>::value_type;
            const Oid oid = queryResult.column_type(column);
            if (!accepts_oid<value_type>(oid)) {
                throw std::system_error(make_error_code(orm_error_code::type_mismatch),
                                        "column \"" + std::string(columnName) + "\": type OID " +
                                            std::to_string(oid) + " received, " +
                                            std::to_string(type_traits<value_type>::oid) + " (" +
                                            std::string(type_traits<value_type>::sql_type_name) + ") expected");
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
