#include <catch2/catch_all.hpp>

#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "psql_orm.hpp"

using namespace psql_orm;
using psql_orm::internal::index_description;
using psql_orm::internal::index_plan;

namespace {
    index_description emailIndex() {
        index_description result;
        result.method = "btree";
        result.key = {"lower(email)"};
        result.included = {"name"};
        result.predicate = "active";
        result.on_table = true;
        return result;
    }
    
    const std::string createSql = "CREATE INDEX \"users_email\" ON \"users\" ((lower(\"email\"))) INCLUDE (\"name\") "
                                  "WHERE \"active\" = TRUE";
}

TEST_CASE("plan_index: an index the database does not have is created") {
    const index_plan plan = internal::plan_index("\"users_email\"", createSql, std::nullopt, emailIndex());
    REQUIRE(plan.result == sync_schema_result::new_table_created);
    REQUIRE(plan.drop.empty());
    REQUIRE(plan.create == std::vector<std::string>{createSql});
}

TEST_CASE("plan_index: the same index as the server describes both is in sync") {
    const index_plan plan = internal::plan_index("\"users_email\"", createSql, emailIndex(), emailIndex());
    REQUIRE(plan.result == sync_schema_result::already_in_sync);
    REQUIRE(plan.drop.empty());
    REQUIRE(plan.create.empty());
}

TEST_CASE("plan_index: any difference drops the index and creates it again") {
    index_description existing = emailIndex();
    SECTION("the key") {
        existing.key = {"email"};
    }
    SECTION("the order of the key") {
        existing.key = {"lower(email)", "id"};
    }
    SECTION("the included columns") {
        existing.included = {};
    }
    SECTION("the predicate") {
        existing.predicate = "";
    }
    SECTION("the method") {
        existing.method = "hash";
    }
    SECTION("uniqueness") {
        existing.unique = true;
    }
    SECTION("an index of the same name on another table") {
        existing.on_table = false;
    }
    const index_plan plan = internal::plan_index("\"app\".\"users_email\"", createSql, existing, emailIndex());
    REQUIRE(plan.result == sync_schema_result::dropped_and_recreated);
    REQUIRE(plan.drop == std::vector<std::string>{"DROP INDEX \"app\".\"users_email\""});
    REQUIRE(plan.create == std::vector<std::string>{createSql});
}

TEST_CASE("plan_index: an index that reads a column dropped and added again is created again") {
    const index_plan plan =
        internal::plan_index("\"app\".\"users_email\"", createSql, emailIndex(), emailIndex(), true);
    REQUIRE(plan.result == sync_schema_result::dropped_and_recreated);
    REQUIRE(plan.drop == std::vector<std::string>{"DROP INDEX \"app\".\"users_email\""});
    REQUIRE(plan.create == std::vector<std::string>{createSql});
    
    //  a new index is only created
    const index_plan created =
        internal::plan_index("\"app\".\"users_email\"", createSql, std::nullopt, emailIndex(), true);
    REQUIRE(created.result == sync_schema_result::new_table_created);
    REQUIRE(created.drop.empty());
    REQUIRE(created.create == std::vector<std::string>{createSql});
}

TEST_CASE("sync_schema_result: dropped_and_recreated prints as in sqlite_orm") {
    std::ostringstream stream;
    stream << sync_schema_result::dropped_and_recreated;
    REQUIRE(stream.str() == "old table dropped and recreated");
}
