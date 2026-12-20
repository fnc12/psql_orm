#pragma once

#include <string>  //  std::string
#include <tuple>  //  std::tuple
#include <type_traits>  //  std::decay_t, std::is_same

#include "../executor/parameters.hpp"
#include "../statements/conditions.hpp"
#include "../statements/locking.hpp"
#include "../table_traits.hpp"
#include "../tuple_helper.hpp"
#include "query_expression.hpp"
#include "quote_identifier.hpp"

namespace psql_orm {
    namespace internal {

        template<class Tables, class E>
        std::string serialize_order_by_term(const Tables &tables, const order_by_t<E> &term, parameters &values) {
            std::string result = serialize_query_expression(tables, term.expression, values, false);
            if (!term.direction.empty()) {
                result += " " + std::string(term.direction);
            }
            if (!term.nulls.empty()) {
                result += " " + std::string(term.nulls);
            }
            return result;
        }

        template<class Tables, class E>
        std::string serialize_order_by(const Tables &tables, const order_by_t<E> &term, parameters &values) {
            return serialize_order_by_term(tables, term, values);
        }

        template<class Tables, class ...Os>
        std::string serialize_order_by(const Tables &tables, const multi_order_by_t<Os...> &terms,
                                       parameters &values) {
            std::string result;
            iterate_tuple(terms.terms, [&tables, &values, &result](auto &term) {
                if (!result.empty()) {
                    result += ", ";
                }
                result += serialize_order_by_term(tables, term, values);
            });
            return result;
        }

        /**
         *  ` WHERE ...` of the where(...) among `conditions`, empty without it; other elements are skipped.
         */
        template<class Tables, class Conditions>
        std::string serialize_where(const Tables &tables, const Conditions &conditions, parameters &values) {
            std::string result;
            iterate_tuple(conditions, [&tables, &values, &result](auto &condition) {
                using C = std::decay_t<decltype(condition)>;
                if constexpr (condition_traits<C>::wheres > 0) {
                    result += " WHERE " + serialize_query_expression(tables, condition.expression, values, false);
                }
            });
            return result;
        }

        /**
         *  ` ORDER BY ... LIMIT $n OFFSET $m` of the elements of `conditions` that are those clauses, in this order.
         */
        template<class Tables, class Conditions>
        std::string serialize_order_by_limit_offset(const Tables &tables, const Conditions &conditions,
                                                    parameters &values) {
            std::string result;
            iterate_tuple(conditions, [&tables, &values, &result](auto &condition) {
                using C = std::decay_t<decltype(condition)>;
                if constexpr (condition_traits<C>::orders > 0) {
                    result += " ORDER BY " + serialize_order_by(tables, condition, values);
                }
            });
            iterate_tuple(conditions, [&values, &result](auto &condition) {
                using C = std::decay_t<decltype(condition)>;
                if constexpr (condition_traits<C>::limits > 0) {
                    values.add(condition.count);
                    result += " LIMIT " + parameter_placeholder(values.size());
                }
            });
            iterate_tuple(conditions, [&values, &result](auto &condition) {
                using C = std::decay_t<decltype(condition)>;
                if constexpr (std::is_same<C, limit_offset_t>::value) {
                    values.add(condition.offset);
                    result += " OFFSET " + parameter_placeholder(values.size());
                } else if constexpr (std::is_same<C, offset_t>::value) {
                    values.add(condition.count);
                    result += " OFFSET " + parameter_placeholder(values.size());
                }
            });
            return result;
        }

        /**
         *  ` FOR UPDATE OF "a" SKIP LOCKED` of each row lock among `conditions`, in their order; empty without one.
         */
        template<class Tables, class Conditions>
        std::string serialize_locks(const Tables &tables, const Conditions &conditions) {
            std::string result;
            iterate_tuple(conditions, [&tables, &result](auto &condition) {
                using C = std::decay_t<decltype(condition)>;
                if constexpr (condition_traits<C>::locks > 0) {
                    result += " FOR " + std::string(condition.strength);
                    bool first = true;
                    iterate_tuple(typename C::objects_type{}, [&tables, &result, &first](auto object) {
                        result += first ? " OF " : ", ";
                        first = false;
                        result += quote_identifier(find_table_by_object<decltype(object)>(tables).name);
                    });
                    if (!condition.wait.empty()) {
                        result += " " + std::string(condition.wait);
                    }
                }
            });
            return result;
        }

        template<class Tuple>
        struct tuple_conditions_check;

        template<class ...Cs>
        struct tuple_conditions_check<std::tuple<Cs...>> : conditions_check<std::decay_t<Cs>...> {};

        /**
         *  ` WHERE ... ORDER BY ... LIMIT $n OFFSET $m FOR UPDATE` of a tuple of conditions, in this order whatever
         *  the order of the arguments, so that the numbers of the parameters follow the text; empty without conditions.
         */
        template<class Tables, class Conditions>
        std::string serialize_conditions(const Tables &tables, const Conditions &conditions, parameters &values) {
            using check = tuple_conditions_check<Conditions>;
            static_assert(check::all_conditions,
                          "a condition is expected: where(...), order_by(...), multi_order_by(...), limit(...), "
                          "offset(...) or a row lock, for_update()");
            static_assert(check::wheres <= 1, "one where(...): join the conditions with && or ||");
            static_assert(check::orders <= 1, "one order_by(...): several terms go into multi_order_by(...)");
            static_assert(check::limits <= 1, "one limit(...)");
            static_assert(check::offsets <= 1, "one offset(...): alone or in limit(count, offset(n)), not both");

            //  one statement each: the parameters are numbered in the order of the text
            std::string result = serialize_where(tables, conditions, values);
            result += serialize_order_by_limit_offset(tables, conditions, values);
            result += serialize_locks(tables, conditions);
            return result;
        }
    }
}
