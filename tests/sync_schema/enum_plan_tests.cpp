#include <catch2/catch_all.hpp>

#include <string>
#include <system_error>
#include <vector>

#include "psql_orm.hpp"

using psql_orm::orm_error_code;
using psql_orm::internal::enum_description;
using psql_orm::internal::plan_enum;

namespace {
    enum_description existingEnum(std::vector<std::string> labels) {
        enum_description result;
        result.exists = true;
        result.is_enum = true;
        result.labels = std::move(labels);
        return result;
    }
}

TEST_CASE("plan_enum: a missing enum is created with its labels in order") {
    REQUIRE(plan_enum("\"role\"", {"admin", "it's"}, enum_description()) ==
            std::vector<std::string>{"CREATE TYPE \"role\" AS ENUM ('admin', 'it''s')"});
    REQUIRE(plan_enum("\"empty\"", {}, enum_description()) ==
            std::vector<std::string>{"CREATE TYPE \"empty\" AS ENUM ()"});
}

TEST_CASE("plan_enum: an enum with every label is left alone, labels only in the database stay") {
    REQUIRE(plan_enum("\"role\"", {"admin", "member"}, existingEnum({"admin", "member"})).empty());
    REQUIRE(plan_enum("\"role\"", {"member"}, existingEnum({"admin", "member", "guest"})).empty());
}

TEST_CASE("plan_enum: missing labels are added where the declaration has them") {
    REQUIRE(plan_enum("\"role\"", {"admin", "owner", "member", "guest"}, existingEnum({"admin", "member"})) ==
            std::vector<std::string>{
                "ALTER TYPE \"role\" ADD VALUE 'owner' AFTER 'admin'",
                "ALTER TYPE \"role\" ADD VALUE 'guest' AFTER 'member'",
            });
    REQUIRE(plan_enum("\"role\"", {"root", "admin"}, existingEnum({"admin"})) ==
            std::vector<std::string>{"ALTER TYPE \"role\" ADD VALUE 'root' BEFORE 'admin'"});
    REQUIRE(plan_enum("\"role\"", {"a", "b"}, existingEnum({})) ==
            std::vector<std::string>{
                "ALTER TYPE \"role\" ADD VALUE 'a'",
                "ALTER TYPE \"role\" ADD VALUE 'b' AFTER 'a'",
            });
}

TEST_CASE("plan_enum: a type of the name that is not an enum") {
    enum_description table;
    table.exists = true;
    REQUIRE_THROWS_MATCHES(
        plan_enum("\"role\"", {"admin"}, table),
        std::system_error,
        Catch::Matchers::Predicate<std::system_error>([](const std::system_error &error) {
            return error.code() == orm_error_code::type_mismatch &&
                   std::string(error.what()) ==
                       "type \"role\" exists and is not an enum: Type of a result column does not match the C++ type";
        }));
}
