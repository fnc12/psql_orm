#pragma once

#include <utility>  //  std::move

#include "expression.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  `CAST(expression AS type)`, the type that of `T` (D8); a select reads it as `T`.
         */
        template<class T, class E>
        struct cast_t : expression_tag, condition_methods<cast_t<T, E>> {
            using type = T;
            using expression_type = E;

            explicit cast_t(E expression) : expression(std::move(expression)) {}

            E expression;
        };
    }

    /**
     *  `cast<int64_t>(c(&User::visits) * 2)`: the expression as `T`; `cast<std::optional<double>>(avg(...))` when
     *  it can be NULL. The SQL type is that of `T` without std::optional.
     */
    template<class T, class E>
    internal::cast_t<T, internal::operand_t<E>> cast(E expression) {
        return internal::cast_t<T, internal::operand_t<E>>(internal::make_operand(std::move(expression)));
    }
}
