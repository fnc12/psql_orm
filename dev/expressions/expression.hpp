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
         *  A column named by its member pointer: `c(&User::email)`.
         */
        template<class M>
        struct column_pointer_t : expression_tag {
            using member_pointer_t = M;

            explicit column_pointer_t(M memberPointer) : member_pointer(memberPointer) {}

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

        template<class T>
        using operand_t = decltype(make_operand(std::declval<std::decay_t<T>>()));
    }

    /**
     *  A column in an expression: `check(c(&User::age) >= 18)`.
     */
    template<class M, std::enable_if_t<std::is_member_object_pointer<M>::value, bool> = true>
    internal::column_pointer_t<M> c(M memberPointer) {
        return internal::column_pointer_t<M>(memberPointer);
    }
}
