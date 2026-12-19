#pragma once

#include <string_view>  //  std::string_view
#include <type_traits>  //  std::is_same
#include <utility>  //  std::move

#include "expression.hpp"
#include "../statements/conditions.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  The argument of `count(*)`.
         */
        struct star_t {};

        /**
         *  No `FILTER (WHERE ...)` after an aggregate.
         */
        struct no_filter_t {};

        /**
         *  The aggregate functions: what each returns is decided by expression_type from the function and the type
         *  of its argument, as the server decides it.
         */
        struct count_function {
            static constexpr std::string_view name = "count";
        };

        struct sum_function {
            static constexpr std::string_view name = "sum";
        };

        struct avg_function {
            static constexpr std::string_view name = "avg";
        };

        struct min_function {
            static constexpr std::string_view name = "min";
        };

        struct max_function {
            static constexpr std::string_view name = "max";
        };

        /**
         *  `name(argument) [FILTER (WHERE condition)]` of an aggregate function `Function`.
         */
        template<class Function, class E, class F = no_filter_t>
        struct aggregate_t : expression_tag, condition_methods<aggregate_t<Function, E, F>> {
            using function_type = Function;
            using argument_type = E;
            using filter_type = F;

            explicit aggregate_t(E argument, F filter = {}) :
            argument(std::move(argument)), filter_condition(std::move(filter)) {}

            /**
             *  `count(*) FILTER (WHERE "users"."visits" > $1)`: only the rows of the condition are aggregated.
             */
            template<class C>
            aggregate_t<Function, E, where_t<C>> filter(where_t<C> condition) const {
                static_assert(std::is_same<F, no_filter_t>::value, "one filter(where(...)) for an aggregate");
                return aggregate_t<Function, E, where_t<C>>(this->argument, std::move(condition));
            }

            E argument;
            F filter_condition;
        };
    }

    /**
     *  `count(*)`: the number of rows, a bigint.
     */
    inline internal::aggregate_t<internal::count_function, internal::star_t> count() {
        return internal::aggregate_t<internal::count_function, internal::star_t>(internal::star_t{});
    }

    /**
     *  `count(expression)`: the number of rows where it is not NULL, a bigint.
     */
    template<class E>
    internal::aggregate_t<internal::count_function, internal::operand_t<E>> count(E expression) {
        return internal::aggregate_t<internal::count_function, internal::operand_t<E>>(
            internal::make_operand(std::move(expression)));
    }

    /**
     *  `sum(expression)`: bigint for smallint and integer, the type itself for real and double precision; NULL
     *  when no row is aggregated.
     */
    template<class E>
    internal::aggregate_t<internal::sum_function, internal::operand_t<E>> sum(E expression) {
        return internal::aggregate_t<internal::sum_function, internal::operand_t<E>>(
            internal::make_operand(std::move(expression)));
    }

    /**
     *  `avg(expression)`: double precision for real and double precision; NULL when no row is aggregated.
     */
    template<class E>
    internal::aggregate_t<internal::avg_function, internal::operand_t<E>> avg(E expression) {
        return internal::aggregate_t<internal::avg_function, internal::operand_t<E>>(
            internal::make_operand(std::move(expression)));
    }

    /**
     *  `min(expression)`: the smallest value, of the type of the expression; NULL when no row is aggregated.
     */
    template<class E>
    internal::aggregate_t<internal::min_function, internal::operand_t<E>> min(E expression) {
        return internal::aggregate_t<internal::min_function, internal::operand_t<E>>(
            internal::make_operand(std::move(expression)));
    }

    template<class E>
    internal::aggregate_t<internal::max_function, internal::operand_t<E>> max(E expression) {
        return internal::aggregate_t<internal::max_function, internal::operand_t<E>>(
            internal::make_operand(std::move(expression)));
    }
}
