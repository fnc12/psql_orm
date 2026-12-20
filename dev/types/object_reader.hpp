#pragma once

#include <string>  //  std::to_string
#include <system_error>  //  std::system_error
#include <type_traits>  //  std::decay_t

#include "../errors/orm_error_code.hpp"
#include "../executor/result.hpp"
#include "field_reader.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  The result has one column per table column, each of a type its C++ field can be read from.
         */
        template<class Table>
        void check_columns(const Table &table, const result &queryResult) {
            const int columnsCount = queryResult.columns_count();
            if (columnsCount != Table::columns_count) {
                throw std::system_error(make_error_code(orm_error_code::column_count_mismatch),
                                        std::to_string(columnsCount) + " received, " +
                                            std::to_string(Table::columns_count) + " expected");
            }
            int columnIndex = 0;
            table.for_each_column([&queryResult, &columnIndex](auto &column) {
                using field_type = typename std::decay_t<decltype(column)>::field_type;
                check_column_type<field_type>(queryResult, columnIndex++, column.name);
            });
        }

        /**
         *  The object of the row `row` of a result checked by check_columns.
         */
        template<class O, class Table>
        O read_object(const Table &table, const result &queryResult, int row) {
            O object;
            int columnIndex = 0;
            table.for_each_column([&queryResult, &columnIndex, &object, row](auto &column) {
                using field_type = typename std::decay_t<decltype(column)>::field_type;
                object.*column.member_pointer = read_field<field_type>(queryResult, row, columnIndex++, column.name);
            });
            return object;
        }
    }
}
