#include <catch2/catch_all.hpp>

#include "psql_orm.hpp"

using namespace psql_orm;

TEST_CASE("sqlstate value") {
    STATIC_REQUIRE(internal::sqlstate_value("00000") == 0);
    STATIC_REQUIRE(internal::sqlstate_value("00001") == 1);
    STATIC_REQUIRE(internal::sqlstate_value("0000Z") == 35);
    STATIC_REQUIRE(internal::sqlstate_value("00010") == 36);
    STATIC_REQUIRE(internal::sqlstate_value("ZZZZZ") == 36 * 36 * 36 * 36 * 36 - 1);
    STATIC_REQUIRE(internal::sqlstate_value("2350") == -1);
    STATIC_REQUIRE(internal::sqlstate_value("235051") == -1);
    STATIC_REQUIRE(internal::sqlstate_value("23p01") == -1);
    REQUIRE(internal::sqlstate_value(std::string_view()) == -1);
    REQUIRE(internal::sqlstate_value(std::string_view("23505")) == int(sqlstate::unique_violation));
}

TEST_CASE("sqlstate string") {
    REQUIRE(internal::sqlstate_string(int(sqlstate::unique_violation)) == "23505");
    REQUIRE(internal::sqlstate_string(int(sqlstate::exclusion_violation)) == "23P01");
    REQUIRE(internal::sqlstate_string(int(sqlstate::invalid_catalog_name)) == "3D000");
    REQUIRE(internal::sqlstate_string(int(sqlstate::internal_error)) == "XX000");
    REQUIRE(internal::sqlstate_string(0) == "00000");
    REQUIRE(internal::sqlstate_string(-1).empty());
    REQUIRE(internal::sqlstate_string(36 * 36 * 36 * 36 * 36).empty());
}

TEST_CASE("sqlstate category") {
    const std::error_code code = sqlstate::serialization_failure;
    REQUIRE(code.category() == get_sqlstate_category());
    REQUIRE(std::string(code.category().name()) == "sqlstate");
    REQUIRE(code.message() == "SQLSTATE 40001");
    REQUIRE(std::error_code(-1, get_sqlstate_category()).message() == "SQLSTATE unknown");
    REQUIRE(code == sqlstate::serialization_failure);
    REQUIRE(code != sqlstate::deadlock_detected);
    REQUIRE(code != std::error_code(int(sqlstate::serialization_failure), std::generic_category()));
}
