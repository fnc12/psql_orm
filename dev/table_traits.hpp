#pragma once

#include <string>  //  std::string
#include <system_error>  //  std::system_error
#include <tuple>    //  std::tuple, std::tuple_element
#include <type_traits>  //  std::is_same, std::enable_if, std::decay_t

#include "column_traits.hpp"
#include "tuple_helper.hpp"
#include "errors/orm_error_code.hpp"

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
        
        /**
         *  Calls `callable(table, column)` for the column of `memberPointer` in the table of its class; throws
         *  orm_error_code::column_not_found if the storage has no such table or the table no such column.
         */
        template<class ...Ts, class M, class C>
        void with_table_column(const std::tuple<Ts...> &tables, M memberPointer, const C &callable) {
            using O = member_object_type_t<M>;
            bool found = false;
            iterate_tuple(tables, [memberPointer, &callable, &found](auto &table) {
                if constexpr (std::is_same<typename std::decay_t<decltype(table)>::object_type, O>::value) {
                    if (!found) {
                        found = true;
                        table.with_column(memberPointer, [&table, &callable](auto &column) {
                            callable(table, column);
                        });
                    }
                }
            });
            if (!found) {
                throw std::system_error(make_error_code(orm_error_code::column_not_found), "no table of its class");
            }
        }
    }
}
