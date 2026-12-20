#pragma once

#include <algorithm>  //  std::find
#include <string>  //  std::string
#include <system_error>  //  std::system_error
#include <tuple>  //  std::tuple
#include <type_traits>  //  std::decay_t, std::is_same
#include <vector>  //  std::vector

#include "../column_traits.hpp"
#include "../errors/orm_error_code.hpp"
#include "../table_traits.hpp"
#include "../tuple_helper.hpp"
#include "../executor/parameters.hpp"
#include "../expressions/expression.hpp"
#include "../expressions/operators.hpp"
#include "../expressions/functions.hpp"
#include "../expressions/aggregates.hpp"
#include "../expressions/cast.hpp"
#include "../prepared/statements.hpp"
#include "../statements/conditions.hpp"
#include "../statements/select.hpp"
#include "../statements/compound.hpp"
#include "../statements/cte.hpp"
#include "../expressions/alias.hpp"
#include "conditions.hpp"
#include "query_expression.hpp"
#include "quote_identifier.hpp"
#include "window.hpp"

namespace psql_orm {
    namespace internal {

        inline void add_name(std::vector<std::string> &names, const std::string &name) {
            if (std::find(names.begin(), names.end(), name) == names.end()) {
                names.push_back(name);
            }
        }

        /**
         *  The tables whose columns an expression or a clause names, in the order they appear: the FROM of a
         *  select without from<T>().
         */
        template<class E>
        struct column_tables {
            template<class Tables>
            static void collect(const Tables &, const E &, std::vector<std::string> &) {}
        };

        template<class Tables, class E>
        void collect_column_tables(const Tables &tables, const E &expression, std::vector<std::string> &names) {
            column_tables<E>::collect(tables, expression, names);
        }

        template<class Tables, class Tuple>
        void collect_column_tables_of_all(const Tables &tables, const Tuple &expressions,
                                          std::vector<std::string> &names) {
            iterate_tuple(expressions, [&tables, &names](auto &expression) {
                collect_column_tables(tables, expression, names);
            });
        }

        template<class M>
        struct column_tables<column_pointer_t<M>> {
            template<class Tables>
            static void collect(const Tables &tables, const column_pointer_t<M> &, std::vector<std::string> &names) {
                add_name(names, find_table_by_object<member_object_type_t<M>>(tables).name);
            }
        };

        template<class L, class R>
        struct column_tables<binary_operator_t<L, R>> {
            template<class Tables>
            static void collect(const Tables &tables, const binary_operator_t<L, R> &node,
                                std::vector<std::string> &names) {
                collect_column_tables(tables, node.lhs, names);
                collect_column_tables(tables, node.rhs, names);
            }
        };

        template<class E>
        struct column_tables<prefix_operator_t<E>> {
            template<class Tables>
            static void collect(const Tables &tables, const prefix_operator_t<E> &node,
                                std::vector<std::string> &names) {
                collect_column_tables(tables, node.operand, names);
            }
        };

        template<class E>
        struct column_tables<postfix_operator_t<E>> {
            template<class Tables>
            static void collect(const Tables &tables, const postfix_operator_t<E> &node,
                                std::vector<std::string> &names) {
                collect_column_tables(tables, node.operand, names);
            }
        };

        template<class E, class ...Vs>
        struct column_tables<in_t<E, Vs...>> {
            template<class Tables>
            static void collect(const Tables &tables, const in_t<E, Vs...> &node, std::vector<std::string> &names) {
                collect_column_tables(tables, node.operand, names);
                collect_column_tables_of_all(tables, node.values, names);
            }
        };

        template<class E, class T>
        struct column_tables<in_values_t<E, T>> {
            template<class Tables>
            static void collect(const Tables &tables, const in_values_t<E, T> &node,
                                std::vector<std::string> &names) {
                collect_column_tables(tables, node.operand, names);
            }
        };

        template<class E, class Low, class High>
        struct column_tables<between_t<E, Low, High>> {
            template<class Tables>
            static void collect(const Tables &tables, const between_t<E, Low, High> &node,
                                std::vector<std::string> &names) {
                collect_column_tables(tables, node.operand, names);
                collect_column_tables(tables, node.low, names);
                collect_column_tables(tables, node.high, names);
            }
        };

        template<class ...Args>
        struct column_tables<function_call_t<Args...>> {
            template<class Tables>
            static void collect(const Tables &tables, const function_call_t<Args...> &call,
                                std::vector<std::string> &names) {
                collect_column_tables_of_all(tables, call.arguments, names);
            }
        };

        template<class Function, class E, class F>
        struct column_tables<aggregate_t<Function, E, F>> {
            template<class Tables>
            static void collect(const Tables &tables, const aggregate_t<Function, E, F> &aggregate,
                                std::vector<std::string> &names) {
                collect_column_tables(tables, aggregate.argument, names);
                collect_column_tables(tables, aggregate.filter_condition, names);
            }
        };

        template<class T, class E>
        struct column_tables<cast_t<T, E>> {
            template<class Tables>
            static void collect(const Tables &tables, const cast_t<T, E> &node, std::vector<std::string> &names) {
                collect_column_tables(tables, node.expression, names);
            }
        };

        template<class E>
        struct column_tables<where_t<E>> {
            template<class Tables>
            static void collect(const Tables &tables, const where_t<E> &condition, std::vector<std::string> &names) {
                collect_column_tables(tables, condition.expression, names);
            }
        };

        template<class E>
        struct column_tables<order_by_t<E>> {
            template<class Tables>
            static void collect(const Tables &tables, const order_by_t<E> &term, std::vector<std::string> &names) {
                collect_column_tables(tables, term.expression, names);
            }
        };

        template<class ...Os>
        struct column_tables<multi_order_by_t<Os...>> {
            template<class Tables>
            static void collect(const Tables &tables, const multi_order_by_t<Os...> &terms,
                                std::vector<std::string> &names) {
                collect_column_tables_of_all(tables, terms.terms, names);
            }
        };

        template<class H, class ...Es>
        struct column_tables<group_by_t<H, Es...>> {
            template<class Tables>
            static void collect(const Tables &tables, const group_by_t<H, Es...> &grouping,
                                std::vector<std::string> &names) {
                collect_column_tables_of_all(tables, grouping.expressions, names);
                collect_column_tables(tables, grouping.having_condition, names);
            }
        };

        template<class ...Es>
        struct column_tables<columns_t<Es...>> {
            template<class Tables>
            static void collect(const Tables &tables, const columns_t<Es...> &selected,
                                std::vector<std::string> &names) {
                collect_column_tables_of_all(tables, selected.expressions, names);
            }
        };

        template<class A, class E>
        struct column_tables<as_t<A, E>> {
            template<class Tables>
            static void collect(const Tables &tables, const as_t<A, E> &node, std::vector<std::string> &names) {
                collect_column_tables(tables, node.expression, names);
            }
        };

        template<class M, class F>
        struct column_tables<cte_column_t<M, F>> {
            template<class Tables>
            static void collect(const Tables &tables, const cte_column_t<M, F> &, std::vector<std::string> &names) {
                add_name(names, find_table_by_object<M>(tables).name);
            }
        };

        template<class E>
        struct column_tables<distinct_t<E>> {
            template<class Tables>
            static void collect(const Tables &tables, const distinct_t<E> &node, std::vector<std::string> &names) {
                collect_column_tables(tables, node.expression, names);
            }
        };

        template<class ...Es>
        struct column_tables<distinct_on_t<Es...>> {
            template<class Tables>
            static void collect(const Tables &tables, const distinct_on_t<Es...> &clause,
                                std::vector<std::string> &names) {
                collect_column_tables_of_all(tables, clause.expressions, names);
            }
        };

        template<class Function, class ...Args>
        struct column_tables<window_function_t<Function, Args...>> {
            template<class Tables>
            static void collect(const Tables &tables, const window_function_t<Function, Args...> &call,
                                std::vector<std::string> &names) {
                collect_column_tables_of_all(tables, call.arguments, names);
            }
        };

        template<class ...Es>
        struct column_tables<partition_by_t<Es...>> {
            template<class Tables>
            static void collect(const Tables &tables, const partition_by_t<Es...> &partition,
                                std::vector<std::string> &names) {
                collect_column_tables_of_all(tables, partition.expressions, names);
            }
        };

        /**
         *  The tables of the function and of PARTITION BY and ORDER BY of its window.
         */
        template<class F, class ...Args>
        struct column_tables<over_t<F, Args...>> {
            template<class Tables>
            static void collect(const Tables &tables, const over_t<F, Args...> &node, std::vector<std::string> &names) {
                collect_column_tables(tables, node.function, names);
                collect_column_tables_of_all(tables, node.arguments, names);
            }
        };

        template<class ...Args>
        struct column_tables<window_defn_t<Args...>> {
            template<class Tables>
            static void collect(const Tables &tables, const window_defn_t<Args...> &window,
                                std::vector<std::string> &names) {
                collect_column_tables_of_all(tables, window.arguments, names);
            }
        };

        template<class E>
        struct column_tables<on_t<E>> {
            template<class Tables>
            static void collect(const Tables &tables, const on_t<E> &constraint, std::vector<std::string> &names) {
                collect_column_tables(tables, constraint.expression, names);
            }
        };

        /**
         *  The tables of ON; USING names columns of the joined table only.
         */
        template<join_kind Kind, class O, class C>
        struct column_tables<join_t<Kind, O, C>> {
            template<class Tables>
            static void collect(const Tables &tables, const join_t<Kind, O, C> &join,
                                std::vector<std::string> &names) {
                collect_column_tables(tables, join.constraint, names);
            }
        };

        /**
         *  The SQL of a select and a name for each selected expression, for the messages of errors: the column
         *  name for a column, the alias of as<A>(...), the SQL of the expression for anything else.
         */
        struct select_statement {
            std::string sql;
            std::vector<std::string> names;
        };

        template<class Tables, class E>
        void serialize_selected_expression(const Tables &tables, const E &expression, parameters &values,
                                           std::string &sql, std::vector<std::string> &names) {
            if constexpr (is_as<E>::value) {
                const std::string alias = E::alias_type::get();
                if (!names.empty()) {
                    sql += ", ";
                }
                sql += serialize_query_expression(tables, expression.expression, values, false) + " AS " +
                       quote_identifier(alias);
                names.push_back(alias);
            } else {
                const std::string expressionSql = serialize_query_expression(tables, expression, values, false);
                if (!names.empty()) {
                    sql += ", ";
                }
                sql += expressionSql;
                if constexpr (is_column_pointer<E>::value) {
                    with_table_column(tables, expression.member_pointer, [&names](auto &, auto &column) {
                        names.push_back(column.name);
                    });
                } else if constexpr (is_cte_column<E>::value) {
                    names.push_back(
                        find_table_by_object<typename E::moniker_type>(tables).column_name(expression.field));
                } else {
                    names.push_back(expressionSql);
                }
            }
        }

        template<class Tables, class S>
        void serialize_selected(const Tables &tables, const S &selected, parameters &values, std::string &sql,
                                std::vector<std::string> &names) {
            if constexpr (is_distinct<S>::value) {
                sql += "DISTINCT ";
                serialize_selected(tables, selected.expression, values, sql, names);
            } else if constexpr (is_columns<S>::value) {
                iterate_tuple(selected.expressions, [&tables, &values, &sql, &names](auto &expression) {
                    serialize_selected_expression(tables, expression, values, sql, names);
                });
            } else {
                serialize_selected_expression(tables, selected, values, sql, names);
            }
        }

        inline std::string_view join_keyword(join_kind kind) {
            switch (kind) {
                case join_kind::inner:
                    return " INNER JOIN ";
                case join_kind::left:
                    return " LEFT JOIN ";
                case join_kind::right:
                    return " RIGHT JOIN ";
                case join_kind::full:
                    return " FULL JOIN ";
                case join_kind::cross:
                    break;
            }
            return " CROSS JOIN ";
        }

        template<class Tables, join_kind Kind, class O, class C>
        std::string serialize_join(const Tables &tables, const join_t<Kind, O, C> &join, parameters &values) {
            auto &table = find_table_by_object<O>(tables);
            std::string result = std::string(join_keyword(Kind)) + quote_identifier(table.name);
            if constexpr (is_using<C>::value) {
                result += " USING (";
                bool first = true;
                iterate_tuple(join.constraint.members, [&table, &result, &first](auto member) {
                    static_assert(std::is_same<member_object_type_t<decltype(member)>, O>::value,
                                  "using_(...) names columns of the joined table");
                    if (!first) {
                        result += ", ";
                    }
                    first = false;
                    table.with_column(member, [&result](auto &column) {
                        result += quote_identifier(column.name);
                    });
                });
                result += ")";
            } else if constexpr (is_join_constraint<C>::value) {
                result += " ON " + serialize_query_expression(tables, join.constraint.expression, values, false);
            }
            return result;
        }

        template<class Tuple>
        struct tuple_select_check;

        template<class ...Args>
        struct tuple_select_check<std::tuple<Args...>> : select_check<std::decay_t<Args>...> {};

        /**
         *  `SELECT [DISTINCT ON (...)] ... FROM ... JOIN ... WHERE ... GROUP BY ... HAVING ... WINDOW ... ORDER BY ...
         *  LIMIT $n OFFSET $m FOR UPDATE ...` of the selected expressions and the clauses, in this order whatever the
         *  order of the arguments, so that the numbers of the parameters follow the text. Without from<T>() the tables
         *  of FROM are those of the columns in the select, its joins (ON), where, group_by and order_by that are not
         *  joined; none, no FROM, and a join without a table in FROM throws orm_error_code::join_without_from before
         *  anything is sent. Several tables of FROM are joined with CROSS JOIN rather than a comma: in PostgreSQL JOIN
         *  binds tighter than a comma, so ON after "a", "b" could not see "a", while the chain of JOINs is
         *  left-associative.
         */
        template<class Tables, class S, class Clauses>
        select_statement serialize_select(const Tables &tables, const S &selected, const Clauses &clauses,
                                          parameters &values) {
            using check = tuple_select_check<Clauses>;
            using conditions = tuple_conditions_check<Clauses>;
            static_assert(check::all_clauses,
                          "a clause of select is expected: from<T>(), a join, where(...), group_by(...), "
                          "order_by(...), multi_order_by(...), limit(...), offset(...), distinct_on(...), "
                          "window(...) or a row lock, for_update()");
            static_assert(check::froms <= 1, "one from<...>(): it takes several tables");
            static_assert(check::group_bys <= 1, "one group_by(...): it takes several expressions");
            static_assert(conditions::wheres <= 1, "one where(...): join the conditions with && or ||");
            static_assert(conditions::orders <= 1, "one order_by(...): several terms go into multi_order_by(...)");
            static_assert(conditions::limits <= 1, "one limit(...)");
            static_assert(conditions::offsets <= 1, "one offset(...): alone or in limit(count, offset(n)), not both");
            static_assert(check::distinct_ons <= 1, "one distinct_on(...): it takes several expressions");
            static_assert(check::distinct_ons == 0 || !is_distinct<S>::value,
                          "distinct(...) or distinct_on(...), not both");

            select_statement statement;
            statement.sql = "SELECT ";
            iterate_tuple(clauses, [&tables, &values, &statement](auto &clause) {
                using C = std::decay_t<decltype(clause)>;
                if constexpr (is_distinct_on<C>::value) {
                    statement.sql += "DISTINCT ON (";
                    bool first = true;
                    iterate_tuple(clause.expressions, [&tables, &values, &statement, &first](auto &expression) {
                        if (!first) {
                            statement.sql += ", ";
                        }
                        first = false;
                        statement.sql += serialize_query_expression(tables, expression, values, false);
                    });
                    statement.sql += ") ";
                }
            });
            serialize_selected(tables, selected, values, statement.sql, statement.names);

            std::vector<std::string> fromNames;
            if constexpr (check::froms > 0) {
                iterate_tuple(clauses, [&tables, &fromNames](auto &clause) {
                    using C = std::decay_t<decltype(clause)>;
                    if constexpr (select_clause_traits<C>::froms > 0) {
                        iterate_tuple(typename C::objects_type{}, [&tables, &fromNames](auto object) {
                            add_name(fromNames, find_table_by_object<decltype(object)>(tables).name);
                        });
                    }
                });
            } else {
                std::vector<std::string> joinedNames;
                iterate_tuple(clauses, [&tables, &joinedNames](auto &clause) {
                    using C = std::decay_t<decltype(clause)>;
                    if constexpr (is_join<C>::value) {
                        joinedNames.push_back(find_table_by_object<typename C::object_type>(tables).name);
                    }
                });
                std::vector<std::string> columnNames;
                collect_column_tables(tables, selected, columnNames);
                iterate_tuple(clauses, [&tables, &columnNames](auto &clause) {
                    collect_column_tables(tables, clause, columnNames);
                });
                for (const std::string &name : columnNames) {
                    if (std::find(joinedNames.begin(), joinedNames.end(), name) == joinedNames.end()) {
                        fromNames.push_back(name);
                    }
                }
                if (fromNames.empty() && check::joins > 0) {
                    throw std::system_error(make_error_code(orm_error_code::join_without_from),
                                            "JOIN \"" + joinedNames.front() + "\"");
                }
            }
            if (!fromNames.empty()) {
                statement.sql += " FROM ";
                bool first = true;
                for (const std::string &name : fromNames) {
                    if (!first) {
                        statement.sql += " CROSS JOIN ";
                    }
                    first = false;
                    statement.sql += quote_identifier(name);
                }
            }

            iterate_tuple(clauses, [&tables, &values, &statement](auto &clause) {
                using C = std::decay_t<decltype(clause)>;
                if constexpr (is_join<C>::value) {
                    statement.sql += serialize_join(tables, clause, values);
                }
            });
            statement.sql += serialize_where(tables, clauses, values);
            iterate_tuple(clauses, [&tables, &values, &statement](auto &clause) {
                using C = std::decay_t<decltype(clause)>;
                if constexpr (select_clause_traits<C>::group_bys > 0) {
                    statement.sql += " GROUP BY ";
                    bool first = true;
                    iterate_tuple(clause.expressions, [&tables, &values, &statement, &first](auto &expression) {
                        if (!first) {
                            statement.sql += ", ";
                        }
                        first = false;
                        statement.sql += serialize_query_expression(tables, expression, values, false);
                    });
                    if constexpr (!std::is_same<typename C::having_type, no_having_t>::value) {
                        statement.sql +=
                            " HAVING " + serialize_query_expression(tables, clause.having_condition, values, false);
                    }
                }
            });
            statement.sql += serialize_windows(tables, clauses, values);
            statement.sql += serialize_order_by_limit_offset(tables, clauses, values);
            statement.sql += serialize_locks(tables, clauses);
            return statement;
        }

        /**
         *  Whether a query in a compound select needs parentheses: a compound, and a select with ORDER BY, LIMIT or
         *  OFFSET, which would otherwise apply to the whole compound or not parse.
         */
        template<class Q>
        struct is_parenthesized_in_compound : is_compound<Q> {};

        template<class S, class ...Args>
        struct is_parenthesized_in_compound<select_t<S, Args...>> {
            using check = tuple_conditions_check<std::tuple<Args...>>;
            static constexpr bool value = check::orders > 0 || check::limits > 0 || check::offsets > 0;
        };

        template<class Tables, class Q>
        select_statement serialize_query(const Tables &tables, const Q &query, parameters &values);

        /**
         *  `query UNION query ...`, the names those of the first query.
         */
        template<class Tables, class ...Qs>
        select_statement serialize_compound(const Tables &tables, const compound_t<Qs...> &compound,
                                            parameters &values) {
            select_statement statement;
            bool first = true;
            iterate_tuple(compound.queries, [&tables, &compound, &values, &statement, &first](auto &query) {
                using Q = std::decay_t<decltype(query)>;
                select_statement serialized = serialize_query(tables, query, values);
                if (first) {
                    statement.names = std::move(serialized.names);
                } else {
                    statement.sql += " " + std::string(compound.keyword) + " ";
                }
                first = false;
                if constexpr (is_parenthesized_in_compound<Q>::value) {
                    statement.sql += "(" + serialized.sql + ")";
                } else {
                    statement.sql += serialized.sql;
                }
            });
            return statement;
        }

        /**
         *  The SQL of a select or a compound select and the names of its selected expressions.
         */
        template<class Tables, class Q>
        select_statement serialize_query(const Tables &tables, const Q &query, parameters &values) {
            if constexpr (is_compound<Q>::value) {
                return serialize_compound(tables, query, values);
            } else {
                return serialize_select(tables, query.selected, query.clauses, values);
            }
        }

        template<class Tables, class Q>
        std::string serialize_subquery(const Tables &tables, const Q &query, parameters &values) {
            return serialize_query(tables, query, values).sql;
        }

        /**
         *  `(SELECT ...)`, a subquery as a value.
         */
        template<class Tables, class S, class ...Args>
        struct query_expression_serializer<Tables, select_t<S, Args...>> {
            static std::string serialize(const Tables &tables, const select_t<S, Args...> &query, parameters &values,
                                         bool) {
                return "(" + serialize_subquery(tables, query, values) + ")";
            }
        };

        template<class Tables, class ...Qs>
        struct query_expression_serializer<Tables, compound_t<Qs...>> {
            static std::string serialize(const Tables &tables, const compound_t<Qs...> &query, parameters &values,
                                         bool) {
                return "(" + serialize_subquery(tables, query, values) + ")";
            }
        };
    }
}
