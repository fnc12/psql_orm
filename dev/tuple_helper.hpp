#pragma once

#include <utility>  //  std::make_index_sequence, std::forward, std::declval, std::index_sequence
#include <tuple>    //  std::tuple_size, std::tuple
#include <type_traits>  //  std::disjunction, std::is_same

namespace psql_orm {
    namespace internal {
    
        template<class Tpl, size_t... Idx, class L>
        void iterate_tuple(const Tpl& tpl, std::index_sequence<Idx...>, const L &lambda) {
            (lambda(std::get<Idx>(tpl)), ...);
        }
        
        template<class Tpl, class L>
        void iterate_tuple(const Tpl& tpl, const L &lambda) {
            iterate_tuple(tpl,
                          std::make_index_sequence<std::tuple_size<Tpl>::value>{},
                          lambda);
        }
    
        template <class T, class Tuple>
        struct tuple_contains;

        template <class T, class... Us>
        struct tuple_contains<T, std::tuple<Us...>> : std::disjunction<std::is_same<T, Us>...> {};
    }
}
