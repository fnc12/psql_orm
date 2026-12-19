#pragma once

#include <string>  //  std::string
#include <type_traits>  //  std::is_same

#include "../column_traits.hpp"
#include "../expressions/expression.hpp"
#include "../expressions/operators.hpp"
#include "../expressions/functions.hpp"
#include "../tuple_helper.hpp"
#include "quote_identifier.hpp"
#include "sql_literal.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  An expression of a utility statement (DEFAULT, CHECK, GENERATED ALWAYS AS): constants as literals (D7),
         *  columns of `table` by their names, unqualified. An operator nested in another operator, or in DEFAULT,
         *  is put in parentheses, so the precedence of the server never regroups it; `nested` is false where the
         *  statement itself puts the expression in parentheses.
         */
        template<class Table, class E>
        std::string serialize_constant_expression(const Table &table, const E &expression, bool nested);

        template<class Table, class E>
        struct constant_expression_serializer;

        template<class Table, class M>
        struct constant_expression_serializer<Table, column_pointer_t<M>> {
            static_assert(std::is_same<member_object_type_t<M>, typename Table::object_type>::value,
                          "a constraint of a table names columns of that table");

            static std::string serialize(const Table &table, const column_pointer_t<M> &column, bool) {
                std::string result;
                table.with_column(column.member_pointer, [&result](auto &found) {
                    result = quote_identifier(found.name);
                });
                return result;
            }
        };

        template<class Table, class T>
        struct constant_expression_serializer<Table, literal_t<T>> {
            static std::string serialize(const Table &, const literal_t<T> &literal, bool) {
                return sql_literal(literal.value);
            }
        };

        template<class Table, class L, class R>
        struct constant_expression_serializer<Table, binary_operator_t<L, R>> {
            static std::string serialize(const Table &table, const binary_operator_t<L, R> &node, bool nested) {
                std::string result = serialize_constant_expression(table, node.lhs, true) + " " +
                                     std::string(node.sign) + " " +
                                     serialize_constant_expression(table, node.rhs, true);
                return nested ? "(" + result + ")" : result;
            }
        };

        template<class Table, class E>
        struct constant_expression_serializer<Table, prefix_operator_t<E>> {
            static std::string serialize(const Table &table, const prefix_operator_t<E> &node, bool nested) {
                //  a space after NOT, none after the minus
                std::string result = std::string(node.sign) + (node.sign == "-" ? "" : " ") +
                                     serialize_constant_expression(table, node.operand, true);
                return nested ? "(" + result + ")" : result;
            }
        };

        template<class Table, class E>
        struct constant_expression_serializer<Table, postfix_operator_t<E>> {
            static std::string serialize(const Table &table, const postfix_operator_t<E> &node, bool nested) {
                std::string result = serialize_constant_expression(table, node.operand, true) + " " +
                                     std::string(node.sign);
                return nested ? "(" + result + ")" : result;
            }
        };

        template<class Table, class E, class ...Vs>
        struct constant_expression_serializer<Table, in_t<E, Vs...>> {
            static std::string serialize(const Table &table, const in_t<E, Vs...> &node, bool nested) {
                std::string result = serialize_constant_expression(table, node.operand, true) +
                                     (node.negated ? " NOT IN (" : " IN (");
                bool first = true;
                iterate_tuple(node.values, [&table, &result, &first](auto &value) {
                    if (!first) {
                        result += ", ";
                    }
                    first = false;
                    result += serialize_constant_expression(table, value, false);
                });
                result += ")";
                return nested ? "(" + result + ")" : result;
            }
        };

        template<class Table, class E, class T>
        struct constant_expression_serializer<Table, in_values_t<E, T>> {
            static std::string serialize(const Table &table, const in_values_t<E, T> &node, bool nested) {
                if (node.values.empty()) {
                    return node.negated ? "TRUE" : "FALSE";
                }
                std::string result = serialize_constant_expression(table, node.operand, true) +
                                     (node.negated ? " NOT IN (" : " IN (");
                bool first = true;
                for (const T &value : node.values) {
                    if (!first) {
                        result += ", ";
                    }
                    first = false;
                    result += sql_literal(value);
                }
                result += ")";
                return nested ? "(" + result + ")" : result;
            }
        };

        template<class Table, class E, class Low, class High>
        struct constant_expression_serializer<Table, between_t<E, Low, High>> {
            static std::string serialize(const Table &table, const between_t<E, Low, High> &node, bool nested) {
                std::string result = serialize_constant_expression(table, node.operand, true) +
                                     (node.negated ? " NOT BETWEEN " : " BETWEEN ") +
                                     serialize_constant_expression(table, node.low, true) + " AND " +
                                     serialize_constant_expression(table, node.high, true);
                return nested ? "(" + result + ")" : result;
            }
        };

        template<class Table, class ...Args>
        struct constant_expression_serializer<Table, function_call_t<Args...>> {
            static std::string serialize(const Table &table, const function_call_t<Args...> &call, bool) {
                std::string result = std::string(call.name) + "(";
                bool first = true;
                iterate_tuple(call.arguments, [&table, &result, &first](auto &argument) {
                    if (!first) {
                        result += ", ";
                    }
                    first = false;
                    result += serialize_constant_expression(table, argument, false);
                });
                return result + ")";
            }
        };

        template<class Table, class E>
        std::string serialize_constant_expression(const Table &table, const E &expression, bool nested) {
            return constant_expression_serializer<Table, E>::serialize(table, expression, nested);
        }
    }
}
