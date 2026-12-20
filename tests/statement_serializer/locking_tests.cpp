#include <catch2/catch_all.hpp>

#include <cstdint>
#include <string>
#include <tuple>
#include <vector>

#include "query_fixtures.hpp"

using namespace psql_orm;
using namespace query_fixtures;
using psql_orm::internal::parameters;
using psql_orm::internal::select_statement;
using psql_orm::internal::serialize_conditions;

namespace {
    template<class ...Cs>
    std::string conditionsSql(parameters &values, const Cs &...conditions) {
        return serialize_conditions(tables, std::forward_as_tuple(conditions...), values);
    }
}

TEST_CASE("row lock: a condition of get_all, after LIMIT and OFFSET whatever the order of the arguments") {
    parameters values;
    SECTION("for_update().skip_locked()") {
        REQUIRE(conditionsSql(values, for_update().skip_locked(), limit(10), where(c(&User::visits) == 0)) ==
                " WHERE \"users\".\"visits\" = $1 LIMIT $2 FOR UPDATE SKIP LOCKED");
        REQUIRE(values.oids() == std::vector<Oid>{23, 20});
    }
    SECTION("the strengths, NOWAIT, the last of nowait() and skip_locked() taken") {
        REQUIRE(conditionsSql(values, for_update()) == " FOR UPDATE");
        REQUIRE(conditionsSql(values, for_no_key_update().nowait()) == " FOR NO KEY UPDATE NOWAIT");
        REQUIRE(conditionsSql(values, for_share()) == " FOR SHARE");
        REQUIRE(conditionsSql(values, for_key_share().nowait().skip_locked()) == " FOR KEY SHARE SKIP LOCKED");
        REQUIRE(values.size() == 0);
    }
}

TEST_CASE("row lock: of<...>() names the tables of a select whose rows are locked, several locks in their order") {
    parameters values;
    const select_statement statement =
        serialize(values,
                  columns(&User::email, &Department::name),
                  for_update().of<User>().nowait(),
                  inner_join<Department>(on(c(&User::departmentId) == &Department::id)),
                  for_key_share().of<Department>(),
                  order_by(&User::id),
                  offset(5));
    REQUIRE(statement.sql == "SELECT \"users\".\"email\", \"departments\".\"name\" FROM \"users\" INNER JOIN "
                             "\"departments\" ON \"users\".\"department_id\" = \"departments\".\"id\" ORDER BY "
                             "\"users\".\"id\" OFFSET $1 FOR UPDATE OF \"users\" NOWAIT FOR KEY SHARE OF "
                             "\"departments\"");

    parameters both;
    REQUIRE(serialize(both, columns(&User::id, &Department::id), for_no_key_update().of<User, Department>()).sql ==
            "SELECT \"users\".\"id\", \"departments\".\"id\" FROM \"users\" CROSS JOIN \"departments\" FOR NO KEY "
            "UPDATE OF \"users\", \"departments\"");
}
