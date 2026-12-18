#pragma once

#include <string_view>  //  std::string_view
#include <type_traits>  //  std::enable_if_t, std::decay_t
#include <utility>  //  std::move

#include "expression.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  `lhs sign rhs`: comparison, logical and arithmetic operators.
         */
        template<class L, class R>
        struct binary_operator_t : expression_tag {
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
        struct prefix_operator_t : expression_tag {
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
}
