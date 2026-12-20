#pragma once

#include <tuple>  //  std::tuple
#include <type_traits>  //  std::false_type, std::true_type
#include <utility>  //  std::move

#include "../expressions/assign.hpp"
#include "../expressions/expression.hpp"
#include "../statements/conditions.hpp"
#include "../statements/select.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  The statements a storage prepares (D13), each the call of the storage of the same name kept as a value:
         *  `storage.prepare(get_all<User>(where(c(&User::id) > 10)))` is `storage.get_all<User>(where(...))` run
         *  later, any number of times, with the values changed by get<N>(statement) in between.
         */
        template<class O, class ...Cs>
        struct get_all_t {
            using object_type = O;
            using conditions_type = std::tuple<Cs...>;

            conditions_type conditions;
        };

        template<class O, class ...Ids>
        struct get_t {
            using object_type = O;
            using ids_type = std::tuple<Ids...>;

            ids_type ids;
        };

        template<class O>
        struct insert_t {
            using object_type = O;

            O object;
        };

        template<class O>
        struct update_t {
            using object_type = O;

            O object;
        };

        template<class O, class ...Ids>
        struct remove_t {
            using object_type = O;
            using ids_type = std::tuple<Ids...>;

            ids_type ids;
        };

        template<class O, class ...Cs>
        struct remove_all_t {
            using object_type = O;
            using conditions_type = std::tuple<Cs...>;

            conditions_type conditions;
        };

        template<class S, class ...Cs>
        struct update_all_t {
            using set_type = S;
            using conditions_type = std::tuple<Cs...>;

            S assigns;
            conditions_type conditions;
        };

        /**
         *  `SELECT ...` as a value: prepared, or a subquery of another statement, `in(&User::id, select(...))`,
         *  `exists(select(...))`, `c(&User::visits) > select(avg(&User::visits))`.
         */
        template<class S, class ...Args>
        struct select_t : expression_tag {
            using selected_type = S;
            using clauses_type = std::tuple<Args...>;

            select_t(S selected, clauses_type clauses) : selected(std::move(selected)), clauses(std::move(clauses)) {}

            S selected;
            clauses_type clauses;
        };

        template<class T>
        struct is_update_statement : std::false_type {};

        template<class O>
        struct is_update_statement<update_t<O>> : std::true_type {};
    }

    /**
     *  storage.get_all<O>(conditions...) to prepare.
     */
    template<class O, class ...Cs>
    internal::get_all_t<O, Cs...> get_all(Cs ...conditions) {
        return {{std::move(conditions)...}};
    }

    /**
     *  storage.get<O>(ids...) to prepare.
     */
    template<class O, class ...Ids>
    internal::get_t<O, Ids...> get(Ids ...ids) {
        return {{std::move(ids)...}};
    }

    /**
     *  storage.insert(object) to prepare; get<0>(statement) is the object.
     */
    template<class O>
    internal::insert_t<O> insert(O object) {
        return {std::move(object)};
    }

    /**
     *  storage.update(object) to prepare; get<0>(statement) is the object.
     */
    template<class O>
    internal::update_t<O> update(O object) {
        return {std::move(object)};
    }

    /**
     *  storage.remove<O>(ids...) to prepare.
     */
    template<class O, class ...Ids>
    internal::remove_t<O, Ids...> remove(Ids ...ids) {
        return {{std::move(ids)...}};
    }

    /**
     *  storage.remove_all<O>(where(...)) to prepare.
     */
    template<class O, class ...Cs>
    internal::remove_all_t<O, Cs...> remove_all(Cs ...conditions) {
        return {{std::move(conditions)...}};
    }

    /**
     *  storage.update_all(set(...), where(...)) to prepare.
     */
    template<class ...As, class ...Cs>
    internal::update_all_t<internal::set_t<As...>, Cs...> update_all(internal::set_t<As...> assigns,
                                                                     Cs ...conditions) {
        return {std::move(assigns), {std::move(conditions)...}};
    }

    /**
     *  storage.select(selected, clauses...) to prepare, or a subquery of another statement. A subquery that
     *  names columns of the statement around it (correlated) gives its own tables with from<T>(): without it the
     *  tables of FROM are those of all its columns, the outer ones too.
     */
    template<class S, class ...Args>
    internal::select_t<internal::selected_t<S>, Args...> select(S selected, Args ...clauses) {
        return {internal::make_selected(std::move(selected)), {std::move(clauses)...}};
    }
}
