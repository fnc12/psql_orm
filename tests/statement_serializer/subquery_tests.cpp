#include <catch2/catch_all.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

#include "query_fixtures.hpp"

using namespace psql_orm;
using namespace query_fixtures;
using psql_orm::internal::expression_type_t;
using psql_orm::internal::parameters;
using psql_orm::internal::select_statement;

TEST_CASE("subquery: IN (SELECT ...), NOT IN, the free function and the member") {
    parameters values;
    SECTION("in(operand, select(...)): the list is the subquery, its tables are not in the FROM around it") {
        const select_statement statement =
            serialize(values, &User::email, where(in(&User::departmentId,
                                                     select(&Department::id, where(c(&Department::budget) > 1.5)))));
        REQUIRE(statement.sql == "SELECT \"users\".\"email\" FROM \"users\" WHERE \"users\".\"department_id\" IN "
                                 "(SELECT \"departments\".\"id\" FROM \"departments\" WHERE "
                                 "\"departments\".\"budget\" > $1)");
        REQUIRE(values.oids() == std::vector<Oid>{701});
    }
    SECTION("c(...).not_in(select(...))") {
        const select_statement statement =
            serialize(values, &User::id, where(c(&User::departmentId).not_in(select(&Department::id))));
        REQUIRE(statement.sql == "SELECT \"users\".\"id\" FROM \"users\" WHERE \"users\".\"department_id\" NOT IN "
                                 "(SELECT \"departments\".\"id\" FROM \"departments\")");
        REQUIRE(values.size() == 0);
    }
}

TEST_CASE("subquery: EXISTS, NOT EXISTS, correlated by from<T>()") {
    parameters values;
    SECTION("exists(select(..., from<T>(), ...)): the outer column stays the outer table's") {
        const select_statement statement = serialize(
            values,
            &Department::name,
            where(exists(select(&User::id,
                                from<User>(),
                                where(c(&User::departmentId) == &Department::id && c(&User::visits) > 3)))));
        REQUIRE(statement.sql == "SELECT \"departments\".\"name\" FROM \"departments\" WHERE EXISTS (SELECT "
                                 "\"users\".\"id\" FROM \"users\" WHERE (\"users\".\"department_id\" = "
                                 "\"departments\".\"id\") AND (\"users\".\"visits\" > $1))");
        REQUIRE(values.oids() == std::vector<Oid>{23});
    }
    SECTION("!exists(...) is NOT EXISTS, without parentheses around EXISTS") {
        const select_statement statement =
            serialize(values,
                      &Department::name,
                      where(!exists(select(1, from<User>(), where(c(&User::departmentId) == &Department::id)))));
        REQUIRE(statement.sql == "SELECT \"departments\".\"name\" FROM \"departments\" WHERE NOT EXISTS (SELECT $1 "
                                 "FROM \"users\" WHERE \"users\".\"department_id\" = \"departments\".\"id\")");
        REQUIRE(values.oids() == std::vector<Oid>{23});
    }
    STATIC_REQUIRE(std::is_same<expression_type_t<decltype(exists(select(&User::id)))>, bool>::value);
}

TEST_CASE("subquery: a value (SELECT ...), its parameters numbered where it stands in the text") {
    parameters values;
    const select_statement statement =
        serialize(values,
                  columns(&User::email, select(count(), from<Department>(), where(c(&Department::budget) > 1.5))),
                  where(c(&User::visits) > select(avg(&User::visits), from<User>()) &&
                        c(&User::departmentId).in(select(&Department::id, where(c(&Department::name) == "R&D")))));
    REQUIRE(statement.sql == "SELECT \"users\".\"email\", (SELECT count(*) FROM \"departments\" WHERE "
                             "\"departments\".\"budget\" > $1) FROM \"users\" WHERE (\"users\".\"visits\" > (SELECT "
                             "avg(\"users\".\"visits\") FROM \"users\")) AND (\"users\".\"department_id\" IN (SELECT "
                             "\"departments\".\"id\" FROM \"departments\" WHERE \"departments\".\"name\" = $2))");
    REQUIRE(values.oids() == std::vector<Oid>{701, 25});
    REQUIRE(statement.names == std::vector<std::string>{
                                   "email",
                                   "(SELECT count(*) FROM \"departments\" WHERE \"departments\".\"budget\" > $1)"});

    //  NULL without rows: std::optional, once
    STATIC_REQUIRE(std::is_same<expression_type_t<decltype(select(&User::visits))>, std::optional<int32_t>>::value);
    STATIC_REQUIRE(
        std::is_same<expression_type_t<decltype(select(&User::name))>, std::optional<std::string>>::value);
    STATIC_REQUIRE(std::is_same<expression_type_t<decltype(select(max(&User::visits)))>,
                                std::optional<int32_t>>::value);
}
