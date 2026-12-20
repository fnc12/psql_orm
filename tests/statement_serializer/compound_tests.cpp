#include <catch2/catch_all.hpp>

#include <cstdint>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

#include "query_fixtures.hpp"

using namespace psql_orm;
using namespace query_fixtures;
using psql_orm::internal::parameters;
using psql_orm::internal::query_row;
using psql_orm::internal::select_statement;

TEST_CASE("compound select: UNION, UNION ALL, INTERSECT, EXCEPT, the names of the first query") {
    parameters values;
    SECTION("union_") {
        const select_statement statement =
            query_fixtures::serialize_query(values, union_(select(&User::email), select(&Department::name)));
        REQUIRE(statement.sql == "SELECT \"users\".\"email\" FROM \"users\" UNION SELECT \"departments\".\"name\" "
                                 "FROM \"departments\"");
        REQUIRE(statement.names == std::vector<std::string>{"email"});
    }
    SECTION("union_all of three, the parameters numbered from the first query") {
        const select_statement statement = query_fixtures::serialize_query(
            values,
            union_all(select(&User::id, where(c(&User::visits) > 3)),
                      select(&Department::id, where(c(&Department::budget) < 1.5)),
                      select(&User::departmentId)));
        REQUIRE(statement.sql == "SELECT \"users\".\"id\" FROM \"users\" WHERE \"users\".\"visits\" > $1 UNION ALL "
                                 "SELECT \"departments\".\"id\" FROM \"departments\" WHERE "
                                 "\"departments\".\"budget\" < $2 UNION ALL SELECT \"users\".\"department_id\" FROM "
                                 "\"users\"");
        REQUIRE(values.oids() == std::vector<Oid>{23, 701});
    }
    SECTION("intersect, except") {
        REQUIRE(query_fixtures::serialize_query(values, intersect(select(&User::departmentId), select(&Department::id)))
                    .sql == "SELECT \"users\".\"department_id\" FROM \"users\" INTERSECT SELECT \"departments\".\"id\" "
                            "FROM \"departments\"");
        REQUIRE(query_fixtures::serialize_query(values, except(select(&Department::id), select(&User::departmentId)))
                    .sql == "SELECT \"departments\".\"id\" FROM \"departments\" EXCEPT SELECT "
                            "\"users\".\"department_id\" FROM \"users\"");
    }
}

TEST_CASE("compound select: parentheses around a nested compound and a query with ORDER BY, LIMIT or OFFSET") {
    parameters values;
    const select_statement statement = query_fixtures::serialize_query(
        values,
        except(select(&Department::id, order_by(&Department::budget).desc(), limit(3)),
               intersect(select(&User::departmentId, offset(1)), select(&Department::id))));
    REQUIRE(statement.sql == "(SELECT \"departments\".\"id\" FROM \"departments\" ORDER BY \"departments\".\"budget\" "
                             "DESC LIMIT $1) EXCEPT ((SELECT \"users\".\"department_id\" FROM \"users\" OFFSET $2) "
                             "INTERSECT SELECT \"departments\".\"id\" FROM \"departments\")");
    REQUIRE(values.oids() == std::vector<Oid>{20, 20});
}

TEST_CASE("compound select: a subquery of IN and a value") {
    parameters values;
    const select_statement statement = serialize(
        values,
        &User::email,
        where(c(&User::departmentId).in(union_(select(&Department::id, where(c(&Department::budget) > 1.5)),
                                               select(&User::departmentId, where(c(&User::visits) == 0))))));
    REQUIRE(statement.sql == "SELECT \"users\".\"email\" FROM \"users\" WHERE \"users\".\"department_id\" IN (SELECT "
                             "\"departments\".\"id\" FROM \"departments\" WHERE \"departments\".\"budget\" > $1 UNION "
                             "SELECT \"users\".\"department_id\" FROM \"users\" WHERE \"users\".\"visits\" = $2)");
    REQUIRE(values.oids() == std::vector<Oid>{701, 23});
}

TEST_CASE("compound select: the rows are those of the first query") {
    STATIC_REQUIRE(
        std::is_same<query_row<decltype(union_(select(&User::id), select(&Department::id)))>::type, int64_t>::value);
    STATIC_REQUIRE(std::is_same<query_row<decltype(union_all(select(columns(&User::id, &User::email)),
                                                             select(columns(&Department::id, &Department::name))))>::type,
                                std::tuple<int64_t, std::string>>::value);
}
