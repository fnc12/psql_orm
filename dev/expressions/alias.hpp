#pragma once

#include <algorithm>  //  std::copy_n
#include <cstddef>  //  std::size_t
#include <string>  //  std::string
#include <type_traits>  //  std::is_base_of, std::enable_if_t, std::integral_constant, std::true_type
#include <utility>  //  std::move, std::index_sequence, std::make_index_sequence

#include "expression.hpp"

namespace psql_orm {

    /**
     *  The base of a column alias: `struct total_alias : alias_tag { static std::string get() { return "total"; }
     *  };`, or one of colalias_a ... colalias_i, `1_colalias` and in C++20 `"total"_col`.
     */
    struct alias_tag {};

    namespace internal {

        template<class T>
        struct is_column_alias : std::is_base_of<alias_tag, T> {};

        /**
         *  A column alias of its characters: `"a"`, `"total"`; a number, `"1"`, names a column of a common table
         *  expression by its position, from 1.
         */
        template<char A, char ...X>
        struct column_alias : alias_tag {
            static std::string get() {
                return {A, X...};
            }
        };

        /**
         *  The value of a numeric alias, 0 for one that is not.
         */
        template<class T>
        struct numeric_alias_value : std::integral_constant<std::size_t, 0> {};

        template<char ...Cs>
        struct numeric_alias_digits;

        template<char C, char ...Cs>
        struct numeric_alias_digits<C, Cs...> {
            static constexpr bool is_digit = C >= '0' && C <= '9';
            static constexpr std::size_t power = numeric_alias_digits<Cs...>::power * 10;
            static constexpr std::size_t value =
                is_digit && numeric_alias_digits<Cs...>::all_digits
                    ? std::size_t(C - '0') * numeric_alias_digits<Cs...>::power + numeric_alias_digits<Cs...>::value
                    : 0;
            static constexpr bool all_digits = is_digit && numeric_alias_digits<Cs...>::all_digits;
        };

        template<>
        struct numeric_alias_digits<> {
            static constexpr std::size_t power = 1;
            static constexpr std::size_t value = 0;
            static constexpr bool all_digits = true;
        };

        template<char A, char ...X>
        struct numeric_alias_value<column_alias<A, X...>>
            : std::integral_constant<std::size_t, numeric_alias_digits<A, X...>::value> {};

        /**
         *  `expression AS "a"` of the selected expressions.
         */
        template<class A, class E>
        struct as_t {
            using alias_type = A;
            using expression_type = E;

            E expression;
        };

        template<class A, class E>
        struct is_as<as_t<A, E>> : std::true_type {};

#if __cpp_nontype_template_args >= 201911L
        /**
         *  The characters of a string literal as a template argument, for `"total"_col` and `"cnt"_cte`.
         */
        template<std::size_t N>
        struct cstring_literal {
            static constexpr std::size_t size() {
                return N - 1;
            }

            constexpr cstring_literal(const char (&text)[N]) {
                std::copy_n(text, N, this->text);
            }

            char text[N];
        };

        template<template<char...> class Template, cstring_literal literal, std::size_t ...Is>
        constexpr auto explode_into(std::index_sequence<Is...>) {
            return Template<literal.text[Is]...>{};
        }
#endif
    }

    using colalias_a = internal::column_alias<'a'>;
    using colalias_b = internal::column_alias<'b'>;
    using colalias_c = internal::column_alias<'c'>;
    using colalias_d = internal::column_alias<'d'>;
    using colalias_e = internal::column_alias<'e'>;
    using colalias_f = internal::column_alias<'f'>;
    using colalias_g = internal::column_alias<'g'>;
    using colalias_h = internal::column_alias<'h'>;
    using colalias_i = internal::column_alias<'i'>;

    /**
     *  `expression AS "a"`: `select(columns(as<colalias_a>(&User::id), ...))`, a selected expression named by the
     *  alias, as a column of a common table expression is.
     */
    template<class A, class E>
    internal::as_t<A, internal::operand_t<E>> as(E expression) {
        static_assert(internal::is_column_alias<A>::value, "as<A>(...) takes a column alias: as<colalias_a>(...)");
        return {internal::make_operand(std::move(expression))};
    }

    /**
     *  `expression >>= alias`, as<A>(expression).
     */
    template<class E, class A, std::enable_if_t<internal::is_column_alias<A>::value, bool> = true>
    internal::as_t<A, internal::operand_t<E>> operator>>=(E expression, const A &) {
        return {internal::make_operand(std::move(expression))};
    }

    inline namespace literals {
        /**
         *  `1_colalias`, the column alias "1": the first column of a common table expression.
         */
        template<char ...Chars>
        internal::column_alias<Chars...> operator""_colalias() {
            static_assert(internal::numeric_alias_digits<Chars...>::value > 0, "a numeric alias counts from 1");
            return {};
        }

#if __cpp_nontype_template_args >= 201911L
        /**
         *  `"total"_col`, the column alias "total" (C++20).
         */
        template<internal::cstring_literal name>
        constexpr auto operator""_col() {
            return internal::explode_into<internal::column_alias, name>(std::make_index_sequence<name.size()>{});
        }
#endif
    }
}
