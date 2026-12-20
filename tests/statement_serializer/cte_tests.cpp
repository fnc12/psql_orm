#include <catch2/catch_all.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <system_error>
#include <tuple>
#include <type_traits>
#include <vector>

#include "prepared/bound_values.hpp"
#include "query_fixtures.hpp"
#include "statement_serializer/cte.hpp"

using namespace psql_orm;
using namespace query_fixtures;
using psql_orm::internal::bound_values_of;
using psql_orm::internal::parameters;
using psql_orm::internal::query_row;
using psql_orm::internal::select_statement;
using psql_orm::internal::serialize_with;

namespace {
    using active = decltype(1_ctealias);
    using counts = decltype(2_ctealias);
}

TEST_CASE("with: the columns of a common table expression named by its query, the parameters in the order of the "
          "text") {
    parameters values;
    const auto statement =
        with(cte<active>().as(select(columns(&User::id, as<colalias_a>(cast<int32_t>(c(&User::visits) * 2))),
                                     where(c(&User::visits) > 3))),
             select(columns(column<active>(&User::id), column<active>(colalias_a{})),
                    where(column<active>(colalias_a{}) < 100)));
    const select_statement serialized = serialize_with(tables, statement, values);
    REQUIRE(serialized.sql == "WITH \"1\"(\"id\", \"a\") AS (SELECT \"users\".\"id\", CAST(\"users\".\"visits\" * $1 "
                              "AS integer) AS \"a\" FROM \"users\" WHERE \"users\".\"visits\" > $2) SELECT "
                              "\"1\".\"id\", \"1\".\"a\" FROM \"1\" WHERE \"1\".\"a\" < $3");
    REQUIRE(serialized.names == std::vector<std::string>{"id", "a"});
    REQUIRE(values.oids() == std::vector<Oid>{23, 23, 23});
    STATIC_REQUIRE(std::is_same<query_row<std::decay_t<decltype(statement.expression)>,
                                          std::decay_t<decltype(statement.ctes)>>::type,
                                std::tuple<int64_t, int32_t>>::value);

    auto prepared = statement;
    REQUIRE(bound_values_of(prepared) == std::make_tuple(2, 3, 100));
}

TEST_CASE("with_recursive: the columns of cte<M>(aliases...), a numeric alias, the types of the first query") {
    using cnt = decltype(1_ctealias);
    parameters values;
    const auto statement = with_recursive(
        cte<cnt>(colalias_i{})
            .as(union_all(select(1),
                          select(cast<int>(column<cnt>(colalias_i{}) + 1), where(column<cnt>(colalias_i{}) < 10)))),
        select(column<cnt>(1_colalias)));
    const select_statement serialized = serialize_with(tables, statement, values);
    REQUIRE(serialized.sql == "WITH RECURSIVE \"1\"(\"i\") AS (SELECT $1 UNION ALL SELECT CAST(\"1\".\"i\" + $2 AS "
                              "integer) FROM \"1\" WHERE \"1\".\"i\" < $3) SELECT \"1\".\"i\" FROM \"1\"");
    REQUIRE(serialized.names == std::vector<std::string>{"i"});
    STATIC_REQUIRE(std::is_same<query_row<std::decay_t<decltype(statement.expression)>,
                                          std::decay_t<decltype(statement.ctes)>>::type,
                                int>::value);

    parameters sugar;
    REQUIRE(serialize_with(tables,
                           with_recursive(cnt{}(colalias_i{}).as(union_all(select(1),
                                                                           select(cast<int>(cnt{}->*colalias_i{} + 1),
                                                                                  where(cnt{}->*colalias_i{} < 10)))),
                                          select(cnt{}->*colalias_i{})),
                           sugar)
                .sql == serialized.sql);
}

TEST_CASE("with: several common table expressions, one reading another, joined with a table") {
    parameters values;
    const auto statement = with(
        std::make_tuple(cte<active>().as(select(columns(&User::departmentId, as<colalias_c>(count())),
                                                group_by(&User::departmentId))),
                        cte<counts>().as(select(column<active>(&User::departmentId),
                                                where(column<active>(colalias_c{}) > 1)))),
        select(columns(&Department::name, column<active>(colalias_c{})),
               inner_join<counts>(on(column<counts>(&User::departmentId) == &Department::id)),
               left_join<active>(on(column<active>(1_colalias) == &Department::id))));
    const select_statement serialized = serialize_with(tables, statement, values);
    REQUIRE(serialized.sql ==
            "WITH \"1\"(\"department_id\", \"c\") AS (SELECT \"users\".\"department_id\", count(*) AS \"c\" FROM "
            "\"users\" GROUP BY \"users\".\"department_id\"), \"2\"(\"department_id\") AS (SELECT "
            "\"1\".\"department_id\" FROM \"1\" WHERE \"1\".\"c\" > $1) SELECT \"departments\".\"name\", \"1\".\"c\" "
            "FROM \"departments\" INNER JOIN \"2\" ON \"2\".\"department_id\" = \"departments\".\"id\" LEFT JOIN \"1\" "
            "ON \"1\".\"department_id\" = \"departments\".\"id\"");
    REQUIRE(serialized.names == std::vector<std::string>{"name", "c"});
    //  LEFT JOIN: the column of the common table expression read as std::optional
    STATIC_REQUIRE(std::is_same<query_row<std::decay_t<decltype(statement.expression)>,
                                          std::decay_t<decltype(statement.ctes)>>::type,
                                std::tuple<std::string, std::optional<int64_t>>>::value);
}

TEST_CASE("with: a member pointer of the type of a selected one that the query does not select throws "
          "column_not_found") {
    parameters values;
    const auto statement = with(cte<active>().as(select(columns(&User::id, &User::email))),
                                select(column<active>(&User::departmentId)));
    const auto notSelected = [](const std::system_error &error) {
        return error.code() == orm_error_code::column_not_found &&
               std::string(error.what()) == "not selected by the common table expression \"1\": Member pointer is "
                                            "not mapped to a column of any table";
    };
    REQUIRE_THROWS_MATCHES(serialize_with(tables, statement, values),
                           std::system_error,
                           Catch::Matchers::Predicate<std::system_error>(notSelected));
}
