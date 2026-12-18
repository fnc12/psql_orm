#pragma once

#include <cmath>  //  std::ldexp, std::isnan, std::isinf, std::fabs
#include <limits>  //  std::numeric_limits
#include <string>  //  std::string, std::to_string
#include <string_view>  //  std::string_view
#include <system_error>  //  std::system_error
#include <type_traits>  //  std::is_arithmetic, std::is_integral, std::is_floating_point, std::is_signed, std::is_same

#include "../errors/orm_error_code.hpp"
#include "type_traits.hpp"
#include "nullable.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  Whether `id` survives the conversion to T unchanged: the same value, the same sign. Both are arithmetic and
         *  a fractional `id` with an integral T never gets here.
         */
        template<class T, class Id>
        bool fits_exactly(Id id) {
            if constexpr (std::is_same<T, Id>::value) {
                return true;
            } else if constexpr (std::is_same<T, bool>::value) {
                return id == Id(0) || id == Id(1);
            } else if constexpr (std::is_same<Id, bool>::value) {
                return true;
            } else if constexpr (std::is_integral<T>::value) {
                const T value = T(id);
                if (Id(value) != id) {
                    return false;
                }
                if constexpr (std::is_signed<Id>::value && !std::is_signed<T>::value) {
                    return !(id < 0);
                } else if constexpr (!std::is_signed<Id>::value && std::is_signed<T>::value) {
                    return !(value < 0);
                } else {
                    return true;
                }
            } else if constexpr (std::is_integral<Id>::value) {
                if constexpr (std::numeric_limits<Id>::digits <= std::numeric_limits<T>::digits) {
                    return true;
                } else {
                    //  rounding may carry the value to 2^digits, which Id cannot hold
                    const T value = T(id);
                    return value < std::ldexp(T(1), std::numeric_limits<Id>::digits) && Id(value) == id;
                }
            } else {
                if (std::isnan(id) || std::isinf(id)) {
                    return true;
                }
                return std::fabs(id) <= std::numeric_limits<T>::max() && Id(T(id)) == id;
            }
        }

        /**
         *  The id passed to get or remove as the C++ type of its primary key column (the value type of a
         *  std::optional column). An integral or floating point id that the column type cannot hold exactly throws
         *  std::system_error with orm_error_code::primary_key_out_of_range before anything reaches the server, as a
         *  narrowed id would select or delete another row. A fractional id for an integral column does not compile.
         */
        template<class Field, class Id>
        typename nullable_traits<Field>::value_type primary_key_value(const Id &id, std::string_view columnName) {
            using value_type = typename nullable_traits<Field>::value_type;
            if constexpr (std::is_arithmetic<value_type>::value && std::is_arithmetic<Id>::value) {
                static_assert(!(std::is_integral<value_type>::value && std::is_floating_point<Id>::value),
                              "a fractional id for an integral primary key column");
                if (!fits_exactly<value_type>(id)) {
                    throw std::system_error(make_error_code(orm_error_code::primary_key_out_of_range),
                                            "column \"" + std::string(columnName) + "\": " + std::to_string(id) +
                                                " does not fit " + std::string(type_traits<value_type>::sql_type_name));
                }
                return value_type(id);
            } else {
                return value_type(id);
            }
        }
    }
}
