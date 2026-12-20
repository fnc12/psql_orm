#pragma once

#include <string_view>  //  std::string_view
#include <tuple>  //  std::tuple
#include <type_traits>  //  std::false_type, std::true_type, std::is_member_object_pointer, std::is_same,
                        //  std::conjunction
#include <utility>  //  std::move, std::declval

#include "../expressions/expression.hpp"
#include "../expressions/window.hpp"
#include "conditions.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  The selected expressions of `select(columns(...))`: a row is a std::tuple of them, in this order.
         */
        template<class ...Es>
        struct columns_t {
            using expressions_type = std::tuple<Es...>;

            expressions_type expressions;
        };

        template<class T>
        struct is_columns : std::false_type {};

        template<class ...Es>
        struct is_columns<columns_t<Es...>> : std::true_type {};

        /**
         *  `DISTINCT expression`: the selected expressions of `SELECT DISTINCT`, or the argument of an aggregate,
         *  `count(DISTINCT ...)`.
         */
        template<class E>
        struct distinct_t {
            using expression_type = E;

            E expression;
        };

        template<class T>
        struct is_distinct : std::false_type {};

        template<class E>
        struct is_distinct<distinct_t<E>> : std::true_type {};

        /**
         *  The selected expressions without DISTINCT.
         */
        template<class S>
        struct undistinct {
            using type = S;
        };

        template<class S>
        struct undistinct<distinct_t<S>> {
            using type = S;
        };

        template<class S>
        using undistinct_t = typename undistinct<S>::type;

        /**
         *  What select takes as its first argument: columns(...) and distinct(...) as they are, anything else as an
         *  operand.
         */
        template<class S>
        auto make_selected(S selected) {
            if constexpr (is_columns<S>::value || is_distinct<S>::value) {
                return selected;
            } else {
                return make_operand(std::move(selected));
            }
        }

        template<class S>
        using selected_t = decltype(make_selected(std::declval<S>()));

        /**
         *  `FROM "a", "b"`: the tables of the objects, in this order.
         */
        template<class ...Os>
        struct from_t {
            using objects_type = std::tuple<Os...>;
        };

        /**
         *  `ON condition` of a join.
         */
        template<class E>
        struct on_t {
            using expression_type = E;

            E expression;
        };

        /**
         *  `USING ("a")`: a column of the same name in both tables, the member pointer naming it in the joined one.
         */
        template<class ...Ms>
        struct using_t {
            using members_type = std::tuple<Ms...>;

            members_type members;
        };

        template<class T>
        struct is_using : std::false_type {};

        template<class ...Ms>
        struct is_using<using_t<Ms...>> : std::true_type {};

        /**
         *  No constraint: `CROSS JOIN`.
         */
        struct no_join_constraint_t {};

        template<class T>
        struct is_join_constraint : std::false_type {};

        template<class E>
        struct is_join_constraint<on_t<E>> : std::true_type {};

        template<class ...Ms>
        struct is_join_constraint<using_t<Ms...>> : std::true_type {};

        enum class join_kind {
            inner,
            left,
            right,
            full,
            cross,
        };

        /**
         *  `[INNER | LEFT | RIGHT | FULL | CROSS] JOIN "table" [ON ... | USING (...)]`.
         */
        template<join_kind Kind, class O, class C>
        struct join_t {
            using object_type = O;
            using constraint_type = C;
            static constexpr join_kind kind = Kind;

            C constraint;
        };

        /**
         *  No `HAVING` after `GROUP BY`.
         */
        struct no_having_t {};

        /**
         *  `GROUP BY a, b [HAVING condition]`.
         */
        template<class H, class ...Es>
        struct group_by_t {
            using expressions_type = std::tuple<Es...>;
            using having_type = H;

            /**
             *  `group_by(&User::departmentId).having(count() > 3)`: only the groups of the condition.
             */
            template<class C>
            group_by_t<operand_t<C>, Es...> having(C condition) const {
                static_assert(std::is_same<H, no_having_t>::value,
                              "one having(...): join the conditions with && or ||");
                return {this->expressions, make_operand(std::move(condition))};
            }

            expressions_type expressions;
            H having_condition;
        };

        /**
         *  What a clause of select is besides the conditions of get_all; FROM and GROUP BY are taken once, joins
         *  any number of times, in the order they are written.
         */
        template<class T>
        struct select_clause_traits {
            static constexpr bool is_clause = false;
            static constexpr int froms = 0;
            static constexpr int group_bys = 0;
        };

        template<class ...Os>
        struct select_clause_traits<from_t<Os...>> {
            static constexpr bool is_clause = true;
            static constexpr int froms = 1;
            static constexpr int group_bys = 0;
        };

        template<join_kind Kind, class O, class C>
        struct select_clause_traits<join_t<Kind, O, C>> {
            static constexpr bool is_clause = true;
            static constexpr int froms = 0;
            static constexpr int group_bys = 0;
        };

        template<class H, class ...Es>
        struct select_clause_traits<group_by_t<H, Es...>> {
            static constexpr bool is_clause = true;
            static constexpr int froms = 0;
            static constexpr int group_bys = 1;
        };

        /**
         *  `DISTINCT ON (a, b)` of a select: the first row of each group of rows equal in these expressions, the
         *  first as order_by sorts them.
         */
        template<class ...Es>
        struct distinct_on_t {
            using expressions_type = std::tuple<Es...>;

            expressions_type expressions;
        };

        template<class ...Es>
        struct select_clause_traits<distinct_on_t<Es...>> {
            static constexpr bool is_clause = true;
            static constexpr int froms = 0;
            static constexpr int group_bys = 0;
        };

        template<class T>
        struct is_distinct_on : std::false_type {};

        template<class ...Es>
        struct is_distinct_on<distinct_on_t<Es...>> : std::true_type {};

        template<class ...Args>
        struct select_clause_traits<window_defn_t<Args...>> {
            static constexpr bool is_clause = true;
            static constexpr int froms = 0;
            static constexpr int group_bys = 0;
        };

        template<class T>
        struct is_join : std::false_type {};

        template<join_kind Kind, class O, class C>
        struct is_join<join_t<Kind, O, C>> : std::true_type {};

        /**
         *  The sums over the arguments of select, as conditions_check (recursion, not a fold, for Visual Studio
         *  2017).
         */
        template<class ...Args>
        struct select_check {
            static constexpr bool all_clauses = true;
            static constexpr int froms = 0;
            static constexpr int group_bys = 0;
            static constexpr int joins = 0;
            static constexpr int distinct_ons = 0;
        };

        template<class A, class ...Args>
        struct select_check<A, Args...> {
            using rest = select_check<Args...>;
            using traits = select_clause_traits<A>;

            static constexpr bool all_clauses =
                (traits::is_clause || condition_traits<A>::is_condition) && rest::all_clauses;
            static constexpr int froms = traits::froms + rest::froms;
            static constexpr int group_bys = traits::group_bys + rest::group_bys;
            static constexpr int joins = (is_join<A>::value ? 1 : 0) + rest::joins;
            static constexpr int distinct_ons = (is_distinct_on<A>::value ? 1 : 0) + rest::distinct_ons;
        };
    }

    /**
     *  The expressions of a select whose rows are tuples: `columns(&User::id, lower(&User::email), count())`.
     */
    template<class ...Es>
    internal::columns_t<internal::operand_t<Es>...> columns(Es ...expressions) {
        return {{internal::make_operand(std::move(expressions))...}};
    }

    /**
     *  `SELECT DISTINCT`: `select(distinct(&User::name))`, `select(distinct(columns(&User::name,
     *  &User::departmentId)))`, the rows without repeats; `count(distinct(&User::name))`, `count(DISTINCT ...)`.
     */
    template<class E>
    internal::distinct_t<internal::selected_t<E>> distinct(E expression) {
        return {internal::make_selected(std::move(expression))};
    }

    /**
     *  `SELECT DISTINCT ON (a, b)`: a clause of select, the first row of each group of rows equal in the
     *  expressions, which order_by begins with: `select(columns(&User::departmentId, &User::name),
     *  distinct_on(&User::departmentId), multi_order_by(order_by(&User::departmentId),
     *  order_by(&User::visits).desc()))`, the most active user of each department.
     */
    template<class E, class ...Es>
    internal::distinct_on_t<internal::operand_t<E>, internal::operand_t<Es>...> distinct_on(E expression,
                                                                                          Es ...expressions) {
        return {{internal::make_operand(std::move(expression)), internal::make_operand(std::move(expressions))...}};
    }

    /**
     *  `FROM "users"`: needed when no selected column names the table, as in `select(count(), from<User>())`;
     *  without it the tables are those of the columns in the select that are not joined.
     */
    template<class O, class ...Os>
    internal::from_t<O, Os...> from() {
        return {};
    }

    /**
     *  `ON condition` of a join: `inner_join<Department>(on(c(&User::departmentId) == &Department::id))`.
     */
    template<class E>
    internal::on_t<internal::operand_t<E>> on(E expression) {
        return {internal::make_operand(std::move(expression))};
    }

    /**
     *  `USING ("department_id")`: columns of the same name in both tables, named by the member pointers of the
     *  joined table.
     */
    template<class M, class ...Ms>
    internal::using_t<M, Ms...> using_(M member, Ms ...members) {
        static_assert(std::conjunction<std::is_member_object_pointer<M>, std::is_member_object_pointer<Ms>...>::value,
                      "using_(...) takes member pointers of the columns: using_(&Department::id)");
        return {{member, members...}};
    }

    template<class O, class C>
    internal::join_t<internal::join_kind::inner, O, C> inner_join(C constraint) {
        static_assert(internal::is_join_constraint<C>::value, "a join takes on(...) or using_(...)");
        return {std::move(constraint)};
    }

    /**
     *  `LEFT JOIN`: every row of the tables before it; the columns of `O` are NULL where nothing matched, so a
     *  select reads them as std::optional.
     */
    template<class O, class C>
    internal::join_t<internal::join_kind::left, O, C> left_join(C constraint) {
        static_assert(internal::is_join_constraint<C>::value, "a join takes on(...) or using_(...)");
        return {std::move(constraint)};
    }

    /**
     *  `RIGHT JOIN`: every row of `O`; the columns of the tables before it are read as std::optional.
     */
    template<class O, class C>
    internal::join_t<internal::join_kind::right, O, C> right_join(C constraint) {
        static_assert(internal::is_join_constraint<C>::value, "a join takes on(...) or using_(...)");
        return {std::move(constraint)};
    }

    /**
     *  `FULL JOIN`: every row of both sides; the columns of both are read as std::optional.
     */
    template<class O, class C>
    internal::join_t<internal::join_kind::full, O, C> full_join(C constraint) {
        static_assert(internal::is_join_constraint<C>::value, "a join takes on(...) or using_(...)");
        return {std::move(constraint)};
    }

    template<class O>
    internal::join_t<internal::join_kind::cross, O, internal::no_join_constraint_t> cross_join() {
        return {{}};
    }

    /**
     *  `GROUP BY a, b`; `.having(condition)` after it.
     */
    template<class E, class ...Es>
    internal::group_by_t<internal::no_having_t, internal::operand_t<E>, internal::operand_t<Es>...>
    group_by(E expression, Es ...expressions) {
        return {{internal::make_operand(std::move(expression)), internal::make_operand(std::move(expressions))...},
                {}};
    }
}
