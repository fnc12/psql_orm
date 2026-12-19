#pragma once

#include <cstdint>  //  std::int64_t
#include <optional>  //  std::optional
#include <type_traits>  //  std::is_integral, std::is_signed, std::is_same, std::integral_constant,
                        //  std::conditional_t

#include "../column_traits.hpp"
#include "../types/nullable.hpp"
#include "../types/type_traits.hpp"
#include "expression.hpp"
#include "aggregates.hpp"
#include "cast.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  The C++ type a select reads an expression as: the type of a column or a constant, `T` of cast<T>, and
         *  for an aggregate the type the server gives it. Other expressions are read through cast<T>(...).
         */
        template<class E>
        struct expression_type {
            static_assert(always_false<E>::value,
                          "the type of this expression is not known: select it as cast<T>(expression)");
        };

        template<class M>
        struct expression_type<column_pointer_t<M>> {
            using type = member_field_type_t<M>;
        };

        template<class T>
        struct expression_type<literal_t<T>> {
            using type = T;
        };

        template<class T, class E>
        struct expression_type<cast_t<T, E>> {
            using type = T;
        };

        template<class E>
        using expression_type_t = typename expression_type<E>::type;

        /**
         *  The type of the argument of an aggregate without std::optional: aggregates skip NULL.
         */
        template<class E>
        using aggregated_type_t = typename nullable_traits<expression_type_t<E>>::value_type;

        template<class T>
        struct is_small_integer
            : std::integral_constant<bool, std::is_integral<T>::value && std::is_signed<T>::value &&
                                               !std::is_same<T, bool>::value && sizeof(T) <= 4> {};

        template<class E, class F>
        struct expression_type<aggregate_t<count_function, E, F>> {
            using type = std::int64_t;
        };

        template<class E, class F>
        struct expression_type<aggregate_t<sum_function, E, F>> {
            using value_type = aggregated_type_t<E>;
            static_assert(!std::is_same<value_type, std::int64_t>::value,
                          "sum of a bigint is numeric in PostgreSQL: select it as "
                          "cast<std::optional<int64_t>>(sum(...))");
            static_assert(is_small_integer<value_type>::value || std::is_same<value_type, std::int64_t>::value ||
                              std::is_same<value_type, float>::value || std::is_same<value_type, double>::value,
                          "sum(...) takes smallint, integer, bigint, real or double precision");
            using type =
                std::optional<std::conditional_t<is_small_integer<value_type>::value, std::int64_t, value_type>>;
        };

        template<class E, class F>
        struct expression_type<aggregate_t<avg_function, E, F>> {
            using value_type = aggregated_type_t<E>;
            static_assert(!std::is_integral<value_type>::value,
                          "avg of an integer is numeric in PostgreSQL: select it as "
                          "cast<std::optional<double>>(avg(...))");
            static_assert(is_small_integer<value_type>::value || std::is_same<value_type, std::int64_t>::value ||
                              std::is_same<value_type, float>::value || std::is_same<value_type, double>::value,
                          "avg(...) takes smallint, integer, bigint, real or double precision");
            using type = std::optional<double>;
        };

        template<class E, class F>
        struct expression_type<aggregate_t<min_function, E, F>> {
            using type = std::optional<aggregated_type_t<E>>;
        };

        template<class E, class F>
        struct expression_type<aggregate_t<max_function, E, F>> {
            using type = std::optional<aggregated_type_t<E>>;
        };
    }
}
