#pragma once

#include <string>  //  std::string
#include <string_view>  //  std::string_view
#include <type_traits>  //  std::is_base_of, std::is_member_object_pointer, std::is_convertible, std::decay_t
#include <utility>  //  std::move, std::declval

namespace psql_orm {
    namespace internal {

        /**
         *  Base of every node of an expression: what makes the operators of psql_orm apply to it.
         */
        struct expression_tag {};

        template<class T>
        struct is_expression : std::is_base_of<expression_tag, T> {};

        /**
         *  `column = value` of `SET`: `c(&User::name) = excluded(&User::name)`.
         */
        template<class L, class R>
        struct assign_t {
            using left_type = L;
            using right_type = R;

            assign_t(L lhs, R rhs) : lhs(std::move(lhs)), rhs(std::move(rhs)) {}

            L lhs;
            R rhs;
        };

        template<class T>
        auto make_operand(T value);

        template<class T>
        using operand_t = decltype(make_operand(std::declval<std::decay_t<T>>()));

        /**
         *  A column named by its member pointer: `c(&User::email)`. Assigning to it makes `column = value` of
         *  `SET`; a column pointer is never assigned itself.
         */
        template<class M>
        struct column_pointer_t : expression_tag {
            using member_pointer_t = M;

            explicit column_pointer_t(M memberPointer) : member_pointer(memberPointer) {}
            column_pointer_t(const column_pointer_t &) = default;
            column_pointer_t(column_pointer_t &&) = default;

            /**
             *  Declared so that `c(&User::name) = c(&User::email)`, the same member type on both sides, is an
             *  assignment of `SET` too and not the copy assignment of the class.
             */
            assign_t<column_pointer_t, column_pointer_t> operator=(const column_pointer_t &rhs) const {
                return {*this, rhs};
            }

            template<class R>
            assign_t<column_pointer_t, operand_t<R>> operator=(R rhs) const {
                return {*this, make_operand(std::move(rhs))};
            }

            M member_pointer;
        };

        /**
         *  A constant of the expression: `3`, `"x"`.
         */
        template<class T>
        struct literal_t : expression_tag {
            using value_type = T;

            explicit literal_t(T value) : value(std::move(value)) {}

            T value;
        };

        /**
         *  An operand as it is kept in an expression: a node stays as it is, a member pointer becomes a column, a
         *  string becomes a std::string constant and anything else a constant of its type.
         */
        template<class T>
        auto make_operand(T value) {
            if constexpr (is_expression<T>::value) {
                return value;
            } else if constexpr (std::is_member_object_pointer<T>::value) {
                return column_pointer_t<T>(value);
            } else if constexpr (std::is_convertible<const T &, std::string_view>::value) {
                return literal_t<std::string>(std::string(std::string_view(value)));
            } else {
                return literal_t<T>(std::move(value));
            }
        }

    }

    /**
     *  A column in an expression: `check(c(&User::age) >= 18)`.
     */
    template<class M, std::enable_if_t<std::is_member_object_pointer<M>::value, bool> = true>
    internal::column_pointer_t<M> c(M memberPointer) {
        return internal::column_pointer_t<M>(memberPointer);
    }
}
