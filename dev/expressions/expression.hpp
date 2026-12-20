#pragma once

#include <initializer_list>  //  std::initializer_list
#include <string>  //  std::string
#include <string_view>  //  std::string_view
#include <type_traits>  //  std::is_base_of, std::is_member_object_pointer, std::is_convertible, std::decay_t,
                        //  std::conditional_t, std::false_type, std::true_type
#include <utility>  //  std::move, std::declval
#include <vector>  //  std::vector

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

        template<class L, class R>
        struct binary_operator_t;

        template<class E>
        struct postfix_operator_t;

        template<class E, class ...Vs>
        struct in_t;

        template<class E, class T>
        struct in_values_t;

        template<class E, class Low, class High>
        struct between_t;

        template<class S, class ...Args>
        struct select_t;

        /**
         *  `expression AS "a"` (as_t of alias.hpp): a selected expression, kept as it is.
         */
        template<class T>
        struct is_as : std::false_type {};

        /**
         *  A query used inside another one: a value `(SELECT ...)`, the list of `IN (SELECT ...)`, the argument of
         *  EXISTS.
         */
        template<class T>
        struct is_subquery : std::false_type {};

        template<class S, class ...Args>
        struct is_subquery<select_t<S, Args...>> : std::true_type {};

        /**
         *  The type a constant of a list is kept as: a string as std::string, anything else as it is.
         */
        template<class T>
        using list_value_t = std::conditional_t<std::is_convertible<const T &, std::string_view>::value, std::string, T>;

        template<class T>
        std::vector<list_value_t<T>> make_list_values(const std::vector<T> &values) {
            return std::vector<list_value_t<T>>(values.begin(), values.end());
        }

        /**
         *  The conditions written after an operand: `c(&User::email).ilike("%@example.com")`,
         *  `lower(c(&User::name)).in("ann", "bob")`. Each makes the same node as the function of the same name.
         */
        template<class Self>
        struct condition_methods {
            template<class R>
            binary_operator_t<Self, operand_t<R>> like(R pattern) const {
                return {this->self(), "LIKE", make_operand(std::move(pattern))};
            }

            template<class R>
            binary_operator_t<Self, operand_t<R>> not_like(R pattern) const {
                return {this->self(), "NOT LIKE", make_operand(std::move(pattern))};
            }

            template<class R>
            binary_operator_t<Self, operand_t<R>> ilike(R pattern) const {
                return {this->self(), "ILIKE", make_operand(std::move(pattern))};
            }

            template<class R>
            binary_operator_t<Self, operand_t<R>> not_ilike(R pattern) const {
                return {this->self(), "NOT ILIKE", make_operand(std::move(pattern))};
            }

            template<class R>
            binary_operator_t<Self, operand_t<R>> regex_match(R pattern) const {
                return {this->self(), "~", make_operand(std::move(pattern))};
            }

            template<class R>
            binary_operator_t<Self, operand_t<R>> iregex_match(R pattern) const {
                return {this->self(), "~*", make_operand(std::move(pattern))};
            }

            template<class R>
            binary_operator_t<Self, operand_t<R>> is_distinct_from(R rhs) const {
                return {this->self(), "IS DISTINCT FROM", make_operand(std::move(rhs))};
            }

            template<class R>
            binary_operator_t<Self, operand_t<R>> is_not_distinct_from(R rhs) const {
                return {this->self(), "IS NOT DISTINCT FROM", make_operand(std::move(rhs))};
            }

            postfix_operator_t<Self> is_null() const {
                return {this->self(), "IS NULL"};
            }

            postfix_operator_t<Self> is_not_null() const {
                return {this->self(), "IS NOT NULL"};
            }

            template<class T>
            in_values_t<Self, list_value_t<T>> in(const std::vector<T> &values) const {
                return {this->self(), make_list_values(values), false};
            }

            template<class T>
            in_values_t<Self, list_value_t<T>> in(std::initializer_list<T> values) const {
                return {this->self(), make_list_values(std::vector<T>(values)), false};
            }

            template<class V, class ...Vs>
            in_t<Self, operand_t<V>, operand_t<Vs>...> in(V value, Vs ...values) const {
                return {this->self(), false, make_operand(std::move(value)), make_operand(std::move(values))...};
            }

            template<class T>
            in_values_t<Self, list_value_t<T>> not_in(const std::vector<T> &values) const {
                return {this->self(), make_list_values(values), true};
            }

            template<class T>
            in_values_t<Self, list_value_t<T>> not_in(std::initializer_list<T> values) const {
                return {this->self(), make_list_values(std::vector<T>(values)), true};
            }

            template<class V, class ...Vs>
            in_t<Self, operand_t<V>, operand_t<Vs>...> not_in(V value, Vs ...values) const {
                return {this->self(), true, make_operand(std::move(value)), make_operand(std::move(values))...};
            }

            template<class Low, class High>
            between_t<Self, operand_t<Low>, operand_t<High>> between(Low low, High high) const {
                return {this->self(), false, make_operand(std::move(low)), make_operand(std::move(high))};
            }

            template<class Low, class High>
            between_t<Self, operand_t<Low>, operand_t<High>> not_between(Low low, High high) const {
                return {this->self(), true, make_operand(std::move(low)), make_operand(std::move(high))};
            }

          private:
            const Self &self() const {
                return static_cast<const Self &>(*this);
            }
        };

        /**
         *  A column named by its member pointer: `c(&User::email)`. Assigning to it makes `column = value` of
         *  `SET`; a column pointer is never assigned itself.
         */
        template<class M>
        struct column_pointer_t : expression_tag, condition_methods<column_pointer_t<M>> {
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

        template<class T>
        struct is_column_pointer : std::false_type {};

        template<class M>
        struct is_column_pointer<column_pointer_t<M>> : std::true_type {};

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
         *  An operand as it is kept in an expression: a node and `as<A>(...)` stay as they are, a member pointer
         *  becomes a column, a string becomes a std::string constant and anything else a constant of its type.
         */
        template<class T>
        auto make_operand(T value) {
            if constexpr (is_expression<T>::value || is_as<T>::value) {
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
