#pragma once

#include <utility>  //  std::move

#include "expression.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  `EXISTS (SELECT ...)`: whether the subquery gives at least one row; `!exists(...)` is NOT EXISTS.
         */
        template<class Q>
        struct exists_t : expression_tag {
            using query_type = Q;

            explicit exists_t(Q query) : query(std::move(query)) {}

            Q query;
        };
    }

    /**
     *  `EXISTS (SELECT ...)`: `where(exists(select(&Order::id, from<Order>(), where(c(&Order::userId) ==
     *  &User::id))))`, the users with an order.
     */
    template<class Q>
    internal::exists_t<Q> exists(Q query) {
        static_assert(internal::is_subquery<Q>::value, "exists(...) takes a query: exists(select(...))");
        return internal::exists_t<Q>(std::move(query));
    }
}
