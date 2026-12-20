#pragma once

#include <optional>  //  std::optional
#include <string>  //  std::string
#include <tuple>  //  std::tuple, std::make_tuple
#include <type_traits>  //  std::conditional_t, std::enable_if_t, std::is_void, std::is_member_object_pointer,
                        //  std::is_same, std::false_type, std::true_type, std::conjunction
#include <utility>  //  std::move

#include "../column_traits.hpp"
#include "../expressions/expression.hpp"
#include "../expressions/functions.hpp"
#include "../expressions/operators.hpp"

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

        /**
         *  An element of an index names columns of `O` only: a column of `O` or an expression over them.
         */
        template<class O, class E>
        struct is_index_element_of
            : std::conditional_t<std::is_void<typename index_object_type<E>::type>::value ||
                                     std::is_same<typename index_object_type<E>::type, O>::value,
                                 std::true_type,
                                 std::false_type> {};

        //  the condition of an index without .where(...)
        struct no_index_condition_t {};

        struct index_base {
            std::string name;
            bool unique = false;

            //  std::nullopt without .using_(...): the default of the server, btree
            std::optional<index_method> method;
        };

        /**
         *  An index of the table of `O` (D5): the key `Columns` (member pointers and expressions), the columns of
         *  `.include(...)` and the condition of `.where(...)`. Each method returns the index with what it adds.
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
             *  A partial index: `WHERE condition`, over columns of the table of the index. Its constants are
             *  written into `CREATE INDEX` as literals (D7).
             */
            template<class E>
            index_t<O, Columns, Included, E> where(E condition) const {
                static_assert(std::is_same<Condition, no_index_condition_t>::value,
                              "one where(...) of an index: join the conditions with && or ||");
                static_assert(is_index_element_of<O, E>::value, "where(...) of an index names columns of its table");
                return {*this, this->columns, this->included, std::move(condition)};
            }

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

        template<class O, class... Cs>
        index_t<O, std::tuple<Cs...>, std::tuple<>, no_index_condition_t>
        make_index_of(std::string name, bool unique, Cs... columns) {
            static_assert(sizeof...(Cs) > 0, "an index takes columns or expressions");
            static_assert(!std::is_void<O>::value,
                          "the table of the index is not known: make_index<User>(name, ...) or name a column");
            static_assert(std::conjunction<is_index_element_of<O, Cs>...>::value,
                          "the columns and expressions of an index name columns of one table");
            return {index_base{std::move(name), unique, std::nullopt},
                    std::make_tuple(std::move(columns)...),
                    std::tuple<>(),
                    no_index_condition_t{}};
        }
    }

    /**
     *  `CREATE INDEX` over columns and expressions of a table, created by sync_schema (D5):
     *
     *      make_index("users_email", &User::email)
     *      make_index("users_email_lower", lower(&User::email)).using_(index_method::btree)
     *      make_index("users_active_email", &User::email).where(c(&User::active) == true).include(&User::name)
     *
     *  The table is that of the columns, or `make_index<User>(...)`.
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
