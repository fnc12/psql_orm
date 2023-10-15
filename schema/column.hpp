#pragma once

#include <string>   //  std::string
#include <tuple>    //  std::tuple, std::make_tuple
#include <utility>  //  std::forward
#include <type_traits>  //  std::false_type

#include "../tuple_helper.hpp"
#include "../column_traits.hpp"

namespace psql_orm {
    namespace internal {
        struct primary_key_t;
    
        struct column_base {
            std::string name;
        };
        
        template<class M, class ...Opts>
        struct column_t: column_base {
            using member_pointer_t = M;
            using options_type = std::tuple<Opts...>;
            using field_type = member_field_type_t<member_pointer_t>;
            
            member_pointer_t member_pointer;
            options_type options;
            
            static constexpr bool has_primary_key = tuple_contains<primary_key_t, options_type>::value;
            
            column_t(std::string name, member_pointer_t member_pointer, options_type options):
            column_base{std::move(name)},
            member_pointer(member_pointer),
            options(std::move(options))
            {}
        };
    
        template<class T>
        struct is_column: std::false_type {};
    
        template<class M, class ...Opts>
        struct is_column<column_t<M, Opts...>>: std::true_type {};
    }

    template<class M, class ...Opts>
    internal::column_t<M, Opts...> make_column(std::string name, M memberPointer, Opts... options) {
        return {std::move(name), memberPointer, std::make_tuple(std::forward<Opts>(options)...)};
    }
}
