#include <catch2/catch_all.hpp>

#include "table_traits.hpp"
#include "schema/table.hpp"
#include "schema/column.hpp"

using namespace psql_orm;

TEST_CASE("table traits") {
    struct User {
        int id = 0;
    };
    struct Visit {
        int id = 0;
    };
    auto tablesTuple = std::make_tuple(make_table<User>("users",
                                                        make_column("id", &User::id)),
                                       make_table<Visit>("visits",
                                                         make_column("id", &Visit::id)));
    std::string foundTableName;
    decltype(foundTableName) expectedTableName;
    SECTION("users") {
        foundTableName = internal::find_table_by_object<User>(tablesTuple).name;
        expectedTableName = "users";
    }
    SECTION("visits") {
        foundTableName = internal::find_table_by_object<Visit>(tablesTuple).name;
        expectedTableName = "visits";
    }
    REQUIRE(foundTableName == expectedTableName);
}
