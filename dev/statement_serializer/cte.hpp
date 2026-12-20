#pragma once

#include <cstddef>  //  std::size_t
#include <string>  //  std::string
#include <system_error>  //  std::system_error
#include <tuple>  //  std::tuple, std::tuple_cat, std::get, std::tuple_size, std::apply
#include <type_traits>  //  std::decay_t, std::is_member_object_pointer, std::is_same
#include <utility>  //  std::index_sequence, std::make_index_sequence
#include <vector>  //  std::vector

#include "../column_traits.hpp"
#include "../errors/orm_error_code.hpp"
#include "../executor/parameters.hpp"
#include "../expressions/alias.hpp"
#include "../statements/cte.hpp"
#include "../statements/cte_row.hpp"
#include "../table_traits.hpp"
#include "../tuple_helper.hpp"
#include "query_expression.hpp"
#include "quote_identifier.hpp"
#include "select.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  The query of a select or the first one of a compound, which names the columns of a common table
         *  expression.
         */
        template<class Q>
        const auto &anchor_of(const Q &query) {
            if constexpr (is_compound<Q>::value) {
                return anchor_of(std::get<0>(query.queries));
            } else {
                return query;
            }
        }

        /**
         *  Calls `callable(expression)` for each selected expression, in their order.
         */
        template<class S, class L>
        void iterate_selected(const S &selected, const L &callable) {
            if constexpr (is_distinct<S>::value) {
                iterate_selected(selected.expression, callable);
            } else if constexpr (is_columns<S>::value) {
                iterate_tuple(selected.expressions, callable);
            } else {
                callable(selected);
            }
        }

        /**
         *  The expression of as<A>(expression), any other as it is.
         */
        template<class E>
        const auto &unaliased(const E &expression) {
            if constexpr (is_as<E>::value) {
                return expression.expression;
            } else {
                return expression;
            }
        }

        /**
         *  Whether a selected expression names its column by the member pointer `field`: a column, or a column of
         *  a common table expression named by a member pointer.
         */
        template<class E, class F>
        bool selects_member(const E &expression, F field) {
            if constexpr (is_column_pointer<E>::value) {
                if constexpr (std::is_same<typename E::member_pointer_t, F>::value) {
                    return expression.member_pointer == field;
                } else {
                    return false;
                }
            } else if constexpr (is_cte_column<E>::value) {
                if constexpr (std::is_same<typename E::field_type, F>::value) {
                    return expression.field == field;
                } else {
                    return false;
                }
            } else {
                return false;
            }
        }

        /**
         *  A common table expression as a table of the statement of with(...): its name and the names of its
         *  columns, found as the tables of the storage are by find_table_by_object<M>.
         */
        template<class C>
        struct cte_table_t {
            using object_type = typename C::moniker_type;

            /**
             *  The name of the column of column<M>(field); throws orm_error_code::column_not_found for a member
             *  pointer the query does not select and for a common table expression whose columns are not known yet,
             *  one after the one that reads it.
             */
            template<class F>
            const std::string &column_name(const F &field) const {
                std::size_t index = cte_column_index<C, F>::value;
                if constexpr (std::is_member_object_pointer<F>::value) {
                    bool found = false;
                    std::size_t position = 0;
                    iterate_selected(anchor_of(this->definition->query).selected,
                                     [&field, &found, &index, &position](auto &expression) {
                                         if (!found && selects_member(unaliased(expression), field)) {
                                             found = true;
                                             index = position;
                                         }
                                         ++position;
                                     });
                    if (!found) {
                        throw std::system_error(make_error_code(orm_error_code::column_not_found),
                                                "not selected by the common table expression \"" + this->name + "\"");
                    }
                }
                if (index >= this->column_names.size()) {
                    throw std::system_error(make_error_code(orm_error_code::column_not_found),
                                            "a column of the common table expression \"" + this->name +
                                                "\", defined after the one that reads it");
                }
                return this->column_names[index];
            }

            std::string name;
            std::vector<std::string> column_names;
            const C *definition;
        };

        /**
         *  The names of the columns of a common table expression: those of cte<M>(aliases...), or of its query, the
         *  alias of as<A>(...), the name of a column, the name of a column of another common table expression, and
         *  the position from 1 for any other expression.
         */
        template<class Tables, class C>
        std::vector<std::string> cte_column_names(const Tables &tables, const C &definition) {
            std::vector<std::string> names;
            if constexpr (std::tuple_size<typename C::columns_type>::value > 0) {
                iterate_tuple(typename C::columns_type{}, [&names](auto alias) {
                    names.push_back(decltype(alias)::get());
                });
            } else {
                iterate_selected(anchor_of(definition.query).selected, [&tables, &names](auto &expression) {
                    using E = std::decay_t<decltype(expression)>;
                    if constexpr (is_as<E>::value) {
                        names.push_back(E::alias_type::get());
                    } else if constexpr (is_column_pointer<E>::value) {
                        with_table_column(tables, expression.member_pointer, [&names](auto &, auto &column) {
                            names.push_back(column.name);
                        });
                    } else if constexpr (is_cte_column<E>::value) {
                        names.push_back(
                            find_table_by_object<typename E::moniker_type>(tables).column_name(expression.field));
                    } else {
                        names.push_back(std::to_string(names.size() + 1));
                    }
                });
            }
            return names;
        }

        /**
         *  The tables of the storage followed by those of the common table expressions, their columns named in the
         *  order of the common table expressions.
         */
        template<class Tables, class ...CTEs, std::size_t ...Is>
        auto make_cte_tables(const Tables &tables, const std::tuple<CTEs...> &ctes, std::index_sequence<Is...>) {
            auto result = std::tuple_cat(
                tables,
                std::make_tuple(cte_table_t<CTEs>{CTEs::moniker_type::get(), {}, &std::get<Is>(ctes)}...));
            constexpr std::size_t base = std::tuple_size<Tables>::value;
            ((std::get<base + Is>(result).column_names = cte_column_names(result, std::get<Is>(ctes))), ...);
            return result;
        }

        /**
         *  `WITH [RECURSIVE] "a"("x", "y") AS (query), ... query`, the names of the selected expressions of the last
         *  query; the parameters are numbered in the order of the text, those of the common table expressions first.
         */
        template<class Tables, class E, class ...CTEs>
        select_statement serialize_with(const Tables &tables, const with_t<E, CTEs...> &statement,
                                        parameters &values) {
            const auto cteTables = make_cte_tables(tables, statement.ctes, std::make_index_sequence<sizeof...(CTEs)>{});
            std::string sql = statement.recursive ? "WITH RECURSIVE " : "WITH ";
            bool first = true;
            iterate_tuple(statement.ctes, [&cteTables, &values, &sql, &first](auto &definition) {
                using C = std::decay_t<decltype(definition)>;
                if (!first) {
                    sql += ", ";
                }
                first = false;
                auto &table = find_table_by_object<typename C::moniker_type>(cteTables);
                sql += quote_identifier(table.name) + "(";
                bool firstColumn = true;
                for (const std::string &column : table.column_names) {
                    if (!firstColumn) {
                        sql += ", ";
                    }
                    firstColumn = false;
                    sql += quote_identifier(column);
                }
                sql += ") AS (" + serialize_query(cteTables, definition.query, values).sql + ")";
            });
            select_statement result = serialize_query(cteTables, statement.expression, values);
            result.sql = sql + " " + result.sql;
            return result;
        }

        /**
         *  `"cnt"."a"`.
         */
        template<class Tables, class M, class F>
        struct query_expression_serializer<Tables, cte_column_t<M, F>> {
            static std::string serialize(const Tables &tables, const cte_column_t<M, F> &column, parameters &,
                                         bool) {
                auto &table = find_table_by_object<M>(tables);
                return quote_identifier(table.name) + "." + quote_identifier(table.column_name(column.field));
            }
        };
    }
}
