#pragma once

#include <cstdint>  //  std::int64_t
#include <string_view>  //  std::string_view
#include <tuple>  //  std::tuple
#include <type_traits>  //  std::false_type, std::true_type, std::conjunction
#include <utility>  //  std::move

#include "../expressions/expression.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  `WHERE condition`.
         */
        template<class E>
        struct where_t {
            using expression_type = E;

            E expression;
        };

        /**
         *  `ORDER BY expression [ASC | DESC] [NULLS FIRST | NULLS LAST]`; an empty direction or nulls order is left
         *  to the server: ascending, NULL after every value when ascending and before when descending.
         */
        template<class E>
        struct order_by_t {
            using expression_type = E;

            explicit order_by_t(E expression) : expression(std::move(expression)) {}

            order_by_t asc() const {
                order_by_t result = *this;
                result.direction = "ASC";
                return result;
            }

            order_by_t desc() const {
                order_by_t result = *this;
                result.direction = "DESC";
                return result;
            }

            order_by_t nulls_first() const {
                order_by_t result = *this;
                result.nulls = "NULLS FIRST";
                return result;
            }

            order_by_t nulls_last() const {
                order_by_t result = *this;
                result.nulls = "NULLS LAST";
                return result;
            }

            E expression;
            std::string_view direction;
            std::string_view nulls;
        };

        template<class T>
        struct is_order_by : std::false_type {};

        template<class E>
        struct is_order_by<order_by_t<E>> : std::true_type {};

        /**
         *  `ORDER BY a, b DESC`: the terms in the order they are written.
         */
        template<class ...Os>
        struct multi_order_by_t {
            using terms_type = std::tuple<Os...>;

            terms_type terms;
        };

        struct offset_t {
            std::int64_t count;
        };

        /**
         *  `LIMIT $n`: the number is a parameter, as every value of a query (D7).
         */
        struct limit_t {
            std::int64_t count;
        };

        /**
         *  `LIMIT $n OFFSET $m` of limit(count, offset(n)): a type of its own, so that only it takes the place of
         *  offset(...).
         */
        struct limit_offset_t {
            std::int64_t count;
            std::int64_t offset;
        };

        /**
         *  What a condition of get_all, remove_all and update_all is; each clause is taken once.
         */
        template<class T>
        struct condition_traits {
            static constexpr bool is_condition = false;
            static constexpr int wheres = 0;
            static constexpr int orders = 0;
            static constexpr int limits = 0;
            static constexpr int offsets = 0;
            static constexpr int locks = 0;
        };

        struct condition_traits_base {
            static constexpr bool is_condition = true;
            static constexpr int wheres = 0;
            static constexpr int orders = 0;
            static constexpr int limits = 0;
            static constexpr int offsets = 0;
            static constexpr int locks = 0;
        };

        template<class E>
        struct condition_traits<where_t<E>> : condition_traits_base {
            static constexpr int wheres = 1;
        };

        template<class E>
        struct condition_traits<order_by_t<E>> : condition_traits_base {
            static constexpr int orders = 1;
        };

        template<class ...Os>
        struct condition_traits<multi_order_by_t<Os...>> : condition_traits_base {
            static constexpr int orders = 1;
        };

        template<>
        struct condition_traits<limit_t> : condition_traits_base {
            static constexpr int limits = 1;
        };

        //  limit(n, offset(m)) counts as an offset too: it can't be given offset(...) again
        template<>
        struct condition_traits<limit_offset_t> : condition_traits_base {
            static constexpr int limits = 1;
            static constexpr int offsets = 1;
        };

        template<>
        struct condition_traits<offset_t> : condition_traits_base {
            static constexpr int offsets = 1;
        };

        /**
         *  The sums of condition_traits over the arguments (recursion, not a fold: Visual Studio 2017 takes no
         *  fold expression in the initializer of a static member).
         */
        template<class ...Cs>
        struct conditions_check {
            static constexpr bool all_conditions = true;
            static constexpr int wheres = 0;
            static constexpr int orders = 0;
            static constexpr int limits = 0;
            static constexpr int offsets = 0;
            static constexpr int locks = 0;
            static constexpr bool where_only = true;
        };

        template<class C, class ...Cs>
        struct conditions_check<C, Cs...> {
            using rest = conditions_check<Cs...>;
            using traits = condition_traits<C>;

            static constexpr bool all_conditions = traits::is_condition && rest::all_conditions;
            static constexpr int wheres = traits::wheres + rest::wheres;
            static constexpr int orders = traits::orders + rest::orders;
            static constexpr int limits = traits::limits + rest::limits;
            static constexpr int offsets = traits::offsets + rest::offsets;
            static constexpr int locks = traits::locks + rest::locks;
            static constexpr bool where_only =
                all_conditions && orders == 0 && limits == 0 && offsets == 0 && locks == 0;
        };
    }

    /**
     *  The condition of a query: `where(c(&User::age) >= 18 && c(&User::email).ilike("%@example.com"))`.
     */
    template<class E>
    internal::where_t<internal::operand_t<E>> where(E expression) {
        return {internal::make_operand(std::move(expression))};
    }

    /**
     *  `order_by(&User::name)`, `order_by(c(&User::visits) * 2).desc().nulls_last()`.
     */
    template<class E>
    internal::order_by_t<internal::operand_t<E>> order_by(E expression) {
        return internal::order_by_t<internal::operand_t<E>>(internal::make_operand(std::move(expression)));
    }

    /**
     *  Several terms of ORDER BY: `multi_order_by(order_by(&User::name), order_by(&User::id).desc())`.
     */
    template<class O, class ...Os>
    internal::multi_order_by_t<O, Os...> multi_order_by(O term, Os ...terms) {
        static_assert(std::conjunction<internal::is_order_by<O>, internal::is_order_by<Os>...>::value,
                      "multi_order_by(...) takes order_by(...) terms");
        return {{std::move(term), std::move(terms)...}};
    }

    /**
     *  `OFFSET $n`: rows skipped before the first returned one; alone or in limit(count, offset(n)).
     */
    inline internal::offset_t offset(std::int64_t count) {
        return {count};
    }

    /**
     *  `LIMIT $n`: at most this many rows; `limit(20, offset(40))` is the third page of twenty.
     */
    inline internal::limit_t limit(std::int64_t count) {
        return {count};
    }

    inline internal::limit_offset_t limit(std::int64_t count, internal::offset_t skipped) {
        return {count, skipped.count};
    }
}
