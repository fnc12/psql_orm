#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <utility>

#include "psql_orm.hpp"
#include "statement_serializer/select.hpp"

/**
 *  The tables of the tests of the statements of step 15 of the plan (subqueries, compound selects, DISTINCT, row
 *  locks, window functions, CTEs) and serialize(...), which writes a select over them.
 */
namespace query_fixtures {
    struct User {
        int64_t id = 0;
        std::string email;
        std::optional<std::string> name;
        int32_t visits = 0;
        int64_t departmentId = 0;
    };

    struct Department {
        int64_t id = 0;
        std::string name;
        double budget = 0;
    };

    inline const auto tables =
        std::make_tuple(psql_orm::make_table<User>("users",
                                                   psql_orm::make_column("id", &User::id, psql_orm::primary_key()),
                                                   psql_orm::make_column("email", &User::email),
                                                   psql_orm::make_column("name", &User::name),
                                                   psql_orm::make_column("visits", &User::visits),
                                                   psql_orm::make_column("department_id", &User::departmentId)),
                        psql_orm::make_table<Department>(
                            "departments",
                            psql_orm::make_column("id", &Department::id, psql_orm::primary_key()),
                            psql_orm::make_column("name", &Department::name),
                            psql_orm::make_column("budget", &Department::budget)));

    template<class S, class ...Args>
    psql_orm::internal::select_statement serialize(psql_orm::internal::parameters &values, S selected,
                                                   const Args &...args) {
        return psql_orm::internal::serialize_select(tables,
                                                    psql_orm::internal::make_selected(std::move(selected)),
                                                    std::forward_as_tuple(args...),
                                                    values);
    }
}

namespace query_fixtures {
    /**
     *  The SQL of a select or a compound select over the tables.
     */
    template<class Q>
    psql_orm::internal::select_statement serialize_query(psql_orm::internal::parameters &values, const Q &query) {
        return psql_orm::internal::serialize_query(tables, query, values);
    }
}
