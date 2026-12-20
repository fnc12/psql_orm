#pragma once

#include <string>  //  std::string
#include <string_view>  //  std::string_view
#include <type_traits>  //  std::decay_t

#include "../schema/column.hpp"
#include "../schema/constraints.hpp"
#include "../schema/foreign_key.hpp"
#include "../statement_serializer/create_table.hpp"
#include "../statement_serializer/quote_identifier.hpp"
#include "../table_traits.hpp"
#include "../tuple_helper.hpp"
#include "table_plan.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  The name of the temporary table that sync_schema creates for every existing table, to read its
         *  declaration back from the server (D6), and drops right after.
         */
        constexpr std::string_view sync_schema_temporary_table = "psql_orm_sync_schema";

        //  the temporary index on it, of the declaration of an index (D6)
        constexpr std::string_view sync_schema_temporary_index = "psql_orm_sync_schema_index";

        /**
         *  An action as confupdtype and confdeltype have it; none is NO ACTION, the default of PostgreSQL.
         */
        inline std::string referential_action_code(referential_action action) {
            switch (action) {
                case referential_action::none:
                case referential_action::no_action:
                    break;
                case referential_action::restrict_:
                    return "r";
                case referential_action::cascade:
                    return "c";
                case referential_action::set_null:
                    return "n";
                case referential_action::set_default:
                    return "d";
            }
            return "a";
        }

        /**
         *  A foreign key of the code as pg_constraint describes one; `source` are the names of the referencing
         *  columns, `sourceSql` the same quoted.
         */
        template<class Tables, class S, class R>
        declared_foreign_key declare_foreign_key(const Tables &tables,
                                                 std::vector<std::string> source,
                                                 const std::string &sourceSql,
                                                 const foreign_key_t<S, R> &key) {
            declared_foreign_key result;
            result.description.type = "f";
            result.description.columns = std::move(source);
            iterate_tuple(key.target, [&tables, &result](auto memberPointer) {
                with_table_column(tables, memberPointer, [&result](auto &table, auto &column) {
                    result.description.referenced_table = table.name;
                    result.description.referenced_columns.push_back(column.name);
                });
            });
            result.description.update_action = referential_action_code(key.update_action);
            result.description.delete_action = referential_action_code(key.delete_action);
            result.sql = "FOREIGN KEY (" + sourceSql + ")" + references_sql(tables, key);
            return result;
        }

        /**
         *  What sync_schema needs of `table`: its columns, their definitions, its foreign keys and CREATE TABLE
         *  without them.
         */
        template<class Tables, class Table>
        declared_table declare_table(const Tables &tables, const Table &table) {
            declared_table result;
            result.name = table.name;
            result.schema_name = table.schema_name;
            result.create_sql = "CREATE TABLE " + quote_table_name(table) + " " +
                                table_elements_sql(tables, table, definition_parts::without_foreign_keys);
            iterate_tuple(table.elements, [&tables, &table, &result](auto &element) {
                using Element = std::decay_t<decltype(element)>;
                if constexpr (is_column<Element>::value) {
                    result.columns.push_back(element.name);
                    result.column_definitions.push_back(
                        column_definition(tables, table, element, definition_parts::without_constraints));
                    iterate_tuple(element.options, [&tables, &result, &element](auto &option) {
                        if constexpr (is_references<std::decay_t<decltype(option)>>::value) {
                            result.foreign_keys.push_back(
                                declare_foreign_key(tables, {element.name}, quote_identifier(element.name), option));
                        }
                    });
                } else if constexpr (is_foreign_key<Element>::value) {
                    std::vector<std::string> source;
                    iterate_tuple(element.source, [&table, &source](auto memberPointer) {
                        table.with_column(memberPointer, [&source](auto &column) {
                            source.push_back(column.name);
                        });
                    });
                    result.foreign_keys.push_back(
                        declare_foreign_key(tables, std::move(source), column_list(table, element.source), element));
                }
            });
            return result;
        }

        /**
         *  `CREATE TEMPORARY TABLE` of the declaration of `table`, foreign keys left out: a temporary table cannot
         *  reference a permanent one.
         */
        template<class Tables, class Table>
        std::string create_temporary_table_sql(const Tables &tables, const Table &table) {
            return "CREATE TEMPORARY TABLE " + quote_identifier(sync_schema_temporary_table) + " " +
                   table_elements_sql(tables, table, definition_parts::without_foreign_keys);
        }
    }
}
