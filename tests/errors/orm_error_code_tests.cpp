#include <catch2/catch_all.hpp>

#include "psql_orm.hpp"

using namespace psql_orm;

TEST_CASE("orm_error_code") {
    const std::error_code code = orm_error_code::not_found;
    REQUIRE(code.category() == get_orm_error_category());
    REQUIRE(std::string(code.category().name()) == "psql_orm");
    REQUIRE(code.value() == 1);
    REQUIRE(code.message() == "Not found");
    REQUIRE(std::error_code(orm_error_code::column_count_mismatch).message() ==
            "Number of result columns does not match the number of mapped columns");
    REQUIRE(std::error_code(orm_error_code::type_mismatch).message() ==
            "Type of a result column does not match the C++ type");
    REQUIRE(std::error_code(orm_error_code::unsupported_server_setting).message() ==
            "Server setting is not supported by psql_orm");
    REQUIRE(std::error_code(orm_error_code::primary_key_out_of_range).message() ==
            "Primary key value does not fit the type of its column");
    REQUIRE(std::error_code(orm_error_code::nul_in_string_literal).message() ==
            "String constant of the schema contains a NUL character");
    REQUIRE(std::error_code(orm_error_code::column_not_found).message() ==
            "Member pointer is not mapped to a column of any table");
    REQUIRE(std::error_code(orm_error_code::join_without_from).message() ==
            "Join without a table in FROM: name it with from<T>()");
    REQUIRE(std::error_code(orm_error_code::statement_of_another_storage).message() ==
            "Prepared statement belongs to the connection of another storage");
    REQUIRE(std::error_code(orm_error_code::invalid_numeric).message() == "Text is not a numeric value");
    REQUIRE(std::error_code(orm_error_code::invalid_uuid).message() == "Text is not a uuid");
    REQUIRE(std::error_code(orm_error_code::connection_busy).message() ==
            "Connection is busy with an iteration: finish it before the next query");
    REQUIRE(std::error_code(orm_error_code::trying_to_dereference_null_iterator).message() ==
            "Trying to dereference null iterator");
    REQUIRE(std::error_code(orm_error_code::invalid_date).message() == "Not a date PostgreSQL keeps");
    REQUIRE(std::error_code(orm_error_code::invalid_time).message() == "Not a time of day");
    REQUIRE(std::error_code(orm_error_code::invalid_timestamp).message() == "Not a timestamp PostgreSQL keeps");
    REQUIRE(std::error_code(0, get_orm_error_category()).message() == "Unknown error");
    REQUIRE(code != sqlstate::unique_violation);
    
    const std::system_error error(orm_error_code::not_found);
    REQUIRE(error.code() == orm_error_code::not_found);
}
