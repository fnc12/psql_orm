#pragma once

#include <tuple>  //  std::tuple
#include <type_traits>  //  std::false_type, std::true_type, std::conjunction
#include <utility>  //  std::move

#include "expression.hpp"

namespace psql_orm {
    namespace internal {

        template<class T>
        struct is_assign : std::false_type {};

        template<class L, class R>
        struct is_assign<assign_t<L, R>> : std::true_type {};

        /**
         *  `SET column = value, ...`: the assignments in the order they are written.
         */
        template<class ...As>
        struct set_t {
            using assigns_type = std::tuple<As...>;

            explicit set_t(As ...assigns) : assigns(std::move(assigns)...) {}

            assigns_type assigns;
        };

        template<class T>
        struct is_set : std::false_type {};

        template<class ...As>
        struct is_set<set_t<As...>> : std::true_type {};
    }

    /**
     *  The assignments of `SET`: `set(c(&User::name) = excluded(&User::name), c(&User::visits) = c(&User::visits) + 1)`.
     */
    template<class A, class ...As>
    internal::set_t<A, As...> set(A assign, As ...assigns) {
        static_assert(std::conjunction<internal::is_assign<A>, internal::is_assign<As>...>::value,
                      "set(...) takes assignments: c(&User::name) = value");
        return internal::set_t<A, As...>(std::move(assign), std::move(assigns)...);
    }
}
