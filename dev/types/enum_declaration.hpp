#pragma once

#include <mutex>  //  std::mutex, std::lock_guard
#include <string>  //  std::string
#include <string_view>  //  std::string_view
#include <system_error>  //  std::system_error
#include <utility>  //  std::pair, std::move
#include <vector>  //  std::vector

#include "../errors/orm_error_code.hpp"
#include "../statement_serializer/quote_identifier.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  What make_enum<E> declared for the C++ enum E: the name of the PostgreSQL type, quoted, as the type of
         *  columns and casts, the name of its array type, and the label of every value, in the order of the type.
         *  The labels of a value belong to the C++ type, so the declaration is kept with it, not with a storage:
         *  type_traits<E> has no storage to ask.
         */
        template<class E>
        struct enum_declaration {
            bool declared = false;
            std::string name;
            std::string sql_type_name;
            std::string array_type_name;
            std::vector<std::pair<E, std::string>> labels;
        };

        /**
         *  The declaration of E, empty until make_enum<E>. A function-local static, so it is there before any
         *  storage of a namespace-scope variable uses it.
         */
        template<class E>
        enum_declaration<E> &declared_enum() {
            static enum_declaration<E> declaration;
            return declaration;
        }

        inline std::mutex &enum_declarations_mutex() {
            static std::mutex mutex;
            return mutex;
        }

        /**
         *  Keeps the first declaration of E. Another make_enum<E> with the same name and labels changes nothing (a
         *  storage made again); one with a different name or labels throws type_mismatch, since every storage
         *  that has E would then read and write it differently.
         */
        template<class E>
        void declare_enum(const std::string &name, const std::vector<std::pair<E, std::string>> &labels) {
            for (auto first = labels.begin(); first != labels.end(); ++first) {
                for (auto second = first + 1; second != labels.end(); ++second) {
                    if (first->first == second->first || first->second == second->second) {
                        throw std::system_error(make_error_code(orm_error_code::type_mismatch),
                                                "enum \"" + name + "\": label \"" + second->second +
                                                    "\" repeats a value or a label of \"" + first->second + "\"");
                    }
                }
            }
            const std::lock_guard<std::mutex> lock(enum_declarations_mutex());
            enum_declaration<E> &declaration = declared_enum<E>();
            if (declaration.declared) {
                if (declaration.name != name || declaration.labels != labels) {
                    throw std::system_error(make_error_code(orm_error_code::type_mismatch),
                                            "enum \"" + name + "\": the C++ enum is declared already as \"" +
                                                declaration.name + "\" with other labels or another name");
                }
                return;
            }
            declaration.name = name;
            declaration.sql_type_name = quote_identifier(name);
            declaration.array_type_name = declaration.sql_type_name + "[]";
            declaration.labels = labels;
            declaration.declared = true;
        }

        /**
         *  The label of `value`; a value without one, or an enum not declared with make_enum, throws type_mismatch.
         */
        template<class E>
        const std::string &enum_label(E value) {
            const enum_declaration<E> &declaration = declared_enum<E>();
            for (const auto &label: declaration.labels) {
                if (label.first == value) {
                    return label.second;
                }
            }
            throw std::system_error(make_error_code(orm_error_code::type_mismatch),
                                    declaration.declared
                                        ? "enum \"" + declaration.name + "\": the value has no label"
                                        : std::string("the enum is not declared with make_enum"));
        }

        /**
         *  The value of `label`; a label the declaration does not have throws type_mismatch.
         */
        template<class E>
        E enum_value(std::string_view label) {
            const enum_declaration<E> &declaration = declared_enum<E>();
            for (const auto &entry: declaration.labels) {
                if (entry.second == label) {
                    return entry.first;
                }
            }
            throw std::system_error(make_error_code(orm_error_code::type_mismatch),
                                    declaration.declared
                                        ? "enum \"" + declaration.name + "\": label \"" + std::string(label) +
                                              "\" received, it is not declared"
                                        : std::string("the enum is not declared with make_enum"));
        }

        /**
         *  The sql_type_name of type_traits<E>: a constant like the names of the other types, the text of the
         *  declaration when it is read.
         */
        template<class E>
        struct enum_type_name {
            operator std::string_view() const {
                return declared_enum<E>().sql_type_name;
            }
        };

        template<class E>
        struct enum_array_type_name {
            operator std::string_view() const {
                return declared_enum<E>().array_type_name;
            }
        };
    }
}
