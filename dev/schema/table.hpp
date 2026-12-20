#pragma once

#include <string>   //  std::string
#include <tuple>    //  std::tuple, std::make_tuple, std::tuple_size, std::tuple_element_t, std::get, std::tuple_cat
#include <initializer_list>  //  std::initializer_list
#include <cstddef>  //  std::size_t
#include <system_error>  //  std::system_error
#include <type_traits>  //  std::integral_constant, std::true_type, std::is_same, std::disjunction,
                        //  std::decay_t, std::conditional_t
#include <utility>  //  std::index_sequence, std::make_index_sequence, std::declval, std::move

#include "../errors/orm_error_code.hpp"
#include "column.hpp"
#include "constraints.hpp"
#include "foreign_key.hpp"

namespace psql_orm {
    namespace internal {
        //  Not a fold expression: Visual Studio 2017 does not accept one in a static member initializer.
        constexpr int count_true(std::initializer_list<bool> values) {
            int result = 0;
            for (bool value : values) {
                result += value ? 1 : 0;
            }
            return result;
        }
        
        constexpr int sum(std::initializer_list<int> values) {
            int result = 0;
            for (int value : values) {
                result += value;
            }
            return result;
        }
        
        /**
         *  What make_table accepts besides columns: the table constraints.
         */
        template<class T>
        struct is_table_constraint
            : std::disjunction<is_primary_key_columns<T>, is_unique_columns<T>, is_check<T>, is_foreign_key<T>> {};
        
        /**
         *  A table constraint of `O` names columns of `O`; true for the other elements.
         */
        template<class O, class E>
        struct names_columns_of : std::true_type {};
        
        template<class O, class ...Ms>
        struct names_columns_of<O, primary_key_columns_t<Ms...>> : are_members_of<O, Ms...> {};
        
        template<class O, class ...Ms>
        struct names_columns_of<O, unique_columns_t<Ms...>> : are_members_of<O, Ms...> {};
        
        template<class O, class ...Ss, class R>
        struct names_columns_of<O, foreign_key_t<std::tuple<Ss...>, R>> : are_members_of<O, Ss...> {};
    
        /**
         *  The C++ types of the primary key columns an element of a table declares, as a std::tuple.
         */
        template<class E>
        struct primary_key_fields_of {
            using type = std::tuple<>;
        };
        
        template<class M, class ...Opts>
        struct primary_key_fields_of<column_t<M, Opts...>> {
            using type = std::conditional_t<column_t<M, Opts...>::has_primary_key,
                                            std::tuple<member_field_type_t<M>>,
                                            std::tuple<>>;
        };
        
        template<class ...Ms>
        struct primary_key_fields_of<primary_key_columns_t<Ms...>> {
            using type = std::tuple<member_field_type_t<Ms>...>;
        };
    
        struct table_base {
            std::string name;
            
            //  empty without .schema(...): the server finds the table by its search_path
            std::string schema_name;
        };
        
        /**
         *  The methods of a table declaration: `make_table<User>("users", ...).schema("app")`.
         */
        template<class Self>
        struct table_methods {
            /**
             *  The table in the schema `schemaName`: every statement names it `"app"."users"` (D5). sync_schema
             *  creates the schema if the database does not have it.
             */
            Self schema(std::string schemaName) const & {
                Self result = static_cast<const Self &>(*this);
                result.schema_name = std::move(schemaName);
                return result;
            }
            
            Self schema(std::string schemaName) && {
                Self result = std::move(static_cast<Self &>(*this));
                result.schema_name = std::move(schemaName);
                return result;
            }
        };
        
        /**
         *  Columns and table constraints of `O`, in the order of declaration.
         */
        template<class O, class... Es>
        struct table_t : table_base, table_methods<table_t<O, Es...>> {
            using elements_type = std::tuple<Es...>;
            using object_type = O;
            
            elements_type elements;
            
            static constexpr int columns_count = count_true({is_column<Es>::value...});
            
            /**
             *  Columns with the option primary_key(); several of them form a composite key.
             */
            static constexpr int column_primary_keys_count = count_true({column_has_primary_key<Es>::value...});
            
            /**
             *  Columns of the table constraint primary_key(...), if there is one.
             */
            static constexpr int table_primary_key_columns_count = sum({primary_key_columns_size<Es>::value...});
            
            static constexpr int primary_key_columns_count = column_primary_keys_count +
                                                             table_primary_key_columns_count;
            
            static constexpr bool has_table_primary_key = count_true({is_primary_key_columns<Es>::value...}) > 0;
            
            /**
             *  The C++ types of the primary key columns in the order of the key, as a std::tuple; empty without a
             *  primary key. A table has its key either on columns or as a table constraint, so the elements in the
             *  order of declaration give the order of the key.
             */
            using primary_key_fields_type =
                decltype(std::tuple_cat(std::declval<typename primary_key_fields_of<Es>::type>()...));
            
            static_assert(count_true({(is_column<Es>::value || is_table_constraint<Es>::value)...}) ==
                              int(sizeof...(Es)),
                          "make_table takes columns and the table constraints primary_key(...), unique(...), "
                          "check(...) and foreign_key(...).references(...)");
            static_assert(count_true({names_columns_of<O, Es>::value...}) == int(sizeof...(Es)),
                          "primary_key(...), unique(...) and foreign_key(...) of a table name columns of that table");
            static_assert(count_true({is_primary_key_columns<Es>::value...}) <= 1,
                          "a table has one primary key");
            static_assert(!(has_table_primary_key && column_primary_keys_count > 0),
                          "a table has one primary key: declare it with primary_key() on columns or with "
                          "primary_key(...) on the table, not both");
            
            table_t(std::string name, elements_type elements):
            table_base{std::move(name)},
            elements(std::move(elements))
            {}
            
            /**
             *  Calls `callable(column)` for every column, in the order of declaration.
             */
            template<class C>
            void for_each_column(const C &callable) const {
                iterate_tuple(this->elements, [&callable](auto &element) {
                    if constexpr (is_column<std::decay_t<decltype(element)>>::value) {
                        callable(element);
                    }
                });
            }
            
            /**
             *  Calls `callable(element)` for every table constraint, in the order of declaration.
             */
            template<class C>
            void for_each_table_constraint(const C &callable) const {
                iterate_tuple(this->elements, [&callable](auto &element) {
                    if constexpr (is_table_constraint<std::decay_t<decltype(element)>>::value) {
                        callable(element);
                    }
                });
            }
            
            /**
             *  Calls `callable(column)` for the column of `memberPointer`; throws orm_error_code::column_not_found if
             *  no column of the table has it.
             */
            template<class M, class C>
            void with_column(M memberPointer, const C &callable) const {
                bool found = false;
                this->for_each_column([memberPointer, &callable, &found](auto &column) {
                    using Column = std::decay_t<decltype(column)>;
                    if constexpr (std::is_same<typename Column::member_pointer_t, M>::value) {
                        if (!found && column.member_pointer == memberPointer) {
                            found = true;
                            callable(column);
                        }
                    }
                });
                if (!found) {
                    throw std::system_error(make_error_code(orm_error_code::column_not_found),
                                            "table \"" + this->name + "\"");
                }
            }
            
            /**
             *  Calls `callable(column)` for every column of the primary key, in the order of the key: the order of
             *  primary_key(...), or of declaration for columns with primary_key().
             */
            template<class C>
            void for_each_primary_key_column(const C &callable) const {
                this->for_each_primary_key_column_at([&callable](auto &column, auto) {
                    callable(column);
                });
            }
            
            /**
             *  Calls `callable(column, id)` for every column of the primary key with the id of the same position in
             *  `ids`, a tuple of as many ids as the key has columns.
             */
            template<class Ids, class C>
            void for_each_primary_key_value(const Ids &ids, const C &callable) const {
                this->for_each_primary_key_column_at([&ids, &callable](auto &column, auto position) {
                    callable(column, std::get<decltype(position)::value>(ids));
                });
            }
            
            /**
             *  Whether the column is in the primary key.
             */
            template<class Column>
            bool is_primary_key_column(const Column &column) const {
                bool result = Column::has_primary_key;
                if constexpr (has_table_primary_key) {
                    this->for_each_primary_key_column([&column, &result](auto &keyColumn) {
                        result = result || &keyColumn == static_cast<const column_base *>(&column);
                    });
                }
                return result;
            }
            
        private:
            /**
             *  Calls `callable(column, std::integral_constant<std::size_t, K>)` for the K-th column of the key.
             */
            template<class C>
            void for_each_primary_key_column_at(const C &callable) const {
                if constexpr (has_table_primary_key) {
                    iterate_tuple(this->elements, [this, &callable](auto &element) {
                        using Element = std::decay_t<decltype(element)>;
                        if constexpr (is_primary_key_columns<Element>::value) {
                            this->for_each_key_member(
                                element.members,
                                callable,
                                std::make_index_sequence<std::tuple_size<typename Element::members_type>::value>{});
                        }
                    });
                } else {
                    this->for_each_column_primary_key_at<0, 0>(callable);
                }
            }
            
            template<class Members, class C, std::size_t ...Ks>
            void for_each_key_member(const Members &members, const C &callable, std::index_sequence<Ks...>) const {
                (this->with_column(std::get<Ks>(members),
                                   [&callable](auto &column) {
                                       callable(column, std::integral_constant<std::size_t, Ks>{});
                                   }),
                 ...);
            }
            
            template<std::size_t I, std::size_t K, class C>
            void for_each_column_primary_key_at(const C &callable) const {
                if constexpr (I < std::tuple_size<elements_type>::value) {
                    using Element = std::tuple_element_t<I, elements_type>;
                    if constexpr (column_has_primary_key<Element>::value) {
                        callable(std::get<I>(this->elements), std::integral_constant<std::size_t, K>{});
                        this->for_each_column_primary_key_at<I + 1, K + 1>(callable);
                    } else {
                        this->for_each_column_primary_key_at<I + 1, K>(callable);
                    }
                }
            }
        };
    }
    
    template<class O, class... Es>
    internal::table_t<O, Es...> make_table(std::string name, Es ...elements) {
        return {std::move(name), std::make_tuple(std::forward<Es>(elements)...)};
    }
}
