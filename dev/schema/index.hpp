#pragma once

#include <cstddef>  //  std::size_t
#include <optional>  //  std::optional
#include <string>  //  std::string
#include <tuple>  //  std::tuple, std::make_tuple, std::tuple_element_t, std::get
#include <type_traits>  //  std::conditional_t, std::enable_if_t, std::is_void, std::is_member_object_pointer,
                        //  std::is_same, std::false_type, std::true_type, std::conjunction, std::disjunction
#include <utility>  //  std::move, std::index_sequence, std::make_index_sequence

#include "../column_traits.hpp"
#include "../expressions/cast.hpp"
#include "../expressions/expression.hpp"
#include "../expressions/functions.hpp"
#include "../expressions/operators.hpp"
#include "../statements/conditions.hpp"

namespace psql_orm {

    /**
     *  The access method of an index, `USING ...` of `CREATE INDEX`.
     */
    enum class index_method {
        btree,
        hash,
        gist,
        spgist,
        gin,
        brin,
    };

    namespace internal {

        inline const char *index_method_sql(index_method method) {
            switch (method) {
                case index_method::btree:
                    return "btree";
                case index_method::hash:
                    return "hash";
                case index_method::gist:
                    return "gist";
                case index_method::spgist:
                    return "spgist";
                case index_method::gin:
                    return "gin";
                case index_method::brin:
                    break;
            }
            return "brin";
        }

        /**
         *  The class whose columns an element of an index names: `O` of `&O::m`, of `c(&O::m)` and of the first
         *  column inside an expression; void for an expression without columns.
         */
        template<class E, class SFINAE = void>
        struct index_object_type {
            using type = void;
        };

        template<class... Es>
        struct first_index_object_type {
            using type = void;
        };

        template<class E, class... Es>
        struct first_index_object_type<E, Es...> {
            using type = std::conditional_t<std::is_void<typename index_object_type<E>::type>::value,
                                            typename first_index_object_type<Es...>::type,
                                            typename index_object_type<E>::type>;
        };

        template<class M>
        struct index_object_type<M, std::enable_if_t<std::is_member_object_pointer<M>::value>> {
            using type = member_object_type_t<M>;
        };

        template<class M>
        struct index_object_type<column_pointer_t<M>> {
            using type = member_object_type_t<M>;
        };

        template<class L, class R>
        struct index_object_type<binary_operator_t<L, R>> : first_index_object_type<L, R> {};

        template<class E>
        struct index_object_type<prefix_operator_t<E>> : index_object_type<E> {};

        template<class E>
        struct index_object_type<postfix_operator_t<E>> : index_object_type<E> {};

        template<class... Args>
        struct index_object_type<function_call_t<Args...>> : first_index_object_type<Args...> {};

        template<class E, class... Vs>
        struct index_object_type<in_t<E, Vs...>> : first_index_object_type<E, Vs...> {};

        template<class E, class T>
        struct index_object_type<in_values_t<E, T>> : index_object_type<E> {};

        template<class E, class Low, class High>
        struct index_object_type<between_t<E, Low, High>> : first_index_object_type<E, Low, High> {};

        template<class T, class E>
        struct index_object_type<cast_t<T, E>> : index_object_type<E> {};

        /**
         *  An element of an index names columns of `O` only: a column of `O` or an expression whose every column
         *  is of `O`. A constant names none.
         */
        template<class O, class E, class SFINAE = void>
        struct is_index_element_of : std::true_type {};

        template<class O, class M>
        struct is_index_element_of<O, M, std::enable_if_t<std::is_member_object_pointer<M>::value>>
            : std::is_same<member_object_type_t<M>, O> {};

        template<class O, class M>
        struct is_index_element_of<O, column_pointer_t<M>> : std::is_same<member_object_type_t<M>, O> {};

        template<class O, class L, class R>
        struct is_index_element_of<O, binary_operator_t<L, R>>
            : std::conjunction<is_index_element_of<O, L>, is_index_element_of<O, R>> {};

        template<class O, class E>
        struct is_index_element_of<O, prefix_operator_t<E>> : is_index_element_of<O, E> {};

        template<class O, class E>
        struct is_index_element_of<O, postfix_operator_t<E>> : is_index_element_of<O, E> {};

        template<class O, class... Args>
        struct is_index_element_of<O, function_call_t<Args...>> : std::conjunction<is_index_element_of<O, Args>...> {};

        template<class O, class E, class... Vs>
        struct is_index_element_of<O, in_t<E, Vs...>>
            : std::conjunction<is_index_element_of<O, E>, is_index_element_of<O, Vs>...> {};

        template<class O, class E, class T>
        struct is_index_element_of<O, in_values_t<E, T>> : is_index_element_of<O, E> {};

        template<class O, class E, class Low, class High>
        struct is_index_element_of<O, between_t<E, Low, High>>
            : std::conjunction<is_index_element_of<O, E>, is_index_element_of<O, Low>, is_index_element_of<O, High>> {
        };

        template<class O, class T, class E>
        struct is_index_element_of<O, cast_t<T, E>> : is_index_element_of<O, E> {};

        template<class T>
        struct is_where : std::false_type {};

        template<class E>
        struct is_where<where_t<E>> : std::true_type {};

        //  the condition of an index without where(...)
        struct no_index_condition_t {};

        struct index_base {
            std::string name;
            bool unique = false;

            //  std::nullopt without .using_(...): the default of the server, btree
            std::optional<index_method> method;
        };

        /**
         *  An index of the table of `O` (D5): the key `Columns` (member pointers and expressions), the columns of
         *  `.include(...)` and the condition of the argument where(...). Each method returns the index with what it
         *  adds.
         */
        template<class O, class Columns, class Included, class Condition>
        struct index_t : index_base {
            using object_type = O;
            using columns_type = Columns;
            using included_type = Included;
            using condition_type = Condition;

            Columns columns;
            Included included;
            Condition condition;

            index_t(index_base base, Columns columns, Included included, Condition condition) :
            index_base(std::move(base)), columns(std::move(columns)), included(std::move(included)),
            condition(std::move(condition)) {}

            /**
             *  `USING method`: index_method::gin, index_method::gist and the others; btree without it.
             */
            index_t using_(index_method method) const {
                index_t result = *this;
                result.method = method;
                return result;
            }

            /**
             *  `INCLUDE (...)`: columns of the table stored in the index without being part of its key.
             */
            template<class... Ms>
            index_t<O, Columns, std::tuple<Ms...>, Condition> include(Ms... members) const {
                static_assert(std::is_same<Included, std::tuple<>>::value, "one include(...) of an index");
                static_assert(sizeof...(Ms) > 0, "include(...) takes columns: include(&User::name)");
                static_assert(std::conjunction<std::is_member_object_pointer<Ms>...>::value,
                              "include(...) takes member pointers of the columns: include(&User::name)");
                static_assert(std::conjunction<std::is_same<member_object_type_t<Ms>, O>...>::value,
                              "include(...) of an index names columns of its table");
                return {*this, this->columns, std::make_tuple(members...), this->condition};
            }
        };

        template<class T>
        struct is_index : std::false_type {};

        template<class O, class Columns, class Included, class Condition>
        struct is_index<index_t<O, Columns, Included, Condition>> : std::true_type {};

        template<class O, class Arguments, std::size_t... Is, class Condition>
        index_t<O, std::tuple<std::tuple_element_t<Is, Arguments>...>, std::tuple<>, Condition>
        make_index_from(std::string name,
                        bool unique,
                        Arguments &arguments,
                        std::index_sequence<Is...>,
                        Condition condition) {
            static_assert(sizeof...(Is) > 0, "an index takes columns or expressions");
            static_assert(!std::disjunction<is_where<std::tuple_element_t<Is, Arguments>>...>::value,
                          "one where(...) of an index, its last argument: join the conditions with && or ||");
            static_assert(!std::is_void<O>::value,
                          "the table of the index is not known: make_index<User>(name, ...) or name a column");
            static_assert(std::conjunction<is_index_element_of<O, std::tuple_element_t<Is, Arguments>>...>::value,
                          "the columns and expressions of an index name columns of one table");
            static_assert(is_index_element_of<O, Condition>::value, "where(...) of an index names columns of its table");
            return {index_base{std::move(name), unique, std::nullopt},
                    std::make_tuple(std::move(std::get<Is>(arguments))...),
                    std::tuple<>(),
                    std::move(condition)};
        }

        /**
         *  The index of the arguments of make_index: columns and expressions, then where(...) for a partial index.
         */
        template<class O, class... Args>
        auto make_index_of(std::string name, bool unique, Args... args) {
            constexpr std::size_t count = sizeof...(Args);
            std::tuple<Args...> arguments(std::move(args)...);
            using last_type = std::tuple_element_t<count - 1, std::tuple<Args...>>;
            if constexpr (is_where<last_type>::value) {
                return make_index_from<O>(std::move(name),
                                          unique,
                                          arguments,
                                          std::make_index_sequence<count - 1>{},
                                          std::move(std::get<count - 1>(arguments).expression));
            } else {
                return make_index_from<O>(std::move(name),
                                          unique,
                                          arguments,
                                          std::make_index_sequence<count>{},
                                          no_index_condition_t{});
            }
        }
    }

    /**
     *  `CREATE INDEX` over columns and expressions of a table, created by sync_schema (D5):
     *
     *      make_index("users_email", &User::email)
     *      make_index("users_email_lower", lower(&User::email)).using_(index_method::btree)
     *      make_index("users_active_email", &User::email, where(c(&User::active) == true)).include(&User::name)
     *
     *  The table is that of the columns, or `make_index<User>(...)`. A partial index takes where(...) as its last
     *  argument, as in sqlite_orm; its constants are written into `CREATE INDEX` as literals (D7).
     */
    template<class O, class C, class... Cs>
    auto make_index(std::string name, C column, Cs... columns) {
        return internal::make_index_of<O>(std::move(name), false, std::move(column), std::move(columns)...);
    }

    template<class C, class... Cs>
    auto make_index(std::string name, C column, Cs... columns) {
        using O = typename internal::first_index_object_type<C, Cs...>::type;
        return internal::make_index_of<O>(std::move(name), false, std::move(column), std::move(columns)...);
    }

    /**
     *  `CREATE UNIQUE INDEX`, as make_index.
     */
    template<class O, class C, class... Cs>
    auto make_unique_index(std::string name, C column, Cs... columns) {
        return internal::make_index_of<O>(std::move(name), true, std::move(column), std::move(columns)...);
    }

    template<class C, class... Cs>
    auto make_unique_index(std::string name, C column, Cs... columns) {
        using O = typename internal::first_index_object_type<C, Cs...>::type;
        return internal::make_index_of<O>(std::move(name), true, std::move(column), std::move(columns)...);
    }
}
