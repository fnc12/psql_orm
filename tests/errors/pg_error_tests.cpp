#include <catch2/catch_all.hpp>

#include "psql_orm.hpp"

using namespace psql_orm;

namespace {
    pg_error makeError(std::string code) {
        pg_error_fields fields;
        fields.sqlstate = std::move(code);
        fields.message = "message";
        return pg_error(std::move(fields));
    }
}

TEST_CASE("pg_error fields") {
    pg_error_fields fields;
    fields.sqlstate = "23505";
    fields.severity = "ERROR";
    fields.message = "duplicate key value violates unique constraint \"users_pkey\"";
    fields.detail = "Key (id)=(1) already exists.";
    fields.hint = "hint";
    fields.schema_name = "public";
    fields.table_name = "users";
    fields.column_name = "id";
    fields.constraint_name = "users_pkey";
    const pg_error error(fields);
    
    REQUIRE(std::string(error.what()) == "duplicate key value violates unique constraint \"users_pkey\"");
    REQUIRE(error.sqlstate() == "23505");
    REQUIRE(error.severity() == "ERROR");
    REQUIRE(error.message() == "duplicate key value violates unique constraint \"users_pkey\"");
    REQUIRE(error.detail() == "Key (id)=(1) already exists.");
    REQUIRE(error.hint() == "hint");
    REQUIRE(error.schema_name() == "public");
    REQUIRE(error.table_name() == "users");
    REQUIRE(error.column_name() == "id");
    REQUIRE(error.constraint_name() == "users_pkey");
    REQUIRE(error.code() == sqlstate::unique_violation);
    REQUIRE(error.code() != sqlstate::foreign_key_violation);
    REQUIRE(error.code().message() == "SQLSTATE 23505");
    REQUIRE(error.is_integrity_constraint_violation());
    REQUIRE_FALSE(error.is_serialization_failure());
}

TEST_CASE("pg_error classes") {
    REQUIRE(makeError("23000").is_integrity_constraint_violation());
    REQUIRE(makeError("23P01").is_integrity_constraint_violation());
    REQUIRE_FALSE(makeError("22001").is_integrity_constraint_violation());
    REQUIRE_FALSE(makeError("").is_integrity_constraint_violation());
    
    REQUIRE(makeError("40001").is_serialization_failure());
    REQUIRE(makeError("40P01").is_serialization_failure());
    REQUIRE_FALSE(makeError("40002").is_serialization_failure());
    REQUIRE_FALSE(makeError("40001").is_integrity_constraint_violation());
}

TEST_CASE("pg_error without sqlstate") {
    const pg_error error = makeError("");
    REQUIRE(error.code().value() == -1);
    REQUIRE(error.code().category() == get_sqlstate_category());
    REQUIRE(error.code().message() == "SQLSTATE unknown");
    REQUIRE(std::string(error.what()) == "message");
}

TEST_CASE("pg_error is a std::system_error") {
    bool caught = false;
    try {
        throw makeError("40P01");
    } catch (const std::system_error &error) {
        caught = true;
        REQUIRE(error.code() == sqlstate::deadlock_detected);
        REQUIRE(std::string(error.what()) == "message");
    }
    REQUIRE(caught);
}
