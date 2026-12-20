#pragma once

#include <cstddef>  //  std::size_t
#include <optional>  //  std::optional
#include <tuple>  //  std::tuple, std::tuple_size, std::tuple_element_t
#include <type_traits>  //  std::conditional_t, std::is_same, std::is_member_object_pointer, std::conjunction

#include "../expressions/alias.hpp"
#include "../expressions/expression.hpp"
#include "../expressions/expression_type.hpp"
#include "../prepared/statements.hpp"
#include "../types/nullable.hpp"
#include "../types/type_traits.hpp"
#include "compound.hpp"
#include "cte.hpp"
#include "select.hpp"
#include "select_row.hpp"

namespace psql_orm {
    namespace internal {

        template<class T>
        struct type_is {
            using type = T;
        };

        /**
         *  The common table expression of the moniker `M` among `Ctx`, those of the with(...) of the statement.
         */
        template<class M, class Ctx>
        struct find_cte;

        template<class M>
        struct find_cte<M, std::tuple<>> {
            static_assert(always_false<M>::value,
                          "column<M>(...) names a common table expression of the with(...) of the statement");
        };

        template<class M, class C, class ...Cs>
        struct find_cte<M, std::tuple<C, Cs...>>
            : std::conditional_t<std::is_same<M, typename C::moniker_type>::value,
                                 type_is<C>,
                                 find_cte<M, std::tuple<Cs...>>> {};

        /**
         *  The query that names and types the columns of a common table expression: the first query of a compound,
         *  the one of a recursive common table expression that does not read its own rows.
         */
        template<class Q>
        struct anchor_query {
            using type = Q;
        };

        template<class Q, class ...Qs>
        struct anchor_query<compound_t<Q, Qs...>> : anchor_query<Q> {};

        /**
         *  The selected expressions of a select as a std::tuple.
         */
        template<class S>
        struct selected_tuple {
            using type = std::tuple<S>;
        };

        template<class ...Es>
        struct selected_tuple<columns_t<Es...>> {
            using type = std::tuple<Es...>;
        };

        template<class S>
        struct selected_tuple<distinct_t<S>> : selected_tuple<S> {};

        template<class C>
        using cte_anchor_t = typename anchor_query<typename C::query_type>::type;

        template<class C>
        using cte_selected_t = typename selected_tuple<typename cte_anchor_t<C>::selected_type>::type;

        /**
         *  The alias of `as<A>(...)`, void for another expression; the expression without its alias.
         */
        template<class E>
        struct alias_of {
            using type = void;
            using expression_type = E;
        };

        template<class A, class E>
        struct alias_of<as_t<A, E>> {
            using type = A;
            using expression_type = E;
        };

        /**
         *  The position of the first `T` of a std::tuple; `found`, whether there is one.
         */
        template<class T, class Tuple>
        struct index_in_tuple;

        template<class T>
        struct index_in_tuple<T, std::tuple<>> {
            static constexpr bool found = false;
            static constexpr std::size_t value = 0;
        };

        template<class T, class U, class ...Us>
        struct index_in_tuple<T, std::tuple<U, Us...>> {
            using rest = index_in_tuple<T, std::tuple<Us...>>;

            static constexpr bool found = std::is_same<T, U>::value || rest::found;
            static constexpr std::size_t value = std::is_same<T, U>::value ? 0 : 1 + rest::value;
        };

        /**
         *  The member pointer a selected expression names a column by: that of a column and of a column of a common
         *  table expression named by a member pointer, as<A>(...) of them too; void for another expression.
         */
        template<class E>
        struct selected_member {
            using type = void;
        };

        template<class M>
        struct selected_member<column_pointer_t<M>> {
            using type = M;
        };

        template<class C, class M>
        struct selected_member<cte_column_t<C, M>> {
            using type = std::conditional_t<std::is_member_object_pointer<M>::value, M, void>;
        };

        template<class A, class E>
        struct selected_member<as_t<A, E>> : selected_member<E> {};

        template<class Tuple>
        struct selected_aliases;

        template<class ...Es>
        struct selected_aliases<std::tuple<Es...>> {
            using type = std::tuple<typename alias_of<Es>::type...>;
            using members_type = std::tuple<typename selected_member<Es>::type...>;
        };

        /**
         *  The position of the column `F` of column<M>(F) in the common table expression `C`: a numeric alias
         *  counts from 1, an alias is one of cte<M>(...) or, without them, of as<A>(...) in the query, a member
         *  pointer is the first column the query selects by a member pointer of its type.
         */
        template<class C, class F>
        struct cte_column_index {
            using selected_type = cte_selected_t<C>;
            using columns_type = typename C::columns_type;

            static constexpr std::size_t compute() {
                if constexpr (std::is_member_object_pointer<F>::value) {
                    using lookup = index_in_tuple<F, typename selected_aliases<selected_type>::members_type>;
                    static_assert(lookup::found, "column<M>(&T::m): the query of M does not select &T::m");
                    return lookup::value;
                } else if constexpr (numeric_alias_value<F>::value > 0) {
                    static_assert(numeric_alias_value<F>::value <= std::tuple_size<selected_type>::value,
                                  "column<M>(n_colalias): M has fewer columns");
                    return numeric_alias_value<F>::value - 1;
                } else if constexpr (std::tuple_size<columns_type>::value > 0) {
                    using lookup = index_in_tuple<F, columns_type>;
                    static_assert(lookup::found, "column<M>(alias): the alias is not a column of cte<M>(...)");
                    return lookup::value;
                } else {
                    using lookup = index_in_tuple<F, typename selected_aliases<selected_type>::type>;
                    static_assert(lookup::found, "column<M>(alias): the query of M has no as<alias>(...)");
                    return lookup::value;
                }
            }

            static constexpr std::size_t value = compute();
        };

        /**
         *  The C++ types of the columns of a common table expression, those of its first query.
         */
        template<class C, class Ctx>
        using cte_fields_t = typename query_fields<cte_anchor_t<C>, Ctx>::type;

        template<class M, class F, class Ctx>
        struct expression_type<cte_column_t<M, F>, Ctx> {
            using cte_type = typename find_cte<M, Ctx>::type;
            using type = std::tuple_element_t<cte_column_index<cte_type, F>::value, cte_fields_t<cte_type, Ctx>>;
        };

        template<class A, class E, class Ctx>
        struct expression_type<as_t<A, E>, Ctx> : expression_type<E, Ctx> {};

        /**
         *  A column of a common table expression that an outer join can leave NULL is read as std::optional.
         */
        template<class M, class F, class Joins, class Ctx>
        struct select_field_type<cte_column_t<M, F>, Joins, Ctx> {
            using field_type = expression_type_t<cte_column_t<M, F>, Ctx>;
            using type = std::conditional_t<!nullable_traits<field_type>::is_nullable &&
                                                is_nullable_object<M, Joins>::value,
                                            std::optional<field_type>,
                                            field_type>;
        };

        template<class A, class E, class Joins, class Ctx>
        struct select_field_type<as_t<A, E>, Joins, Ctx> : select_field_type<E, Joins, Ctx> {};

        /**
         *  What with(...) is checked for when it runs: the number of the columns of cte<M>(...) is that of its
         *  query, and the queries of a compound (union_all of a recursive one) select the same C++ types.
         */
        template<class C, class Ctx>
        struct cte_check {
            using fields_type = typename query_fields<typename C::query_type, Ctx>::type;
            static constexpr std::size_t columns = std::tuple_size<typename C::columns_type>::value;
            static_assert(columns == 0 || columns == std::tuple_size<fields_type>::value,
                          "cte<M>(aliases...) names as many columns as its query selects");
            static constexpr bool value = true;
        };

        template<class W>
        struct with_check;

        template<class E, class ...CTEs>
        struct with_check<with_t<E, CTEs...>> {
            using ctes_type = std::tuple<CTEs...>;
            static constexpr bool value = std::conjunction<cte_check<CTEs, ctes_type>...>::value;
        };
    }
}
