#pragma once

#include <string>  //  std::string
#include <tuple>  //  std::tuple, std::make_tuple
#include <type_traits>  //  std::false_type, std::true_type, std::is_same, std::conjunction,
                        //  std::is_member_object_pointer, std::enable_if_t
#include <utility>  //  std::move

#include "../column_traits.hpp"
#include "../schema/constraints.hpp"
#include "../expressions/expression.hpp"
#include "../expressions/assign.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  `excluded."column"`: in `ON CONFLICT DO UPDATE`, the value the conflicting row would have been inserted
         *  with.
         */
        template<class M>
        struct excluded_t : expression_tag {
            using member_pointer_t = M;

            explicit excluded_t(M memberPointer) : member_pointer(memberPointer) {}

            M member_pointer;
        };

        /**
         *  Targets of `ON CONFLICT`: `("a", "b")`, the columns of a unique index or constraint; `ON CONSTRAINT
         *  "name"`; or none, which only `DO NOTHING` accepts.
         */
        template<class ...Ms>
        struct conflict_columns_t {
            using members_type = std::tuple<Ms...>;

            members_type members;
        };

        struct conflict_constraint_t {
            std::string name;
        };

        struct no_conflict_target_t {};

        /**
         *  Actions of `ON CONFLICT`: `DO NOTHING` and `DO UPDATE SET ... [WHERE ...]`. `no_condition_t` stands for
         *  the absent `WHERE`.
         */
        struct do_nothing_t {};

        struct no_condition_t {};

        template<class S, class W>
        struct do_update_t {
            S assigns;
            W condition;
        };

        struct no_conflict_action_t {};

        template<class A>
        struct is_do_update_without_condition : std::false_type {};

        template<class S>
        struct is_do_update_without_condition<do_update_t<S, no_condition_t>> : std::true_type {};

        /**
         *  `ON CONFLICT target action`, the argument of upsert.
         */
        template<class T, class A>
        struct on_conflict_t {
            using target_type = T;
            using action_type = A;

            T target;
            A action;

            /**
             *  `DO NOTHING`: the conflicting row stays as it is and nothing is inserted.
             */
            on_conflict_t<T, do_nothing_t> do_nothing() const {
                static_assert(std::is_same<A, no_conflict_action_t>::value, "on_conflict(...) takes one action");
                return {this->target, {}};
            }

            /**
             *  `DO UPDATE SET ...`: the conflicting row is updated with these assignments instead.
             */
            template<class S>
            on_conflict_t<T, do_update_t<S, no_condition_t>> do_update(S assigns) const {
                static_assert(std::is_same<A, no_conflict_action_t>::value, "on_conflict(...) takes one action");
                static_assert(is_set<S>::value, "do_update(...) takes set(...)");
                static_assert(!std::is_same<T, no_conflict_target_t>::value,
                              "ON CONFLICT DO UPDATE needs a target: on_conflict(&User::email) or "
                              "on_conflict(on_constraint(\"name\"))");
                return {this->target, {std::move(assigns), {}}};
            }

            /**
             *  `DO UPDATE SET ... WHERE condition`: only a conflicting row that satisfies it is updated; for the
             *  others nothing is done.
             */
            template<class W>
            auto where(W condition) const {
                static_assert(is_do_update_without_condition<A>::value, "where(...) follows do_update(...)");
                return on_conflict_t<T, do_update_t<decltype(this->action.assigns), operand_t<W>>>{
                    this->target,
                    {this->action.assigns, make_operand(std::move(condition))}};
            }
        };

        template<class T>
        struct is_on_conflict : std::false_type {};

        template<class T, class A>
        struct is_on_conflict<on_conflict_t<T, A>> : std::true_type {};
    }

    /**
     *  `ON CONFLICT ON CONSTRAINT "name"`, a target of on_conflict.
     */
    inline internal::conflict_constraint_t on_constraint(std::string name) {
        return {std::move(name)};
    }

    /**
     *  `ON CONFLICT`, the argument of upsert, followed by `.do_nothing()` or `.do_update(set(...))`: with the
     *  columns of a unique index or constraint, `on_conflict(&User::email)`; with a constraint by name,
     *  `on_conflict(on_constraint("users_email_key"))`; with no target, `on_conflict().do_nothing()` for a conflict
     *  with any of them.
     */
    inline internal::on_conflict_t<internal::no_conflict_target_t, internal::no_conflict_action_t> on_conflict() {
        return {};
    }

    inline internal::on_conflict_t<internal::conflict_constraint_t, internal::no_conflict_action_t>
    on_conflict(internal::conflict_constraint_t constraint) {
        return {std::move(constraint), {}};
    }

    template<class M,
             class ...Ms,
             std::enable_if_t<std::is_member_object_pointer<M>::value, bool> = true>
    internal::on_conflict_t<internal::conflict_columns_t<M, Ms...>, internal::no_conflict_action_t>
    on_conflict(M member, Ms ...members) {
        static_assert(std::conjunction<std::is_member_object_pointer<Ms>...>::value,
                      "on_conflict(...) takes member pointers of the columns of a unique index or constraint");
        static_assert(internal::are_members_of<internal::member_object_type_t<M>, Ms...>::value,
                      "the columns of on_conflict(...) belong to one table");
        return {{std::make_tuple(member, members...)}, {}};
    }

    /**
     *  `excluded."column"` in `do_update(set(...))`: the value the conflicting row would have been inserted with.
     */
    template<class M, std::enable_if_t<std::is_member_object_pointer<M>::value, bool> = true>
    internal::excluded_t<M> excluded(M memberPointer) {
        return internal::excluded_t<M>(memberPointer);
    }
}
