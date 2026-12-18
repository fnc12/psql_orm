#pragma once

#include <string>   //  std::string
#include <tuple>    //  std::tuple, std::make_tuple
#include <utility>  //  std::forward
#include <type_traits>  //  std::false_type, std::integral_constant, std::is_same, std::is_integral,
                        //  std::is_signed, std::disjunction, std::conjunction

#include "../tuple_helper.hpp"
#include "../column_traits.hpp"
#include "constraints.hpp"
#include "foreign_key.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  What make_column accepts after the member pointer.
         */
        template<class T>
        struct is_column_option
            : std::disjunction<std::is_same<T, primary_key_t>,
                               std::is_same<T, unique_t>,
                               std::is_same<T, identity_t>,
                               std::is_same<T, identity_always_t>,
                               std::is_same<T, collate_t>,
                               is_default<T>,
                               is_check<T>,
                               is_generated_stored<T>,
                               is_references<T>> {};

        template<template<class> class Trait, class Tuple>
        struct tuple_any_of;

        template<template<class> class Trait, class ...Ts>
        struct tuple_any_of<Trait, std::tuple<Ts...>> : std::disjunction<Trait<Ts>...> {};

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
            static constexpr bool is_identity = tuple_contains<identity_t, options_type>::value ||
                                                tuple_contains<identity_always_t, options_type>::value;
            static constexpr bool is_generated = tuple_any_of<is_generated_stored, options_type>::value;
            
            /**
             *  insert leaves identity and generated columns to the server.
             */
            static constexpr bool is_insertable = !is_identity && !is_generated;
            
            /**
             *  update cannot set a generated column nor a `GENERATED ALWAYS` identity.
             */
            static constexpr bool is_updatable = !is_generated &&
                                                 !tuple_contains<identity_always_t, options_type>::value;
            
            static_assert(std::conjunction<is_column_option<Opts>...>::value,
                          "make_column takes primary_key(), unique(), identity(), default_value(...), check(...), "
                          "collate(...), generated_always_as(...).stored() and references(...) after the member "
                          "pointer");
            static_assert(!is_identity || (std::is_integral<field_type>::value && std::is_signed<field_type>::value),
                          "identity() needs a non-nullable integer column: smallint, integer or bigint");
            static_assert(!(is_identity && is_generated), "a column is either identity() or generated");
            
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
        
        /**
         *  `Column::has_primary_key`, false for the other elements of a table.
         */
        template<class T>
        struct column_has_primary_key : std::false_type {};
        
        template<class M, class ...Opts>
        struct column_has_primary_key<column_t<M, Opts...>>
            : std::integral_constant<bool, column_t<M, Opts...>::has_primary_key> {};
    }

    template<class M, class ...Opts>
    internal::column_t<M, Opts...> make_column(std::string name, M memberPointer, Opts... options) {
        return {std::move(name), memberPointer, std::make_tuple(std::forward<Opts>(options)...)};
    }
}
