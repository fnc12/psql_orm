#pragma once

#include <optional>  //  std::optional
#include <tuple>  //  std::tuple, std::tuple_cat
#include <type_traits>  //  std::conditional_t, std::is_same, std::integral_constant, std::disjunction,
                        //  std::conjunction
#include <utility>  //  std::declval

#include "../column_traits.hpp"
#include "../expressions/expression.hpp"
#include "../expressions/expression_type.hpp"
#include "../prepared/statements.hpp"
#include "compound.hpp"
#include "../types/nullable.hpp"
#include "select.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  The joins among the arguments of select, in the order they are written.
         */
        template<class ...Args>
        using joins_of_t = decltype(std::tuple_cat(
            std::declval<std::conditional_t<is_join<Args>::value, std::tuple<Args>, std::tuple<>>>()...));

        template<class Clauses>
        struct clauses_joins;

        template<class ...Args>
        struct clauses_joins<std::tuple<Args...>> {
            using type = joins_of_t<Args...>;
        };

        /**
         *  joins_of_t of a std::tuple of the clauses of a select.
         */
        template<class Clauses>
        using clauses_joins_t = typename clauses_joins<Clauses>::type;

        template<class O, class Joins>
        struct is_joined;

        template<class O, class ...Js>
        struct is_joined<O, std::tuple<Js...>> : std::disjunction<std::is_same<O, typename Js::object_type>...> {};

        /**
         *  Whether an outer join can leave the columns of `O` NULL: `O` is joined with LEFT or FULL JOIN, or a
         *  RIGHT or FULL JOIN comes after it (after FROM, for a table that is not joined). `Seen`: the join of `O`
         *  is behind.
         */
        template<class O, bool Joined, bool Seen, class Joins>
        struct outer_joined;

        template<class O, bool Joined, bool Seen>
        struct outer_joined<O, Joined, Seen, std::tuple<>> : std::false_type {};

        template<class O, bool Joined, bool Seen, class J, class ...Js>
        struct outer_joined<O, Joined, Seen, std::tuple<J, Js...>> {
            static constexpr bool is_this = std::is_same<O, typename J::object_type>::value;
            static constexpr bool keeps_left = J::kind == join_kind::left || J::kind == join_kind::full;
            static constexpr bool keeps_right = J::kind == join_kind::right || J::kind == join_kind::full;
            static constexpr bool value = (is_this && keeps_left) || (!is_this && keeps_right && (Seen || !Joined)) ||
                                          outer_joined<O, Joined, Seen || is_this, std::tuple<Js...>>::value;
        };

        template<class O, class Joins>
        struct is_nullable_object
            : std::integral_constant<bool, outer_joined<O, is_joined<O, Joins>::value, false, Joins>::value> {};

        /**
         *  The C++ type of a selected expression: that of expression_type, and std::optional for a column that an
         *  outer join can leave NULL. `Ctx`: the common table expressions of the statement, as of expression_type.
         */
        template<class E, class Joins, class Ctx = std::tuple<>>
        struct select_field_type {
            using type = expression_type_t<E, Ctx>;
        };

        template<class M, class Joins, class Ctx>
        struct select_field_type<column_pointer_t<M>, Joins, Ctx> {
            using field_type = member_field_type_t<M>;
            using type = std::conditional_t<!nullable_traits<field_type>::is_nullable &&
                                                is_nullable_object<member_object_type_t<M>, Joins>::value,
                                            std::optional<field_type>,
                                            field_type>;
        };

        /**
         *  The fields of a row of `select(S, ...)`: one for an expression, one per expression of columns(...).
         */
        template<class S, class Joins, class Ctx = std::tuple<>>
        struct select_fields {
            using type = std::tuple<typename select_field_type<S, Joins, Ctx>::type>;
        };

        template<class ...Es, class Joins, class Ctx>
        struct select_fields<columns_t<Es...>, Joins, Ctx> {
            using type = std::tuple<typename select_field_type<Es, Joins, Ctx>::type...>;
        };

        /**
         *  A row as select returns it: the value for an expression, a std::tuple for columns(...), even of one.
         */
        template<class S, class Joins, class Ctx = std::tuple<>>
        struct select_row {
            using type = std::tuple_element_t<0, typename select_fields<S, Joins, Ctx>::type>;
        };

        template<class ...Es, class Joins, class Ctx>
        struct select_row<columns_t<Es...>, Joins, Ctx> {
            using type = typename select_fields<columns_t<Es...>, Joins, Ctx>::type;
        };

        /**
         *  DISTINCT keeps the rows as they are.
         */
        template<class S, class Joins, class Ctx>
        struct select_fields<distinct_t<S>, Joins, Ctx> : select_fields<S, Joins, Ctx> {};

        template<class S, class Joins, class Ctx>
        struct select_row<distinct_t<S>, Joins, Ctx> : select_row<S, Joins, Ctx> {};

        /**
         *  The fields of a row of a query: those of the selected expressions of a select, of the first query of a
         *  compound, whose queries select the same C++ types.
         */
        template<class Q, class Ctx = std::tuple<>>
        struct query_fields;

        template<class S, class ...Args, class Ctx>
        struct query_fields<select_t<S, Args...>, Ctx> {
            using type = typename select_fields<S, joins_of_t<Args...>, Ctx>::type;
        };

        template<class Q, class ...Qs, class Ctx>
        struct query_fields<compound_t<Q, Qs...>, Ctx> {
            using type = typename query_fields<Q, Ctx>::type;
            static_assert(std::conjunction<std::is_same<type, typename query_fields<Qs, Ctx>::type>...>::value,
                          "the queries of a compound select select the same C++ types: cast<T>(...) where they "
                          "differ");
        };

        /**
         *  A row of a query as storage.select returns it: as select_row, of the first query for a compound.
         */
        template<class Q, class Ctx = std::tuple<>>
        struct query_row;

        template<class S, class ...Args, class Ctx>
        struct query_row<select_t<S, Args...>, Ctx> {
            using type = typename select_row<S, joins_of_t<Args...>, Ctx>::type;
        };

        template<class Q, class ...Qs, class Ctx>
        struct query_row<compound_t<Q, Qs...>, Ctx> {
            using fields_type = typename query_fields<compound_t<Q, Qs...>, Ctx>::type;
            using type = typename query_row<Q, Ctx>::type;
        };

        /**
         *  A subquery as a value: its only selected expression, std::optional as it is NULL without rows.
         */
        template<class Q, class Ctx>
        struct subquery_value_type {
            using fields_type = typename query_fields<Q, Ctx>::type;
            static_assert(std::tuple_size<fields_type>::value == 1, "a subquery as a value selects one expression");
            using field_type = std::tuple_element_t<0, fields_type>;
            using type = std::conditional_t<nullable_traits<field_type>::is_nullable,
                                            field_type,
                                            std::optional<field_type>>;
        };

        template<class S, class ...Args, class Ctx>
        struct expression_type<select_t<S, Args...>, Ctx> : subquery_value_type<select_t<S, Args...>, Ctx> {};

        template<class ...Qs, class Ctx>
        struct expression_type<compound_t<Qs...>, Ctx> : subquery_value_type<compound_t<Qs...>, Ctx> {};
    }
}
