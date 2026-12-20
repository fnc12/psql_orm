#pragma once

#include <cstdint>  //  std::int64_t, std::int32_t
#include <optional>  //  std::optional
#include <tuple>  //  std::tuple
#include <type_traits>  //  std::is_integral, std::is_signed, std::is_same, std::is_floating_point,
                        //  std::integral_constant, std::conditional_t

#include "../column_traits.hpp"
#include "../types/nullable.hpp"
#include "../types/type_traits.hpp"
#include "../types/numeric.hpp"
#include "expression.hpp"
#include "aggregates.hpp"
#include "cast.hpp"
#include "exists.hpp"
#include "window.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  The C++ type a select reads an expression as: the type of a column or a constant, `T` of cast<T>, and
         *  for an aggregate the type the server gives it. Other expressions are read through cast<T>(...). `Ctx`:
         *  the std::tuple of the common table expressions of the statement, which give the types of their columns.
         */
        template<class E, class Ctx = std::tuple<>>
        struct expression_type {
            static_assert(always_false<E>::value,
                          "the type of this expression is not known: select it as cast<T>(expression)");
        };

        template<class M, class Ctx>
        struct expression_type<column_pointer_t<M>, Ctx> {
            using type = member_field_type_t<M>;
        };

        template<class T, class Ctx>
        struct expression_type<literal_t<T>, Ctx> {
            using type = T;
        };

        template<class T, class E, class Ctx>
        struct expression_type<cast_t<T, E>, Ctx> {
            using type = T;
        };

        template<class Q, class Ctx>
        struct expression_type<exists_t<Q>, Ctx> {
            using type = bool;
        };

        /**
         *  The argument of `count(DISTINCT ...)`, of the type of its expression.
         */
        template<class E, class Ctx>
        struct expression_type<distinct_t<E>, Ctx> : expression_type<E, Ctx> {};

        template<class E, class Ctx = std::tuple<>>
        using expression_type_t = typename expression_type<E, Ctx>::type;

        /**
         *  The type of the argument of an aggregate without std::optional: aggregates skip NULL.
         */
        template<class E, class Ctx = std::tuple<>>
        using aggregated_type_t = typename nullable_traits<expression_type_t<E, Ctx>>::value_type;

        template<class T>
        struct is_small_integer
            : std::integral_constant<bool, std::is_integral<T>::value && std::is_signed<T>::value &&
                                               !std::is_same<T, bool>::value && sizeof(T) <= 4> {};

        template<class E, class F, class Ctx>
        struct expression_type<aggregate_t<count_function, E, F>, Ctx> {
            using type = std::int64_t;
        };

        /**
         *  The types sum(...) and avg(...) take: the integers, numeric, real and double precision.
         */
        template<class T>
        struct is_summable
            : std::integral_constant<bool, is_small_integer<T>::value || std::is_same<T, std::int64_t>::value ||
                                               std::is_same<T, numeric>::value || std::is_same<T, float>::value ||
                                               std::is_same<T, double>::value> {};

        /**
         *  sum of smallint and integer is bigint, of bigint and numeric numeric, of real and double precision the
         *  type itself.
         */
        template<class E, class F, class Ctx>
        struct expression_type<aggregate_t<sum_function, E, F>, Ctx> {
            using value_type = aggregated_type_t<E, Ctx>;
            static_assert(is_summable<value_type>::value,
                          "sum(...) takes smallint, integer, bigint, numeric, real or double precision");
            using sum_type = std::conditional_t<std::is_same<value_type, std::int64_t>::value, numeric, value_type>;
            using type =
                std::optional<std::conditional_t<is_small_integer<value_type>::value, std::int64_t, sum_type>>;
        };

        /**
         *  avg of the integers and numeric is numeric, of real and double precision double precision.
         */
        template<class E, class F, class Ctx>
        struct expression_type<aggregate_t<avg_function, E, F>, Ctx> {
            using value_type = aggregated_type_t<E, Ctx>;
            static_assert(is_summable<value_type>::value,
                          "avg(...) takes smallint, integer, bigint, numeric, real or double precision");
            using type =
                std::optional<std::conditional_t<std::is_floating_point<value_type>::value, double, numeric>>;
        };

        template<class E, class F, class Ctx>
        struct expression_type<aggregate_t<min_function, E, F>, Ctx> {
            using type = std::optional<aggregated_type_t<E, Ctx>>;
        };

        template<class E, class F, class Ctx>
        struct expression_type<aggregate_t<max_function, E, F>, Ctx> {
            using type = std::optional<aggregated_type_t<E, Ctx>>;
        };

        /**
         *  What a window function returns: bigint for the numbers and ranks, double precision for the relative
         *  ranks, integer for ntile, the type of the value as std::optional for those that read a value of
         *  another row.
         */
        template<class Ctx, class Function, class ...Args>
        struct window_function_type;

        template<class Ctx>
        struct window_function_type<Ctx, row_number_function> {
            using type = std::int64_t;
        };

        template<class Ctx>
        struct window_function_type<Ctx, rank_function> {
            using type = std::int64_t;
        };

        template<class Ctx>
        struct window_function_type<Ctx, dense_rank_function> {
            using type = std::int64_t;
        };

        template<class Ctx>
        struct window_function_type<Ctx, percent_rank_function> {
            using type = double;
        };

        template<class Ctx>
        struct window_function_type<Ctx, cume_dist_function> {
            using type = double;
        };

        template<class Ctx, class N>
        struct window_function_type<Ctx, ntile_function, N> {
            using type = std::int32_t;
        };

        template<class Ctx, class E, class ...Rest>
        struct window_function_type<Ctx, lag_function, E, Rest...> {
            using type = std::optional<aggregated_type_t<E, Ctx>>;
        };

        template<class Ctx, class E, class ...Rest>
        struct window_function_type<Ctx, lead_function, E, Rest...> : window_function_type<Ctx, lag_function, E> {};

        template<class Ctx, class E>
        struct window_function_type<Ctx, first_value_function, E> : window_function_type<Ctx, lag_function, E> {};

        template<class Ctx, class E>
        struct window_function_type<Ctx, last_value_function, E> : window_function_type<Ctx, lag_function, E> {};

        template<class Ctx, class E, class N>
        struct window_function_type<Ctx, nth_value_function, E, N> : window_function_type<Ctx, lag_function, E> {};

        template<class Ctx, class Function, class ...Args, class ...OverArgs>
        struct expression_type<over_t<window_function_t<Function, Args...>, OverArgs...>, Ctx>
            : window_function_type<Ctx, Function, Args...> {};

        /**
         *  An aggregate over a window is of the type of the aggregate.
         */
        template<class Ctx, class Function, class E, class F, class ...OverArgs>
        struct expression_type<over_t<aggregate_t<Function, E, F>, OverArgs...>, Ctx>
            : expression_type<aggregate_t<Function, E, F>, Ctx> {};
    }
}
