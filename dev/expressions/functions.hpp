#pragma once

#include <string_view>  //  std::string_view
#include <tuple>  //  std::tuple
#include <utility>  //  std::move

#include "expression.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  `name(arguments...)`, a call of a function of the server.
         */
        template<class ...Args>
        struct function_call_t : expression_tag, condition_methods<function_call_t<Args...>> {
            using arguments_type = std::tuple<Args...>;

            explicit function_call_t(std::string_view name, Args ...arguments) :
            name(name), arguments(std::move(arguments)...) {}

            std::string_view name;
            arguments_type arguments;
        };

        template<class ...Args>
        function_call_t<operand_t<Args>...> make_function_call(std::string_view name, Args ...arguments) {
            return function_call_t<operand_t<Args>...>(name, make_operand(std::move(arguments))...);
        }
    }

    /**
     *  `length(text)`: the number of characters.
     */
    template<class T>
    auto length(T text) {
        return internal::make_function_call("length", std::move(text));
    }

    template<class T>
    auto lower(T text) {
        return internal::make_function_call("lower", std::move(text));
    }

    template<class T>
    auto upper(T text) {
        return internal::make_function_call("upper", std::move(text));
    }

    /**
     *  `now()`: the start time of the current transaction, a timestamptz.
     */
    inline auto now() {
        return internal::make_function_call("now");
    }
}
