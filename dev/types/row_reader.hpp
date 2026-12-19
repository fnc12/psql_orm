#pragma once

#include <cstddef>  //  std::size_t
#include <string>  //  std::string, std::to_string
#include <system_error>  //  std::system_error
#include <tuple>  //  std::tuple, std::get
#include <utility>  //  std::index_sequence, std::make_index_sequence, std::move
#include <vector>  //  std::vector

#include "../errors/orm_error_code.hpp"
#include "../executor/result.hpp"
#include "../statements/returning.hpp"
#include "field_reader.hpp"

namespace psql_orm {
    namespace internal {

        template<class Fields>
        struct row_reader;

        /**
         *  Rows of a result with one column per field of `Fs`, in this order, named `names` in error messages.
         */
        template<class ...Fs>
        struct row_reader<std::tuple<Fs...>> {
            using row_type = row_type_t<std::tuple<Fs...>>;

            static std::vector<row_type> read_all(const result &queryResult, const std::vector<std::string> &names) {
                check(queryResult, names, std::make_index_sequence<sizeof...(Fs)>{});
                const int rowsCount = queryResult.rows_count();
                std::vector<row_type> rows;
                rows.reserve(std::size_t(rowsCount));
                for (int row = 0; row < rowsCount; ++row) {
                    rows.push_back(read(queryResult, row, names, std::make_index_sequence<sizeof...(Fs)>{}));
                }
                return rows;
            }

            /**
             *  As read_all, a std::tuple for every row, even of one field.
             */
            static std::vector<std::tuple<Fs...>> read_all_tuples(const result &queryResult,
                                                                  const std::vector<std::string> &names) {
                check(queryResult, names, std::make_index_sequence<sizeof...(Fs)>{});
                const int rowsCount = queryResult.rows_count();
                std::vector<std::tuple<Fs...>> rows;
                rows.reserve(std::size_t(rowsCount));
                for (int row = 0; row < rowsCount; ++row) {
                    rows.push_back(read_tuple(queryResult, row, names, std::make_index_sequence<sizeof...(Fs)>{}));
                }
                return rows;
            }

        private:
            template<std::size_t ...Is>
            static void check(const result &queryResult, const std::vector<std::string> &names,
                              std::index_sequence<Is...>) {
                const int columnsCount = queryResult.columns_count();
                if (columnsCount != int(sizeof...(Fs))) {
                    throw std::system_error(make_error_code(orm_error_code::column_count_mismatch),
                                            std::to_string(columnsCount) + " received, " +
                                                std::to_string(sizeof...(Fs)) + " expected");
                }
                (check_column_type<Fs>(queryResult, int(Is), names[Is]), ...);
            }

            template<std::size_t ...Is>
            static std::tuple<Fs...> read_tuple(const result &queryResult, int row,
                                                const std::vector<std::string> &names, std::index_sequence<Is...>) {
                //  braces: the fields are read in order
                return std::tuple<Fs...>{read_field<Fs>(queryResult, row, int(Is), names[Is])...};
            }

            template<std::size_t ...Is>
            static row_type read(const result &queryResult, int row, const std::vector<std::string> &names,
                                 std::index_sequence<Is...> indexes) {
                std::tuple<Fs...> fields = read_tuple(queryResult, row, names, indexes);
                if constexpr (sizeof...(Fs) == 1) {
                    return std::get<0>(std::move(fields));
                } else {
                    return fields;
                }
            }
        };

        template<class Fields>
        std::vector<row_type_t<Fields>> read_rows(const result &queryResult, const std::vector<std::string> &names) {
            return row_reader<Fields>::read_all(queryResult, names);
        }
    }
}
