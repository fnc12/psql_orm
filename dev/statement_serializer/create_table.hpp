#pragma once

#include <string>  //  std::string
#include <tuple>  //  std::tuple, std::get, std::tuple_size
#include <type_traits>  //  std::decay_t, std::is_same
#include <utility>  //  std::index_sequence, std::make_index_sequence

#include "../schema/column.hpp"
#include "../schema/constraints.hpp"
#include "../schema/foreign_key.hpp"
#include "../schema/table.hpp"
#include "../table_traits.hpp"
#include "../tuple_helper.hpp"
#include "../types/nullable.hpp"
#include "../types/type_traits.hpp"
#include "constant_expression.hpp"
#include "quote_identifier.hpp"
#include "table_name.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  What a definition of a table or a column includes. sync_schema creates tables without their foreign keys
         *  and adds those after all the tables exist; a column it adds gets its constraints separately.
         */
        enum class definition_parts {
            all,
            without_foreign_keys,
            without_constraints,
        };

        /**
         *  `"a", "b"`: the columns of `table` named by the member pointers of `members`.
         */
        template<class Table, class ...Ms>
        std::string column_list(const Table &table, const std::tuple<Ms...> &members) {
            std::string result;
            iterate_tuple(members, [&table, &result](auto memberPointer) {
                table.with_column(memberPointer, [&result](auto &column) {
                    if (!result.empty()) {
                        result += ", ";
                    }
                    result += quote_identifier(column.name);
                });
            });
            return result;
        }

        /**
         *  ` REFERENCES "table" ("a", "b") ON DELETE ... ON UPDATE ...`; the referenced table is found among
         *  `tables` by the class of the referenced members.
         */
        template<class Tables, class S, class R>
        std::string references_sql(const Tables &tables, const foreign_key_t<S, R> &key) {
            std::string tableName;
            std::string columns;
            iterate_tuple(key.target, [&tables, &tableName, &columns](auto memberPointer) {
                with_table_column(tables, memberPointer, [&tableName, &columns](auto &table, auto &column) {
                    tableName = quote_table_name(table);
                    if (!columns.empty()) {
                        columns += ", ";
                    }
                    columns += quote_identifier(column.name);
                });
            });
            std::string result = " REFERENCES " + tableName + " (" + columns + ")";
            if (key.delete_action != referential_action::none) {
                result += " ON DELETE " + std::string(referential_action_sql(key.delete_action));
            }
            if (key.update_action != referential_action::none) {
                result += " ON UPDATE " + std::string(referential_action_sql(key.update_action));
            }
            return result;
        }

        /**
         *  `"name" type [COLLATE "c"] [NOT NULL] constraints...`: NOT NULL follows the C++ type (D5), the
         *  constraints come in the order of declaration. A primary_key() is written here only when it is the only
         *  one of the table; several form a table constraint. `parts` leaves out references, or every constraint
         *  (PRIMARY KEY, UNIQUE, CHECK and REFERENCES); identity, defaults and generation stay.
         */
        template<class Tables, class Table, class Column>
        std::string column_definition(const Tables &tables,
                                      const Table &table,
                                      const Column &column,
                                      definition_parts parts = definition_parts::all) {
            using nullable = nullable_traits<typename Column::field_type>;
            std::string result = quote_identifier(column.name) + " " +
                                 std::string(type_traits<typename nullable::value_type>::sql_type_name);
            iterate_tuple(column.options, [&result](auto &option) {
                if constexpr (std::is_same<std::decay_t<decltype(option)>, collate_t>::value) {
                    result += " COLLATE " + quote_identifier(option.name);
                }
            });
            if (!nullable::is_nullable) {
                result += " NOT NULL";
            }
            const bool withConstraints = parts != definition_parts::without_constraints;
            iterate_tuple(column.options, [&tables, &table, &result, parts, withConstraints](auto &option) {
                using Option = std::decay_t<decltype(option)>;
                if constexpr (std::is_same<Option, primary_key_t>::value) {
                    if (withConstraints && Table::column_primary_keys_count == 1) {
                        result += " PRIMARY KEY";
                    }
                } else if constexpr (std::is_same<Option, unique_t>::value) {
                    if (withConstraints) {
                        result += " UNIQUE";
                    }
                } else if constexpr (std::is_same<Option, identity_t>::value) {
                    result += " GENERATED BY DEFAULT AS IDENTITY";
                } else if constexpr (std::is_same<Option, identity_always_t>::value) {
                    result += " GENERATED ALWAYS AS IDENTITY";
                } else if constexpr (is_default<Option>::value) {
                    result += " DEFAULT " + serialize_constant_expression(table, option.expression, true);
                } else if constexpr (is_check<Option>::value) {
                    if (withConstraints) {
                        result += " CHECK (" + serialize_constant_expression(table, option.expression, false) + ")";
                    }
                } else if constexpr (is_generated_stored<Option>::value) {
                    result += " GENERATED ALWAYS AS (" +
                              serialize_constant_expression(table, option.expression, false) + ") STORED";
                } else if constexpr (is_references<Option>::value) {
                    if (parts == definition_parts::all) {
                        result += references_sql(tables, option);
                    }
                }
            });
            return result;
        }

        template<class Tables, class Table, class E>
        std::string table_constraint_definition(const Tables &tables, const Table &table, const E &constraint) {
            if constexpr (is_primary_key_columns<E>::value) {
                return "PRIMARY KEY (" + column_list(table, constraint.members) + ")";
            } else if constexpr (is_unique_columns<E>::value) {
                return "UNIQUE (" + column_list(table, constraint.members) + ")";
            } else if constexpr (is_check<E>::value) {
                return "CHECK (" + serialize_constant_expression(table, constraint.expression, false) + ")";
            } else {
                return "FOREIGN KEY (" + column_list(table, constraint.source) + ")" +
                       references_sql(tables, constraint);
            }
        }

        /**
         *  `("a" ..., "b" ..., PRIMARY KEY (...))`: columns and table constraints in the order of declaration, then the
         *  composite key of columns with primary_key(). `tables` are all the tables of the storage, for references;
         *  `parts` is all or without_foreign_keys.
         */
        template<class Tables, class Table>
        std::string table_elements_sql(const Tables &tables, const Table &table, definition_parts parts) {
            std::string elements;
            iterate_tuple(table.elements, [&tables, &table, &elements, parts](auto &element) {
                using Element = std::decay_t<decltype(element)>;
                if constexpr (is_column<Element>::value) {
                    if (!elements.empty()) {
                        elements += ", ";
                    }
                    elements += column_definition(tables, table, element, parts);
                } else {
                    if (is_foreign_key<Element>::value && parts != definition_parts::all) {
                        return;
                    }
                    if (!elements.empty()) {
                        elements += ", ";
                    }
                    elements += table_constraint_definition(tables, table, element);
                }
            });
            if (Table::column_primary_keys_count > 1) {
                std::string key;
                table.for_each_primary_key_column([&key](auto &column) {
                    if (!key.empty()) {
                        key += ", ";
                    }
                    key += quote_identifier(column.name);
                });
                elements += ", PRIMARY KEY (" + key + ")";
            }
            return "(" + elements + ")";
        }

        /**
         *  `CREATE TABLE "name" (...)` with everything declared, foreign keys included.
         */
        template<class Tables, class Table>
        std::string create_table_sql(const Tables &tables, const Table &table) {
            return "CREATE TABLE " + quote_table_name(table) + " " +
                   table_elements_sql(tables, table, definition_parts::all);
        }
    }
}
