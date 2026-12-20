#pragma once

#include <cstddef>  //  std::size_t
#include <string>  //  std::string
#include <tuple>  //  std::tuple, std::tuple_size
#include <type_traits>  //  std::false_type, std::true_type, std::is_member_object_pointer, std::is_same,
                        //  std::conjunction, std::disjunction, std::integral_constant
#include <utility>  //  std::move, std::make_index_sequence

#include "../expressions/alias.hpp"
#include "../expressions/expression.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  The name of a common table expression: what `with(...)` defines and its statement reads like a table,
         *  `from<cnt>()`, `column<cnt>(colalias_a{})`. Made by `1_ctealias` and, in C++20, `"cnt"_cte`.
         */
        template<char A, char ...X>
        struct cte_moniker {
            static std::string get() {
                return {A, X...};
            }

            /**
             *  `cnt(colalias_a{}).as(select(...))`, cte<cnt>(colalias_a{}).as(select(...)).
             */
            template<class ...Cols>
            auto operator()(Cols ...columns) const;
        };

        template<class T>
        struct is_cte_moniker : std::false_type {};

        template<char A, char ...X>
        struct is_cte_moniker<cte_moniker<A, X...>> : std::true_type {};

        /**
         *  `"cnt"."a"`, a column of the common table expression `M`: `F` is a column alias (a numeric one is the
         *  position of the column, from 1) or a member pointer that the query of the common table expression selects.
         */
        template<class M, class F>
        struct cte_column_t : expression_tag, condition_methods<cte_column_t<M, F>> {
            using moniker_type = M;
            using field_type = F;

            explicit cte_column_t(F field) : field(std::move(field)) {}

            F field;
        };

        template<class T>
        struct is_cte_column : std::false_type {};

        template<class M, class F>
        struct is_cte_column<cte_column_t<M, F>> : std::true_type {};

        /**
         *  `"cnt"("a", "b") AS (query)`: `Cols`, a std::tuple of the column aliases given to cte<M>(...), empty
         *  when the columns are named by the query.
         */
        template<class M, class Cols, class Q>
        struct common_table_expression {
            using moniker_type = M;
            using columns_type = Cols;
            using query_type = Q;

            Q query;
        };

        template<class T>
        struct is_common_table_expression : std::false_type {};

        template<class M, class Cols, class Q>
        struct is_common_table_expression<common_table_expression<M, Cols, Q>> : std::true_type {};

        /**
         *  What cte<M>(...) gives: the name and the columns of a common table expression without its query yet.
         */
        template<class M, class ...Cols>
        struct cte_builder {
            /**
             *  `cte<cnt>(colalias_a{}).as(select(1))`: the query of the common table expression, a select or a
             *  compound select, union_all(...) of a recursive one.
             */
            template<class Q>
            common_table_expression<M, std::tuple<Cols...>, Q> as(Q query) const {
                static_assert(is_subquery<Q>::value,
                              "a common table expression is a query: select(...), union_all(...), ...");
                return {std::move(query)};
            }
        };

        template<char A, char ...X>
        template<class ...Cols>
        auto cte_moniker<A, X...>::operator()(Cols ...) const {
            static_assert(std::conjunction<is_column_alias<Cols>...>::value,
                          "the columns of a common table expression are column aliases: cte<M>(colalias_a{})");
            return cte_builder<cte_moniker, Cols...>{};
        }

        /**
         *  `WITH [RECURSIVE] "a" AS (...), "b" AS (...) query`.
         */
        template<class E, class ...CTEs>
        struct with_t {
            using expression_type = E;
            using ctes_type = std::tuple<CTEs...>;

            bool recursive;
            ctes_type ctes;
            E expression;
        };

        template<class T>
        struct is_with : std::false_type {};

        template<class E, class ...CTEs>
        struct is_with<with_t<E, CTEs...>> : std::true_type {};

        template<class E, class ...CTEs>
        with_t<E, CTEs...> make_with(bool recursive, std::tuple<CTEs...> ctes, E expression) {
            static_assert(sizeof...(CTEs) > 0, "with(...) takes a common table expression or a std::tuple of them");
            static_assert(std::conjunction<is_common_table_expression<CTEs>...>::value,
                          "with(...) takes common table expressions: cte<M>().as(select(...))");
            static_assert(is_subquery<E>::value,
                          "the statement of with(...) is a query: select(...), union_(...), ...");
            return {recursive, std::move(ctes), std::move(expression)};
        }

        template<class T>
        struct ctes_tuple {
            using type = std::tuple<T>;

            static type make(T cte) {
                return type(std::move(cte));
            }
        };

        template<class ...CTEs>
        struct ctes_tuple<std::tuple<CTEs...>> {
            using type = std::tuple<CTEs...>;

            static type make(type ctes) {
                return ctes;
            }
        };
    }

    /**
     *  A common table expression named `M`: `cte<cnt>().as(select(...))` takes the names of its columns from the
     *  query (a member pointer the name of its column, as<A>(...) the alias, anything else its position);
     *  `cte<cnt>(colalias_a{}, colalias_b{})` names them.
     */
    template<class M, class ...Cols>
    internal::cte_builder<M, Cols...> cte(Cols ...) {
        static_assert(internal::is_cte_moniker<M>::value,
                      "cte<M>(...) takes a moniker: using cnt = decltype(1_ctealias)");
        static_assert(std::conjunction<internal::is_column_alias<Cols>...>::value,
                      "the columns of a common table expression are column aliases: cte<M>(colalias_a{})");
        return {};
    }

    /**
     *  A column of the common table expression `M`, in the statement of with(...): `column<cnt>(colalias_a{})`,
     *  `column<cnt>(1_colalias)` (the first column), `column<cnt>(&User::id)` (the column the query of `cnt`
     *  selected as &User::id).
     */
    template<class M, class F>
    internal::cte_column_t<M, F> column(F field) {
        static_assert(internal::is_cte_moniker<M>::value, "column<M>(...) names a column of a common table expression");
        static_assert(internal::is_column_alias<F>::value || std::is_member_object_pointer<F>::value,
                      "column<M>(...) takes a column alias or a member pointer");
        return internal::cte_column_t<M, F>(std::move(field));
    }

    /**
     *  `cnt{}->*colalias_a{}`, column<cnt>(colalias_a{}).
     */
    template<char A, char ...X, class F>
    internal::cte_column_t<internal::cte_moniker<A, X...>, F> operator->*(const internal::cte_moniker<A, X...> &,
                                                                         F field) {
        return column<internal::cte_moniker<A, X...>>(std::move(field));
    }

    /**
     *  `WITH "cnt" AS (...) query`: `storage.with(cte<cnt>().as(select(...)), select(column<cnt>(...)))`; several
     *  common table expressions in a std::tuple, `with(std::make_tuple(cte<a>().as(...), cte<b>().as(...)), ...)`.
     */
    template<class C, class E>
    auto with(C ctes, E expression) {
        return internal::make_with(false, internal::ctes_tuple<C>::make(std::move(ctes)), std::move(expression));
    }

    /**
     *  `WITH RECURSIVE`: a common table expression reads its own rows, `cte<cnt>(colalias_a{}).as(union_all(
     *  select(1), select(cast<int>(column<cnt>(colalias_a{}) + 1), where(column<cnt>(colalias_a{}) < 10))))`.
     */
    template<class C, class E>
    auto with_recursive(C ctes, E expression) {
        return internal::make_with(true, internal::ctes_tuple<C>::make(std::move(ctes)), std::move(expression));
    }

    inline namespace literals {
        /**
         *  `1_ctealias`, the moniker "1" of a common table expression: `using cnt = decltype(1_ctealias);`.
         */
        template<char ...Chars>
        internal::cte_moniker<Chars...> operator""_ctealias() {
            return {};
        }

#if __cpp_nontype_template_args >= 201911L
        /**
         *  `"cnt"_cte`, the moniker "cnt" (C++20): `constexpr auto cnt = "cnt"_cte;`, `cnt().as(...)`,
         *  `cnt->*colalias_a{}`.
         */
        template<internal::cstring_literal name>
        constexpr auto operator""_cte() {
            return internal::explode_into<internal::cte_moniker, name>(std::make_index_sequence<name.size()>{});
        }
#endif
    }
}
