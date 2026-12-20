#pragma once

#include <string>  //  std::string
#include <string_view>  //  std::string_view
#include <tuple>  //  std::tuple
#include <type_traits>  //  std::false_type, std::true_type, std::is_same, std::disjunction
#include <utility>  //  std::move

#include "expression.hpp"
#include "../statements/conditions.hpp"

namespace psql_orm {
    namespace internal {

        struct unbounded_preceding_t {};

        /**
         *  `offset PRECEDING`, the offset a parameter as every value of a query.
         */
        template<class E>
        struct preceding_t {
            using expression_type = E;

            E expression;
        };

        struct current_row_t {};

        template<class E>
        struct following_t {
            using expression_type = E;

            E expression;
        };

        struct unbounded_following_t {};

        template<class T>
        struct is_preceding : std::false_type {};

        template<class E>
        struct is_preceding<preceding_t<E>> : std::true_type {};

        template<class T>
        struct is_frame_start : std::false_type {};

        template<>
        struct is_frame_start<unbounded_preceding_t> : std::true_type {};

        template<class E>
        struct is_frame_start<preceding_t<E>> : std::true_type {};

        template<>
        struct is_frame_start<current_row_t> : std::true_type {};

        template<class E>
        struct is_frame_start<following_t<E>> : std::true_type {};

        template<class T>
        struct is_frame_end : std::false_type {};

        template<class E>
        struct is_frame_end<preceding_t<E>> : std::true_type {};

        template<>
        struct is_frame_end<current_row_t> : std::true_type {};

        template<class E>
        struct is_frame_end<following_t<E>> : std::true_type {};

        template<>
        struct is_frame_end<unbounded_following_t> : std::true_type {};

        enum class frame_type {
            rows,
            range,
            groups,
        };

        enum class frame_exclude {
            no_others,
            current_row,
            group,
            ties,
        };

        /**
         *  `ROWS | RANGE | GROUPS BETWEEN start AND end [EXCLUDE ...]`: the rows of the partition a window function
         *  sees for the current row.
         */
        template<class Start, class End>
        struct frame_spec_t {
            using start_type = Start;
            using end_type = End;

            frame_spec_t exclude_current_row() const {
                frame_spec_t result = *this;
                result.exclude = frame_exclude::current_row;
                return result;
            }

            /**
             *  `EXCLUDE GROUP`: without the current row and its peers, the rows equal to it in ORDER BY.
             */
            frame_spec_t exclude_group() const {
                frame_spec_t result = *this;
                result.exclude = frame_exclude::group;
                return result;
            }

            /**
             *  `EXCLUDE TIES`: without the peers of the current row, the row itself kept.
             */
            frame_spec_t exclude_ties() const {
                frame_spec_t result = *this;
                result.exclude = frame_exclude::ties;
                return result;
            }

            /**
             *  No `EXCLUDE`: the default of PostgreSQL, EXCLUDE NO OTHERS.
             */
            frame_spec_t exclude_no_others() const {
                frame_spec_t result = *this;
                result.exclude = frame_exclude::no_others;
                return result;
            }

            frame_type type;
            Start start;
            End end;
            frame_exclude exclude = frame_exclude::no_others;
        };

        template<class T>
        struct is_frame_spec : std::false_type {};

        template<class Start, class End>
        struct is_frame_spec<frame_spec_t<Start, End>> : std::true_type {};

        template<class Start, class End>
        frame_spec_t<Start, End> make_frame_spec(frame_type type, Start start, End end) {
            static_assert(is_frame_start<Start>::value,
                          "a frame starts with unbounded_preceding(), preceding(...), current_row() or "
                          "following(...)");
            static_assert(is_frame_end<End>::value,
                          "a frame ends with preceding(...), current_row(), following(...) or unbounded_following()");
            return {type, std::move(start), std::move(end)};
        }

        /**
         *  `PARTITION BY a, b`: the window of a row is the rows equal to it in these expressions.
         */
        template<class ...Es>
        struct partition_by_t {
            using expressions_type = std::tuple<Es...>;

            expressions_type expressions;
        };

        template<class T>
        struct is_partition_by : std::false_type {};

        template<class ...Es>
        struct is_partition_by<partition_by_t<Es...>> : std::true_type {};

        /**
         *  `OVER "w"`: the window of window("w", ...) of the select.
         */
        struct window_ref_t {
            std::string name;
        };

        /**
         *  What a definition of a window takes: partition_by(...), order_by(...) or multi_order_by(...) and a frame,
         *  each once (recursion, not a fold, for Visual Studio 2017).
         */
        template<class ...Args>
        struct window_check {
            static constexpr bool all_elements = true;
            static constexpr int partitions = 0;
            static constexpr int orders = 0;
            static constexpr int frames = 0;
        };

        template<class A, class ...Args>
        struct window_check<A, Args...> {
            using rest = window_check<Args...>;

            static constexpr bool is_order = condition_traits<A>::orders > 0;
            static constexpr bool all_elements =
                (is_partition_by<A>::value || is_order || is_frame_spec<A>::value) && rest::all_elements;
            static constexpr int partitions = (is_partition_by<A>::value ? 1 : 0) + rest::partitions;
            static constexpr int orders = (is_order ? 1 : 0) + rest::orders;
            static constexpr int frames = (is_frame_spec<A>::value ? 1 : 0) + rest::frames;
        };

        template<class ...Args>
        void check_window_definition() {
            using check = window_check<Args...>;
            static_assert(check::all_elements,
                          "a window takes partition_by(...), order_by(...) or multi_order_by(...) and a frame: "
                          "rows(...), range(...) or groups(...)");
            static_assert(check::partitions <= 1, "one partition_by(...): it takes several expressions");
            static_assert(check::orders <= 1, "one order_by(...): several terms go into multi_order_by(...)");
            static_assert(check::frames <= 1, "one frame: rows(...), range(...) or groups(...)");
        }

        template<class ...Args>
        struct is_window_ref_only : std::false_type {};

        template<>
        struct is_window_ref_only<window_ref_t> : std::true_type {};

        /**
         *  `function OVER (...)` or `function OVER "w"`: a window function, or an aggregate over a window.
         */
        template<class F, class ...Args>
        struct over_t : expression_tag, condition_methods<over_t<F, Args...>> {
            using function_type = F;
            using arguments_type = std::tuple<Args...>;

            over_t(F function, Args ...arguments) : function(std::move(function)), arguments(std::move(arguments)...) {}

            F function;
            arguments_type arguments;
        };

        template<class F, class ...Args>
        over_t<F, Args...> make_over(F function, Args ...arguments) {
            if constexpr (!is_window_ref_only<Args...>::value) {
                check_window_definition<Args...>();
            }
            return over_t<F, Args...>(std::move(function), std::move(arguments)...);
        }

        /**
         *  `WINDOW "w" AS (...)` of a select, the window that `over(window_ref("w"))` names.
         */
        template<class ...Args>
        struct window_defn_t {
            using arguments_type = std::tuple<Args...>;

            std::string name;
            arguments_type arguments;
        };

        template<class T>
        struct is_window_defn : std::false_type {};

        template<class ...Args>
        struct is_window_defn<window_defn_t<Args...>> : std::true_type {};

        /**
         *  The window functions of PostgreSQL; what each returns is decided by expression_type.
         */
        struct row_number_function {
            static constexpr std::string_view name = "row_number";
        };

        struct rank_function {
            static constexpr std::string_view name = "rank";
        };

        struct dense_rank_function {
            static constexpr std::string_view name = "dense_rank";
        };

        struct percent_rank_function {
            static constexpr std::string_view name = "percent_rank";
        };

        struct cume_dist_function {
            static constexpr std::string_view name = "cume_dist";
        };

        struct ntile_function {
            static constexpr std::string_view name = "ntile";
        };

        struct lag_function {
            static constexpr std::string_view name = "lag";
        };

        struct lead_function {
            static constexpr std::string_view name = "lead";
        };

        struct first_value_function {
            static constexpr std::string_view name = "first_value";
        };

        struct last_value_function {
            static constexpr std::string_view name = "last_value";
        };

        struct nth_value_function {
            static constexpr std::string_view name = "nth_value";
        };

        /**
         *  `name(arguments...)` of a window function, an expression only with over(...) after it.
         */
        template<class Function, class ...Args>
        struct window_function_t {
            using function_type = Function;
            using arguments_type = std::tuple<Args...>;

            explicit window_function_t(Args ...arguments) : arguments(std::move(arguments)...) {}

            /**
             *  `row_number().over(partition_by(&User::departmentId), order_by(&User::visits).desc())`, or
             *  `over(window_ref("w"))` for a window of the select.
             */
            template<class ...OverArgs>
            over_t<window_function_t, OverArgs...> over(OverArgs ...overArguments) const {
                return make_over(*this, std::move(overArguments)...);
            }

            arguments_type arguments;
        };

        template<class Function, class ...Args>
        window_function_t<Function, operand_t<Args>...> make_window_function(Args ...arguments) {
            return window_function_t<Function, operand_t<Args>...>(make_operand(std::move(arguments))...);
        }
    }

    /**
     *  `UNBOUNDED PRECEDING`: the frame starts at the first row of the partition.
     */
    inline internal::unbounded_preceding_t unbounded_preceding() {
        return {};
    }

    /**
     *  `offset PRECEDING`: `rows(preceding(2), current_row())`, the current row and the two before it.
     */
    template<class E>
    internal::preceding_t<internal::operand_t<E>> preceding(E offset) {
        return {internal::make_operand(std::move(offset))};
    }

    inline internal::current_row_t current_row() {
        return {};
    }

    template<class E>
    internal::following_t<internal::operand_t<E>> following(E offset) {
        return {internal::make_operand(std::move(offset))};
    }

    /**
     *  `UNBOUNDED FOLLOWING`: the frame ends at the last row of the partition.
     */
    inline internal::unbounded_following_t unbounded_following() {
        return {};
    }

    /**
     *  `ROWS BETWEEN start AND end`: the frame counted in rows.
     */
    template<class Start, class End>
    internal::frame_spec_t<Start, End> rows(Start start, End end) {
        return internal::make_frame_spec(internal::frame_type::rows, std::move(start), std::move(end));
    }

    /**
     *  `RANGE BETWEEN start AND end`: the frame of the rows whose ORDER BY value is within the offsets of that of
     *  the current row.
     */
    template<class Start, class End>
    internal::frame_spec_t<Start, End> range(Start start, End end) {
        return internal::make_frame_spec(internal::frame_type::range, std::move(start), std::move(end));
    }

    /**
     *  `GROUPS BETWEEN start AND end`: the frame counted in groups of peers, rows equal in ORDER BY.
     */
    template<class Start, class End>
    internal::frame_spec_t<Start, End> groups(Start start, End end) {
        return internal::make_frame_spec(internal::frame_type::groups, std::move(start), std::move(end));
    }

    /**
     *  `PARTITION BY a, b` of a window.
     */
    template<class E, class ...Es>
    internal::partition_by_t<internal::operand_t<E>, internal::operand_t<Es>...> partition_by(E expression,
                                                                                            Es ...expressions) {
        return {{internal::make_operand(std::move(expression)), internal::make_operand(std::move(expressions))...}};
    }

    /**
     *  `OVER "w"`: the window that window("w", ...) defines among the clauses of the select.
     */
    inline internal::window_ref_t window_ref(std::string name) {
        return {std::move(name)};
    }

    /**
     *  `WINDOW "w" AS (PARTITION BY ... ORDER BY ...)`, a clause of select: a window that several functions share
     *  by over(window_ref("w")).
     */
    template<class ...Args>
    internal::window_defn_t<Args...> window(std::string name, Args ...arguments) {
        internal::check_window_definition<Args...>();
        return {std::move(name), {std::move(arguments)...}};
    }

    /**
     *  `row_number()`: the number of the row in its partition from 1, a bigint.
     */
    inline internal::window_function_t<internal::row_number_function> row_number() {
        return internal::window_function_t<internal::row_number_function>();
    }

    /**
     *  `rank()`: the rank of the row with gaps, peers of the same rank, a bigint.
     */
    inline internal::window_function_t<internal::rank_function> rank() {
        return internal::window_function_t<internal::rank_function>();
    }

    /**
     *  `dense_rank()`: the rank of the row without gaps, a bigint.
     */
    inline internal::window_function_t<internal::dense_rank_function> dense_rank() {
        return internal::window_function_t<internal::dense_rank_function>();
    }

    /**
     *  `percent_rank()`: (rank - 1) / (rows of the partition - 1), from 0 to 1, a double precision.
     */
    inline internal::window_function_t<internal::percent_rank_function> percent_rank() {
        return internal::window_function_t<internal::percent_rank_function>();
    }

    /**
     *  `cume_dist()`: the share of the rows of the partition up to the row and its peers, a double precision.
     */
    inline internal::window_function_t<internal::cume_dist_function> cume_dist() {
        return internal::window_function_t<internal::cume_dist_function>();
    }

    /**
     *  `ntile(buckets)`: the number of the bucket of the row, from 1 to `buckets` (an integer), as equal as
     *  possible.
     */
    template<class N>
    auto ntile(N buckets) {
        return internal::make_window_function<internal::ntile_function>(std::move(buckets));
    }

    /**
     *  `lag(value [, offset [, default]])`: the value `offset` rows (1 by default, an integer) before the row in
     *  its partition, `default` or NULL where there is none; std::optional.
     */
    template<class E, class ...Rest>
    auto lag(E value, Rest ...rest) {
        static_assert(sizeof...(Rest) <= 2, "lag(value [, offset [, default]])");
        return internal::make_window_function<internal::lag_function>(std::move(value), std::move(rest)...);
    }

    /**
     *  `lead(value [, offset [, default]])`: as lag, the value `offset` rows after the row.
     */
    template<class E, class ...Rest>
    auto lead(E value, Rest ...rest) {
        static_assert(sizeof...(Rest) <= 2, "lead(value [, offset [, default]])");
        return internal::make_window_function<internal::lead_function>(std::move(value), std::move(rest)...);
    }

    /**
     *  `first_value(value)`: the value at the first row of the frame; std::optional, NULL for an empty frame.
     */
    template<class E>
    auto first_value(E value) {
        return internal::make_window_function<internal::first_value_function>(std::move(value));
    }

    template<class E>
    auto last_value(E value) {
        return internal::make_window_function<internal::last_value_function>(std::move(value));
    }

    /**
     *  `nth_value(value, n)`: the value at the n-th row of the frame from 1 (an integer), NULL where there is none.
     */
    template<class E, class N>
    auto nth_value(E value, N n) {
        return internal::make_window_function<internal::nth_value_function>(std::move(value), std::move(n));
    }
}
