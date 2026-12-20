#pragma once

#include <string>  //  std::string
#include <tuple>  //  std::get
#include <type_traits>  //  std::is_same, std::decay_t, std::false_type

#include "../column_traits.hpp"
#include "../table_traits.hpp"
#include "../tuple_helper.hpp"
#include "../executor/parameters.hpp"
#include "../expressions/expression.hpp"
#include "../expressions/operators.hpp"
#include "../expressions/functions.hpp"
#include "../expressions/assign.hpp"
#include "../expressions/aggregates.hpp"
#include "../expressions/cast.hpp"
#include "../expressions/exists.hpp"
#include "../types/nullable.hpp"
#include "../types/type_traits.hpp"
#include "../statements/on_conflict.hpp"
#include "../statements/select.hpp"
#include "quote_identifier.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  An expression of a query (D7): every constant becomes the next parameter of `values`, `$n`; a column is
         *  qualified with the name of its table, `"users"."email"`, so it is never ambiguous with `excluded` or a
         *  joined table. Operators nest in parentheses as in serialize_constant_expression.
         */
        template<class Tables, class E>
        std::string serialize_query_expression(const Tables &tables, const E &expression, parameters &values,
                                               bool nested);

        template<class Tables, class E>
        struct query_expression_serializer;

        /**
         *  The SQL of a subquery without parentheses, its values numbered after those before it; defined with
         *  serialize_select.
         */
        template<class Tables, class Q>
        std::string serialize_subquery(const Tables &tables, const Q &query, parameters &values);

        /**
         *  The values of IN are one subquery: `IN (SELECT ...)`, not a list of one value.
         */
        template<class ...Vs>
        struct is_subquery_list : std::false_type {};

        template<class Q>
        struct is_subquery_list<Q> : is_subquery<Q> {};

        template<class Tables, class M>
        struct query_expression_serializer<Tables, column_pointer_t<M>> {
            static std::string serialize(const Tables &tables, const column_pointer_t<M> &column, parameters &,
                                         bool) {
                std::string result;
                with_table_column(tables, column.member_pointer, [&result](auto &table, auto &found) {
                    result = quote_identifier(table.name) + "." + quote_identifier(found.name);
                });
                return result;
            }
        };

        template<class Tables, class M>
        struct query_expression_serializer<Tables, excluded_t<M>> {
            static std::string serialize(const Tables &tables, const excluded_t<M> &column, parameters &, bool) {
                std::string result;
                with_table_column(tables, column.member_pointer, [&result](auto &, auto &found) {
                    result = "excluded." + quote_identifier(found.name);
                });
                return result;
            }
        };

        template<class Tables, class T>
        struct query_expression_serializer<Tables, literal_t<T>> {
            static std::string serialize(const Tables &, const literal_t<T> &literal, parameters &values, bool) {
                values.add(literal.value);
                return parameter_placeholder(values.size());
            }
        };

        template<class Tables, class L, class R>
        struct query_expression_serializer<Tables, binary_operator_t<L, R>> {
            static std::string serialize(const Tables &tables, const binary_operator_t<L, R> &node,
                                         parameters &values, bool nested) {
                //  one statement each: the operands of + are evaluated in no set order, the parameters are numbered
                //  from left to right
                std::string result = serialize_query_expression(tables, node.lhs, values, true);
                result += " " + std::string(node.sign) + " ";
                result += serialize_query_expression(tables, node.rhs, values, true);
                return nested ? "(" + result + ")" : result;
            }
        };

        template<class Tables, class E>
        struct query_expression_serializer<Tables, prefix_operator_t<E>> {
            static std::string serialize(const Tables &tables, const prefix_operator_t<E> &node, parameters &values,
                                         bool nested) {
                //  a space after NOT, none after the minus
                std::string result = std::string(node.sign) + (node.sign == "-" ? "" : " ") +
                                     serialize_query_expression(tables, node.operand, values, true);
                return nested ? "(" + result + ")" : result;
            }
        };

        template<class Tables, class E>
        struct query_expression_serializer<Tables, postfix_operator_t<E>> {
            static std::string serialize(const Tables &tables, const postfix_operator_t<E> &node,
                                         parameters &values, bool nested) {
                std::string result = serialize_query_expression(tables, node.operand, values, true) + " " +
                                     std::string(node.sign);
                return nested ? "(" + result + ")" : result;
            }
        };

        template<class Tables, class E, class ...Vs>
        struct query_expression_serializer<Tables, in_t<E, Vs...>> {
            static std::string serialize(const Tables &tables, const in_t<E, Vs...> &node, parameters &values,
                                         bool nested) {
                std::string result = serialize_query_expression(tables, node.operand, values, true) +
                                     (node.negated ? " NOT IN (" : " IN (");
                if constexpr (is_subquery_list<Vs...>::value) {
                    result += serialize_subquery(tables, std::get<0>(node.values), values);
                } else {
                    bool first = true;
                    iterate_tuple(node.values, [&tables, &values, &result, &first](auto &value) {
                        if (!first) {
                            result += ", ";
                        }
                        first = false;
                        result += serialize_query_expression(tables, value, values, false);
                    });
                }
                result += ")";
                return nested ? "(" + result + ")" : result;
            }
        };

        template<class Tables, class E, class T>
        struct query_expression_serializer<Tables, in_values_t<E, T>> {
            static std::string serialize(const Tables &tables, const in_values_t<E, T> &node, parameters &values,
                                         bool nested) {
                if (node.values.empty()) {
                    return node.negated ? "TRUE" : "FALSE";
                }
                std::string result = serialize_query_expression(tables, node.operand, values, true) +
                                     (node.negated ? " NOT IN (" : " IN (");
                bool first = true;
                for (const T &value : node.values) {
                    if (!first) {
                        result += ", ";
                    }
                    first = false;
                    values.add(value);
                    result += parameter_placeholder(values.size());
                }
                result += ")";
                return nested ? "(" + result + ")" : result;
            }
        };

        template<class Tables, class E, class Low, class High>
        struct query_expression_serializer<Tables, between_t<E, Low, High>> {
            static std::string serialize(const Tables &tables, const between_t<E, Low, High> &node,
                                         parameters &values, bool nested) {
                std::string result = serialize_query_expression(tables, node.operand, values, true);
                result += node.negated ? " NOT BETWEEN " : " BETWEEN ";
                result += serialize_query_expression(tables, node.low, values, true);
                result += " AND ";
                result += serialize_query_expression(tables, node.high, values, true);
                return nested ? "(" + result + ")" : result;
            }
        };

        template<class Tables, class ...Args>
        struct query_expression_serializer<Tables, function_call_t<Args...>> {
            static std::string serialize(const Tables &tables, const function_call_t<Args...> &call,
                                         parameters &values, bool) {
                std::string result = std::string(call.name) + "(";
                bool first = true;
                iterate_tuple(call.arguments, [&tables, &values, &result, &first](auto &argument) {
                    if (!first) {
                        result += ", ";
                    }
                    first = false;
                    result += serialize_query_expression(tables, argument, values, false);
                });
                return result + ")";
            }
        };

        template<class Tables, class Function, class E, class F>
        struct query_expression_serializer<Tables, aggregate_t<Function, E, F>> {
            static std::string serialize(const Tables &tables, const aggregate_t<Function, E, F> &aggregate,
                                         parameters &values, bool) {
                std::string result = std::string(Function::name) + "(";
                if constexpr (std::is_same<E, star_t>::value) {
                    result += "*";
                } else {
                    result += serialize_query_expression(tables, aggregate.argument, values, false);
                }
                result += ")";
                if constexpr (!std::is_same<F, no_filter_t>::value) {
                    result += " FILTER (WHERE " +
                              serialize_query_expression(tables, aggregate.filter_condition.expression, values, false) +
                              ")";
                }
                return result;
            }
        };

        template<class Tables, class T, class E>
        struct query_expression_serializer<Tables, cast_t<T, E>> {
            static std::string serialize(const Tables &tables, const cast_t<T, E> &node, parameters &values, bool) {
                using value_type = typename nullable_traits<T>::value_type;
                return "CAST(" + serialize_query_expression(tables, node.expression, values, false) + " AS " +
                       std::string(type_traits<value_type>::sql_type_name) + ")";
            }
        };

        template<class Tables, class E>
        struct query_expression_serializer<Tables, distinct_t<E>> {
            static std::string serialize(const Tables &tables, const distinct_t<E> &node, parameters &values, bool) {
                return "DISTINCT " + serialize_query_expression(tables, node.expression, values, false);
            }
        };

        template<class Tables, class Q>
        struct query_expression_serializer<Tables, exists_t<Q>> {
            static std::string serialize(const Tables &tables, const exists_t<Q> &node, parameters &values, bool) {
                return "EXISTS (" + serialize_subquery(tables, node.query, values) + ")";
            }
        };

        template<class Tables, class E>
        std::string serialize_query_expression(const Tables &tables, const E &expression, parameters &values,
                                               bool nested) {
            return query_expression_serializer<Tables, E>::serialize(tables, expression, values, nested);
        }

        /**
         *  `"a" = value, "b" = value` of `SET` for a row of `table`: the column assigned unqualified, as PostgreSQL
         *  requires, the value as an expression of a query.
         */
        template<class Tables, class Table, class ...As>
        std::string serialize_set(const Tables &tables, const Table &table, const set_t<As...> &assigns,
                                  parameters &values) {
            std::string result;
            iterate_tuple(assigns.assigns, [&tables, &table, &values, &result](auto &assign) {
                using Assign = std::decay_t<decltype(assign)>;
                using Left = typename Assign::left_type;
                static_assert(std::is_same<member_object_type_t<typename Left::member_pointer_t>,
                                           typename Table::object_type>::value,
                              "set(...) assigns columns of the table that is written");
                if (!result.empty()) {
                    result += ", ";
                }
                table.with_column(assign.lhs.member_pointer, [&result](auto &column) {
                    result += quote_identifier(column.name);
                });
                result += " = " + serialize_query_expression(tables, assign.rhs, values, false);
            });
            return result;
        }
    }
}
