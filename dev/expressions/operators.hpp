#pragma once

#include <initializer_list>  //  std::initializer_list
#include <string_view>  //  std::string_view
#include <tuple>  //  std::tuple
#include <type_traits>  //  std::enable_if_t, std::decay_t
#include <utility>  //  std::move
#include <vector>  //  std::vector

#include "expression.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  `lhs sign rhs`: comparison, logical and arithmetic operators, LIKE, ILIKE, `~`, IS DISTINCT FROM.
         */
        template<class L, class R>
        struct binary_operator_t : expression_tag, condition_methods<binary_operator_t<L, R>> {
            binary_operator_t(L lhs, std::string_view sign, R rhs) :
            lhs(std::move(lhs)), sign(sign), rhs(std::move(rhs)) {}

            L lhs;
            std::string_view sign;
            R rhs;
        };

        /**
         *  `sign operand`: NOT and the unary minus.
         */
        template<class E>
        struct prefix_operator_t : expression_tag, condition_methods<prefix_operator_t<E>> {
            prefix_operator_t(std::string_view sign, E operand) : sign(sign), operand(std::move(operand)) {}

            std::string_view sign;
            E operand;
        };

        /**
         *  `operand sign`: IS NULL and IS NOT NULL.
         */
        template<class E>
        struct postfix_operator_t : expression_tag {
            postfix_operator_t(E operand, std::string_view sign) : operand(std::move(operand)), sign(sign) {}

            E operand;
            std::string_view sign;
        };

        /**
         *  `operand [NOT] IN (v1, v2, ...)` over operands written in the code: constants, columns, expressions.
         */
        template<class E, class ...Vs>
        struct in_t : expression_tag {
            using values_type = std::tuple<Vs...>;

            in_t(E operand, bool negated, Vs ...values) :
            operand(std::move(operand)), negated(negated), values(std::move(values)...) {}

            E operand;
            bool negated;
            values_type values;
        };

        /**
         *  `operand [NOT] IN ($1, $2, ...)` over a list known at run time, one parameter per element. An empty list
         *  is `FALSE` (`TRUE` for NOT IN), as PostgreSQL has no `IN ()`.
         */
        template<class E, class T>
        struct in_values_t : expression_tag {
            in_values_t(E operand, std::vector<T> values, bool negated) :
            operand(std::move(operand)), values(std::move(values)), negated(negated) {}

            E operand;
            std::vector<T> values;
            bool negated;
        };

        /**
         *  `operand [NOT] BETWEEN low AND high`.
         */
        template<class E, class Low, class High>
        struct between_t : expression_tag {
            between_t(E operand, bool negated, Low low, High high) :
            operand(std::move(operand)), negated(negated), low(std::move(low)), high(std::move(high)) {}

            E operand;
            bool negated;
            Low low;
            High high;
        };

        /**
         *  At least one of the operands is a node of an expression; `c(&User::id) > 3` is, `&User::id > 3` is not.
         */
        template<class L, class R>
        using enable_if_operands_t = std::enable_if_t<is_expression<std::decay_t<L>>::value ||
                                                          is_expression<std::decay_t<R>>::value,
                                                      bool>;

        template<class L, class R>
        binary_operator_t<operand_t<L>, operand_t<R>> make_binary_operator(L lhs, std::string_view sign, R rhs) {
            return {make_operand(std::move(lhs)), sign, make_operand(std::move(rhs))};
        }

        template<class L, class R, enable_if_operands_t<L, R> = true>
        auto operator==(L lhs, R rhs) {
            return make_binary_operator(std::move(lhs), "=", std::move(rhs));
        }

        template<class L, class R, enable_if_operands_t<L, R> = true>
        auto operator!=(L lhs, R rhs) {
            return make_binary_operator(std::move(lhs), "<>", std::move(rhs));
        }

        template<class L, class R, enable_if_operands_t<L, R> = true>
        auto operator<(L lhs, R rhs) {
            return make_binary_operator(std::move(lhs), "<", std::move(rhs));
        }

        template<class L, class R, enable_if_operands_t<L, R> = true>
        auto operator<=(L lhs, R rhs) {
            return make_binary_operator(std::move(lhs), "<=", std::move(rhs));
        }

        template<class L, class R, enable_if_operands_t<L, R> = true>
        auto operator>(L lhs, R rhs) {
            return make_binary_operator(std::move(lhs), ">", std::move(rhs));
        }

        template<class L, class R, enable_if_operands_t<L, R> = true>
        auto operator>=(L lhs, R rhs) {
            return make_binary_operator(std::move(lhs), ">=", std::move(rhs));
        }

        template<class L, class R, enable_if_operands_t<L, R> = true>
        auto operator&&(L lhs, R rhs) {
            return make_binary_operator(std::move(lhs), "AND", std::move(rhs));
        }

        template<class L, class R, enable_if_operands_t<L, R> = true>
        auto operator||(L lhs, R rhs) {
            return make_binary_operator(std::move(lhs), "OR", std::move(rhs));
        }

        template<class L, class R, enable_if_operands_t<L, R> = true>
        auto operator+(L lhs, R rhs) {
            return make_binary_operator(std::move(lhs), "+", std::move(rhs));
        }

        template<class L, class R, enable_if_operands_t<L, R> = true>
        auto operator-(L lhs, R rhs) {
            return make_binary_operator(std::move(lhs), "-", std::move(rhs));
        }

        template<class L, class R, enable_if_operands_t<L, R> = true>
        auto operator*(L lhs, R rhs) {
            return make_binary_operator(std::move(lhs), "*", std::move(rhs));
        }

        template<class L, class R, enable_if_operands_t<L, R> = true>
        auto operator/(L lhs, R rhs) {
            return make_binary_operator(std::move(lhs), "/", std::move(rhs));
        }

        template<class L, class R, enable_if_operands_t<L, R> = true>
        auto operator%(L lhs, R rhs) {
            return make_binary_operator(std::move(lhs), "%", std::move(rhs));
        }

        template<class E, std::enable_if_t<is_expression<E>::value, bool> = true>
        prefix_operator_t<E> operator!(E operand) {
            return {"NOT", std::move(operand)};
        }

        template<class E, std::enable_if_t<is_expression<E>::value, bool> = true>
        prefix_operator_t<E> operator-(E operand) {
            return {"-", std::move(operand)};
        }
    }

    template<class T>
    internal::postfix_operator_t<internal::operand_t<T>> is_null(T operand) {
        return {internal::make_operand(std::move(operand)), "IS NULL"};
    }

    template<class T>
    internal::postfix_operator_t<internal::operand_t<T>> is_not_null(T operand) {
        return {internal::make_operand(std::move(operand)), "IS NOT NULL"};
    }

    template<class L, class R>
    auto like(L operand, R pattern) {
        return internal::make_binary_operator(std::move(operand), "LIKE", std::move(pattern));
    }

    template<class L, class R>
    auto not_like(L operand, R pattern) {
        return internal::make_binary_operator(std::move(operand), "NOT LIKE", std::move(pattern));
    }

    /**
     *  `operand ILIKE pattern`: LIKE ignoring case.
     */
    template<class L, class R>
    auto ilike(L operand, R pattern) {
        return internal::make_binary_operator(std::move(operand), "ILIKE", std::move(pattern));
    }

    template<class L, class R>
    auto not_ilike(L operand, R pattern) {
        return internal::make_binary_operator(std::move(operand), "NOT ILIKE", std::move(pattern));
    }

    /**
     *  `operand ~ pattern`: the POSIX regular expression matches somewhere in the text.
     */
    template<class L, class R>
    auto regex_match(L operand, R pattern) {
        return internal::make_binary_operator(std::move(operand), "~", std::move(pattern));
    }

    /**
     *  `operand ~* pattern`: regex_match ignoring case.
     */
    template<class L, class R>
    auto iregex_match(L operand, R pattern) {
        return internal::make_binary_operator(std::move(operand), "~*", std::move(pattern));
    }

    /**
     *  `lhs IS DISTINCT FROM rhs`: `<>` where NULL is a value like any other, never unknown.
     */
    template<class L, class R>
    auto is_distinct_from(L lhs, R rhs) {
        return internal::make_binary_operator(std::move(lhs), "IS DISTINCT FROM", std::move(rhs));
    }

    template<class L, class R>
    auto is_not_distinct_from(L lhs, R rhs) {
        return internal::make_binary_operator(std::move(lhs), "IS NOT DISTINCT FROM", std::move(rhs));
    }

    /**
     *  `lhs || rhs`: concatenation of text; the operator || of C++ is OR.
     */
    template<class L, class R>
    auto conc(L lhs, R rhs) {
        return internal::make_binary_operator(std::move(lhs), "||", std::move(rhs));
    }

    /**
     *  `operand IN (...)`: `in(&User::id, std::vector<int64_t>{1, 2})` and `in(&User::id, {1, 2})` take a list
     *  of constants, one parameter each; `in(&User::id, 1, c(&User::ownerId))` takes operands as they are written.
     */
    template<class L, class T>
    internal::in_values_t<internal::operand_t<L>, internal::list_value_t<T>> in(L operand,
                                                                               const std::vector<T> &values) {
        return {internal::make_operand(std::move(operand)), internal::make_list_values(values), false};
    }

    template<class L, class T>
    internal::in_values_t<internal::operand_t<L>, internal::list_value_t<T>> in(L operand,
                                                                               std::initializer_list<T> values) {
        return {internal::make_operand(std::move(operand)), internal::make_list_values(std::vector<T>(values)), false};
    }

    template<class L, class V, class ...Vs>
    internal::in_t<internal::operand_t<L>, internal::operand_t<V>, internal::operand_t<Vs>...> in(L operand,
                                                                                                 V value,
                                                                                                 Vs ...values) {
        return {internal::make_operand(std::move(operand)),
                false,
                internal::make_operand(std::move(value)),
                internal::make_operand(std::move(values))...};
    }

    template<class L, class T>
    internal::in_values_t<internal::operand_t<L>, internal::list_value_t<T>> not_in(L operand,
                                                                                   const std::vector<T> &values) {
        return {internal::make_operand(std::move(operand)), internal::make_list_values(values), true};
    }

    template<class L, class T>
    internal::in_values_t<internal::operand_t<L>, internal::list_value_t<T>> not_in(L operand,
                                                                                   std::initializer_list<T> values) {
        return {internal::make_operand(std::move(operand)), internal::make_list_values(std::vector<T>(values)), true};
    }

    template<class L, class V, class ...Vs>
    internal::in_t<internal::operand_t<L>, internal::operand_t<V>, internal::operand_t<Vs>...> not_in(L operand,
                                                                                                     V value,
                                                                                                     Vs ...values) {
        return {internal::make_operand(std::move(operand)),
                true,
                internal::make_operand(std::move(value)),
                internal::make_operand(std::move(values))...};
    }

    /**
     *  `operand BETWEEN low AND high`, both ends included.
     */
    template<class E, class Low, class High>
    internal::between_t<internal::operand_t<E>, internal::operand_t<Low>, internal::operand_t<High>>
    between(E operand, Low low, High high) {
        return {internal::make_operand(std::move(operand)),
                false,
                internal::make_operand(std::move(low)),
                internal::make_operand(std::move(high))};
    }

    template<class E, class Low, class High>
    internal::between_t<internal::operand_t<E>, internal::operand_t<Low>, internal::operand_t<High>>
    not_between(E operand, Low low, High high) {
        return {internal::make_operand(std::move(operand)),
                true,
                internal::make_operand(std::move(low)),
                internal::make_operand(std::move(high))};
    }
}
