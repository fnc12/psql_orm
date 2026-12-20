#include <catch2/catch_all.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

#include "prepared/bound_values.hpp"
#include "query_fixtures.hpp"

using namespace psql_orm;
using namespace query_fixtures;
using psql_orm::internal::bound_values_of;
using psql_orm::internal::expression_type_t;
using psql_orm::internal::parameters;
using psql_orm::internal::query_row;
using psql_orm::internal::select_statement;

TEST_CASE("distinct: SELECT DISTINCT, the rows as without it") {
    parameters values;
    SECTION("one expression") {
        const select_statement statement = serialize(values, distinct(&User::name));
        REQUIRE(statement.sql == "SELECT DISTINCT \"users\".\"name\" FROM \"users\"");
        REQUIRE(statement.names == std::vector<std::string>{"name"});
        STATIC_REQUIRE(
            std::is_same<query_row<decltype(select(distinct(&User::name)))>::type, std::optional<std::string>>::value);
    }
    SECTION("columns(...)") {
        const select_statement statement =
            serialize(values, distinct(columns(&User::departmentId, &User::visits)), where(c(&User::id) > 1));
        REQUIRE(statement.sql == "SELECT DISTINCT \"users\".\"department_id\", \"users\".\"visits\" FROM \"users\" "
                                 "WHERE \"users\".\"id\" > $1");
        REQUIRE(statement.names == std::vector<std::string>{"department_id", "visits"});
        STATIC_REQUIRE(std::is_same<query_row<decltype(select(distinct(columns(&User::departmentId,
                                                                                &User::visits))))>::type,
                                    std::tuple<int64_t, int32_t>>::value);
    }
}

TEST_CASE("distinct: the argument of an aggregate, count(DISTINCT ...)") {
    parameters values;
    const select_statement statement =
        serialize(values, columns(count(distinct(&User::name)), sum(distinct(c(&User::visits) + 1))));
    REQUIRE(statement.sql == "SELECT count(DISTINCT \"users\".\"name\"), sum(DISTINCT \"users\".\"visits\" + $1) FROM "
                             "\"users\"");
    STATIC_REQUIRE(std::is_same<expression_type_t<decltype(count(distinct(&User::name)))>, int64_t>::value);
    STATIC_REQUIRE(
        std::is_same<expression_type_t<decltype(sum(distinct(&User::visits)))>, std::optional<int64_t>>::value);
}

TEST_CASE("distinct_on: SELECT DISTINCT ON (...) first in the text and in the numbers of the parameters") {
    parameters values;
    const select_statement statement = serialize(values,
                                                 columns(&User::email, cast<int32_t>(c(&User::visits) / 5)),
                                                 where(c(&User::id) > 1),
                                                 distinct_on(c(&User::visits) / 10, &User::departmentId),
                                                 multi_order_by(order_by(c(&User::visits) / 10), order_by(&User::id)));
    REQUIRE(statement.sql == "SELECT DISTINCT ON (\"users\".\"visits\" / $1, \"users\".\"department_id\") "
                             "\"users\".\"email\", CAST(\"users\".\"visits\" / $2 AS integer) FROM \"users\" WHERE "
                             "\"users\".\"id\" > $3 ORDER BY \"users\".\"visits\" / $4, \"users\".\"id\"");
    REQUIRE(values.oids() == std::vector<Oid>{23, 23, 23, 23});

    auto prepared = select(columns(&User::email, cast<int32_t>(c(&User::visits) / 5)),
                           where(c(&User::id) > 1),
                           distinct_on(c(&User::visits) / 10));
    const auto bound = bound_values_of(prepared);
    REQUIRE(bound == std::make_tuple(10, 5, 1));

    parameters onlyDistinctOn;
    REQUIRE(serialize(onlyDistinctOn, count(), distinct_on(&Department::name)).sql ==
            "SELECT DISTINCT ON (\"departments\".\"name\") count(*) FROM \"departments\"");
}
