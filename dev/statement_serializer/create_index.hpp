#pragma once

#include <string>  //  std::string
#include <tuple>  //  std::tuple_size
#include <type_traits>  //  std::is_member_object_pointer, std::is_same

#include "../expressions/expression.hpp"
#include "../schema/index.hpp"
#include "../tuple_helper.hpp"
#include "constant_expression.hpp"
#include "quote_identifier.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  An element of the key of an index: `"email"` for a column, `(lower("email"))` for an expression, whose
         *  constants are literals (D7).
         */
        template<class Table, class E>
        std::string index_element_sql(const Table &table, const E &element) {
            std::string result;
            if constexpr (std::is_member_object_pointer<E>::value) {
                table.with_column(element, [&result](auto &column) {
                    result = quote_identifier(column.name);
                });
            } else if constexpr (is_column_pointer<E>::value) {
                table.with_column(element.member_pointer, [&result](auto &column) {
                    result = quote_identifier(column.name);
                });
            } else {
                result = "(" + serialize_constant_expression(table, element, false) + ")";
            }
            return result;
        }

        /**
         *  `CREATE [UNIQUE] INDEX indexName ON tableName [USING method] (key) [INCLUDE (...)] [WHERE condition]`
         *  of `index` over `table`; both names come quoted. sync_schema names the index and the table of the
         *  database, or the temporary ones of the comparison (D6).
         */
        template<class Table, class Index>
        std::string create_index_sql(const Table &table, const Index &index, const std::string &indexName,
                                     const std::string &tableName) {
            std::string result = index.unique ? "CREATE UNIQUE INDEX " : "CREATE INDEX ";
            result += indexName + " ON " + tableName;
            if (index.method) {
                result += " USING " + std::string(index_method_sql(*index.method));
            }
            result += " (";
            bool first = true;
            iterate_tuple(index.columns, [&table, &result, &first](auto &element) {
                if (!first) {
                    result += ", ";
                }
                first = false;
                result += index_element_sql(table, element);
            });
            result += ")";
            if constexpr (std::tuple_size<typename Index::included_type>::value > 0) {
                result += " INCLUDE (";
                first = true;
                iterate_tuple(index.included, [&table, &result, &first](auto member) {
                    if (!first) {
                        result += ", ";
                    }
                    first = false;
                    result += index_element_sql(table, member);
                });
                result += ")";
            }
            if constexpr (!std::is_same<typename Index::condition_type, no_index_condition_t>::value) {
                result += " WHERE " + serialize_constant_expression(table, index.condition, false);
            }
            return result;
        }
    }
}
