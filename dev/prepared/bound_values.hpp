#pragma once

#include <cstdint>  //  std::int64_t
#include <tuple>  //  std::tuple, std::tuple_cat, std::apply
#include <type_traits>  //  std::is_same
#include <vector>  //  std::vector

#include "../expressions/aggregates.hpp"
#include "../expressions/assign.hpp"
#include "../expressions/cast.hpp"
#include "../expressions/exists.hpp"
#include "../expressions/window.hpp"
#include "../expressions/expression.hpp"
#include "../expressions/functions.hpp"
#include "../expressions/operators.hpp"
#include "../statements/conditions.hpp"
#include "../statements/on_conflict.hpp"
#include "../statements/select.hpp"
#include "../statements/compound.hpp"
#include "../statements/cte.hpp"
#include "../expressions/alias.hpp"
#include "statements.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  The values of a node that the serializer sends as parameters, as a std::tuple of references to them, in
         *  the order of its SQL text: what get<N>(statement) indexes (D13). A list of in(std::vector) is one value,
         *  the std::vector. Every node is named here, those without values too, so that a new node does not compile
         *  until it is.
         */
        template<class E>
        struct bound_values;

        template<class E>
        auto bound_values_of(E &node) {
            return bound_values<E>::of(node);
        }

        /**
         *  The values of the elements of a tuple, in their order.
         */
        template<class Tuple>
        auto bound_values_of_all(Tuple &nodes) {
            return std::apply(
                [](auto &...elements) {
                    return std::tuple_cat(bound_values_of(elements)...);
                },
                nodes);
        }

        struct no_bound_values {
            template<class E>
            static std::tuple<> of(E &) {
                return {};
            }
        };

        template<class M>
        struct bound_values<column_pointer_t<M>> : no_bound_values {};

        template<class M>
        struct bound_values<excluded_t<M>> : no_bound_values {};

        template<>
        struct bound_values<star_t> : no_bound_values {};

        template<>
        struct bound_values<no_filter_t> : no_bound_values {};

        template<>
        struct bound_values<no_having_t> : no_bound_values {};

        template<>
        struct bound_values<no_join_constraint_t> : no_bound_values {};

        template<class ...Os>
        struct bound_values<from_t<Os...>> : no_bound_values {};

        template<class ...Ms>
        struct bound_values<using_t<Ms...>> : no_bound_values {};

        template<class T>
        struct bound_values<literal_t<T>> {
            static std::tuple<T &> of(literal_t<T> &literal) {
                return {literal.value};
            }
        };

        template<class L, class R>
        struct bound_values<binary_operator_t<L, R>> {
            static auto of(binary_operator_t<L, R> &node) {
                return std::tuple_cat(bound_values_of(node.lhs), bound_values_of(node.rhs));
            }
        };

        template<class E>
        struct bound_values<prefix_operator_t<E>> {
            static auto of(prefix_operator_t<E> &node) {
                return bound_values_of(node.operand);
            }
        };

        template<class E>
        struct bound_values<postfix_operator_t<E>> {
            static auto of(postfix_operator_t<E> &node) {
                return bound_values_of(node.operand);
            }
        };

        template<class E, class ...Vs>
        struct bound_values<in_t<E, Vs...>> {
            static auto of(in_t<E, Vs...> &node) {
                return std::tuple_cat(bound_values_of(node.operand), bound_values_of_all(node.values));
            }
        };

        template<class E, class T>
        struct bound_values<in_values_t<E, T>> {
            static auto of(in_values_t<E, T> &node) {
                return std::tuple_cat(bound_values_of(node.operand), std::tuple<std::vector<T> &>(node.values));
            }
        };

        template<class E, class Low, class High>
        struct bound_values<between_t<E, Low, High>> {
            static auto of(between_t<E, Low, High> &node) {
                return std::tuple_cat(bound_values_of(node.operand),
                                      bound_values_of(node.low),
                                      bound_values_of(node.high));
            }
        };

        template<class ...Args>
        struct bound_values<function_call_t<Args...>> {
            static auto of(function_call_t<Args...> &call) {
                return bound_values_of_all(call.arguments);
            }
        };

        template<class Function, class E, class F>
        struct bound_values<aggregate_t<Function, E, F>> {
            static auto of(aggregate_t<Function, E, F> &aggregate) {
                return std::tuple_cat(bound_values_of(aggregate.argument), bound_values_of(aggregate.filter_condition));
            }
        };

        template<class T, class E>
        struct bound_values<cast_t<T, E>> {
            static auto of(cast_t<T, E> &node) {
                return bound_values_of(node.expression);
            }
        };

        template<class Q>
        struct bound_values<exists_t<Q>> {
            static auto of(exists_t<Q> &node) {
                return bound_values_of(node.query);
            }
        };

        template<>
        struct bound_values<unbounded_preceding_t> : no_bound_values {};

        template<>
        struct bound_values<current_row_t> : no_bound_values {};

        template<>
        struct bound_values<unbounded_following_t> : no_bound_values {};

        template<>
        struct bound_values<window_ref_t> : no_bound_values {};

        template<class E>
        struct bound_values<preceding_t<E>> {
            static auto of(preceding_t<E> &bound) {
                return bound_values_of(bound.expression);
            }
        };

        template<class E>
        struct bound_values<following_t<E>> {
            static auto of(following_t<E> &bound) {
                return bound_values_of(bound.expression);
            }
        };

        template<class Start, class End>
        struct bound_values<frame_spec_t<Start, End>> {
            static auto of(frame_spec_t<Start, End> &frame) {
                return std::tuple_cat(bound_values_of(frame.start), bound_values_of(frame.end));
            }
        };

        template<class ...Es>
        struct bound_values<partition_by_t<Es...>> {
            static auto of(partition_by_t<Es...> &partition) {
                return bound_values_of_all(partition.expressions);
            }
        };

        template<class Function, class ...Args>
        struct bound_values<window_function_t<Function, Args...>> {
            static auto of(window_function_t<Function, Args...> &call) {
                return bound_values_of_all(call.arguments);
            }
        };

        template<class A, class E>
        struct bound_values<as_t<A, E>> {
            static auto of(as_t<A, E> &node) {
                return bound_values_of(node.expression);
            }
        };

        template<class M, class F>
        struct bound_values<cte_column_t<M, F>> : no_bound_values {};

        template<class M, class Cols, class Q>
        struct bound_values<common_table_expression<M, Cols, Q>> {
            static auto of(common_table_expression<M, Cols, Q> &definition) {
                return bound_values_of(definition.query);
            }
        };

        template<class E>
        struct bound_values<where_t<E>> {
            static auto of(where_t<E> &condition) {
                return bound_values_of(condition.expression);
            }
        };

        template<class E>
        struct bound_values<order_by_t<E>> {
            static auto of(order_by_t<E> &term) {
                return bound_values_of(term.expression);
            }
        };

        template<class ...Os>
        struct bound_values<multi_order_by_t<Os...>> {
            static auto of(multi_order_by_t<Os...> &terms) {
                return bound_values_of_all(terms.terms);
            }
        };

        template<class L, class R>
        struct bound_values<assign_t<L, R>> {
            static auto of(assign_t<L, R> &assign) {
                return bound_values_of(assign.rhs);
            }
        };

        template<class ...As>
        struct bound_values<set_t<As...>> {
            static auto of(set_t<As...> &assigns) {
                return bound_values_of_all(assigns.assigns);
            }
        };

        template<class E>
        struct bound_values<distinct_t<E>> {
            static auto of(distinct_t<E> &node) {
                return bound_values_of(node.expression);
            }
        };

        template<class ...Es>
        struct bound_values<distinct_on_t<Es...>> {
            static auto of(distinct_on_t<Es...> &clause) {
                return bound_values_of_all(clause.expressions);
            }
        };

        template<class ...Es>
        struct bound_values<columns_t<Es...>> {
            static auto of(columns_t<Es...> &selected) {
                return bound_values_of_all(selected.expressions);
            }
        };

        template<class E>
        struct bound_values<on_t<E>> {
            static auto of(on_t<E> &constraint) {
                return bound_values_of(constraint.expression);
            }
        };

        template<join_kind Kind, class O, class C>
        struct bound_values<join_t<Kind, O, C>> {
            static auto of(join_t<Kind, O, C> &join) {
                return bound_values_of(join.constraint);
            }
        };

        template<class H, class ...Es>
        struct bound_values<group_by_t<H, Es...>> {
            static auto of(group_by_t<H, Es...> &group) {
                return std::tuple_cat(bound_values_of_all(group.expressions), bound_values_of(group.having_condition));
            }
        };

        /**
         *  The values of the clauses of one kind among `clauses`, in their order: the serializer writes the clauses
         *  of select and of the conditions by kind, whatever the order of the arguments.
         */
        template<class Kind, class Tuple>
        auto bound_values_of_kind(Tuple &clauses) {
            return std::apply(
                [](auto &...elements) {
                    return std::tuple_cat(Kind::of(elements)...);
                },
                clauses);
        }

        struct where_clauses {
            template<class C>
            static auto of(C &clause) {
                if constexpr (condition_traits<C>::wheres > 0) {
                    return bound_values_of(clause);
                } else {
                    return std::tuple<>();
                }
            }
        };

        struct distinct_on_clauses {
            template<class C>
            static auto of(C &clause) {
                if constexpr (is_distinct_on<C>::value) {
                    return bound_values_of(clause);
                } else {
                    return std::tuple<>();
                }
            }
        };

        struct partition_by_elements {
            template<class C>
            static auto of(C &element) {
                if constexpr (is_partition_by<C>::value) {
                    return bound_values_of(element);
                } else {
                    return std::tuple<>();
                }
            }
        };

        struct frame_elements {
            template<class C>
            static auto of(C &element) {
                if constexpr (is_frame_spec<C>::value) {
                    return bound_values_of(element);
                } else {
                    return std::tuple<>();
                }
            }
        };

        struct window_clauses {
            template<class C>
            static auto of(C &clause) {
                if constexpr (is_window_defn<C>::value) {
                    return bound_values_of(clause);
                } else {
                    return std::tuple<>();
                }
            }
        };

        struct join_clauses {
            template<class C>
            static auto of(C &clause) {
                if constexpr (is_join<C>::value) {
                    return bound_values_of(clause);
                } else {
                    return std::tuple<>();
                }
            }
        };

        struct group_by_clauses {
            template<class C>
            static auto of(C &clause) {
                if constexpr (select_clause_traits<C>::group_bys > 0) {
                    return bound_values_of(clause);
                } else {
                    return std::tuple<>();
                }
            }
        };

        struct order_by_clauses {
            template<class C>
            static auto of(C &clause) {
                if constexpr (condition_traits<C>::orders > 0) {
                    return bound_values_of(clause);
                } else {
                    return std::tuple<>();
                }
            }
        };

        //  the count of limit(n) and of limit(n, offset(m))
        struct limit_clauses {
            template<class C>
            static auto of(C &clause) {
                if constexpr (condition_traits<C>::limits > 0) {
                    return std::tuple<std::int64_t &>(clause.count);
                } else {
                    return std::tuple<>();
                }
            }
        };

        //  the offset of offset(m) and of limit(n, offset(m))
        struct offset_clauses {
            template<class C>
            static auto of(C &clause) {
                if constexpr (std::is_same<C, limit_offset_t>::value) {
                    return std::tuple<std::int64_t &>(clause.offset);
                } else if constexpr (std::is_same<C, offset_t>::value) {
                    return std::tuple<std::int64_t &>(clause.count);
                } else {
                    return std::tuple<>();
                }
            }
        };

        /**
         *  The values of the elements of a window as serialize_window_spec writes them: PARTITION BY, ORDER BY,
         *  the frame.
         */
        template<class Arguments>
        auto bound_values_of_window(Arguments &arguments) {
            return std::tuple_cat(bound_values_of_kind<partition_by_elements>(arguments),
                                  bound_values_of_kind<order_by_clauses>(arguments),
                                  bound_values_of_kind<frame_elements>(arguments));
        }

        template<class F, class ...Args>
        struct bound_values<over_t<F, Args...>> {
            static auto of(over_t<F, Args...> &node) {
                return std::tuple_cat(bound_values_of(node.function), bound_values_of_window(node.arguments));
            }
        };

        template<class ...Args>
        struct bound_values<window_defn_t<Args...>> {
            static auto of(window_defn_t<Args...> &window) {
                return bound_values_of_window(window.arguments);
            }
        };

        /**
         *  The values of conditions as serialize_conditions writes them: WHERE, ORDER BY, LIMIT, OFFSET.
         */
        template<class Conditions>
        auto bound_values_of_conditions(Conditions &conditions) {
            return std::tuple_cat(bound_values_of_kind<where_clauses>(conditions),
                                  bound_values_of_kind<order_by_clauses>(conditions),
                                  bound_values_of_kind<limit_clauses>(conditions),
                                  bound_values_of_kind<offset_clauses>(conditions));
        }

        template<class O, class ...Cs>
        struct bound_values<get_all_t<O, Cs...>> {
            static auto of(get_all_t<O, Cs...> &statement) {
                return bound_values_of_conditions(statement.conditions);
            }
        };

        template<class O, class ...Ids>
        struct bound_values<get_t<O, Ids...>> {
            static std::tuple<Ids &...> of(get_t<O, Ids...> &statement) {
                return std::apply([](Ids &...ids) { return std::tuple<Ids &...>(ids...); }, statement.ids);
            }
        };

        template<class O, class ...Ids>
        struct bound_values<remove_t<O, Ids...>> {
            static std::tuple<Ids &...> of(remove_t<O, Ids...> &statement) {
                return std::apply([](Ids &...ids) { return std::tuple<Ids &...>(ids...); }, statement.ids);
            }
        };

        //  the object, as in sqlite_orm, rather than each of its columns
        template<class O>
        struct bound_values<insert_t<O>> {
            static std::tuple<O &> of(insert_t<O> &statement) {
                return {statement.object};
            }
        };

        template<class O>
        struct bound_values<update_t<O>> {
            static std::tuple<O &> of(update_t<O> &statement) {
                return {statement.object};
            }
        };

        template<class O, class ...Cs>
        struct bound_values<remove_all_t<O, Cs...>> {
            static auto of(remove_all_t<O, Cs...> &statement) {
                return bound_values_of_conditions(statement.conditions);
            }
        };

        template<class S, class ...Cs>
        struct bound_values<update_all_t<S, Cs...>> {
            static auto of(update_all_t<S, Cs...> &statement) {
                return std::tuple_cat(bound_values_of(statement.assigns),
                                      bound_values_of_conditions(statement.conditions));
            }
        };

        /**
         *  The values of select as serialize_select writes them: DISTINCT ON, the selected expressions, the joins,
         *  WHERE, GROUP BY and HAVING, WINDOW, ORDER BY, LIMIT, OFFSET.
         */
        template<class S, class ...Args>
        struct bound_values<select_t<S, Args...>> {
            static auto of(select_t<S, Args...> &statement) {
                return std::tuple_cat(bound_values_of_kind<distinct_on_clauses>(statement.clauses),
                                      bound_values_of(statement.selected),
                                      bound_values_of_kind<join_clauses>(statement.clauses),
                                      bound_values_of_kind<where_clauses>(statement.clauses),
                                      bound_values_of_kind<group_by_clauses>(statement.clauses),
                                      bound_values_of_kind<window_clauses>(statement.clauses),
                                      bound_values_of_kind<order_by_clauses>(statement.clauses),
                                      bound_values_of_kind<limit_clauses>(statement.clauses),
                                      bound_values_of_kind<offset_clauses>(statement.clauses));
            }
        };

        /**
         *  The values of with(...) as serialize_with writes them: those of the common table expressions, then of
         *  the query.
         */
        template<class E, class ...CTEs>
        struct bound_values<with_t<E, CTEs...>> {
            static auto of(with_t<E, CTEs...> &statement) {
                return std::tuple_cat(bound_values_of_all(statement.ctes), bound_values_of(statement.expression));
            }
        };

        /**
         *  The values of the queries of a compound select, in their order.
         */
        template<class ...Qs>
        struct bound_values<compound_t<Qs...>> {
            static auto of(compound_t<Qs...> &compound) {
                return bound_values_of_all(compound.queries);
            }
        };
    }
}
