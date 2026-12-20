#pragma once

#include <string>  //  std::string
#include <string_view>  //  std::string_view
#include <tuple>  //  std::get
#include <type_traits>  //  std::decay_t, std::is_same

#include "../executor/parameters.hpp"
#include "../expressions/window.hpp"
#include "../tuple_helper.hpp"
#include "conditions.hpp"
#include "query_expression.hpp"
#include "quote_identifier.hpp"

namespace psql_orm {
    namespace internal {

        template<class Tables, class B>
        std::string serialize_frame_bound(const Tables &tables, const B &bound, parameters &values) {
            if constexpr (std::is_same<B, unbounded_preceding_t>::value) {
                return "UNBOUNDED PRECEDING";
            } else if constexpr (std::is_same<B, current_row_t>::value) {
                return "CURRENT ROW";
            } else if constexpr (std::is_same<B, unbounded_following_t>::value) {
                return "UNBOUNDED FOLLOWING";
            } else if constexpr (is_preceding<B>::value) {
                return serialize_query_expression(tables, bound.expression, values, true) + " PRECEDING";
            } else {
                return serialize_query_expression(tables, bound.expression, values, true) + " FOLLOWING";
            }
        }

        inline std::string_view frame_keyword(frame_type type) {
            switch (type) {
                case frame_type::rows:
                    return "ROWS";
                case frame_type::range:
                    return "RANGE";
                case frame_type::groups:
                    break;
            }
            return "GROUPS";
        }

        inline std::string_view frame_exclude_keyword(frame_exclude exclude) {
            switch (exclude) {
                case frame_exclude::current_row:
                    return " EXCLUDE CURRENT ROW";
                case frame_exclude::group:
                    return " EXCLUDE GROUP";
                case frame_exclude::ties:
                    return " EXCLUDE TIES";
                case frame_exclude::no_others:
                    break;
            }
            return "";
        }

        /**
         *  `PARTITION BY ... ORDER BY ... ROWS BETWEEN ... AND ...` of the elements of a window, in this order
         *  whatever the order of the arguments, so that the numbers of the parameters follow the text.
         */
        template<class Tables, class Arguments>
        std::string serialize_window_spec(const Tables &tables, const Arguments &arguments, parameters &values) {
            std::string result;
            iterate_tuple(arguments, [&tables, &values, &result](auto &argument) {
                using A = std::decay_t<decltype(argument)>;
                if constexpr (is_partition_by<A>::value) {
                    result += "PARTITION BY ";
                    bool first = true;
                    iterate_tuple(argument.expressions, [&tables, &values, &result, &first](auto &expression) {
                        if (!first) {
                            result += ", ";
                        }
                        first = false;
                        result += serialize_query_expression(tables, expression, values, false);
                    });
                }
            });
            iterate_tuple(arguments, [&tables, &values, &result](auto &argument) {
                using A = std::decay_t<decltype(argument)>;
                if constexpr (condition_traits<A>::orders > 0) {
                    result += (result.empty() ? "" : " ");
                    result += "ORDER BY " + serialize_order_by(tables, argument, values);
                }
            });
            iterate_tuple(arguments, [&tables, &values, &result](auto &argument) {
                using A = std::decay_t<decltype(argument)>;
                if constexpr (is_frame_spec<A>::value) {
                    result += (result.empty() ? "" : " ");
                    result += std::string(frame_keyword(argument.type)) + " BETWEEN ";
                    result += serialize_frame_bound(tables, argument.start, values);
                    result += " AND ";
                    result += serialize_frame_bound(tables, argument.end, values);
                    result += frame_exclude_keyword(argument.exclude);
                }
            });
            return result;
        }

        /**
         *  `name(arguments...)` of a window function, before its OVER.
         */
        template<class Tables, class Function, class ...Args>
        struct query_expression_serializer<Tables, window_function_t<Function, Args...>> {
            static std::string serialize(const Tables &tables, const window_function_t<Function, Args...> &call,
                                         parameters &values, bool) {
                std::string result = std::string(Function::name) + "(";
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

        /**
         *  `function OVER (...)`, `function OVER "w"`.
         */
        template<class Tables, class F, class ...Args>
        struct query_expression_serializer<Tables, over_t<F, Args...>> {
            static std::string serialize(const Tables &tables, const over_t<F, Args...> &node, parameters &values,
                                         bool nested) {
                std::string result = serialize_query_expression(tables, node.function, values, false) + " OVER ";
                if constexpr (is_window_ref_only<Args...>::value) {
                    result += quote_identifier(std::get<0>(node.arguments).name);
                } else {
                    result += "(" + serialize_window_spec(tables, node.arguments, values) + ")";
                }
                return nested ? "(" + result + ")" : result;
            }
        };

        /**
         *  ` WINDOW "a" AS (...), "b" AS (...)` of the window(...) clauses among `clauses`, empty without one.
         */
        template<class Tables, class Clauses>
        std::string serialize_windows(const Tables &tables, const Clauses &clauses, parameters &values) {
            std::string result;
            iterate_tuple(clauses, [&tables, &values, &result](auto &clause) {
                using C = std::decay_t<decltype(clause)>;
                if constexpr (is_window_defn<C>::value) {
                    result += result.empty() ? " WINDOW " : ", ";
                    result += quote_identifier(clause.name) + " AS (" +
                              serialize_window_spec(tables, clause.arguments, values) + ")";
                }
            });
            return result;
        }
    }
}
