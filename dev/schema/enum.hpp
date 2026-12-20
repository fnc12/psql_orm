#pragma once

#include <string>  //  std::string
#include <type_traits>  //  std::false_type, std::true_type, std::is_enum
#include <utility>  //  std::pair, std::move
#include <vector>  //  std::vector

#include "../types/enum_declaration.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  An enum of the storage: the PostgreSQL type `name` and its labels in their order, each with the value of
         *  the C++ enum E it stands for.
         */
        template<class E>
        struct enum_t {
            using enum_type = E;

            std::string name;
            std::vector<std::pair<E, std::string>> labels;
        };

        template<class T>
        struct is_enum_declaration : std::false_type {};

        template<class E>
        struct is_enum_declaration<enum_t<E>> : std::true_type {};
    }

    /**
     *  The PostgreSQL enum type `name` for the C++ enum E, passed to make_storage with the tables:
     *
     *      make_enum<Role>("role", {{Role::admin, "admin"}, {Role::member, "member"}})
     *
     *  sync_schema creates the type (`CREATE TYPE "role" AS ENUM ('admin', 'member')`) before the tables, and adds
     *  the labels it is missing (`ALTER TYPE ... ADD VALUE`, in the declared order); a label of the database that the
     *  declaration does not have is kept, as PostgreSQL cannot drop one. Columns and parameters of type E travel as
     *  the label. The labels belong to the C++ type: every storage that has E declares it the same way, and a
     *  value or a label given twice, or another declaration of E, throws std::system_error with
     *  orm_error_code::type_mismatch.
     */
    template<class E>
    internal::enum_t<E> make_enum(std::string name, std::vector<std::pair<E, std::string>> labels) {
        static_assert(std::is_enum<E>::value, "make_enum takes an enum type");
        internal::declare_enum(name, labels);
        return {std::move(name), std::move(labels)};
    }
}
