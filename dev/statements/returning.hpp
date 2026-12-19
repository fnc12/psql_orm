#pragma once

#include <tuple>  //  std::tuple
#include <type_traits>  //  std::false_type, std::true_type, std::conjunction, std::is_member_object_pointer

#include "../column_traits.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  `RETURNING "a", "b"`: columns of the written table, by their member pointers.
         */
        template<class ...Ms>
        struct returning_t {
            using members_type = std::tuple<Ms...>;

            /**
             *  The C++ types of the returned columns.
             */
            using fields_type = std::tuple<member_field_type_t<Ms>...>;

            members_type members;
        };

        template<class T>
        struct is_returning : std::false_type {};

        template<class ...Ms>
        struct is_returning<returning_t<Ms...>> : std::true_type {};

        /**
         *  A returned row as the caller gets it: the value itself for one column, a std::tuple for several.
         */
        template<class Fields>
        struct row_type {
            using type = Fields;
        };

        template<class F>
        struct row_type<std::tuple<F>> {
            using type = F;
        };

        template<class Fields>
        using row_type_t = typename row_type<Fields>::type;
    }

    /**
     *  The columns a write returns: `storage.insert(user, returning(&User::id, &User::createdAt))` gives a
     *  `std::tuple<int64_t, std::string>`, `returning(&User::id)` the `int64_t` alone.
     */
    template<class M, class ...Ms>
    internal::returning_t<M, Ms...> returning(M member, Ms ...members) {
        static_assert(std::conjunction<std::is_member_object_pointer<M>, std::is_member_object_pointer<Ms>...>::value,
                      "returning(...) takes member pointers of the columns: returning(&User::id)");
        return {{member, members...}};
    }
}
