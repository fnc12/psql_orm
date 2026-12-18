#pragma once

#include <string>   //  std::string
#include <tuple>    //  std::tuple, std::make_tuple, std::tuple_size, std::tuple_element_t, std::get
#include <initializer_list>  //  std::initializer_list
#include <cstddef>  //  std::size_t

#include "column.hpp"

namespace psql_orm {
    namespace internal {
        //  Not a fold expression: Visual Studio 2017 does not accept one in a static member initializer.
        constexpr int count_true(std::initializer_list<bool> values) {
            int result = 0;
            for (bool value : values) {
                result += value ? 1 : 0;
            }
            return result;
        }
    
        struct table_base {
            std::string name;
        };
        
        template<class O, class... Cs>
        struct table_t : table_base {
            using columns_type = std::tuple<Cs...>;
            using object_type = O;
            
            columns_type columns;
            
            static constexpr int columns_count = static_cast<int>(std::tuple_size<columns_type>::value);
            static constexpr int primary_key_columns_count = count_true({Cs::has_primary_key...});
            
            static_assert(count_true({is_column<Cs>::value...}) == columns_count,
                          "Non-column is passed to columns pack");
            
            table_t(std::string name, columns_type columns):
            table_base{std::move(name)},
            columns(std::move(columns))
            {}
            
            template<class C>
            void for_each_column(const C &callable) const {
                iterate_tuple(this->columns, callable);
            }
            
            /**
             *  Calls `callable(column)` for every column of the primary key, in the order of declaration.
             */
            template<std::size_t I = 0, class C>
            void for_each_primary_key_column(const C &callable) const {
                if constexpr (I < std::tuple_size<columns_type>::value) {
                    if constexpr (std::tuple_element_t<I, columns_type>::has_primary_key) {
                        callable(std::get<I>(this->columns));
                    }
                    this->for_each_primary_key_column<I + 1>(callable);
                }
            }
            
            /**
             *  Calls `callable(column, id)` for every column of the primary key with the id of the same position in
             *  `ids`, a tuple of as many ids as the key has columns.
             */
            template<std::size_t I = 0, std::size_t K = 0, class Ids, class C>
            void for_each_primary_key_value(const Ids &ids, const C &callable) const {
                if constexpr (I < std::tuple_size<columns_type>::value) {
                    using column_type = std::tuple_element_t<I, columns_type>;
                    if constexpr (column_type::has_primary_key) {
                        callable(std::get<I>(this->columns), std::get<K>(ids));
                        this->for_each_primary_key_value<I + 1, K + 1>(ids, callable);
                    } else {
                        this->for_each_primary_key_value<I + 1, K>(ids, callable);
                    }
                }
            }
        };
    }
    
    template<class O, class... Cs>
    internal::table_t<O, Cs...> make_table(std::string name, Cs ...columns) {
        return {std::move(name), std::make_tuple(std::forward<Cs>(columns)...)};
    }
}
