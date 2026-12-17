#pragma once

#include <tuple>    //  std::tuple, std::tuple_element
#include <type_traits>  //  std::is_same, std::enable_if

namespace psql_orm {
    namespace internal {
    
        template<class O, int I = 0, class ...Ts>
        const auto& find_table_by_object(const std::tuple<Ts...> &tablesTuple) {
            using TupleType = std::tuple<Ts...>;
            using TableObjectType = typename std::tuple_element<I, TupleType>::type::object_type;
            if constexpr (std::is_same<O, TableObjectType>::value) {
                return std::get<I>(tablesTuple);
            } else {
                return find_table_by_object<O, I + 1>(tablesTuple);
            }
        }
    }
}
