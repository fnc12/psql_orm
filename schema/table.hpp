#pragma once

#include <string>   //  std::string
#include <tuple>    //  std::tuple, std::make_tuple, std::tuple_size

#include "column.hpp"

namespace psql_orm {
    namespace internal {
        struct table_base {
            std::string name;
        };
        
        template<class O, class... Cs>
        struct table_t : table_base {
            using columns_type = std::tuple<Cs...>;
            using object_type = O;
            
            columns_type columns;
            
            static constexpr int columns_count = static_cast<int>(std::tuple_size<columns_type>::value);
            static constexpr int primary_key_columns_count = (static_cast<int>(Cs::has_primary_key) + ... + 0);
            
            static_assert((static_cast<int>(is_column<Cs>::value) + ... + 0) == columns_count, "Non-column is passed to columns pack");
            
            table_t(std::string name, columns_type columns):
            table_base{std::move(name)},
            columns(std::move(columns))
            {}
            
            template<class C>
            void for_each_column(const C &callable) const {
                iterate_tuple(this->columns, callable);
            }
        };
    }
    
    template<class O, class... Cs>
    internal::table_t<O, Cs...> make_table(std::string name, Cs ...columns) {
        return {std::move(name), std::make_tuple(std::forward<Cs>(columns)...)};
    }
}
